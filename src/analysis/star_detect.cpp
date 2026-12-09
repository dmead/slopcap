#include "analysis/star_detect.hpp"

#include "util/shared_pool.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>

namespace slopcap::analysis {

namespace {

constexpr int kCell = 32;   // the sky's squares, pixels

void inBands(int rows, int threads, const std::function<void(int, int)>& f) {
    if (threads == 1 || rows < 64) f(0, rows);
    else sharedBands(rows, f);
}

float medianOf(std::vector<float>& v) {
    if (v.empty()) return 0;
    const auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
    std::nth_element(v.begin(), mid, v.end());
    return *mid;
}

}  // namespace

Picture pictureOf(std::span<const std::byte> frame, int width, int height, int bitDepth, bool bayer) {
    Picture p;
    const bool wide = bitDepth > 8;
    const std::size_t need = static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * (wide ? 2 : 1);
    if (width <= 0 || height <= 0 || frame.size() < need) return p;
    auto at = [&](int x, int y) -> float {
        const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
        if (!wide) return static_cast<float>(std::to_integer<std::uint8_t>(frame[i]));
        return static_cast<float>(std::to_integer<std::uint16_t>(frame[2 * i]) | (std::to_integer<std::uint16_t>(frame[2 * i + 1]) << 8));
    };
    const float top = wide ? 65535.0f : 255.0f;
    if (!bayer) {
        p.width = width, p.height = height;
        p.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
        if (!wide) {
            const auto* s = reinterpret_cast<const std::uint8_t*>(frame.data());
            for (std::size_t i = 0; i < p.pixels.size(); ++i) p.pixels[i] = s[i];
        } else {
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x) p.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)] = at(x, y);
        }
        p.saturation = top;
        return p;
    }
    p.width = width / 2, p.height = height / 2, p.binned = 2;
    p.pixels.resize(static_cast<std::size_t>(p.width) * static_cast<std::size_t>(p.height));
    for (int y = 0; y < p.height; ++y)
        for (int x = 0; x < p.width; ++x) {
            const float a = at(2 * x, 2 * y), b = at(2 * x + 1, 2 * y), c = at(2 * x, 2 * y + 1), d = at(2 * x + 1, 2 * y + 1);
            // a cell is clipped when any of its four is: it is then marked as at the top of the four together
            p.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(p.width) + static_cast<std::size_t>(x)] =
                std::max({a, b, c, d}) >= top ? 4 * top : a + b + c + d;
        }
    p.saturation = 4 * top;
    return p;
}

FoundStars findStars(const Picture& pic, const StarFinding& how) {
    FoundStars out;
    const int w = pic.width, h = pic.height;
    if (w < 16 || h < 16 || pic.pixels.size() < static_cast<std::size_t>(w) * static_cast<std::size_t>(h)) return out;
    const float* px = pic.pixels.data();
    const auto W = static_cast<std::size_t>(w);
    const int threads = how.threads > 0 ? how.threads : 0;

    // ---- the sky: each square's median, then a 3 × 3 median over the squares
    const int gx = (w + kCell - 1) / kCell, gy = (h + kCell - 1) / kCell;
    std::vector<float> cells(static_cast<std::size_t>(gx) * static_cast<std::size_t>(gy));
    inBands(gy, threads, [&](int c0, int c1) {
        std::vector<float> v;
        for (int cy = c0; cy < c1; ++cy)
            for (int cx = 0; cx < gx; ++cx) {
                v.clear();
                const int x1 = std::min(w, (cx + 1) * kCell), y1 = std::min(h, (cy + 1) * kCell);
                for (int y = cy * kCell; y < y1; y += 2)
                    for (int x = cx * kCell + (y / 2 & 1); x < x1; x += 2) v.push_back(px[static_cast<std::size_t>(y) * W + static_cast<std::size_t>(x)]);
                cells[static_cast<std::size_t>(cy) * static_cast<std::size_t>(gx) + static_cast<std::size_t>(cx)] = medianOf(v);
            }
    });
    std::vector<float> sky(cells.size());
    {
        std::vector<float> v;
        for (int cy = 0; cy < gy; ++cy)
            for (int cx = 0; cx < gx; ++cx) {
                v.clear();
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int x = cx + dx, y = cy + dy;
                        if (x >= 0 && y >= 0 && x < gx && y < gy) v.push_back(cells[static_cast<std::size_t>(y) * static_cast<std::size_t>(gx) + static_cast<std::size_t>(x)]);
                    }
                sky[static_cast<std::size_t>(cy) * static_cast<std::size_t>(gx) + static_cast<std::size_t>(cx)] = medianOf(v);
            }
    }
    {
        std::vector<float> all = sky;
        out.sky = medianOf(all);
    }

    // ---- the picture less the sky (blended between the squares' centres)
    std::vector<float> rest(pic.pixels.size());
    inBands(h, threads, [&](int y0, int y1) {
        std::vector<float> row(W);
        for (int y = y0; y < y1; ++y) {
            const float fy = std::clamp((static_cast<float>(y) + 0.5f) / kCell - 0.5f, 0.0f, static_cast<float>(gy - 1));
            const int cy = std::min(static_cast<int>(fy), gy - 1), cy1 = std::min(cy + 1, gy - 1);
            const float ty = fy - static_cast<float>(cy);
            // this row's sky at each square's centre, then along the row
            for (int x = 0; x < w; ++x) {
                const float fx = std::clamp((static_cast<float>(x) + 0.5f) / kCell - 0.5f, 0.0f, static_cast<float>(gx - 1));
                const int cx = std::min(static_cast<int>(fx), gx - 1), cx1 = std::min(cx + 1, gx - 1);
                const float tx = fx - static_cast<float>(cx);
                const auto g = [&](int a, int b) { return sky[static_cast<std::size_t>(b) * static_cast<std::size_t>(gx) + static_cast<std::size_t>(a)]; };
                row[static_cast<std::size_t>(x)] = (g(cx, cy) * (1 - tx) + g(cx1, cy) * tx) * (1 - ty) + (g(cx, cy1) * (1 - tx) + g(cx1, cy1) * tx) * ty;
            }
            const float* src = px + static_cast<std::size_t>(y) * W;
            float* dst = rest.data() + static_cast<std::size_t>(y) * W;
            for (std::size_t x = 0; x < W; ++x) dst[x] = src[x] - row[x];
        }
    });

    // ---- its noise: the median distance from the sky over a sample, as a standard deviation
    {
        std::vector<float> v;
        v.reserve(rest.size() / 9 + 1);
        for (std::size_t i = 0; i < rest.size(); i += 9) v.push_back(std::abs(rest[i]));
        out.noise = 1.4826 * medianOf(v);
        // a picture with no noise at all (made up, or 8-bit and dark): at least half a step of the camera's
        out.noise = std::max(out.noise, 0.5 * pic.binned * pic.binned / 2.0);
    }

    // ---- smoothed: 1-4-6-4-1 along the rows, then along the columns
    std::vector<float> across(rest.size()), smooth(rest.size());
    inBands(h, threads, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            const float* s = rest.data() + static_cast<std::size_t>(y) * W;
            float* d = across.data() + static_cast<std::size_t>(y) * W;
            d[0] = d[1] = d[W - 2] = d[W - 1] = 0;
            for (std::size_t x = 2; x + 2 < W; ++x) d[x] = (s[x - 2] + s[x + 2] + 4 * (s[x - 1] + s[x + 1]) + 6 * s[x]) * (1.0f / 16);
        }
    });
    inBands(h, threads, [&](int y0, int y1) {
        for (int y = y0; y < y1; ++y) {
            float* d = smooth.data() + static_cast<std::size_t>(y) * W;
            if (y < 2 || y + 2 >= h) {
                std::fill_n(d, W, 0.0f);
                continue;
            }
            const float *a = across.data() + static_cast<std::size_t>(y - 2) * W, *b = a + W, *c = b + W, *e = c + W, *f = e + W;
            for (std::size_t x = 0; x < W; ++x) d[x] = (a[x] + f[x] + 4 * (b[x] + e[x]) + 6 * c[x]) * (1.0f / 16);
        }
    });
    // a separable kernel's 2-D weights squared sum to (the 1-D's squared sum)², so its noise is the picture's times that
    const double smoothNoise = out.noise * (70.0 / 256.0);
    const auto threshold = static_cast<float>(how.sigma * smoothNoise);

    // ---- the peaks, and each star
    const int edge = std::max(how.edge, 3), R = 3;
    std::vector<std::vector<FoundStar>> found(static_cast<std::size_t>(h));
    inBands(h, threads, [&](int y0, int y1) {
        for (int y = std::max(y0, edge); y < std::min(y1, h - edge); ++y) {
            const float* s = smooth.data() + static_cast<std::size_t>(y) * W;
            for (int x = edge; x < w - edge; ++x) {
                const float v = s[x];
                if (v <= threshold) continue;
                // above its neighbours: strictly above the ones before it, so a flat top gives one peak
                const float* up = s - W;
                const float* dn = s + W;
                if (!(v > up[x - 1] && v > up[x] && v > up[x + 1] && v > s[x - 1] && v >= s[x + 1] && v >= dn[x - 1] && v >= dn[x] && v >= dn[x + 1])) continue;
                FoundStar st;
                double sx = 0, sy = 0, sum = 0, around = 0;
                float top = 0, raw = 0;
                for (int dy = -R; dy <= R; ++dy)
                    for (int dx = -R; dx <= R; ++dx) {
                        const int xx = x + dx, yy = y + dy;
                        if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
                        const std::size_t i = static_cast<std::size_t>(yy) * W + static_cast<std::size_t>(xx);
                        const float r = rest[i];
                        raw = std::max(raw, px[i]);
                        if (r <= 0) continue;
                        top = std::max(top, r);
                        sx += r * dx, sy += r * dy, sum += r;
                        if (std::abs(dx) <= 1 && std::abs(dy) <= 1 && (dx != 0 || dy != 0)) around += r;
                    }
                if (sum <= 0) continue;
                const float centre = std::max(rest[static_cast<std::size_t>(y) * W + static_cast<std::size_t>(x)], 0.0f);
                // a hot pixel: one bright pixel with next to nothing around it (a star spreads into its neighbours)
                // (a star smaller than a pixel still puts a tenth or more of its light around its brightest pixel)
                if (centre > 0 && around < 0.1 * centre && centre > 8 * out.noise) continue;
                st.x = (x + sx / sum + 0.5) * pic.binned - 0.5;
                st.y = (y + sy / sum + 0.5) * pic.binned - 0.5;
                st.flux = sum;
                st.peak = top;
                st.snr = v / smoothNoise;
                st.saturated = pic.saturation > 0 && raw >= pic.saturation * 0.98f;
                found[static_cast<std::size_t>(y)].push_back(st);
            }
        }
    });
    for (auto& row : found)
        for (auto& s : row) out.stars.push_back(s);
    std::sort(out.stars.begin(), out.stars.end(), [](const FoundStar& a, const FoundStar& b) { return a.flux > b.flux; });
    if (how.most > 0 && out.stars.size() > static_cast<std::size_t>(how.most)) out.stars.resize(static_cast<std::size_t>(how.most));
    return out;
}

}  // namespace slopcap::analysis
