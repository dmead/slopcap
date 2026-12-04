#include "analysis/disc.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <numbers>
#include <optional>
#include <random>
#include <vector>

namespace slopcap::analysis {

namespace {

struct Point {
    double x, y;
};
struct Circle {
    double x, y, r;
};

/// The circle through three points (nullopt: they are nearly in a line).
std::optional<Circle> through(Point a, Point b, Point c) {
    const double d = 2 * (a.x * (b.y - c.y) + b.x * (c.y - a.y) + c.x * (a.y - b.y));
    if (std::abs(d) < 1e-9) return std::nullopt;
    const double a2 = a.x * a.x + a.y * a.y, b2 = b.x * b.x + b.y * b.y, c2 = c.x * c.x + c.y * c.y;
    const double x = (a2 * (b.y - c.y) + b2 * (c.y - a.y) + c2 * (a.y - b.y)) / d;
    const double y = (a2 * (c.x - b.x) + b2 * (a.x - c.x) + c2 * (b.x - a.x)) / d;
    return Circle{x, y, std::hypot(a.x - x, a.y - y)};
}

/// Least squares (the algebraic fit: x² + y² + Dx + Ey + F = 0) over the points.
std::optional<Circle> fit(const std::vector<Point>& pts) {
    if (pts.size() < 3) return std::nullopt;
    double mx = 0, my = 0;
    for (const auto& p : pts) mx += p.x, my += p.y;
    mx /= static_cast<double>(pts.size()), my /= static_cast<double>(pts.size());
    double suu = 0, suv = 0, svv = 0, suuu = 0, svvv = 0, suvv = 0, svuu = 0;
    for (const auto& p : pts) {
        const double u = p.x - mx, v = p.y - my;
        suu += u * u, suv += u * v, svv += v * v;
        suuu += u * u * u, svvv += v * v * v, suvv += u * v * v, svuu += v * u * u;
    }
    const double det = suu * svv - suv * suv;
    if (std::abs(det) < 1e-9) return std::nullopt;
    const double bu = (suuu + suvv) / 2, bv = (svvv + svuu) / 2;
    const double uc = (bu * svv - bv * suv) / det, vc = (bv * suu - bu * suv) / det;
    const double r2 = uc * uc + vc * vc + (suu + svv) / static_cast<double>(pts.size());
    return Circle{uc + mx, vc + my, std::sqrt(r2)};
}

}  // namespace

FrameMeasure measureFrame(std::span<const std::byte> pixels, int width, int height, int bitDepth, Bayer /*bayer*/) {
    FrameMeasure m;
    m.width = width, m.height = height;
    const bool wide = bitDepth > 8;
    const std::size_t count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    if (width < 8 || height < 8 || pixels.size() < count * (wide ? 2 : 1)) return m;
    const auto* p8 = reinterpret_cast<const uint8_t*>(pixels.data());
    auto value = [&](std::size_t i) -> uint32_t {
        if (!wide) return p8[i];
        uint16_t v;
        std::memcpy(&v, p8 + 2 * i, 2);
        return v;
    };
    const double full = wide ? 65535.0 : 255.0;

    // ---- the levels, from every pixel
    std::vector<uint32_t> hist(wide ? 65536 : 256);
    for (std::size_t i = 0; i < count; ++i) ++hist[value(i)];
    const std::size_t atFull = wide ? 65280 : 255;   // (16-bit samples are MSB-aligned: the top byte full is full scale)
    uint64_t clipped = 0;
    for (std::size_t v = atFull; v < hist.size(); ++v) clipped += hist[v];
    m.clipped = static_cast<double>(clipped) / static_cast<double>(count);
    const uint64_t few = std::max<uint64_t>(16, count / 10000);
    uint64_t above = 0;
    bool haveMax = false;
    for (std::size_t v = hist.size(); v-- > 0;) {
        if (!hist[v]) continue;
        if (!haveMax) m.max = static_cast<double>(v) / full, haveMax = true;
        above += hist[v];
        if (above >= few) {
            m.peak = static_cast<double>(v) / full;
            break;
        }
    }
    uint64_t below = 0;
    for (std::size_t v = 0; v < hist.size(); ++v) {
        below += hist[v];
        if (below * 2 >= count) {
            m.background = static_cast<double>(v) / full;
            break;
        }
    }

    // ---- the lit part, on a grid of 2x2 means at most 512 across
    int step = std::max(2, (std::max(width, height) + 511) / 512);
    step += step % 2;   // even: a cell starts on the same colour of a Bayer mosaic as the last
    const int gw = (width - 1) / step, gh = (height - 1) / step;   // (each cell's 2x2 block inside the frame)
    if (gw < 4 || gh < 4) return m;
    std::vector<float> grid(static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh));
    for (int j = 0; j < gh; ++j)
        for (int i = 0; i < gw; ++i) {
            const std::size_t at = static_cast<std::size_t>(j * step) * static_cast<std::size_t>(width) + static_cast<std::size_t>(i * step);
            const uint32_t sum = value(at) + value(at + 1) + value(at + static_cast<std::size_t>(width)) + value(at + static_cast<std::size_t>(width) + 1);
            grid[static_cast<std::size_t>(j) * static_cast<std::size_t>(gw) + static_cast<std::size_t>(i)] = static_cast<float>(sum / 4.0 / full);
        }
    // the target's own brightest level: what the brightest 0.1% of the cells reach
    std::vector<float> sorted = grid;
    const std::size_t top = sorted.size() - 1 - std::min(sorted.size() - 1, std::max<std::size_t>(3, sorted.size() / 1000));
    std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(top), sorted.end());
    const double bright = sorted[top];
    std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2), sorted.end());
    const double sky = sorted[sorted.size() / 2];
    if (bright - sky < 0.03) return m;   // nothing stands out
    const double level = sky + 0.25 * (bright - sky);
    auto lit = [&](int i, int j) {
        return i >= 0 && j >= 0 && i < gw && j < gh && grid[static_cast<std::size_t>(j) * static_cast<std::size_t>(gw) + static_cast<std::size_t>(i)] >= level;
    };
    std::vector<Point> outline, inside;
    std::size_t litCells = 0;
    int bx0 = gw, by0 = gh, bx1 = -1, by1 = -1;
    for (int j = 0; j < gh; ++j)
        for (int i = 0; i < gw; ++i) {
            if (!lit(i, j)) continue;
            const int neighbours = lit(i - 1, j) + lit(i + 1, j) + lit(i, j - 1) + lit(i, j + 1);
            if (neighbours < 2) continue;   // a speck: a hot pixel, a star
            ++litCells;
            bx0 = std::min(bx0, i), by0 = std::min(by0, j), bx1 = std::max(bx1, i), by1 = std::max(by1, j);
            const bool atEdge = i == 0 || j == 0 || i == gw - 1 || j == gh - 1;
            if (atEdge) m.cut = true;
            if ((litCells & 7) == 0) inside.push_back({static_cast<double>(i), static_cast<double>(j)});
            if (neighbours < 4 && !atEdge) outline.push_back({static_cast<double>(i), static_cast<double>(j)});
        }
    if (litCells < 12) return m;
    m.target = true;
    m.x0 = bx0 * step, m.y0 = by0 * step, m.x1 = (bx1 + 1) * step, m.y1 = (by1 + 1) * step;
    if (outline.size() < 12) return m;

    // ---- the limb: the circle most of the outline lies on, with the lit part inside it
    std::mt19937 rng(20261204);   // (the same frame measures the same every time)
    std::uniform_int_distribution<std::size_t> pick(0, outline.size() - 1);
    const double tol = 1.5;
    const double tooBig = 4.0 * std::max(gw, gh);
    auto support = [&](const Circle& c) {
        std::size_t n = 0;
        for (const auto& p : outline) n += std::abs(std::hypot(p.x - c.x, p.y - c.y) - c.r) <= tol;
        return n;
    };
    auto holds = [&](const Circle& c) {   // the lit part is inside
        std::size_t out = 0;
        for (const auto& p : inside) out += std::hypot(p.x - c.x, p.y - c.y) > c.r + tol;
        return out * 50 <= inside.size();
    };
    std::optional<Circle> best;
    std::size_t bestSupport = 0;
    for (int it = 0; it < 500; ++it) {
        const auto c = through(outline[pick(rng)], outline[pick(rng)], outline[pick(rng)]);
        if (!c || c->r < 3 || c->r > tooBig) continue;
        const std::size_t n = support(*c);
        if (n > bestSupport && holds(*c)) best = c, bestSupport = n;
    }
    if (!best || bestSupport * 10 < outline.size() * 3 || bestSupport < 10) return m;
    for (int pass = 0; pass < 2; ++pass) {   // the fit over the points on it, twice
        std::vector<Point> on;
        for (const auto& p : outline)
            if (std::abs(std::hypot(p.x - best->x, p.y - best->y) - best->r) <= tol) on.push_back(p);
        if (const auto c = fit(on); c && c->r >= 3 && c->r <= tooBig) best = c;
    }
    // grid cells to frame pixels: a cell's block is centred half a pixel into it, and the outline's cells are the
    // outermost lit ones, half a step inside the edge on average
    m.disc = true;
    m.cx = best->x * step + 1, m.cy = best->y * step + 1;
    m.radius = best->r * step + step / 2.0;
    m.lit = std::min(1.0, static_cast<double>(litCells) / (std::numbers::pi * best->r * best->r));
    return m;
}

}  // namespace slopcap::analysis
