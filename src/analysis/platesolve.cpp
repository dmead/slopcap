#include "analysis/platesolve.hpp"

#include "util/shared_pool.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <mutex>
#include <vector>

namespace slopcap::analysis {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kArcsec = kPi / 180 / 3600;

/// The chance of `k` or more when `lambda` are expected (Poisson), as its log10.
double log10Tail(int k, double lambda) {
    if (k <= 0) return 0;
    if (lambda <= 0) return -300;
    // the first term dominates when lambda is small: sum a few
    double logTerm = -lambda + k * std::log(lambda) - std::lgamma(k + 1.0), sum = 0, term = 1;
    for (int j = k; j < k + 60; ++j) {
        sum += term;
        term *= lambda / (j + 1);
        if (term < 1e-12 * sum) break;
    }
    return (logTerm + std::log(sum)) / std::log(10.0);
}

struct Pair {
    std::size_t star;     // the picture's
    std::uint32_t cat;    // the catalogue's
};

/// A fit of (xi, eta) at `wcs.centre` to the pixels of the pairs, then the centre moved to where (cx, cy) falls.
/// `similar`: scale, angle and position only (with `mirror` saying which way round); else every linear term.
bool fit(Wcs& wcs, const SolveIndex& index, std::span<const FoundStar> stars, const std::vector<Pair>& pairs, bool similar, bool mirror) {
    const std::size_t n = pairs.size();
    if (n < (similar ? 2u : 3u)) return false;
    std::vector<double> x(n), y(n), u(n), v(n);
    for (std::size_t k = 0; k < n; ++k) {
        x[k] = stars[pairs[k].star].x - wcs.cx, y[k] = stars[pairs[k].star].y - wcs.cy;
        if (!project(wcs.centre, index.star(pairs[k].cat), u[k], v[k])) return false;
    }
    double e = 0, f = 0;
    if (similar) {
        using C = std::complex<double>;
        C zm, wm;
        for (std::size_t k = 0; k < n; ++k) zm += C(x[k], mirror ? -y[k] : y[k]), wm += C(u[k], v[k]);
        zm /= static_cast<double>(n), wm /= static_cast<double>(n);
        C num;
        double den = 0;
        for (std::size_t k = 0; k < n; ++k) {
            const C z = C(x[k], mirror ? -y[k] : y[k]) - zm, w = C(u[k], v[k]) - wm;
            num += w * std::conj(z);
            den += std::norm(z);
        }
        if (den <= 0) return false;
        const C a = num / den, b = wm - a * zm;
        // w = a z' + b with z' = x + i(±y): xi = Re a x ∓ Im a y, eta = Im a x ± Re a y
        const double s = mirror ? -1 : 1;
        wcs.cd[0][0] = a.real(), wcs.cd[0][1] = -a.imag() * s;
        wcs.cd[1][0] = a.imag(), wcs.cd[1][1] = a.real() * s;
        e = b.real(), f = b.imag();
    } else {
        // least squares for u = a x + b y + e and v = c x + d y + f
        double sxx = 0, sxy = 0, syy = 0, sx = 0, sy = 0, sxu = 0, syu = 0, su = 0, sxv = 0, syv = 0, sv = 0;
        for (std::size_t k = 0; k < n; ++k) {
            sxx += x[k] * x[k], sxy += x[k] * y[k], syy += y[k] * y[k], sx += x[k], sy += y[k];
            sxu += x[k] * u[k], syu += y[k] * u[k], su += u[k];
            sxv += x[k] * v[k], syv += y[k] * v[k], sv += v[k];
        }
        const double N = static_cast<double>(n);
        // solve [[sxx sxy sx][sxy syy sy][sx sy N]] p = rhs, by Cramer's rule
        const double m[3][3] = {{sxx, sxy, sx}, {sxy, syy, sy}, {sx, sy, N}};
        auto det3 = [](const double (&a)[3][3]) {
            return a[0][0] * (a[1][1] * a[2][2] - a[1][2] * a[2][1]) - a[0][1] * (a[1][0] * a[2][2] - a[1][2] * a[2][0]) +
                   a[0][2] * (a[1][0] * a[2][1] - a[1][1] * a[2][0]);
        };
        const double D = det3(m);
        if (std::abs(D) < 1e-30) return false;
        auto solve3 = [&](double r0, double r1, double r2, double (&p)[3]) {
            for (int c = 0; c < 3; ++c) {
                double a[3][3];
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j) a[i][j] = m[i][j];
                a[0][c] = r0, a[1][c] = r1, a[2][c] = r2;
                p[c] = det3(a) / D;
            }
        };
        double pu[3], pv[3];
        solve3(sxu, syu, su, pu);
        solve3(sxv, syv, sv, pv);
        wcs.cd[0][0] = pu[0], wcs.cd[0][1] = pu[1], e = pu[2];
        wcs.cd[1][0] = pv[0], wcs.cd[1][1] = pv[1], f = pv[2];
    }
    wcs.centre = deproject(wcs.centre, e, f);
    return true;
}

struct Check {
    std::vector<Pair> pairs;
    int compared = 0;
    double log10Chance = 0;
    double rmsPx = 0;
};

/// How well a guess holds: the catalogue's bright stars of its field put where it says, and the picture's brightest
/// stars that fall within `tolerance` pixels of one.
Check check(const Wcs& wcs, const SolveIndex& index, std::span<const FoundStar> stars, const SolveRequest& req, double tolerance) {
    Check c;
    const std::size_t test = std::min<std::size_t>(stars.size(), 60);
    c.compared = static_cast<int>(test);
    const double halfDiagonal = std::hypot(req.width, req.height) / 2 * wcs.scale() * kArcsec;
    const Vec3 middle = wcs.sky(req.width / 2, req.height / 2);
    const auto near = index.brightest(middle, halfDiagonal * 1.02, std::max<std::size_t>(3 * test, 60));
    std::vector<double> px, py;
    std::vector<std::uint32_t> ids;
    for (auto id : near) {
        double x, y;
        if (!wcs.pixel(index.star(id), x, y)) continue;
        if (x < -0.5 || y < -0.5 || x > req.width - 0.5 || y > req.height - 0.5) continue;
        px.push_back(x), py.push_back(y), ids.push_back(id);
        if (ids.size() >= 2 * test) break;   // as deep as the picture's stars go, about
    }
    std::vector<bool> used(ids.size(), false);
    double sum2 = 0;
    const double t2 = tolerance * tolerance;
    for (std::size_t s = 0; s < test; ++s) {
        double best = t2;
        std::size_t at = ids.size();
        for (std::size_t k = 0; k < ids.size(); ++k) {
            if (used[k]) continue;
            const double d2 = (px[k] - stars[s].x) * (px[k] - stars[s].x) + (py[k] - stars[s].y) * (py[k] - stars[s].y);
            if (d2 < best) best = d2, at = k;
        }
        if (at == ids.size()) continue;
        used[at] = true;
        c.pairs.push_back({s, ids[at]});
        sum2 += best;
    }
    c.rmsPx = c.pairs.empty() ? 0 : std::sqrt(sum2 / static_cast<double>(c.pairs.size()));
    // by chance: each star tested lands near one of the catalogue's with the share of the picture they cover
    const double area = req.width * req.height;
    const double share = std::min(1.0, static_cast<double>(ids.size()) * kPi * t2 / std::max(area, 1.0));
    c.log10Chance = log10Tail(static_cast<int>(c.pairs.size()) - 4, static_cast<double>(test) * share);
    return c;
}

}  // namespace

Wcs Wcs::make(const Vec3& centre, double cx, double cy, double arcsecPerPixel, double angleDeg, bool mirrored) {
    Wcs w;
    w.centre = centre, w.cx = cx, w.cy = cy;
    const double s = arcsecPerPixel * kArcsec, t = angleDeg * kPi / 180;
    if (!mirrored) {
        w.cd[0][0] = -s * std::cos(t), w.cd[0][1] = -s * std::sin(t);
        w.cd[1][0] = s * std::sin(t), w.cd[1][1] = -s * std::cos(t);
    } else {
        w.cd[0][0] = s * std::cos(t), w.cd[0][1] = -s * std::sin(t);
        w.cd[1][0] = -s * std::sin(t), w.cd[1][1] = -s * std::cos(t);
    }
    return w;
}

Vec3 Wcs::sky(double x, double y) const {
    const double dx = x - cx, dy = y - cy;
    return deproject(centre, cd[0][0] * dx + cd[0][1] * dy, cd[1][0] * dx + cd[1][1] * dy);
}

bool Wcs::pixel(const Vec3& d, double& x, double& y) const {
    double xi, eta;
    if (!project(centre, d, xi, eta)) return false;
    const double det = cd[0][0] * cd[1][1] - cd[0][1] * cd[1][0];
    if (det == 0) return false;
    x = cx + (cd[1][1] * xi - cd[0][1] * eta) / det;
    y = cy + (-cd[1][0] * xi + cd[0][0] * eta) / det;
    return true;
}

double Wcs::scale() const { return std::sqrt(std::abs(cd[0][0] * cd[1][1] - cd[0][1] * cd[1][0])) / kArcsec; }

double Wcs::angle() const {
    double a = std::atan2(-cd[0][1], -cd[1][1]) * 180 / kPi;
    if (a < 0) a += 360;
    return a;
}

bool Wcs::mirrored() const { return cd[0][0] * cd[1][1] - cd[0][1] * cd[1][0] < 0; }

Solution solve(const SolveIndex& index, std::span<const FoundStar> stars, const SolveRequest& req) {
    const SolveIndex* one[] = {&index};
    return solve(one, stars, req);
}

Solution solve(std::span<const SolveIndex* const> indexes, std::span<const FoundStar> stars, const SolveRequest& req) {
    Solution out;
    const auto t0 = std::chrono::steady_clock::now();
    auto finish = [&](Solution s) {
        s.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        return s;
    };
    if (std::all_of(indexes.begin(), indexes.end(), [](const SolveIndex* i) { return !i || i->empty(); })) {
        out.why = "no index: download the plate-solving stars first (Options → Catalogues)";
        return finish(out);
    }
    const int n = static_cast<int>(std::min<std::size_t>(stars.size(), static_cast<std::size_t>(std::max(req.most, 4))));
    if (n < 4) {
        out.why = stars.empty() ? "no stars in the picture" : "only " + std::to_string(stars.size()) + " stars in the picture: four at least";
        return finish(out);
    }
    const double sLo = (req.scaleLow > 0 ? req.scaleLow : 0.1) * kArcsec * 0.95;
    const double sHi = (req.scaleHigh > 0 ? req.scaleHigh : 300) * kArcsec * 1.05;
    const double nearCos = req.near ? std::cos(req.nearRadiusDeg * kPi / 180) : -2;
    const double diagonal = std::hypot(req.width, req.height);

    std::atomic<bool> found{false};
    std::atomic<long long> tried{0};
    std::mutex winner;
    Solution best;
    auto expired = [&] {
        return std::chrono::steady_clock::now() - t0 > req.limit || (req.cancel && req.cancel->load(std::memory_order_relaxed));
    };

    // a guess: the catalogue's quad q (A, B, C, D) is the picture's stars s[0..3] in that order
    auto guess = [&](const SolveIndex& index, const std::array<std::uint32_t, 4>& q, const int (&s)[4], bool mirror, double ab) {
        const double angle = angleBetween(index.star(q[0]), index.star(q[1]));
        const double scale = angle / ab;
        if (scale < sLo || scale > sHi) return;
        Vec3 c{0, 0, 0};
        for (auto id : q) {
            const Vec3 d = index.star(id);
            c.x += d.x, c.y += d.y, c.z += d.z;
        }
        const double len = std::sqrt(c.x * c.x + c.y * c.y + c.z * c.z);
        Wcs wcs;
        wcs.centre = {c.x / len, c.y / len, c.z / len};
        wcs.cx = req.width / 2, wcs.cy = req.height / 2;
        std::vector<Pair> pairs;
        for (int k = 0; k < 4; ++k) pairs.push_back({static_cast<std::size_t>(s[k]), q[static_cast<std::size_t>(k)]});
        if (!fit(wcs, index, stars, pairs, true, mirror)) return;
        if (req.near) {
            const Vec3 m = wcs.centre, h = *req.near;
            if (m.x * h.x + m.y * h.y + m.z * h.z < nearCos) return;
        }
        // first with room for a fit made from four stars, then refined from all that matched
        Check c1 = check(wcs, index, stars, req, std::max(3.0, 0.006 * diagonal));
        if (c1.log10Chance > -6 || static_cast<int>(c1.pairs.size()) < 6) return;
        for (int round = 0; round < 3; ++round) {
            Wcs refined = wcs;
            if (!fit(refined, index, stars, c1.pairs, c1.pairs.size() < 8, mirror)) return;
            Check c2 = check(refined, index, stars, req, round == 0 ? 3.0 : std::max(1.5, 3 * c1.rmsPx));
            if (c2.pairs.size() < 6) return;
            wcs = refined, c1 = std::move(c2);
        }
        if (c1.log10Chance > -10) return;
        if (wcs.mirrored() != mirror) return;
        if (req.parity == SolveRequest::Parity::Normal && wcs.mirrored()) return;
        if (req.parity == SolveRequest::Parity::Mirrored && !wcs.mirrored()) return;
        const std::lock_guard lock(winner);
        if (found.load()) return;
        Solution sol;
        sol.solved = true;
        sol.wcs = wcs;
        raDecDegrees(wcs.sky(req.width / 2, req.height / 2), sol.raDeg, sol.decDeg);
        sol.scale = wcs.scale();
        sol.angle = wcs.angle();
        sol.mirrored = wcs.mirrored();
        sol.widthDeg = req.width * sol.scale / 3600, sol.heightDeg = req.height * sol.scale / 3600;
        sol.matched = static_cast<int>(c1.pairs.size());
        sol.compared = c1.compared;
        sol.rmsArcsec = c1.rmsPx * sol.scale;
        best = std::move(sol);
        found.store(true);
    };

    // the picture's quads: every four with the newest of the first n
    auto tryQuad = [&](const int (&in)[4]) {
        double x[4], y[4];
        for (int k = 0; k < 4; ++k) x[k] = stars[static_cast<std::size_t>(in[k])].x, y[k] = stars[static_cast<std::size_t>(in[k])].y;
        // A and B: the two furthest apart
        int a = 0, b = 1;
        double far = -1;
        for (int i = 0; i < 4; ++i)
            for (int j = i + 1; j < 4; ++j) {
                const double d = (x[i] - x[j]) * (x[i] - x[j]) + (y[i] - y[j]) * (y[i] - y[j]);
                if (d > far) far = d, a = i, b = j;
            }
        const double ab = std::sqrt(far);
        if (ab < 30) return;   // too small to say its shape well
        int cd[2], m = 0;
        for (int k = 0; k < 4; ++k)
            if (k != a && k != b) cd[m++] = k;
        // C and D inside the circle on A-B, as every quad of the index is
        const double mx = (x[a] + x[b]) / 2, my = (y[a] + y[b]) / 2;
        for (int k : cd)
            if ((x[k] - mx) * (x[k] - mx) + (y[k] - my) * (y[k] - my) >= far / 4) return;
        const float tol = static_cast<float>(std::clamp(2.5 / ab, 0.005, 0.02));
        ++tried;
        for (int mirror = 0; mirror < 2; ++mirror) {
            if (req.parity == SolveRequest::Parity::Normal && mirror) continue;
            if (req.parity == SolveRequest::Parity::Mirrored && !mirror) continue;
            for (int swapAB = 0; swapAB < 2; ++swapAB)
                for (int swapCD = 0; swapCD < 2; ++swapCD) {
                    const int order[4] = {swapAB ? b : a, swapAB ? a : b, swapCD ? cd[1] : cd[0], swapCD ? cd[0] : cd[1]};
                    double qx[4], qy[4];
                    for (int k = 0; k < 4; ++k) qx[k] = x[order[k]], qy[k] = mirror ? -y[order[k]] : y[order[k]];
                    const auto code = quadCode(qx, qy);
                    const int s[4] = {in[order[0]], in[order[1]], in[order[2]], in[order[3]]};
                    for (const SolveIndex* ix : indexes) {
                        if (!ix) continue;
                        for (const auto& band : ix->bands()) {
                            if (band.hi < ab * sLo || band.lo > ab * sHi) continue;
                            band.codes.within(code.data(), tol, [&](std::size_t i) {
                                if (!found.load(std::memory_order_relaxed)) guess(*ix, band.quads[i], s, mirror != 0, ab);
                            });
                        }
                    }
                }
        }
    };

    for (int newest = 3; newest < n && !found.load() && !expired(); ++newest) {
        std::vector<std::array<int, 3>> triples;
        for (int i = 0; i < newest; ++i)
            for (int j = i + 1; j < newest; ++j)
                for (int k = j + 1; k < newest; ++k) triples.push_back({i, j, k});
        sharedBands(static_cast<int>(triples.size()), [&](int from, int to) {
            for (int t = from; t < to && !found.load(std::memory_order_relaxed); ++t) {
                if ((t & 63) == 0 && expired()) return;
                const auto& tr = triples[static_cast<std::size_t>(t)];
                const int quad[4] = {tr[0], tr[1], tr[2], newest};
                tryQuad(quad);
            }
        });
    }
    if (found.load()) {
        best.quads = tried.load();
        return finish(best);
    }
    out.quads = tried.load();
    if (req.cancel && req.cancel->load()) out.why = "stopped";
    else if (expired()) out.why = "not solved in " + std::to_string(req.limit.count() / 1000) + " s";
    else out.why = "no match among the " + std::to_string(n) + " brightest stars";
    return finish(out);
}

std::string describe(const Solution& s) {
    if (!s.solved) return s.why;
    char buf[200];
    double h = s.raDeg / 15;
    const int rh = static_cast<int>(h);
    const int rm = static_cast<int>((h - rh) * 60);
    const double rs = ((h - rh) * 60 - rm) * 60;
    const double ad = std::abs(s.decDeg);
    const int dd = static_cast<int>(ad), dm = static_cast<int>((ad - dd) * 60);
    const double ds = ((ad - dd) * 60 - dm) * 60;
    std::snprintf(buf, sizeof buf, "%02dh %02dm %04.1fs  %c%02d° %02d′ %02.0f″ · %.2f″/px · %.1f°%s · %.2g × %.2g° · %d stars · %.2f s", rh, rm, rs,
                  s.decDeg < 0 ? '-' : '+', dd, dm, ds, s.scale, s.angle, s.mirrored ? " mirrored" : "", s.widthDeg, s.heightDeg, s.matched,
                  s.seconds);
    return buf;
}

}  // namespace slopcap::analysis
