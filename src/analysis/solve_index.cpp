#include "analysis/solve_index.hpp"

#include "io/fits_table.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <mutex>
#include <numeric>
#include <thread>

namespace slopcap::analysis {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180;
constexpr char kMagic[8] = {'S', 'L', 'P', 'C', 'I', 'D', 'X', '1'};

double chordOf(double angle) { return 2 * std::sin(std::min(angle, kPi) / 2); }

// ---- the cells: a cube's six faces, each divided into n × n by equal angles
struct Face {
    int major;   // the axis the face is across (0 x, 1 y, 2 z)
    int sign;
    int u, v;    // the axes along it
};
constexpr Face kFaces[6] = {{0, 1, 1, 2}, {0, -1, 1, 2}, {1, 1, 0, 2}, {1, -1, 0, 2}, {2, 1, 0, 1}, {2, -1, 0, 1}};

double component(const Vec3& d, int axis) { return axis == 0 ? d.x : axis == 1 ? d.y : d.z; }

std::uint32_t cellOf(const Vec3& d, int n) {
    const double ax = std::abs(d.x), ay = std::abs(d.y), az = std::abs(d.z);
    const int major = ax >= ay && ax >= az ? 0 : ay >= az ? 1 : 2;
    const double m = component(d, major);
    const int f = 2 * major + (m < 0 ? 1 : 0);
    const Face& face = kFaces[f];
    const double a = std::atan(component(d, face.u) / std::abs(m)), b = std::atan(component(d, face.v) / std::abs(m));
    const int ix = std::clamp(static_cast<int>((a + kPi / 4) / (kPi / 2) * n), 0, n - 1);
    const int iy = std::clamp(static_cast<int>((b + kPi / 4) / (kPi / 2) * n), 0, n - 1);
    return static_cast<std::uint32_t>((f * n + iy) * n + ix);
}

Vec3 cellCentre(std::uint32_t cell, int n) {
    const int f = static_cast<int>(cell) / (n * n), rest = static_cast<int>(cell) % (n * n), iy = rest / n, ix = rest % n;
    const Face& face = kFaces[f];
    const double a = -kPi / 4 + (ix + 0.5) / n * (kPi / 2), b = -kPi / 4 + (iy + 0.5) / n * (kPi / 2);
    double c[3] = {0, 0, 0};
    c[face.major] = face.sign;
    c[face.u] = std::tan(a);
    c[face.v] = std::tan(b);
    const double len = std::sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]);
    return {c[0] / len, c[1] / len, c[2] / len};
}

/// Puts a quad's code in its one way of being written, and its stars in the same order.
void canonical(std::array<float, 4>& code, std::array<std::uint32_t, 4>& star) {
    if (code[0] > code[2]) {
        std::swap(code[0], code[2]), std::swap(code[1], code[3]);
        std::swap(star[2], star[3]);
    }
    if (code[0] + code[2] > 1) {
        for (float& c : code) c = 1 - c;
        std::swap(star[0], star[1]);
        if (code[0] > code[2]) {
            std::swap(code[0], code[2]), std::swap(code[1], code[3]);
            std::swap(star[2], star[3]);
        }
    }
}

template <class T>
void put(std::ofstream& f, const T& v) {
    f.write(reinterpret_cast<const char*>(&v), sizeof(T));
}
template <class T>
void putVector(std::ofstream& f, const std::vector<T>& v) {
    put(f, static_cast<std::uint64_t>(v.size()));
    if (!v.empty()) f.write(reinterpret_cast<const char*>(v.data()), static_cast<std::streamsize>(v.size() * sizeof(T)));
}
template <class T>
bool get(std::ifstream& f, T& v) {
    return static_cast<bool>(f.read(reinterpret_cast<char*>(&v), sizeof(T)));
}
template <class T>
bool getVector(std::ifstream& f, std::vector<T>& v, std::uint64_t most) {
    std::uint64_t n = 0;
    if (!get(f, n) || n > most) return false;
    v.resize(static_cast<std::size_t>(n));
    return n == 0 || static_cast<bool>(f.read(reinterpret_cast<char*>(v.data()), static_cast<std::streamsize>(n * sizeof(T))));
}

}  // namespace

Vec3 unitVector(double raDeg, double decDeg) {
    const double a = raDeg * kDeg, d = decDeg * kDeg;
    return {std::cos(d) * std::cos(a), std::cos(d) * std::sin(a), std::sin(d)};
}

void raDecDegrees(const Vec3& v, double& raDeg, double& decDeg) {
    raDeg = std::atan2(v.y, v.x) / kDeg;
    if (raDeg < 0) raDeg += 360;
    decDeg = std::atan2(v.z, std::hypot(v.x, v.y)) / kDeg;
}

double angleBetween(const Vec3& a, const Vec3& b) {
    // atan2 of the cross and dot products: exact for small angles too
    const double cx = a.y * b.z - a.z * b.y, cy = a.z * b.x - a.x * b.z, cz = a.x * b.y - a.y * b.x;
    return std::atan2(std::sqrt(cx * cx + cy * cy + cz * cz), a.x * b.x + a.y * b.y + a.z * b.z);
}

namespace {
/// East and north at a direction (any east at a pole)
void axesAt(const Vec3& c, Vec3& east, Vec3& north) {
    const double r = std::hypot(c.x, c.y);
    if (r < 1e-12) {
        east = {0, 1, 0};
        north = {c.z > 0 ? -1.0 : 1.0, 0, 0};
        return;
    }
    east = {-c.y / r, c.x / r, 0};
    north = {-c.z * c.x / r, -c.z * c.y / r, r};
}
}  // namespace

bool project(const Vec3& centre, const Vec3& v, double& xi, double& eta) {
    Vec3 e, n;
    axesAt(centre, e, n);
    const double w = v.x * centre.x + v.y * centre.y + v.z * centre.z;
    if (w <= 1e-9) return false;
    xi = (v.x * e.x + v.y * e.y + v.z * e.z) / w;
    eta = (v.x * n.x + v.y * n.y + v.z * n.z) / w;
    return true;
}

Vec3 deproject(const Vec3& centre, double xi, double eta) {
    Vec3 e, n;
    axesAt(centre, e, n);
    Vec3 d{centre.x + xi * e.x + eta * n.x, centre.y + xi * e.y + eta * n.y, centre.z + xi * e.z + eta * n.z};
    const double len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    return {d.x / len, d.y / len, d.z / len};
}

int astrometryNetPart(double raDeg, double decDeg) {
    // HEALPix (Górski et al. 2005), Nside 2: the base pixel (face) and the place in it, x and y each 0 or 1
    constexpr int nside = 2;
    const double z = std::sin(decDeg * kDeg), za = std::abs(z);
    double phi = std::fmod(raDeg * kDeg, 2 * kPi);
    if (phi < 0) phi += 2 * kPi;
    const double tt = phi / (kPi / 2);   // 0..4
    int face = 0, ix = 0, iy = 0;
    if (za <= 2.0 / 3) {
        const double t1 = nside * (0.5 + tt), t2 = nside * z * 0.75;
        const int jp = static_cast<int>(t1 - t2), jm = static_cast<int>(t1 + t2);
        const int ifp = jp / nside, ifm = jm / nside;
        face = ifp == ifm ? (ifp % 4) + 4 : ifp < ifm ? ifp % 4 : (ifm % 4) + 8;
        ix = jm & (nside - 1);
        iy = nside - (jp & (nside - 1)) - 1;
    } else {
        const int ntt = std::min(static_cast<int>(tt), 3);
        const double tp = tt - ntt, tmp = nside * std::sqrt(3 * (1 - za));
        const int jp = std::min(static_cast<int>(tp * tmp), nside - 1), jm = std::min(static_cast<int>((1 - tp) * tmp), nside - 1);
        if (z >= 0) face = ntt, ix = nside - jm - 1, iy = nside - jp - 1;
        else face = ntt + 8, ix = jp, iy = jm;
    }
    return (face * nside + ix) * nside + iy;
}

std::array<float, 4> quadCode(const double (&x)[4], const double (&y)[4]) {
    // z' = (z - A) / (B - A) * (1 + i): A to 0, B to 1 + i
    const double bx = x[1] - x[0], by = y[1] - y[0], len2 = bx * bx + by * by;
    std::array<float, 4> code{};
    for (int k = 0; k < 2; ++k) {
        const double px = x[2 + k] - x[0], py = y[2 + k] - y[0];
        // (p / b): (px + i py)(bx - i by) / |b|²
        const double qr = (px * bx + py * by) / len2, qi = (py * bx - px * by) / len2;
        // times (1 + i)
        code[2 * k] = static_cast<float>(qr - qi);
        code[2 * k + 1] = static_cast<float>(qr + qi);
    }
    return code;
}

std::size_t SolveIndex::quads() const {
    std::size_t n = 0;
    for (const auto& b : bands_) n += b.quads.size();
    return n;
}

std::size_t SolveIndex::bytes() const {
    std::size_t n = mags_.size() * sizeof(float);
    for (const auto& l : layers_) n += l.tree.points().size() * sizeof(float) + l.tree.splits().size() * 5;
    for (const auto& b : bands_) n += b.quads.size() * 16 + b.codes.points().size() * sizeof(float) + b.codes.splits().size() * 5;
    return n;
}

Vec3 SolveIndex::star(std::uint32_t i) const {
    std::size_t l = layers_.size() - 1;
    while (l > 0 && layers_[l].first > i) --l;
    const float* p = layers_[l].tree.point(i - layers_[l].first);
    return {p[0], p[1], p[2]};
}

std::vector<std::uint32_t> SolveIndex::brightest(const Vec3& centre, double radius, std::size_t want) const {
    std::vector<std::uint32_t> out;
    const float q[3] = {static_cast<float>(centre.x), static_cast<float>(centre.y), static_cast<float>(centre.z)};
    const auto r = static_cast<float>(chordOf(radius));
    for (const auto& layer : layers_) {
        layer.tree.within(q, r, [&](std::size_t i) { out.push_back(layer.first + static_cast<std::uint32_t>(i)); });
        if (out.size() >= want) break;
    }
    std::sort(out.begin(), out.end(), [&](std::uint32_t a, std::uint32_t b) { return mags_[a] < mags_[b]; });
    if (out.size() > want) out.resize(want);
    return out;
}

std::vector<std::uint32_t> SolveIndex::layOut(std::size_t n, const std::function<Vec3(std::size_t)>& dir, std::span<const float> mag) {
    std::vector<std::uint32_t> byMag(n);
    std::iota(byMag.begin(), byMag.end(), 0u);
    std::stable_sort(byMag.begin(), byMag.end(), [&](std::uint32_t a, std::uint32_t b) { return mag[a] < mag[b]; });
    std::vector<std::uint32_t> placeOf(n);
    mags_.resize(n);
    layers_.clear();
    std::size_t first = 0, size = 10'000;
    while (first < n) {
        const std::size_t count = std::min(size, n - first);
        std::vector<float> pts(count * 3);
        for (std::size_t k = 0; k < count; ++k) {
            const Vec3 d = dir(byMag[first + k]);
            pts[3 * k] = static_cast<float>(d.x), pts[3 * k + 1] = static_cast<float>(d.y), pts[3 * k + 2] = static_cast<float>(d.z);
        }
        Layer layer;
        layer.first = static_cast<std::uint32_t>(first);
        const auto order = layer.tree.build(pts);
        for (std::size_t k = 0; k < count; ++k) {
            const std::uint32_t star = byMag[first + order[k]];
            mags_[first + k] = mag[star];
            placeOf[star] = static_cast<std::uint32_t>(first + k);
        }
        layers_.push_back(std::move(layer));
        first += count;
        size *= 3;
    }
    return placeOf;
}

std::optional<SolveIndex> SolveIndex::readAstrometryNet(const std::filesystem::path& file, std::string* error) {
    auto fail = [&](const std::string& why) -> std::optional<SolveIndex> {
        if (error) *error = file.filename().string() + ": " + why;
        return std::nullopt;
    };
    std::string err;
    const auto head = fits::readHeader(file, &err);
    if (!head) return fail(err);
    auto number = [&](const char* key) -> std::optional<double> {
        const auto it = head->find(key);
        if (it == head->end()) return std::nullopt;
        try {
            return std::stod(it->second);
        } catch (const std::exception&) {
            return std::nullopt;
        }
    };
    const auto lo = number("SCALE_L"), hi = number("SCALE_U");
    if (!lo || !hi || head->count("AN_FILE") == 0) return fail("not one of astrometry.net's index files");
    const auto range = fits::readTable(file, "kdtree_range_stars", &err);
    const auto data = fits::readTable(file, "kdtree_data_stars", &err);
    const auto sweep = fits::readTable(file, "sweep", &err);
    const auto quads = fits::readTable(file, "quads", &err);
    const auto stars = fits::readTable(file, "kdtree_header_stars", &err);
    if (!range || !data || !quads || !stars) return fail("not a whole index file (" + err + ")");
    // the trees are written in the order of the computer that made them, which their header says
    const auto endian = stars->header.find("ENDIAN");
    const bool little = endian == stars->header.end() || endian->second.rfind("04:03:02:01", 0) == 0;
    if (!little) return fail("its numbers are big-endian, which this reader doesn't take");
    if (range->rows * range->rowBytes < 7 * 8 || data->rowBytes != 12 || quads->rowBytes != 16) return fail("its tables aren't as expected");
    double r[7];
    std::memcpy(r, range->data.data(), sizeof r);   // min x y z, max x y z, scale
    const std::size_t n = data->rows;
    auto at32 = [](const std::byte* p) {
        std::uint32_t v;
        std::memcpy(&v, p, 4);
        return v;
    };
    std::vector<Vec3> dirs(n);
    for (std::size_t i = 0; i < n; ++i) {
        const std::byte* p = data->data.data() + i * 12;
        double v[3];
        for (int k = 0; k < 3; ++k) v[k] = r[k] + at32(p + 4 * k) / r[6];
        const double len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        dirs[i] = {v[0] / len, v[1] / len, v[2] / len};
    }
    // no magnitudes in these files: the sweep a star was taken in (0 for each small patch's brightest, then 1, ...)
    // stands for its brightness
    std::vector<float> mag(n, 0.0f);
    if (sweep && sweep->rows == n && sweep->rowBytes == 1)
        for (std::size_t i = 0; i < n; ++i) mag[i] = std::to_integer<std::uint8_t>(sweep->data[i]);
    SolveIndex ix;
    const auto placeOf = ix.layOut(n, [&](std::size_t i) { return dirs[i]; }, mag);
    Band band;
    band.lo = *lo, band.hi = *hi;
    std::vector<std::array<std::uint32_t, 4>> qs;
    std::vector<float> codes;
    qs.reserve(quads->rows);
    codes.reserve(quads->rows * 4);
    for (std::size_t q = 0; q < quads->rows; ++q) {
        const std::byte* p = quads->data.data() + q * 16;
        std::array<std::uint32_t, 4> s{};
        bool ok = true;
        for (int k = 0; k < 4; ++k) {
            const std::uint32_t id = at32(p + 4 * k);
            ok = ok && id < n;
            s[static_cast<std::size_t>(k)] = ok ? id : 0;
        }
        if (!ok) continue;
        // the code made here, from where the stars are (as the Tycho-2 quads' are)
        const Vec3 a = dirs[s[0]], b = dirs[s[1]];
        const Vec3 mid{(a.x + b.x) / 2, (a.y + b.y) / 2, (a.z + b.z) / 2};
        const double ml = std::sqrt(mid.x * mid.x + mid.y * mid.y + mid.z * mid.z);
        const Vec3 m{mid.x / ml, mid.y / ml, mid.z / ml};
        double x[4], y[4];
        for (int k = 0; k < 4; ++k) project(m, dirs[s[static_cast<std::size_t>(k)]], x[k], y[k]);
        auto code = quadCode(x, y);
        for (auto& id : s) id = placeOf[id];
        canonical(code, s);
        qs.push_back(s);
        codes.insert(codes.end(), code.begin(), code.end());
    }
    const auto order = band.codes.build(codes);
    band.quads.resize(qs.size());
    for (std::size_t k = 0; k < qs.size(); ++k) band.quads[k] = qs[order[k]];
    ix.bands_.push_back(std::move(band));
    return ix;
}

SolveIndex SolveIndex::build(std::span<const double> raDeg, std::span<const double> decDeg, std::span<const float> mag,
                             const SolveIndexOptions& how, const std::function<void(double)>& progress,
                             const std::atomic<bool>* cancel) {
    SolveIndex ix;
    const std::size_t n = std::min({raDeg.size(), decDeg.size(), mag.size()});
    if (n < 4) return ix;
    auto cancelled = [&] { return cancel && cancel->load(std::memory_order_relaxed); };

    // ---- the stars, brightest first, in layers of 10,000 × 3^k
    ix.layOut(n, [&](std::size_t i) { return unitVector(raDeg[i], decDeg[i]); }, mag);
    if (cancelled()) return {};

    // ---- the bands
    const int threads = how.threads > 0 ? how.threads : std::max(1, static_cast<int>(std::thread::hardware_concurrency()));
    std::vector<int> sides;
    double totalCells = 0;
    for (int b = 0; b < how.bandCount; ++b) {
        const double lo = how.smallestQuad / 60 * kDeg * std::pow(std::sqrt(2.0), b);
        const int side = std::max(1, static_cast<int>(std::ceil((kPi / 2) / lo)));
        sides.push_back(side);
        totalCells += 6.0 * side * side;
    }
    std::atomic<std::uint64_t> done{0};
    for (int b = 0; b < how.bandCount && !cancelled(); ++b) {
        Band band;
        band.lo = how.smallestQuad / 60 * kDeg * std::pow(std::sqrt(2.0), b);
        band.hi = band.lo * std::sqrt(2.0);
        const int side = sides[static_cast<std::size_t>(b)];
        const std::uint32_t cells = static_cast<std::uint32_t>(6 * side * side);
        const double cellRadius = (kPi / 2) / side * 0.8;   // the half-diagonal of the largest cells, near the corners
        std::vector<std::vector<std::array<std::uint32_t, 4>>> quadsOf(static_cast<std::size_t>(threads));
        std::vector<std::vector<float>> codesOf(static_cast<std::size_t>(threads));
        std::atomic<std::uint32_t> next{0};
        auto work = [&](int t) {
            auto& quads = quadsOf[static_cast<std::size_t>(t)];
            auto& codes = codesOf[static_cast<std::size_t>(t)];
            std::vector<Vec3> dir;
            for (;;) {
                const std::uint32_t c0 = next.fetch_add(256);
                if (c0 >= cells || cancelled()) return;
                const std::uint32_t c1 = std::min(cells, c0 + 256);
                for (std::uint32_t cell = c0; cell < c1; ++cell) {
                    const Vec3 centre = cellCentre(cell, side);
                    const auto near = ix.brightest(centre, band.hi / 2 + cellRadius, 14);
                    if (near.size() < 4) continue;
                    dir.resize(near.size());
                    for (std::size_t k = 0; k < near.size(); ++k) dir[k] = ix.star(near[k]);
                    int made = 0;
                    for (std::size_t i = 0; i < near.size() && made < how.quadsPerCell; ++i)
                        for (std::size_t j = i + 1; j < near.size() && made < how.quadsPerCell; ++j) {
                            const double ab = angleBetween(dir[i], dir[j]);
                            if (ab < band.lo || ab > band.hi) continue;
                            const Vec3 mid{(dir[i].x + dir[j].x) / 2, (dir[i].y + dir[j].y) / 2, (dir[i].z + dir[j].z) / 2};
                            const double ml = std::sqrt(mid.x * mid.x + mid.y * mid.y + mid.z * mid.z);
                            const Vec3 m{mid.x / ml, mid.y / ml, mid.z / ml};
                            if (cellOf(m, side) != cell) continue;   // its middle is another cell's: that one makes it
                            double x[4], y[4];
                            project(m, dir[i], x[0], y[0]);
                            project(m, dir[j], x[1], y[1]);
                            const double r2 = ((x[1] - x[0]) * (x[1] - x[0]) + (y[1] - y[0]) * (y[1] - y[0])) / 4 * 0.98;
                            std::size_t pick[2];
                            int got = 0;
                            for (std::size_t k = 0; k < near.size() && got < 2; ++k) {
                                if (k == i || k == j) continue;
                                double px, py;
                                if (!project(m, dir[k], px, py) || px * px + py * py >= r2) continue;
                                x[2 + got] = px, y[2 + got] = py;
                                pick[got++] = k;
                            }
                            if (got < 2) continue;
                            auto code = quadCode(x, y);
                            std::array<std::uint32_t, 4> stars{near[i], near[j], near[pick[0]], near[pick[1]]};
                            canonical(code, stars);
                            quads.push_back(stars);
                            codes.insert(codes.end(), code.begin(), code.end());
                            ++made;
                        }
                }
                const auto d = done.fetch_add(c1 - c0) + (c1 - c0);
                if (progress && t == 0) progress(static_cast<double>(d) / totalCells);
            }
        };
        std::vector<std::thread> pool;
        for (int t = 1; t < threads; ++t) pool.emplace_back(work, t);
        work(0);
        for (auto& th : pool) th.join();
        if (cancelled()) return {};
        std::vector<std::array<std::uint32_t, 4>> quads;
        std::vector<float> codes;
        for (int t = 0; t < threads; ++t) {
            quads.insert(quads.end(), quadsOf[static_cast<std::size_t>(t)].begin(), quadsOf[static_cast<std::size_t>(t)].end());
            codes.insert(codes.end(), codesOf[static_cast<std::size_t>(t)].begin(), codesOf[static_cast<std::size_t>(t)].end());
        }
        const auto order = band.codes.build(codes);
        band.quads.resize(quads.size());
        for (std::size_t k = 0; k < quads.size(); ++k) band.quads[k] = quads[order[k]];
        ix.bands_.push_back(std::move(band));
    }
    if (cancelled()) return {};
    if (progress) progress(1.0);
    return ix;
}

bool SolveIndex::save(const std::filesystem::path& file, std::string* error) const {
    std::ofstream f(file, std::ios::binary | std::ios::trunc);
    if (!f) {
        if (error) *error = "can't write " + file.string();
        return false;
    }
    f.write(kMagic, sizeof kMagic);
    putVector(f, mags_);
    put(f, static_cast<std::uint32_t>(layers_.size()));
    for (const auto& l : layers_) {
        put(f, l.first);
        putVector(f, l.tree.points());
        putVector(f, l.tree.splits());
        putVector(f, l.tree.splitDims());
    }
    put(f, static_cast<std::uint32_t>(bands_.size()));
    for (const auto& b : bands_) {
        put(f, b.lo);
        put(f, b.hi);
        putVector(f, b.codes.points());
        putVector(f, b.codes.splits());
        putVector(f, b.codes.splitDims());
        putVector(f, b.quads);
    }
    f.flush();
    if (!f) {
        if (error) *error = "couldn't write all of " + file.string() + " (is the disk full?)";
        return false;
    }
    return true;
}

std::optional<SolveIndex> SolveIndex::load(const std::filesystem::path& file, std::string* error) {
    auto fail = [&](const std::string& why) -> std::optional<SolveIndex> {
        if (error) *error = why;
        return std::nullopt;
    };
    std::ifstream f(file, std::ios::binary);
    if (!f) return fail("can't open " + file.string());
    char magic[sizeof kMagic];
    if (!f.read(magic, sizeof magic) || std::memcmp(magic, kMagic, sizeof magic) != 0) return fail(file.string() + " isn't a plate-solving index of this version");
    SolveIndex ix;
    constexpr std::uint64_t kMost = std::uint64_t{1} << 32;
    std::uint32_t layers = 0, bands = 0;
    if (!getVector(f, ix.mags_, kMost) || !get(f, layers) || layers > 64) return fail(file.string() + " is cut short");
    for (std::uint32_t k = 0; k < layers; ++k) {
        Layer l;
        if (!get(f, l.first) || !getVector(f, l.tree.points(), kMost) || !getVector(f, l.tree.splits(), kMost) ||
            !getVector(f, l.tree.splitDims(), kMost) || !l.tree.adopt())
            return fail(file.string() + " is cut short");
        ix.layers_.push_back(std::move(l));
    }
    if (!get(f, bands) || bands > 64) return fail(file.string() + " is cut short");
    for (std::uint32_t k = 0; k < bands; ++k) {
        Band b;
        if (!get(f, b.lo) || !get(f, b.hi) || !getVector(f, b.codes.points(), kMost) || !getVector(f, b.codes.splits(), kMost) ||
            !getVector(f, b.codes.splitDims(), kMost) || !b.codes.adopt() || !getVector(f, b.quads, kMost) || b.quads.size() != b.codes.size())
            return fail(file.string() + " is cut short");
        ix.bands_.push_back(std::move(b));
    }
    std::size_t stars = 0;
    for (const auto& l : ix.layers_) {
        if (l.first != stars) return fail(file.string() + " doesn't hold together");
        stars += l.tree.size();
    }
    if (stars != ix.mags_.size()) return fail(file.string() + " doesn't hold together");
    for (const auto& b : ix.bands_)
        for (const auto& q : b.quads)
            for (auto s : q)
                if (s >= stars) return fail(file.string() + " doesn't hold together");
    return ix;
}

}  // namespace slopcap::analysis
