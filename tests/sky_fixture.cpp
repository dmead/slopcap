#include "sky_fixture.hpp"

#include "io/ser.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <string>

namespace slopcap::test {

namespace {
constexpr double kPi = 3.14159265358979323846;
}

MadeUpSky madeUpSky(std::size_t n, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> u(0, 1);
    MadeUpSky c;
    for (std::size_t i = 0; i < n; ++i) {
        c.ra.push_back(360 * u(rng));
        c.dec.push_back(std::asin(2 * u(rng) - 1) * 180 / kPi);
        // N(<m) ∝ 10^(0.4 m): m = 11 + 2.5 log10(u)
        c.mag.push_back(static_cast<float>(std::max(3.0, 11 + 2.5 * std::log10(std::max(u(rng), 1e-6)))));
    }
    return c;
}

void writeCatalogueFits(const std::filesystem::path& file, const MadeUpSky& sky) {
    std::string out;
    auto block = [&](const std::vector<std::string>& cards) {
        std::string b;
        for (const auto& c : cards) b += (c + std::string(80, ' ')).substr(0, 80);
        b += std::string(80, ' ').replace(0, 3, "END");
        b.resize((b.size() + 2879) / 2880 * 2880, ' ');
        out += b;
    };
    auto card = [](const char* key, const std::string& value) {
        std::string k = std::string(key) + std::string(8, ' ');
        return k.substr(0, 8) + "= " + value;
    };
    block({card("SIMPLE", "T"), card("BITPIX", "8"), card("NAXIS", "0"), card("EXTEND", "T")});
    block({card("XTENSION", "'BINTABLE'"), card("BITPIX", "8"), card("NAXIS", "2"), card("NAXIS1", "32"),
           card("NAXIS2", std::to_string(sky.ra.size())), card("PCOUNT", "0"), card("GCOUNT", "1"), card("TFIELDS", "6"),
           card("TTYPE1", "'RA'"), card("TFORM1", "'1D'"), card("TTYPE2", "'DEC'"), card("TFORM2", "'1D'"), card("TTYPE3", "'MAG_BT'"),
           card("TFORM3", "'1E'"), card("TTYPE4", "'MAG_VT'"), card("TFORM4", "'1E'"), card("TTYPE5", "'MAG_HP'"), card("TFORM5", "'1E'"),
           card("TTYPE6", "'MAG'"), card("TFORM6", "'1E'")});
    auto be = [&](auto v) {
        char b[sizeof v];
        std::memcpy(b, &v, sizeof v);
        for (std::size_t i = sizeof v; i-- > 0;) out += b[i];
    };
    for (std::size_t i = 0; i < sky.ra.size(); ++i) {
        be(sky.ra[i]), be(sky.dec[i]);
        for (int k = 0; k < 4; ++k) be(sky.mag[i]);
    }
    out.resize((out.size() + 2879) / 2880 * 2880, '\0');
    std::ofstream(file, std::ios::binary).write(out.data(), static_cast<std::streamsize>(out.size()));
}

MadeUpSky madeUpPatch(double raDeg, double decDeg, double radiusDeg, std::size_t n, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> u(0, 1);
    MadeUpSky c;
    const analysis::Vec3 centre = analysis::unitVector(raDeg, decDeg);
    const double r = radiusDeg * kPi / 180;
    while (c.ra.size() < n) {
        // evenly over the cap: on the tangent plane, out to the radius (close enough for a degree or two)
        const double x = (2 * u(rng) - 1) * std::tan(r), y = (2 * u(rng) - 1) * std::tan(r);
        if (x * x + y * y > std::tan(r) * std::tan(r)) continue;
        double ra = 0, dec = 0;
        analysis::raDecDegrees(analysis::deproject(centre, x, y), ra, dec);
        c.ra.push_back(ra), c.dec.push_back(dec);
        c.mag.push_back(static_cast<float>(std::max(6.0, 15 + 2.5 * std::log10(std::max(u(rng), 1e-6)))));
    }
    return c;
}

void writeAstrometryIndex(const std::filesystem::path& file, const MadeUpSky& sky, double raDeg, double decDeg, double radiusDeg,
                          double loArcmin, double hiArcmin, int part) {
    const analysis::Vec3 centre = analysis::unitVector(raDeg, decDeg);
    std::vector<std::size_t> in;
    for (std::size_t i = 0; i < sky.ra.size(); ++i)
        if (analysis::angleBetween(analysis::unitVector(sky.ra[i], sky.dec[i]), centre) <= radiusDeg * kPi / 180) in.push_back(i);
    std::sort(in.begin(), in.end(), [&](std::size_t a, std::size_t b) { return sky.mag[a] < sky.mag[b]; });
    std::vector<analysis::Vec3> d(in.size());
    for (std::size_t k = 0; k < in.size(); ++k) d[k] = analysis::unitVector(sky.ra[in[k]], sky.dec[in[k]]);
    // quads: each of the brightest stars with the brightest one at the right distance, and the two brightest in the
    // circle on them
    const double lo = loArcmin / 60 * kPi / 180, hi = hiArcmin / 60 * kPi / 180;
    std::vector<std::array<std::uint32_t, 4>> quads;
    const std::size_t heads = std::min<std::size_t>(in.size(), 1500);
    for (std::size_t a = 0; a < heads; ++a)
        for (std::size_t b = 0; b < in.size(); ++b) {
            const double ab = analysis::angleBetween(d[a], d[b]);
            if (b == a || ab < lo || ab > hi) continue;
            const analysis::Vec3 m0{(d[a].x + d[b].x) / 2, (d[a].y + d[b].y) / 2, (d[a].z + d[b].z) / 2};
            const double ml = std::sqrt(m0.x * m0.x + m0.y * m0.y + m0.z * m0.z);
            const analysis::Vec3 m{m0.x / ml, m0.y / ml, m0.z / ml};
            double ax, ay, bx, by;
            analysis::project(m, d[a], ax, ay);
            analysis::project(m, d[b], bx, by);
            const double r2 = ((bx - ax) * (bx - ax) + (by - ay) * (by - ay)) / 4 * 0.98;
            std::vector<std::uint32_t> cd;
            for (std::size_t k = 0; k < in.size() && cd.size() < 2; ++k) {
                if (k == a || k == b) continue;
                double x, y;
                if (analysis::project(m, d[k], x, y) && x * x + y * y < r2) cd.push_back(static_cast<std::uint32_t>(k));
            }
            if (cd.size() == 2) quads.push_back({static_cast<std::uint32_t>(a), static_cast<std::uint32_t>(b), cd[0], cd[1]});
            break;
        }
    // the file
    std::string out;
    auto block = [&](const std::vector<std::string>& cards) {
        std::string b;
        for (const auto& c : cards) b += (c + std::string(80, ' ')).substr(0, 80);
        b += std::string(80, ' ').replace(0, 3, "END");
        b.resize((b.size() + 2879) / 2880 * 2880, ' ');
        out += b;
    };
    auto card = [](const char* key, const std::string& value) { return (std::string(key) + std::string(8, ' ')).substr(0, 8) + "= " + value; };
    auto pad = [&] { out.resize((out.size() + 2879) / 2880 * 2880, '\0'); };
    auto table = [&](const char* name, std::size_t rowBytes, std::size_t rows, const char* form, std::vector<std::string> extra = {}) {
        std::vector<std::string> cards{card("XTENSION", "'BINTABLE'"), card("BITPIX", "8"),          card("NAXIS", "2"),
                                       card("NAXIS1", std::to_string(rowBytes)), card("NAXIS2", std::to_string(rows)),
                                       card("PCOUNT", "0"), card("GCOUNT", "1"), card("TFIELDS", "1"),
                                       card("TFORM1", std::string("'") + form + "'"), card("TTYPE1", std::string("'") + name + "'")};
        cards.insert(cards.end(), extra.begin(), extra.end());
        block(cards);
    };
    auto le = [&](auto v) {
        char b[sizeof v];
        std::memcpy(b, &v, sizeof v);
        out.append(b, sizeof v);
    };
    char num[64];
    std::snprintf(num, sizeof num, "%.12f", hi);
    const std::string su = num;
    std::snprintf(num, sizeof num, "%.12f", lo);
    block({card("SIMPLE", "T"), card("BITPIX", "8"), card("NAXIS", "0"), card("EXTEND", "T"), card("AN_FILE", "'QUAD'"), card("SCALE_U", su),
           card("SCALE_L", num), card("INDEXID", "5299"), card("HEALPIX", std::to_string(part)), card("HPNSIDE", "2"),
           card("NSTARS", std::to_string(in.size())), card("NQUADS", std::to_string(quads.size()))});
    table("quads", 16, quads.size(), "16A");
    for (const auto& q : quads)
        for (auto s : q) le(s);
    pad();
    table("kdtree_header_stars", 0, 0, "0A", {card("AN_FILE", "'SKDT'"), card("ENDIAN", "'04:03:02:01'")});
    table("kdtree_range_stars", 8, 7, "8A");
    const double scale = 4294967295.0 / 2;
    for (double v : {-1.0, -1.0, -1.0, 1.0, 1.0, 1.0, scale}) le(v);
    pad();
    table("kdtree_data_stars", 12, in.size(), "12A");
    for (const auto& v : d)
        for (double c : {v.x, v.y, v.z}) le(static_cast<std::uint32_t>(std::llround((c + 1) * scale)));   // (llround: a long is 32 bits on Windows)
    pad();
    table("sweep", 1, in.size(), "1B");
    for (std::size_t k = 0; k < in.size(); ++k) out += static_cast<char>(std::min<std::size_t>(9, k * 10 / std::max<std::size_t>(in.size(), 1)));
    pad();
    std::ofstream(file, std::ios::binary).write(out.data(), static_cast<std::streamsize>(out.size()));
}

analysis::Picture renderSky(const analysis::SolveIndex& ix, const analysis::Wcs& wcs, int w, int h, unsigned seed, int strangers) {
    analysis::Picture p;
    p.width = w, p.height = h;
    p.saturation = 65535;
    p.pixels.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0.0f);
    std::mt19937 rng(seed);
    std::normal_distribution<double> noise(0, 12);
    std::uniform_real_distribution<double> u(0, 1);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            p.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)] = static_cast<float>(1000 + 0.05 * x + 0.03 * y + noise(rng));
    auto blob = [&](double cx, double cy, double flux) {
        const double s = 1.3;
        for (int y = static_cast<int>(cy) - 8; y <= static_cast<int>(cy) + 8; ++y)
            for (int x = static_cast<int>(cx) - 8; x <= static_cast<int>(cx) + 8; ++x) {
                if (x < 0 || y < 0 || x >= w || y >= h) continue;
                const double v = flux / (2 * kPi * s * s) * std::exp(-((x - cx) * (x - cx) + (y - cy) * (y - cy)) / (2 * s * s));
                float& px = p.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)];
                px = static_cast<float>(std::min(65535.0, px + v));
            }
    };
    const double radius = std::hypot(w, h) / 2 * wcs.scale() / 3600 * kPi / 180;
    int k = 0;
    for (auto id : ix.brightest(wcs.sky(w / 2.0, h / 2.0), radius, 400)) {
        double x, y;
        if (!wcs.pixel(ix.star(id), x, y) || x < 0 || y < 0 || x >= w || y >= h) continue;
        if (++k % 20 == 0) continue;
        blob(x, y, 3e5 * std::pow(10.0, -0.4 * (ix.magnitude(id) - 6)));
    }
    for (int s = 0; s < strangers; ++s) blob(u(rng) * w, u(rng) * h, 3e5 * std::pow(10.0, -0.4 * (8 + 3 * u(rng) - 6)));
    return p;
}

void writeSkySer(const std::filesystem::path& file, const analysis::SolveIndex& ix, const analysis::Wcs& wcs, int w, int h, int frames) {
    ser::Header hd;
    hd.colorId = ser::ColorId::Mono;
    hd.width = w, hd.height = h, hd.bitDepth = 16;
    ser::Writer wr(file, hd);
    std::vector<std::byte> f(hd.frameBytes());
    for (int i = 0; i < frames; ++i) {
        const auto pic = renderSky(ix, wcs, w, h, static_cast<unsigned>(100 + i));
        for (std::size_t k = 0; k < pic.pixels.size(); ++k) {
            const auto v = static_cast<std::uint16_t>(std::clamp(pic.pixels[k], 0.0f, 65535.0f));
            f[2 * k] = static_cast<std::byte>(v & 0xff);
            f[2 * k + 1] = static_cast<std::byte>(v >> 8);
        }
        wr.writeFrame(f, 639270383770360000 + int64_t{i} * 5'000'000);   // 2 a second
    }
}

}  // namespace slopcap::test
