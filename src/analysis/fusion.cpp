#include "analysis/fusion.hpp"

#include "util/simd.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace slopcap::analysis {

namespace {

inline int reflect(int i, int n) {
    if (i < 0) i = -i;
    if (i >= n) i = 2 * n - 2 - i;
    return std::clamp(i, 0, n - 1);
}

/// One a trous smoothing: [1 4 6 4 1] / 16 each way with the taps `step` apart, edges mirrored.
void smooth(const float* src, float* dst, std::vector<float>& tmp, int w, int h, int step) {
    tmp.resize(static_cast<std::size_t>(w) * h);
    for (int y = 0; y < h; ++y) {
        const float* s = src + static_cast<std::size_t>(y) * w;
        float* d = tmp.data() + static_cast<std::size_t>(y) * w;
        auto edge = [&](int x) {
            return 0.0625f * (s[reflect(x - 2 * step, w)] + s[reflect(x + 2 * step, w)]) + 0.25f * (s[reflect(x - step, w)] + s[reflect(x + step, w)]) +
                   0.375f * s[x];
        };
        const int lo = std::min(2 * step, w), hi = std::max(lo, w - 2 * step);
        for (int x = 0; x < lo; ++x) d[x] = edge(x);
        for (int x = lo; x < hi; ++x) d[x] = 0.0625f * (s[x - 2 * step] + s[x + 2 * step]) + 0.25f * (s[x - step] + s[x + step]) + 0.375f * s[x];
        for (int x = hi; x < w; ++x) d[x] = edge(x);
    }
    for (int y = 0; y < h; ++y) {
        auto row = [&](int yy) { return tmp.data() + static_cast<std::size_t>(reflect(yy, h)) * w; };
        const float *a = row(y - 2 * step), *b = row(y - step), *c = row(y), *e = row(y + step), *f = row(y + 2 * step);
        float* d = dst + static_cast<std::size_t>(y) * w;
        for (int x = 0; x < w; ++x) d[x] = 0.0625f * (a[x] + f[x]) + 0.25f * (b[x] + e[x]) + 0.375f * c[x];
    }
}

/// [1 2 1] / 4 each way, `times` over.
void soften(std::vector<float>& img, int w, int h, int times) {
    std::vector<float> tmp(img.size());
    for (int t = 0; t < times; ++t) {
        for (int y = 0; y < h; ++y) {
            const float* s = img.data() + static_cast<std::size_t>(y) * w;
            float* d = tmp.data() + static_cast<std::size_t>(y) * w;
            for (int x = 0; x < w; ++x) d[x] = 0.25f * (s[std::max(x - 1, 0)] + 2 * s[x] + s[std::min(x + 1, w - 1)]);
        }
        for (int y = 0; y < h; ++y) {
            const float* a = tmp.data() + static_cast<std::size_t>(std::max(y - 1, 0)) * w;
            const float* b = tmp.data() + static_cast<std::size_t>(y) * w;
            const float* c = tmp.data() + static_cast<std::size_t>(std::min(y + 1, h - 1)) * w;
            float* d = img.data() + static_cast<std::size_t>(y) * w;
            for (int x = 0; x < w; ++x) d[x] = 0.25f * (a[x] + 2 * b[x] + c[x]);
        }
    }
}

/// A stack at half resolution, as registration sees it: where its disc is, and its edges.
struct Outline {
    int w = 0, h = 0;
    std::vector<float> edge;
    double cx = 0, cy = 0, radius = 0;
    bool ok = false;
};

Outline outline(const Planes& img) {
    Outline o;
    if (img.empty() || img.width < 32 || img.height < 32) return o;
    o.w = img.width / 2, o.h = img.height / 2;
    const std::size_t n = static_cast<std::size_t>(o.w) * o.h;
    std::vector<float> lum(n, 0.f);
    for (int c = 0; c < img.channels; ++c) {
        const float* p = img.plane(c);
        for (int j = 0; j < o.h; ++j)
            for (int i = 0; i < o.w; ++i) {
                const float* q = p + static_cast<std::size_t>(2 * j) * img.width + 2 * i;
                lum[static_cast<std::size_t>(j) * o.w + i] += q[0] + q[1] + q[img.width] + q[img.width + 1];
            }
    }
    soften(lum, o.w, o.h, 3);
    const float peak = *std::max_element(lum.begin(), lum.end());
    if (!(peak > 0)) return o;
    double sx = 0, sy = 0, area = 0;
    for (int j = 0; j < o.h; ++j)
        for (int i = 0; i < o.w; ++i)
            if (lum[static_cast<std::size_t>(j) * o.w + i] > 0.3f * peak) sx += i, sy += j, area += 1;
    if (area < 50 || area > 0.9 * static_cast<double>(n)) return o;
    o.cx = sx / area, o.cy = sy / area, o.radius = std::sqrt(area / std::numbers::pi);
    o.edge.assign(n, 0.f);
    float top = 0;
    for (int j = 1; j < o.h - 1; ++j)
        for (int i = 1; i < o.w - 1; ++i) {
            const std::size_t k = static_cast<std::size_t>(j) * o.w + i;
            const float e = std::hypot(lum[k + 1] - lum[k - 1], lum[k + o.w] - lum[k - o.w]);
            o.edge[k] = e;
            top = std::max(top, e);
        }
    if (!(top > 0)) return o;
    for (float& e : o.edge) e /= top;
    o.ok = true;
    return o;
}

/// Solve the 4x4 system m x = v in place (v becomes x). False when singular.
bool solve4(double m[4][4], double v[4]) {
    for (int c = 0; c < 4; ++c) {
        int p = c;
        for (int r = c + 1; r < 4; ++r)
            if (std::abs(m[r][c]) > std::abs(m[p][c])) p = r;
        if (std::abs(m[p][c]) < 1e-12) return false;
        if (p != c) {
            std::swap(v[p], v[c]);
            for (int k = 0; k < 4; ++k) std::swap(m[p][k], m[c][k]);
        }
        for (int r = c + 1; r < 4; ++r) {
            const double f = m[r][c] / m[c][c];
            for (int k = c; k < 4; ++k) m[r][k] -= f * m[c][k];
            v[r] -= f * v[c];
        }
    }
    for (int c = 3; c >= 0; --c) {
        for (int k = c + 1; k < 4; ++k) v[c] -= m[c][k] * v[k];
        v[c] /= m[c][c];
    }
    return true;
}

/// Gauss-Newton on the edges: move p = (a, b, tx, ty) so the moving image, seen through it, lies on the reference.
/// Coordinates are about the reference's middle. Only the reference's pixels within `reach` of (dx, dy) count: the
/// planet and what is close to it, not the edges of the frame, where a stack ends and which would hold the two frames
/// to each other instead of the two planets. Returns how alike the two then are (normalised correlation).
double refine(const std::vector<float>& ref, const std::vector<float>& mov, int w, int h, int mw, int mh, double p[4], int iterations, double dx,
              double dy, double reach) {
    std::vector<float> gx(mov.size(), 0.f), gy(mov.size(), 0.f);
    for (int j = 1; j < mh - 1; ++j)
        for (int i = 1; i < mw - 1; ++i) {
            const std::size_t k = static_cast<std::size_t>(j) * mw + i;
            gx[k] = 0.5f * (mov[k + 1] - mov[k - 1]), gy[k] = 0.5f * (mov[k + mw] - mov[k - mw]);
        }
    const double cx = w * 0.5, cy = h * 0.5;
    double likeness = 0;
    for (int it = 0; it <= iterations; ++it) {
        double jtj[4][4] = {}, jtr[4] = {}, tt = 0, ti = 0, ii = 0;
        // two passes over the pixels: the gain between the images first, then the step
        for (int pass = 0; pass < 2; ++pass) {
            const double gain = ii > 0 ? ti / ii : 1;
            if (pass == 1 && it == iterations) break;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    const double X = x - cx, Y = y - cy;
                    if ((x - dx) * (x - dx) + (y - dy) * (y - dy) > reach * reach) continue;
                    const double sx = p[0] * X - p[1] * Y + cx + p[2], sy = p[1] * X + p[0] * Y + cy + p[3];
                    if (!(sx >= 1 && sy >= 1 && sx < mw - 2 && sy < mh - 2)) continue;
                    const int ix = static_cast<int>(sx), iy = static_cast<int>(sy);
                    const float a = static_cast<float>(sx - ix), b = static_cast<float>(sy - iy);
                    const std::size_t k = static_cast<std::size_t>(iy) * mw + ix;
                    auto at = [&](const std::vector<float>& img) {
                        return (img[k] * (1 - a) + img[k + 1] * a) * (1 - b) + (img[k + mw] * (1 - a) + img[k + mw + 1] * a) * b;
                    };
                    const double t = ref[static_cast<std::size_t>(y) * w + x], m = at(mov);
                    if (pass == 0) {
                        tt += t * t, ti += t * m, ii += m * m;
                        continue;
                    }
                    const double ex = gain * at(gx), ey = gain * at(gy), r = t - gain * m;
                    const double jac[4] = {ex * X + ey * Y, -ex * Y + ey * X, ex, ey};
                    for (int u = 0; u < 4; ++u) {
                        jtr[u] += jac[u] * r;
                        for (int v = u; v < 4; ++v) jtj[u][v] += jac[u] * jac[v];
                    }
                }
        }
        likeness = tt > 0 && ii > 0 ? ti / std::sqrt(tt * ii) : 0;
        if (it == iterations) break;
        for (int u = 0; u < 4; ++u)
            for (int v = 0; v < u; ++v) jtj[u][v] = jtj[v][u];
        if (!solve4(jtj, jtr)) break;
        for (int u = 0; u < 4; ++u) p[u] += jtr[u];
        if (std::abs(jtr[2]) + std::abs(jtr[3]) < 1e-3 && std::abs(jtr[0]) + std::abs(jtr[1]) < 1e-6) iterations = it + 1;   // settled: one more look
    }
    return likeness;
}

/// A stack with the pixels nothing has reached (exactly 0: beyond a camera's frame once it is moved onto the planet
/// or onto the other camera) given the sky's level, each plane its own (its 10th percentile, which is sky as long as
/// such pixels are few; a sky that really is 0 stays 0). Left at 0 they are a step down from the sky, and sharpening
/// draws a line along it.
Planes skyFilled(const Planes& img) {
    Planes out = img;
    const std::size_t n = img.area();
    std::vector<float> sample;
    sample.reserve(n / 5 + 1);
    for (int c = 0; c < img.channels; ++c) {
        float* p = out.plane(c);
        sample.clear();
        for (std::size_t i = 0; i < n; i += 5) sample.push_back(p[i]);
        if (sample.empty()) continue;
        const auto at = sample.begin() + static_cast<std::ptrdiff_t>(sample.size() / 10);
        std::nth_element(sample.begin(), at, sample.end());
        const float sky = *at;
        for (std::size_t i = 0; i < n; ++i)
            if (!(p[i] > 0)) p[i] = sky;
    }
    return out;
}

inline float cubic(float t, int tap) {   // Catmull-Rom weights for the taps at -1, 0, 1, 2
    switch (tap) {
        case 0: return ((-0.5f * t + 1.f) * t - 0.5f) * t;
        case 1: return (1.5f * t - 2.5f) * t * t + 1.f;
        case 2: return ((-1.5f * t + 2.f) * t + 0.5f) * t;
        default: return (0.5f * t - 0.5f) * t * t;
    }
}

}  // namespace

void atrous(const float* src, int width, int height, int levels, std::vector<std::vector<float>>& layers, std::vector<float>& residual) {
    const std::size_t n = static_cast<std::size_t>(width) * height;
    layers.assign(static_cast<std::size_t>(levels), std::vector<float>(n));
    residual.assign(src, src + n);
    std::vector<float> next(n), tmp;
    for (int j = 0; j < levels; ++j) {
        smooth(residual.data(), next.data(), tmp, width, height, 1 << j);
        float* l = layers[static_cast<std::size_t>(j)].data();
        for (std::size_t i = 0; i < n; ++i) l[i] = residual[i] - next[i];
        residual.swap(next);
    }
}

double Similarity::scale() const { return std::hypot(a, b); }
double Similarity::rotationDegrees() const { return std::atan2(b, a) * 180.0 / std::numbers::pi; }

std::optional<Similarity> registerImages(const Planes& reference, const Planes& moving) {
    Outline r = outline(reference), m = outline(moving);
    if (!r.ok || !m.ok) return std::nullopt;
    // from the discs: scale by their sizes, shift by their centres, no rotation yet
    const double k = m.radius / r.radius;
    const double cx = r.w * 0.5, cy = r.h * 0.5;
    double p[4] = {k, 0, m.cx - cx - k * (r.cx - cx), m.cy - cy - k * (r.cy - cy)};
    // coarse first (the edges spread wide, so they overlap from a rough start), then as they are
    std::vector<float> rs = r.edge, ms = m.edge;
    soften(rs, r.w, r.h, 8);
    soften(ms, m.w, m.h, 8);
    const double reach = 1.35 * r.radius;   // the disc, its moons close by
    refine(rs, ms, r.w, r.h, m.w, m.h, p, 25, r.cx, r.cy, reach);
    const double likeness = refine(r.edge, m.edge, r.w, r.h, m.w, m.h, p, 25, r.cx, r.cy, reach);
    const double s = std::hypot(p[0], p[1]);
    if (!(likeness > 0.5) || !(s > 0.7 && s < 1.4)) return std::nullopt;
    // from half-resolution pixels about the middle to full-resolution pixels (full = 2 half + 0.5)
    const double txh = cx + p[2] - p[0] * cx + p[1] * cy, tyh = cy + p[3] - p[1] * cx - p[0] * cy;
    return Similarity{p[0], p[1], 2 * txh + 0.5 - 0.5 * p[0] + 0.5 * p[1], 2 * tyh + 0.5 - 0.5 * p[1] - 0.5 * p[0]};
}

Planes resample(const Planes& src, const Similarity& toSrc, int width, int height) {
    Planes out(width, height, src.channels);
    if (src.empty()) return out;
    const std::size_t area = out.area(), sarea = src.area();
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const double sx = toSrc.a * x - toSrc.b * y + toSrc.tx, sy = toSrc.b * x + toSrc.a * y + toSrc.ty;
            if (!(sx >= 1 && sy >= 1 && sx < src.width - 2 && sy < src.height - 2)) continue;
            const int ix = static_cast<int>(sx), iy = static_cast<int>(sy);
            const float fx = static_cast<float>(sx - ix), fy = static_cast<float>(sy - iy);
            float wx[4], wy[4];
            for (int t = 0; t < 4; ++t) wx[t] = cubic(fx, t), wy[t] = cubic(fy, t);
            const std::size_t at = static_cast<std::size_t>(iy - 1) * src.width + (ix - 1);
            const std::size_t to = static_cast<std::size_t>(y) * width + x;
            for (int c = 0; c < src.channels; ++c) {
                const float* p = src.px.data() + static_cast<std::size_t>(c) * sarea + at;
                float v = 0;
                for (int j = 0; j < 4; ++j) {
                    const float* q = p + static_cast<std::size_t>(j) * src.width;
                    v += wy[j] * (wx[0] * q[0] + wx[1] * q[1] + wx[2] * q[2] + wx[3] * q[3]);
                }
                out.px[static_cast<std::size_t>(c) * area + to] = v;
            }
        }
    return out;
}

double limbWidth(const Planes& stack) {
    if (stack.empty() || stack.width < 64 || stack.height < 64) return 0;
    const int w = stack.width, h = stack.height;
    const std::size_t n = stack.area();
    std::vector<float> lum(n, 0.f);
    for (int c = 0; c < stack.channels; ++c) {
        const float* p = stack.plane(c);
        for (std::size_t i = 0; i < n; ++i) lum[i] += p[i];
    }
    // above the sky (the 10th percentile: a planet leaves more than a tenth of the frame to it), the disc: its centre and size
    std::vector<float> sample;
    for (int y = 0; y < h; y += 5)
        for (int x = 0; x < w; x += 5) sample.push_back(lum[static_cast<std::size_t>(y) * w + x]);
    const auto tenth = sample.begin() + static_cast<std::ptrdiff_t>(sample.size() / 10);
    std::nth_element(sample.begin(), tenth, sample.end());
    const float sky = *tenth;
    const float peak = *std::max_element(lum.begin(), lum.end()) - sky;
    if (!(peak > 0)) return 0;
    double sx = 0, sy = 0, area = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (lum[static_cast<std::size_t>(y) * w + x] - sky > 0.25f * peak) sx += x, sy += y, area += 1;
    if (area < 1) return 0;
    const double cx = sx / area, cy = sy / area, radius = std::sqrt(area / std::numbers::pi);
    if (radius < 24) return 0;   // too few pixels across the limb to tell its width

    // the mean brightness at each distance from the centre, 0.6 to 1.4 radii, in each sector
    const int first = static_cast<int>(0.6 * radius);
    const double inner = first, outer = 1.4 * radius;   // from a whole pixel, so the first bin is a whole one
    const int bins = static_cast<int>(outer) - first + 1;
    if (bins < 8) return 0;
    // sectors some 11 px wide at the inner edge, so every bin of a sector's profile has pixels in it; 96 at most
    // (a big disc: narrow sectors, in which an oblate planet's limb stays at one distance)
    const int sectors = std::clamp(static_cast<int>(2 * std::numbers::pi * inner / 11), 12, 96);
    std::vector<double> total(static_cast<std::size_t>(sectors) * bins, 0.0);
    std::vector<int> count(total.size(), 0);
    const int y0 = std::max(0, static_cast<int>(cy - outer)), y1 = std::min(h - 1, static_cast<int>(cy + outer) + 1);
    const int x0 = std::max(0, static_cast<int>(cx - outer)), x1 = std::min(w - 1, static_cast<int>(cx + outer) + 1);
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x) {
            const double dx = x - cx, dy = y - cy, r = std::hypot(dx, dy);
            if (!(r >= inner && r < outer)) continue;
            const int sector = static_cast<int>((std::atan2(dy, dx) + std::numbers::pi) / (2 * std::numbers::pi) * sectors) % sectors;
            const std::size_t k = static_cast<std::size_t>(sector) * bins + static_cast<std::size_t>(static_cast<int>(r - first));
            total[k] += lum[static_cast<std::size_t>(y) * w + x] - sky;
            ++count[k];
        }
    // per sector: the profile smoothed over 3 px, its steepest fall, and the brightness there over that slope
    // (as far out as the frame has it: a big planet's sky can end before 1.4 radii. Short of 1.15 radii the limb itself
    // may be cut, and that sector is left out)
    const int needed = std::min(bins, static_cast<int>(1.15 * radius) - first + 1);
    std::vector<double> widths, profile(static_cast<std::size_t>(bins)), smooth(static_cast<std::size_t>(bins - 2));
    for (int s = 0; s < sectors; ++s) {
        int have = 0;
        for (; have < bins; ++have) {
            const std::size_t k = static_cast<std::size_t>(s) * bins + have;
            if (count[k] == 0) break;
            profile[static_cast<std::size_t>(have)] = total[k] / count[k];
        }
        if (have < needed) continue;
        const std::size_t points = static_cast<std::size_t>(have - 2);
        for (std::size_t b = 0; b < points; ++b) smooth[b] = (profile[b] + profile[b + 1] + profile[b + 2]) / 3;
        double steepest = 0;
        std::size_t at = 0;
        for (std::size_t b = 0; b + 2 < points; ++b)
            if (const double slope = (smooth[b + 2] - smooth[b]) / 2; slope < steepest) steepest = slope, at = b;
        if (steepest < 0 && smooth[at + 1] > 0) widths.push_back(smooth[at + 1] / -steepest);
    }
    if (4 * widths.size() < 3 * static_cast<std::size_t>(sectors)) return 0;   // a disc that runs off the frame
    std::sort(widths.begin(), widths.end());
    const double q = 0.25 * static_cast<double>(widths.size() - 1);
    const std::size_t lo = static_cast<std::size_t>(q);
    return widths[lo] + (q - static_cast<double>(lo)) * (widths[std::min(lo + 1, widths.size() - 1)] - widths[lo]);
}

namespace {

/// What blur has taken from the wavelet layer at scale 2^j px, in e-folds, for a stack whose limb is `width` px wide:
/// the layer is left with exp(-(k w / 2^j)^(5/3)) of what it had, the form of the atmosphere's transfer function. k
/// suits simulated Jupiter stacks between 1.0 and 2.5 arcseconds of seeing best, against their ground truth.
constexpr double kScale = 0.45;
double lostTo(double width, std::size_t j, double scale = kScale) {
    return std::pow(scale * std::max(width, 0.0) / static_cast<double>(1 << j), 5.0 / 3.0);
}

// The same for the detail camera's layers where they stand in for the colour camera's: a larger k, so more gain than
// its blur alone would call for. Its layers are in the colour camera's brightness, not its contrast (on the simulated
// pairs the colour camera's layers hold some 1.2 to 1.4 times what the near infrared ones do of the same features),
// and only part of what they hold is what the colour camera would have seen. With the blur's own k a sharp detail
// stack got less gain than the colour stack it replaces, and the fused picture came out softer than the colour camera
// alone in good seeing. Fitted on the fused pictures of the same simulated pairs, kScale as it is.
constexpr double kDetailScale = 0.55;

// The widest limbs the defaults were chosen on, px (simulated Jupiter at 0.08"/px in 1.0 to 2.5" seeing): the
// sharpening's limit and its untouched finest layer, from all the stacks; the detail camera's shares, from its own
// (between 6 and 9 px). A stack blurred over more pixels than these is finer sampled than its blur needs, and both
// move to coarser layers with it, an octave for every doubling, so the same blur gets the same treatment at any
// sampling: a planet recorded three times finer is not three times noisier where it counts.
constexpr double kSharpenedUpTo = 16.5, kSharedUpTo = 9;

/// How many octaves finer than the defaults suit a stack with this limb is sampled; 0 for one within them.
double octavesBeyond(double width, double tunedUpTo) { return width > tunedUpTo ? std::log2(width / tunedUpTo) : 0.0; }

/// The gains for a limb this wide, with lostTo's k as given.
std::vector<float> gainsFor(double limbWidthPx, int levels, double scale) {
    // The gain gives back what the blur took, up to a limit (fitted with lostTo's k), beyond which it is noise that is
    // raised. The finest layer is left as it is: at these samplings it holds next to nothing but noise; with a stack
    // sampled finer than that, the layers finer than the blur's octave are left with it.
    constexpr double kMaxGain = 12;
    const double untouched = octavesBeyond(limbWidthPx, kSharpenedUpTo);
    std::vector<float> gains(static_cast<std::size_t>(std::max(levels, 0)));
    for (std::size_t j = 0; j < gains.size(); ++j) {
        const double full = std::min(kMaxGain, std::exp(lostTo(limbWidthPx, j, scale)));
        gains[j] = static_cast<float>(1 + (full - 1) * std::clamp(static_cast<double>(j) - untouched, 0.0, 1.0));
    }
    return gains;
}

}  // namespace

std::vector<float> sharpeningFor(double limbWidthPx, int levels) { return gainsFor(limbWidthPx, levels, kScale); }

double detailGate(double colourBlur, double detailBlur) {
    constexpr double kFrom = 1.2, kAll = 1.6;
    if (!(colourBlur > 0) || !(detailBlur > 0)) return 1;
    return std::clamp((colourBlur / detailBlur - kFrom) / (kAll - kFrom), 0.0, 1.0);
}

FusionLayers fusionLayers(double colourBlur, double detailBlur, bool fused, const FusionSettings& settings) {
    // enough layers that the coarsest still holds scales the blur has taken from
    const double beyond = std::max(octavesBeyond(colourBlur, kSharpenedUpTo), fused ? octavesBeyond(detailBlur, kSharpenedUpTo) : 0.0);
    const int levels = kFusionLayers + static_cast<int>(std::ceil(beyond - 1e-9));
    auto fixed = [&] {
        std::vector<float> g(settings.sharpen.begin(), settings.sharpen.end());
        g.resize(static_cast<std::size_t>(levels), 1.f);
        return g;
    };
    FusionLayers plan;
    plan.colourGains = colourBlur > 0 ? sharpeningFor(colourBlur, levels) : fixed();
    plan.detailGains = fused && detailBlur > 0 ? gainsFor(detailBlur, levels, kDetailScale) : fixed();
    plan.detailShare.assign(static_cast<std::size_t>(levels), 0.f);
    if (!fused) return plan;
    const double shift = detailBlur > 0 ? octavesBeyond(detailBlur, kSharedUpTo) : 0.0;
    for (std::size_t j = 0; j < plan.detailShare.size(); ++j) {
        // the share set for the layer this one stands in for at the defaults' sampling (between two: a mix)
        const double at = std::clamp(static_cast<double>(j) - shift, 0.0, static_cast<double>(kFusionLayers - 1));
        const std::size_t below = static_cast<std::size_t>(at), above = std::min(below + 1, settings.detail.size() - 1);
        const double t = at - static_cast<double>(below);
        float share = std::clamp(static_cast<float>(settings.detail[below] * (1 - t) + settings.detail[above] * t), 0.f, 1.f);
        // a layer the colour camera's blur has all but emptied, and the detail camera's has not (over an e-fold more
        // lost: far worse seeing on that side), goes to the detail camera further, all of it from five e-folds on
        if (share > 0 && colourBlur > 0 && detailBlur > 0)
            share += (1 - share) * static_cast<float>(std::clamp((lostTo(colourBlur, j) - lostTo(detailBlur, j) - 1) / 4, 0.0, 1.0));
        if (settings.gate) share *= static_cast<float>(detailGate(colourBlur, detailBlur));
        plan.detailShare[j] = share;
    }
    return plan;
}

Planes fuse(const Planes& colourStack, const Planes& detailStack, const FusionSettings& settings, double frames) {
    if (colourStack.empty()) return {};
    const Planes colour = skyFilled(colourStack), detail = skyFilled(detailStack);
    const int w = colour.width, h = colour.height;
    const std::size_t n = colour.area();
    const bool rgb = colour.channels >= 3;
    const bool fused = rgb && !detail.empty() && detail.width == w && detail.height == h;
    const float ramp = static_cast<float>(std::clamp(std::sqrt(std::max(frames, 0.0) / std::max(settings.fullStrengthFrames, 1.0)), 0.0, 1.0)) *
                       std::max(settings.strength, 0.f);
    // each camera's layers by its own blur
    auto blurOf = [&](const Planes& stack, double measured) { return !settings.adaptive ? 0.0 : measured != 0 ? measured : limbWidth(stack); };
    const double blurOwn = blurOf(colourStack, settings.colourBlur), blurOther = fused ? blurOf(detailStack, settings.detailBlur) : 0.0;
    const FusionLayers plan = fusionLayers(blurOwn, blurOther, fused, settings);
    const int levels = static_cast<int>(plan.colourGains.size());
    const auto& wb = settings.whiteBalance;

    // the colour camera's brightness, in layers
    std::vector<float> lum(n);
    if (rgb) {
        const float *r = colour.plane(0), *g = colour.plane(1), *b = colour.plane(2);
        for (std::size_t i = 0; i < n; ++i) lum[i] = (r[i] * wb[0] + g[i] * wb[1] + b[i] * wb[2]) * (1.f / 3.f);
    } else {
        std::copy(colour.plane(0), colour.plane(0) + n, lum.begin());
    }
    std::vector<std::vector<float>> own, other;
    std::vector<float> rest, restDetail;
    atrous(lum.data(), w, h, levels, own, rest);
    const float floorLevel = 0.02f * *std::max_element(rest.begin(), rest.end()) + 1e-6f;

    if (fused) {
        // the detail camera in the colour camera's units: the same brightness at the coarsest scale, so what its layers
        // hold is structure relative to its own smooth image, whatever its filter does to the tones
        std::vector<std::vector<float>> unused;
        atrous(detail.plane(0), w, h, levels, unused, restDetail);
        const float floorDetail = 0.02f * *std::max_element(restDetail.begin(), restDetail.end()) + 1e-6f;
        std::vector<float> scaled(n);
        const float* d = detail.plane(0);
        for (std::size_t i = 0; i < n; ++i) scaled[i] = d[i] * rest[i] / std::max(restDetail[i], floorDetail);
        std::vector<float> restScaled;
        atrous(scaled.data(), w, h, levels, other, restScaled);
    }

    std::vector<float> out(rest);
    for (int j = 0; j < levels; ++j) {
        const std::size_t k = static_cast<std::size_t>(j);
        const float gain = 1 + (plan.colourGains[k] - 1) * ramp;
        const float share = plan.detailShare[k];
        const float* a = own[k].data();
        if (share > 0) {
            const float* b = other[k].data();
            const float mine = gain * (1 - share), theirs = (1 + (plan.detailGains[k] - 1) * ramp) * share;
            for (std::size_t i = 0; i < n; ++i) out[i] += mine * a[i] + theirs * b[i];
        } else {
            for (std::size_t i = 0; i < n; ++i) out[i] += gain * a[i];
        }
    }

    // Nothing is darker than the sky. Sharpening undershoots beside every edge, and outside the limb that would be a
    // dark ring around the planet, the wider the coarser the layers that were raised.
    {
        std::vector<float> sample;
        for (int y = 0; y < h; y += 5)
            for (int x = 0; x < w; x += 5) sample.push_back(lum[static_cast<std::size_t>(y) * w + x]);
        const auto tenth = sample.begin() + static_cast<std::ptrdiff_t>(sample.size() / 10);
        std::nth_element(sample.begin(), tenth, sample.end());
        const float sky = *tenth;
        for (float& v : out) v = std::max(v, sky);
    }

    Planes picture(w, h, 3);
    if (!rgb) {
        for (int c = 0; c < 3; ++c)
            for (std::size_t i = 0; i < n; ++i) picture.plane(c)[i] = std::max(out[i], 0.f);
        return picture;
    }
    // colours: each channel's ratio to the brightness, both without their two finest layers (where the colour noise is)
    std::vector<float> smoothLum(n);
    for (std::size_t i = 0; i < n; ++i) smoothLum[i] = std::max(lum[i] - own[0][i] - own[1][i], floorLevel);
    std::vector<float> channel(n), smoothChannel;
    std::vector<std::vector<float>> fine;
    for (int c = 0; c < 3; ++c) {
        const float* s = colour.plane(c);
        for (std::size_t i = 0; i < n; ++i) channel[i] = s[i] * wb[static_cast<std::size_t>(c)];
        atrous(channel.data(), w, h, 2, fine, smoothChannel);
        float* p = picture.plane(c);
        for (std::size_t i = 0; i < n; ++i) p[i] = std::max(smoothChannel[i] / smoothLum[i] * out[i], 0.f);
    }
    return picture;
}

}  // namespace slopcap::analysis
