#include "analysis/livestack.hpp"

#include "util/simd.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <thread>

namespace slopcap::analysis {

namespace {

struct Site {
    int x, y;
};
struct Sites {
    Site r, g1, g2, b;
};

Sites sitesOf(Bayer b) {
    switch (b) {
        case Bayer::GRBG: return {{1, 0}, {0, 0}, {1, 1}, {0, 1}};
        case Bayer::GBRG: return {{0, 1}, {0, 0}, {1, 1}, {1, 0}};
        case Bayer::BGGR: return {{1, 1}, {1, 0}, {0, 1}, {0, 0}};
        default: return {{0, 0}, {1, 0}, {0, 1}, {1, 1}};   // RGGB
    }
}

/// [1 2 1] / 4 each way, in place (edges repeated).
void blur121(std::vector<float>& img, std::vector<float>& tmp, int w, int h) {
    tmp.resize(img.size());
    for (int y = 0; y < h; ++y) {
        const float* s = img.data() + static_cast<std::size_t>(y) * w;
        float* d = tmp.data() + static_cast<std::size_t>(y) * w;
        d[0] = 0.25f * (3 * s[0] + s[1]);
        for (int x = 1; x < w - 1; ++x) d[x] = 0.25f * (s[x - 1] + 2 * s[x] + s[x + 1]);
        d[w - 1] = 0.25f * (s[w - 2] + 3 * s[w - 1]);
    }
    for (int y = 0; y < h; ++y) {
        const float* a = tmp.data() + static_cast<std::size_t>(std::max(y - 1, 0)) * w;
        const float* b = tmp.data() + static_cast<std::size_t>(y) * w;
        const float* c = tmp.data() + static_cast<std::size_t>(std::min(y + 1, h - 1)) * w;
        float* d = img.data() + static_cast<std::size_t>(y) * w;
        for (int x = 0; x < w; ++x) d[x] = 0.25f * (a[x] + 2 * b[x] + c[x]);
    }
}

/// One colour of a mosaic at (sx, sy): bilinear between the four sites of that colour around it.
inline float sampleSite(const float* raw, int w, Site s, float sx, float sy) {
    const float u = (sx - static_cast<float>(s.x)) * 0.5f, v = (sy - static_cast<float>(s.y)) * 0.5f;
    const int i = static_cast<int>(u), j = static_cast<int>(v);   // u, v >= 0 here
    const float a = u - static_cast<float>(i), b = v - static_cast<float>(j);
    const float* p = raw + static_cast<std::size_t>(2 * j + s.y) * w + (2 * i + s.x);
    const float* q = p + 2 * static_cast<std::size_t>(w);
    return (p[0] * (1 - a) + p[2] * a) * (1 - b) + (q[0] * (1 - a) + q[2] * a) * b;
}

LiveStackOptions usable(LiveStackOptions o) {
    if (o.threads <= 0) o.threads = std::clamp(static_cast<int>(std::thread::hardware_concurrency()) / 4, 1, 4);
    o.slices = std::max(1, o.slices);
    o.pointStep = std::max(8, o.pointStep & ~3);
    o.windowSeconds = std::max(0.1, o.windowSeconds);
    return o;
}

}  // namespace

LiveStack::LiveStack(LiveStackOptions options) : opt_(usable(options)) {}

void LiveStack::restart(const LiveStackOptions& options) {
    {
        const std::lock_guard lock(pendingMutex_);
        pending_ = usable(options);
    }
    reset();
}

void LiveStack::reset() { resetAsked_.store(true, std::memory_order_release); }

void LiveStack::start(int width, int height, int bitDepth, Bayer bayer) {
    width_ = width, height_ = height, bits_ = bitDepth, bayer_ = bayer;
    channels_ = bayer == Bayer::None ? 1 : 3;
    hw_ = width / 2, hh_ = height / 2;
    const int sh = opt_.pointStep / 2;
    grid_ = hw_ / sh, gridH_ = hh_ / sh;
    raw_.assign(static_cast<std::size_t>(width) * height, 0.f);
    ref_.clear();
    anchor_.assign(static_cast<std::size_t>(hw_) * hh_, 0.f);
    anchorCount_ = 0;
    haveRef_ = false;
    pointValid_.assign(static_cast<std::size_t>(grid_) * gridH_, 0);
    shift_.assign(2 * static_cast<std::size_t>(grid_) * gridH_, 0.f);
    const std::lock_guard lock(mutex_);
    slices_.clear();
    total_ = Planes(width, height, channels_ + 1);
    totalDirty_ = false;
    stats_ = Stats();
}

void LiveStack::makeLuminance(std::vector<float>& out) const {
    out.resize(static_cast<std::size_t>(hw_) * hh_);
    for (int j = 0; j < hh_; ++j) {
        const float* r0 = raw_.data() + static_cast<std::size_t>(2 * j) * width_;
        const float* r1 = r0 + width_;
        float* d = out.data() + static_cast<std::size_t>(j) * hw_;
        for (int i = 0; i < hw_; ++i) d[i] = 0.25f * (r0[2 * i] + r0[2 * i + 1] + r1[2 * i] + r1[2 * i + 1]);
    }
}

bool LiveStack::findDisc(const std::vector<float>& lum, double& cx, double& cy) const {
    const float peak = *std::max_element(lum.begin(), lum.end());
    if (peak < 4.f) return false;
    const float thr = 0.25f * peak;
    double sx = 0, sy = 0, n = 0;
    for (int y = 0; y < hh_; ++y) {
        const float* row = lum.data() + static_cast<std::size_t>(y) * hw_;
        int count = 0;
        long long sum = 0;
        for (int x = 0; x < hw_; ++x) {
            const int in = row[x] > thr;
            count += in;
            sum += in * x;
        }
        sx += static_cast<double>(sum), sy += static_cast<double>(count) * y, n += count;
    }
    const double all = static_cast<double>(lum.size());
    if (n < 0.005 * all || n > 0.9 * all) return false;   // nothing there, or nothing but noise
    cx = sx / n, cy = sy / n;
    return true;
}

void LiveStack::setReference(const std::vector<float>& ref) {
    ref_ = ref;
    const float peak = *std::max_element(ref_.begin(), ref_.end());
    double sum = 0, n = 0;
    for (float v : ref_)
        if (v > 0.25f * peak) sum += v, n += 1;
    const double level = n > 0 ? sum / n : 0;
    const int sh = opt_.pointStep / 2, box = 2 * sh;
    for (int j = 0; j < gridH_; ++j)
        for (int i = 0; i < grid_; ++i) {
            const int bx = i * sh - sh / 2, by = j * sh - sh / 2;
            bool ok = bx >= 0 && by >= 0 && bx + box <= hw_ && by + box <= hh_;
            if (ok) {
                double s = 0;
                for (int y = 0; y < box; ++y) {
                    const float* r = ref_.data() + static_cast<std::size_t>(by + y) * hw_ + bx;
                    for (int x = 0; x < box; ++x) s += r[x];
                }
                ok = s / (box * box) > 0.35 * level;
            }
            pointValid_[static_cast<std::size_t>(j) * grid_ + i] = ok;
        }
    haveRef_ = true;
}

void LiveStack::referenceFromStack() {
    std::vector<float> ref(static_cast<std::size_t>(hw_) * hh_);
    {
        const std::lock_guard lock(mutex_);
        ensureTotal();
        const std::size_t area = total_.area();
        const float* w = total_.plane(channels_);
        if (w[static_cast<std::size_t>(height_ / 2) * width_ + width_ / 2] < static_cast<float>(opt_.bootstrapFrames) * 0.5f) return;
        auto at = [&](std::size_t i) {
            if (w[i] <= 0) return 0.f;
            const float v = channels_ == 1 ? total_.px[i] : 0.25f * (total_.px[i] + 2 * total_.px[area + i] + total_.px[2 * area + i]);
            return v / w[i];
        };
        for (int j = 0; j < hh_; ++j)
            for (int i = 0; i < hw_; ++i) {
                const std::size_t p = static_cast<std::size_t>(2 * j) * width_ + 2 * i;
                ref[static_cast<std::size_t>(j) * hw_ + i] = 0.25f * (at(p) + at(p + 1) + at(p + width_) + at(p + width_ + 1));
            }
    }
    blur121(ref, tmp_, hw_, hh_);
    setReference(ref);
    // Pin it to the anchor: where the anchor has what the stack shows at each point is how far the stack has crept,
    // and the reference is the stack's picture moved back by that.
    std::vector<float> creep(shift_.size());
    matchPoints(anchor_, 0, 0, creep);
    const int sh = opt_.pointStep / 2;
    const float step = static_cast<float>(sh), first = step / 2 - 0.5f;
    if (grid_ < 2 || gridH_ < 2) return;
    std::vector<float> pinned(ref.size());
    for (int y = 0; y < hh_; ++y) {
        const float gyf = std::clamp((static_cast<float>(y) - first) / step, 0.f, static_cast<float>(gridH_ - 1));
        const int j0 = std::min(static_cast<int>(gyf), gridH_ - 2);
        const float fy = gyf - static_cast<float>(j0);
        for (int x = 0; x < hw_; ++x) {
            const float gxf = std::clamp((static_cast<float>(x) - first) / step, 0.f, static_cast<float>(grid_ - 1));
            const int i0 = std::min(static_cast<int>(gxf), grid_ - 2);
            const float fx = gxf - static_cast<float>(i0);
            const float* a = creep.data() + 2 * (static_cast<std::size_t>(j0) * grid_ + i0);
            const float* b = a + 2 * static_cast<std::size_t>(grid_);
            // the points' shifts are in full-resolution px: half of that here
            const float dx = 0.5f * ((a[0] * (1 - fx) + a[2] * fx) * (1 - fy) + (b[0] * (1 - fx) + b[2] * fx) * fy);
            const float dy = 0.5f * ((a[1] * (1 - fx) + a[3] * fx) * (1 - fy) + (b[1] * (1 - fx) + b[3] * fx) * fy);
            const float sx = std::clamp(static_cast<float>(x) - dx, 0.f, static_cast<float>(hw_) - 1.001f);
            const float sy = std::clamp(static_cast<float>(y) - dy, 0.f, static_cast<float>(hh_) - 1.001f);
            const int ix = static_cast<int>(sx), iy = static_cast<int>(sy);
            const float u = sx - static_cast<float>(ix), v = sy - static_cast<float>(iy);
            const float* p = ref.data() + static_cast<std::size_t>(iy) * hw_ + ix;
            pinned[static_cast<std::size_t>(y) * hw_ + x] = (p[0] * (1 - u) + p[1] * u) * (1 - v) + (p[hw_] * (1 - u) + p[hw_ + 1] * u) * v;
        }
    }
    setReference(pinned);
}

double LiveStack::matchPoints(const std::vector<float>& lum, double gx, double gy, std::vector<float>& shifts) const {
    const int sh = opt_.pointStep / 2, box = 2 * sh, s = std::max(1, opt_.search / 2), n = 2 * s + 1;
    const int ox = static_cast<int>(std::lround(gx)), oy = static_cast<int>(std::lround(gy));
    const std::size_t points = static_cast<std::size_t>(grid_) * gridH_;
    std::vector<float> found(2 * points, 0.f), weight(points, 0.f);
    bands_->run(gridH_, [&](int firstRow, int lastRow) {
        std::vector<float> ssd(static_cast<std::size_t>(n) * n);
        for (int j = firstRow; j < lastRow; ++j)
            for (int i = 0; i < grid_; ++i) {
                const std::size_t k = static_cast<std::size_t>(j) * grid_ + i;
                if (!pointValid_[k]) continue;
                const int bx = i * sh - sh / 2, by = j * sh - sh / 2;
                const int fx = bx + ox, fy = by + oy;
                if (fx - s < 0 || fy - s < 0 || fx + s + box > hw_ || fy + s + box > hh_) continue;
                // Mean-free squared difference, so a brighter or dimmer frame (thin cloud, the stack's own scale) matches too
                for (int v = -s; v <= s; ++v)
                    for (int u = -s; u <= s; ++u) {
                        float sd = 0, sdd = 0;
                        for (int y = 0; y < box; ++y) {
                            const float* f = lum.data() + static_cast<std::size_t>(fy + v + y) * hw_ + (fx + u);
                            const float* r = ref_.data() + static_cast<std::size_t>(by + y) * hw_ + bx;
                            SLOPCAP_SIMD_SUM(sd, sdd)
                            for (int x = 0; x < box; ++x) {
                                const float d = f[x] - r[x];
                                sd += d;
                                sdd += d * d;
                            }
                        }
                        ssd[static_cast<std::size_t>(v + s) * n + (u + s)] = sdd - sd * sd / static_cast<float>(box * box);
                    }
                const auto best = std::min_element(ssd.begin(), ssd.end()) - ssd.begin();
                const int bu = static_cast<int>(best % n), bv = static_cast<int>(best / n);
                if (bu == 0 || bv == 0 || bu == n - 1 || bv == n - 1) continue;   // at the edge of the search: not a match
                auto sub = [](float a, float c, float b) {   // the parabola through three samples: where its minimum is
                    const float den = a - 2 * c + b;
                    return den > 1e-12f ? std::clamp(0.5f * (a - b) / den, -1.f, 1.f) : 0.f;
                };
                const float c = ssd[static_cast<std::size_t>(best)];
                const float du = sub(ssd[static_cast<std::size_t>(best) - 1], c, ssd[static_cast<std::size_t>(best) + 1]);
                const float dv = sub(ssd[static_cast<std::size_t>(best - n)], c, ssd[static_cast<std::size_t>(best + n)]);
                // half-resolution offsets to full-resolution pixels, less the part the disc's centre already explains
                found[2 * k] = 2 * (static_cast<float>(ox + bu - s) + du) - 2 * static_cast<float>(gx);
                found[2 * k + 1] = 2 * (static_cast<float>(oy + bv - s) + dv) - 2 * static_cast<float>(gy);
                weight[k] = 1;
            }
    });
    // each point's shift becomes the weighted mean over its neighbours: fills the ones that found nothing, calms the rest
    static constexpr float k3[3] = {1, 2, 1};
    double sq = 0, count = 0;
    for (int j = 0; j < gridH_; ++j)
        for (int i = 0; i < grid_; ++i) {
            float sx = 0, sy = 0, sw = 0;
            for (int dj = -1; dj <= 1; ++dj)
                for (int di = -1; di <= 1; ++di) {
                    const int jj = j + dj, ii = i + di;
                    if (jj < 0 || ii < 0 || jj >= gridH_ || ii >= grid_) continue;
                    const std::size_t q = static_cast<std::size_t>(jj) * grid_ + ii;
                    const float wq = weight[q] * k3[dj + 1] * k3[di + 1];
                    sx += wq * found[2 * q], sy += wq * found[2 * q + 1], sw += wq;
                }
            const std::size_t k = static_cast<std::size_t>(j) * grid_ + i;
            shifts[2 * k] = sw > 0 ? sx / sw : 0.f;
            shifts[2 * k + 1] = sw > 0 ? sy / sw : 0.f;
            if (weight[k] > 0) sq += found[2 * k] * found[2 * k] + found[2 * k + 1] * found[2 * k + 1], count += 1;
        }
    return count > 0 ? std::sqrt(sq / count) : 0;
}

void LiveStack::accumulate(double gx, double gy, Slice& slice) {
    const std::size_t area = total_.area();
    const float step = static_cast<float>(opt_.pointStep), first = step / 2 - 0.5f;
    const bool local = haveRef_ && grid_ >= 2 && gridH_ >= 2;
    const Sites sites = sitesOf(bayer_);
    const float* raw = raw_.data();
    float* s = slice.sum.px.data();
    totalDirty_ = true;
    bands_->run(height_, [&](int firstRow, int lastRow) {
        std::vector<float> rowShift(2 * static_cast<std::size_t>(std::max(grid_, 2)), 0.f);
        for (int y = firstRow; y < lastRow; ++y) {
            if (local) {
                const float g = std::clamp((static_cast<float>(y) - first) / step, 0.f, static_cast<float>(gridH_ - 1));
                const int j0 = std::min(static_cast<int>(g), gridH_ - 2);
                const float fy = g - static_cast<float>(j0);
                const float* a = shift_.data() + 2 * static_cast<std::size_t>(j0) * grid_;
                const float* b = a + 2 * static_cast<std::size_t>(grid_);
                for (int i = 0; i < 2 * grid_; ++i) rowShift[static_cast<std::size_t>(i)] = a[i] * (1 - fy) + b[i] * fy;
            }
            const std::size_t row = static_cast<std::size_t>(y) * width_;
            for (int x = 0; x < width_; ++x) {
                float lx = 0, ly = 0;
                if (local) {
                    const float g = std::clamp((static_cast<float>(x) - first) / step, 0.f, static_cast<float>(grid_ - 1));
                    const int i0 = std::min(static_cast<int>(g), grid_ - 2);
                    const float fx = g - static_cast<float>(i0);
                    const float* r = rowShift.data() + 2 * static_cast<std::size_t>(i0);
                    lx = r[0] * (1 - fx) + r[2] * fx, ly = r[1] * (1 - fx) + r[3] * fx;
                }
                const float sx = static_cast<float>(x) + static_cast<float>(gx) + lx, sy = static_cast<float>(y) + static_cast<float>(gy) + ly;
                const std::size_t i = row + x;
                if (channels_ == 1) {
                    if (!(sx >= 0 && sy >= 0 && sx < static_cast<float>(width_ - 1) && sy < static_cast<float>(height_ - 1))) continue;
                    const int ix = static_cast<int>(sx), iy = static_cast<int>(sy);
                    const float a = sx - static_cast<float>(ix), b = sy - static_cast<float>(iy);
                    const float* p = raw + static_cast<std::size_t>(iy) * width_ + ix;
                    const float v = (p[0] * (1 - a) + p[1] * a) * (1 - b) + (p[width_] * (1 - a) + p[width_ + 1] * a) * b;
                    s[i] += v, s[area + i] += 1;
                } else {
                    if (!(sx >= 2 && sy >= 2 && sx < static_cast<float>(width_ - 3) && sy < static_cast<float>(height_ - 3))) continue;
                    const float r = sampleSite(raw, width_, sites.r, sx, sy);
                    const float g = 0.5f * (sampleSite(raw, width_, sites.g1, sx, sy) + sampleSite(raw, width_, sites.g2, sx, sy));
                    const float b = sampleSite(raw, width_, sites.b, sx, sy);
                    s[i] += r, s[area + i] += g, s[2 * area + i] += b, s[3 * area + i] += 1;
                }
            }
        }
    });
}

void LiveStack::ensureTotal() const {
    if (!totalDirty_) return;
    totalDirty_ = false;
    std::fill(total_.px.begin(), total_.px.end(), 0.f);
    for (const Slice& s : slices_) {
        const float* src = s.sum.px.data();
        float* dst = total_.px.data();
        for (std::size_t i = 0; i < total_.px.size(); ++i) dst[i] += src[i];
    }
}

bool LiveStack::locate(std::span<const std::byte> pixels, int width, int height, int bitDepth, double& cx, double& cy, int& extent) {
    constexpr int kStep = 8;
    const int cw = width / kStep, ch = height / kStep;
    coarse_.resize(static_cast<std::size_t>(cw) * ch);
    const auto* s = reinterpret_cast<const unsigned char*>(pixels.data());
    const std::size_t w = static_cast<std::size_t>(width);
    for (int j = 0; j < ch; ++j) {
        float* d = coarse_.data() + static_cast<std::size_t>(j) * cw;
        const std::size_t row = static_cast<std::size_t>(j) * kStep * w;
        if (bitDepth == 8) {
            const unsigned char *r0 = s + row, *r1 = r0 + w;
            for (int i = 0; i < cw; ++i) d[i] = 0.25f * static_cast<float>(r0[kStep * i] + r0[kStep * i + 1] + r1[kStep * i] + r1[kStep * i + 1]);
        } else {
            const unsigned char *r0 = s + 2 * row, *r1 = r0 + 2 * w;
            auto at = [](const unsigned char* p) { return p[0] | (p[1] << 8); };
            for (int i = 0; i < cw; ++i) {
                const unsigned char *a = r0 + 2 * kStep * i, *b = r1 + 2 * kStep * i;
                d[i] = 0.25f / 257.f * static_cast<float>(at(a) + at(a + 2) + at(b) + at(b + 2));
            }
        }
    }
    blur121(coarse_, coarseTmp_, cw, ch);
    const float peak = *std::max_element(coarse_.begin(), coarse_.end());
    if (peak < 4.f) return false;
    const float thr = 0.25f * peak;
    double sx = 0, sy = 0, n = 0;
    int x0 = cw, x1 = -1, y0 = ch, y1 = -1;
    for (int y = 0; y < ch; ++y) {
        const float* row = coarse_.data() + static_cast<std::size_t>(y) * cw;
        for (int x = 0; x < cw; ++x)
            if (row[x] > thr) {
                sx += x, sy += y, n += 1;
                x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
            }
    }
    const double all = static_cast<double>(coarse_.size());
    if (n < 0.005 * all || n > 0.9 * all) return false;
    cx = kStep * sx / n + 0.5, cy = kStep * sy / n + 0.5;   // the middle of the 2 x 2 cell
    extent = kStep * std::max(x1 - x0 + 1, y1 - y0 + 1);
    return true;
}

bool LiveStack::add(std::span<const std::byte> pixels, int width, int height, int bitDepth, Bayer bayer, double seconds) {
    if (width < 64 || height < 64 || (bitDepth != 8 && bitDepth != 16)) return false;
    const std::size_t bytes = static_cast<std::size_t>(bitDepth / 8);
    if (pixels.size() < static_cast<std::size_t>(width) * height * bytes) return false;
    bool wanted = opt_.cropToPlanet;
    const bool again = resetAsked_.load(std::memory_order_acquire);   // addFrame takes it
    if (again) {
        const std::lock_guard lock(pendingMutex_);
        if (pending_) wanted = pending_->cropToPlanet;
    }
    if (again || width != fullW_ || height != fullH_ || bitDepth != fullBits_ || bayer != fullBayer_) {
        fullW_ = width, fullH_ = height, fullBits_ = bitDepth, fullBayer_ = bayer;
        box_ = wanted ? 0 : -1;
    }
    if (box_ < 0) {
        boxX_ = boxY_ = 0;
        return addFrame(pixels, width, height, bitDepth, bayer, seconds);
    }

    double cx = 0, cy = 0;
    int extent = 0;
    if (!locate(pixels, width, height, bitDepth, cx, cy, extent)) {
        if (box_ == 0) {
            // No stack yet and nothing to start one with: the frame is counted, and that is all. (It used to go the
            // whole way first, turned into floats and halved before it was found empty: two full sensors pointed at
            // a dark sky kept two and a half cores busy doing that.) What a reset or another format leaves goes here.
            if (resetAsked_.exchange(false, std::memory_order_acq_rel)) {
                const std::lock_guard pending(pendingMutex_);
                if (pending_) opt_ = *pending_;
                pending_.reset();
            }
            const std::lock_guard lock(mutex_);
            if (width_ != 0) {
                slices_.clear();
                total_ = Planes();
                totalDirty_ = false;
                stats_ = Stats();
                width_ = height_ = 0;   // the next frame with a planet in it starts the stack
            }
            ++stats_.rejected;
            return false;
        }
        const std::lock_guard lock(mutex_);   // a stack in its box: kept, and the frame counted
        ++stats_.rejected;
        return false;
    }
    if (box_ == 0) {
        // room about the planet for the sky its limb is measured against, the seeing's shifts and the coarsest layers
        const int side = std::max(256, (extent * 3 / 2 + 96 + 31) & ~31);
        box_ = side * 5 <= std::min(width, height) * 3 ? side : -1;   // a planet that fills its frame: the whole frame
        if (box_ < 0) {
            boxX_ = boxY_ = 0;
            return addFrame(pixels, width, height, bitDepth, bayer, seconds);
        }
    }
    boxX_ = std::clamp(static_cast<int>(std::lround(cx)) - box_ / 2, 0, width - box_) & ~1;
    boxY_ = std::clamp(static_cast<int>(std::lround(cy)) - box_ / 2, 0, height - box_) & ~1;
    const std::size_t rowBytes = static_cast<std::size_t>(box_) * bytes;
    boxed_.resize(rowBytes * static_cast<std::size_t>(box_));
    for (int y = 0; y < box_; ++y)
        std::memcpy(boxed_.data() + static_cast<std::size_t>(y) * rowBytes,
                    pixels.data() + (static_cast<std::size_t>(boxY_ + y) * width + static_cast<std::size_t>(boxX_)) * bytes, rowBytes);
    return addFrame(boxed_, box_, box_, bitDepth, bayer, seconds);
}

bool LiveStack::addFrame(std::span<const std::byte> pixels, int width, int height, int bitDepth, Bayer bayer, double seconds) {
    const auto t0 = std::chrono::steady_clock::now();
    const std::size_t count = static_cast<std::size_t>(width) * height;
    const bool again = resetAsked_.exchange(false, std::memory_order_acq_rel);
    if (again) {
        const std::lock_guard lock(pendingMutex_);
        if (pending_) opt_ = *pending_;
        pending_.reset();
    }
    if (again || width != width_ || height != height_ || bitDepth != bits_ || bayer != bayer_) start(width, height, bitDepth, bayer);
    if (!bands_ || bands_->threads() != opt_.threads) bands_ = std::make_unique<BandPool>(opt_.threads);   // kept: util/band_pool.hpp

    if (bitDepth == 8) {
        const auto* s = reinterpret_cast<const unsigned char*>(pixels.data());
        for (std::size_t i = 0; i < count; ++i) raw_[i] = static_cast<float>(s[i]);
    } else {
        const auto* s = reinterpret_cast<const unsigned char*>(pixels.data());
        for (std::size_t i = 0; i < count; ++i) raw_[i] = static_cast<float>(s[2 * i] | (s[2 * i + 1] << 8)) * (1.f / 257.f);
    }
    makeLuminance(lum_);
    blur121(lum_, tmp_, hw_, hh_);
    double cx = 0, cy = 0;
    if (!findDisc(lum_, cx, cy)) {
        const std::lock_guard lock(mutex_);
        ++stats_.rejected;
        return false;
    }
    const double gx = cx - (hw_ * 0.5 - 0.5), gy = cy - (hh_ * 0.5 - 0.5);   // half-resolution px from the middle

    // the time slice this frame belongs to; a clock that went back starts the stack again
    const long long index = static_cast<long long>(std::floor(seconds / (opt_.windowSeconds / opt_.slices)));
    bool rolled = false;
    {
        std::unique_lock lock(mutex_);
        if (!slices_.empty() && index < slices_.back().index) {
            lock.unlock();
            start(width, height, bitDepth, bayer);
            lock.lock();
        }
        if (slices_.empty() || slices_.back().index != index) {
            rolled = !slices_.empty();
            slices_.push_back(Slice{index, Planes(width_, height_, channels_ + 1)});
            while (slices_.front().index <= index - opt_.slices) slices_.pop_front();
            totalDirty_ = true;
        }
    }
    if (haveRef_ && (rolled || seconds - refTime_ >= opt_.referenceSeconds)) {
        referenceFromStack();
        refTime_ = seconds;
    }

    {
        // the anchor: every frame placed by its disc's centre alone, into a running mean
        anchorCount_ = std::min(anchorCount_ + 1, std::max(1, opt_.anchorFrames));
        const float share = 1.f / static_cast<float>(anchorCount_);
        const float fxs = static_cast<float>(gx), fys = static_cast<float>(gy);
        for (int y = 0; y < hh_; ++y)
            for (int x = 0; x < hw_; ++x) {
                const float sx = static_cast<float>(x) + fxs, sy = static_cast<float>(y) + fys;
                if (!(sx >= 0 && sy >= 0 && sx < static_cast<float>(hw_ - 1) && sy < static_cast<float>(hh_ - 1))) continue;
                const int ix = static_cast<int>(sx), iy = static_cast<int>(sy);
                const float a = sx - static_cast<float>(ix), b = sy - static_cast<float>(iy);
                const float* p = lum_.data() + static_cast<std::size_t>(iy) * hw_ + ix;
                float& to = anchor_[static_cast<std::size_t>(y) * hw_ + x];
                to += share * ((p[0] * (1 - a) + p[1] * a) * (1 - b) + (p[hw_] * (1 - a) + p[hw_ + 1] * a) * b - to);
            }
    }
    if (haveRef_) {
        localShift_ = matchPoints(lum_, gx, gy, shift_);
    } else {
        std::fill(shift_.begin(), shift_.end(), 0.f);   // the first frames: placed by the disc's centre alone
        localShift_ = 0;
    }

    {
        const std::lock_guard lock(mutex_);
        accumulate(2 * gx, 2 * gy, slices_.back());
        ++stats_.added;
        stats_.localShift = localShift_;
        stats_.centreX = boxX_ + 2 * cx + 0.5, stats_.centreY = boxY_ + 2 * cy + 0.5;
        stats_.width = width_, stats_.height = height_;
        stats_.frames = 0;
        for (const Slice& sl : slices_) stats_.frames += sl.sum.plane(channels_)[static_cast<std::size_t>(height_ / 2) * width_ + width_ / 2];
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        stats_.msPerFrame = stats_.msPerFrame > 0 ? 0.95 * stats_.msPerFrame + 0.05 * ms : ms;
    }
    if (!haveRef_ && anchorCount_ >= opt_.bootstrapFrames) {
        setReference(anchor_);   // the first reference: the anchor itself
        refTime_ = seconds;
    }
    return true;
}

Planes LiveStack::image() const {
    const std::lock_guard lock(mutex_);
    if (total_.empty() || resetAsked_.load(std::memory_order_acquire)) return {};
    ensureTotal();
    const int c = total_.channels - 1;
    Planes out(total_.width, total_.height, c);
    const std::size_t area = total_.area();
    const float* w = total_.plane(c);
    for (int k = 0; k < c; ++k) {
        const float* s = total_.plane(k);
        float* d = out.plane(k);
        for (std::size_t i = 0; i < area; ++i) d[i] = w[i] > 0 ? s[i] / w[i] : 0.f;
    }
    return out;
}

LiveStack::Stats LiveStack::stats() const {
    const std::lock_guard lock(mutex_);
    return resetAsked_.load(std::memory_order_acquire) ? Stats() : stats_;
}

}  // namespace slopcap::analysis
