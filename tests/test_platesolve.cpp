// Plate solving: the FITS table reader, quad codes, the k-d tree, finding stars in a picture, the index (built, saved
// and read back) and solving pictures made from it: at known places, angles and scales, mirrored or not, blind or
// told roughly where, at the pole and across RA 0; and a picture of stars that aren't in the catalogue, which must
// not solve.
//
// The catalogue here is made up (stars strewn at random over the sky, more of them faint than bright, as the real sky
// has): no real star data is part of SlopCap (analysis/solve_index.hpp). With SLOPCAP_TYCHO2 set to the path of
// astrometry.net's tycho2-cut.fits, one test builds the real index and solves a picture made from it.
#include "analysis/platesolve.hpp"
#include "analysis/solve_index.hpp"
#include "analysis/star_detect.hpp"
#include "io/fits_table.hpp"
#include "sky_fixture.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <random>
#include <tuple>

using namespace slopcap;
using namespace slopcap::analysis;
using Catch::Approx;

namespace {

constexpr double kPi = 3.14159265358979323846;

using test::madeUpSky;
using Catalogue = test::MadeUpSky;

const Catalogue& sky() {
    static const Catalogue c = madeUpSky(400'000, 7);
    return c;
}

const SolveIndex& skyIndex() {
    static const SolveIndex ix = [] {
        SolveIndexOptions how;
        how.smallestQuad = 40;   // fields of a degree and more: the made-up sky has ten stars a square degree
        how.bandCount = 7;
        return SolveIndex::build(sky().ra, sky().dec, sky().mag, how);
    }();
    return ix;
}

Picture render(const SolveIndex& ix, const Wcs& wcs, int w, int h, unsigned seed, int strangers = 8) {
    return test::renderSky(ix, wcs, w, h, seed, strangers);
}


double arcsecBetween(const Vec3& a, const Vec3& b) { return angleBetween(a, b) * 180 / kPi * 3600; }

}  // namespace

TEST_CASE("FITS: a binary table's columns, by name", "[platesolve]") {
    // a file made here: an empty first part, then a table of two rows of RA (D), DEC (D) and MAG (E)
    std::vector<std::byte> file;
    auto block = [&](const std::vector<std::string>& cards) {
        std::string b;
        for (const auto& c : cards) b += (c + std::string(80, ' ')).substr(0, 80);
        b += std::string(80, ' ').replace(0, 3, "END");
        b.resize((b.size() + 2879) / 2880 * 2880, ' ');
        for (char ch : b) file.push_back(static_cast<std::byte>(ch));
    };
    block({"SIMPLE  =                    T", "BITPIX  =                    8", "NAXIS   =                    0"});
    block({"XTENSION= 'BINTABLE'", "BITPIX  =                    8", "NAXIS   =                    2", "NAXIS1  =                   20",
           "NAXIS2  =                    2", "PCOUNT  =                    0", "TFIELDS =                    3", "TTYPE1  = 'RA      '",
           "TFORM1  = '1D      '", "TTYPE2  = 'DEC     '", "TFORM2  = '1D      '", "TTYPE3  = 'MAG     '", "TFORM3  = '1E      ' / mag",
           "EXTNAME = 'stars'"});
    auto be = [&](auto v) {
        std::byte b[sizeof v];
        std::memcpy(b, &v, sizeof v);
        for (std::size_t i = sizeof v; i-- > 0;) file.push_back(b[i]);
    };
    be(83.8221), be(-5.3911), be(4.5f);
    be(279.2347), be(38.7837), be(0.03f);
    file.resize((file.size() + 2879) / 2880 * 2880, std::byte{0});

    std::string err;
    const auto t = fits::readTable(file, {}, &err);
    REQUIRE(t);
    CHECK(err.empty());
    CHECK(t->rows == 2);
    const auto* ra = t->column("ra");
    const auto* mag = t->column("MAG");
    REQUIRE(ra);
    REQUIRE(mag);
    CHECK(t->value(*ra, 1) == Approx(279.2347));
    CHECK(t->doubles(*t->column("DEC"))[0] == Approx(-5.3911));
    CHECK(t->floats(*mag)[1] == Approx(0.03f));
    CHECK(fits::readTable(file, "stars"));
    CHECK_FALSE(fits::readTable(file, "quads", &err));
    CHECK(err.find("quads") != std::string::npos);
    std::vector<std::byte> notFits(3000, std::byte{'x'});
    CHECK_FALSE(fits::readTable(notFits, {}, &err));
}

TEST_CASE("Quad codes don't change when the quad is moved, turned or scaled", "[platesolve]") {
    const double x[4] = {0, 10, 4, 7}, y[4] = {0, 9, 6, 3};
    const auto code = quadCode(x, y);
    for (double angle : {0.3, 2.0, -1.2})
        for (double scale : {0.01, 3.0}) {
            double X[4], Y[4];
            for (int k = 0; k < 4; ++k) {
                X[k] = 100 + scale * (x[k] * std::cos(angle) - y[k] * std::sin(angle));
                Y[k] = -50 + scale * (x[k] * std::sin(angle) + y[k] * std::cos(angle));
            }
            const auto c = quadCode(X, Y);
            for (int k = 0; k < 4; ++k) CHECK(c[static_cast<std::size_t>(k)] == Approx(code[static_cast<std::size_t>(k)]).margin(1e-5));
        }
    // A at (0, 0) and B at (1, 1): a point on A-B's middle is (0.5, 0.5)
    const double mx[4] = {0, 10, 5, 2}, my[4] = {0, 0, 0, 0};
    const auto m = quadCode(mx, my);
    CHECK(m[0] == Approx(0.5));
    CHECK(m[1] == Approx(0.5));
}

TEST_CASE("The k-d tree finds every point within a distance, and no other", "[platesolve]") {
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> u(-1, 1);
    std::vector<float> pts(4 * 5000);
    for (float& p : pts) p = u(rng);
    KdTree<4> tree;
    const auto order = tree.build(pts);
    REQUIRE(order.size() == 5000);
    for (int q = 0; q < 50; ++q) {
        const float at[4] = {u(rng), u(rng), u(rng), u(rng)};
        std::vector<std::uint32_t> got, want;
        tree.within(at, 0.3f, [&](std::size_t i) { got.push_back(order[i]); });
        for (std::uint32_t i = 0; i < 5000; ++i) {
            float d2 = 0;
            for (int d = 0; d < 4; ++d) d2 += (pts[i * 4 + static_cast<unsigned>(d)] - at[d]) * (pts[i * 4 + static_cast<unsigned>(d)] - at[d]);
            if (d2 <= 0.09f) want.push_back(i);
        }
        std::sort(got.begin(), got.end());
        CHECK(got == want);
    }
}

TEST_CASE("Stars are found where they are, a hot pixel isn't one, and a clipped star says so", "[platesolve]") {
    Picture p;
    p.width = 400, p.height = 300, p.saturation = 4095;
    p.pixels.assign(400 * 300, 0.0f);
    std::mt19937 rng(11);
    std::normal_distribution<double> noise(0, 5);
    for (int y = 0; y < 300; ++y)
        for (int x = 0; x < 400; ++x) p.pixels[static_cast<std::size_t>(y * 400 + x)] = static_cast<float>(200 + 0.2 * x + noise(rng));
    struct Truth {
        double x, y, flux;
    };
    const std::vector<Truth> truth = {{100.3, 80.7, 20000}, {250.62, 150.15, 8000}, {320.5, 240.25, 3000}, {50.9, 200.4, 1500}};
    for (const auto& t : truth)
        for (int y = 0; y < 300; ++y)
            for (int x = 0; x < 400; ++x) {
                const double s = 1.5, v = t.flux / (2 * kPi * s * s) * std::exp(-((x - t.x) * (x - t.x) + (y - t.y) * (y - t.y)) / (2 * s * s));
                float& px = p.pixels[static_cast<std::size_t>(y * 400 + x)];
                px = static_cast<float>(std::min(4095.0, px + v));
            }
    p.pixels[150 * 400 + 30] += 3000;   // a hot pixel
    // a star bright enough to clip
    for (int y = 20; y < 40; ++y)
        for (int x = 360; x < 380; ++x) {
            const double v = 200000 / (2 * kPi * 4) * std::exp(-((x - 370.0) * (x - 370.0) + (y - 30.0) * (y - 30.0)) / 8);
            float& px = p.pixels[static_cast<std::size_t>(y * 400 + x)];
            px = static_cast<float>(std::min(4095.0, px + v));
        }
    const auto found = findStars(p);
    CHECK(found.noise == Approx(5).epsilon(0.2));
    REQUIRE(found.stars.size() == 5);
    CHECK(found.stars[0].saturated);
    for (const auto& t : truth) {
        const FoundStar* near = nullptr;
        for (const auto& s : found.stars)
            if (std::hypot(s.x - t.x, s.y - t.y) < 1) near = &s;
        REQUIRE(near);
        INFO("a star at " << t.x << ", " << t.y << " found at " << near->x << ", " << near->y);
        CHECK(std::hypot(near->x - t.x, near->y - t.y) < 0.12);
        CHECK_FALSE(near->saturated);
    }
    for (const auto& s : found.stars) CHECK(std::hypot(s.x - 30, s.y - 150) > 2);

    // a colour camera's frame: each 2 × 2 cell summed, the places in the frame's own pixels
    std::vector<std::byte> raw(400 * 300 * 2);
    for (int y = 0; y < 300; ++y)
        for (int x = 0; x < 400; ++x) {
            const double v = 300 + 30000 / (2 * kPi * 4) * std::exp(-((x - 201.0) * (x - 201.0) + (y - 99.5) * (y - 99.5)) / 8);
            const auto s = static_cast<std::uint16_t>(v + noise(rng));
            raw[static_cast<std::size_t>(2 * (y * 400 + x))] = static_cast<std::byte>(s & 0xff);
            raw[static_cast<std::size_t>(2 * (y * 400 + x) + 1)] = static_cast<std::byte>(s >> 8);
        }
    const Picture binned = pictureOf(raw, 400, 300, 16, true);
    CHECK(binned.width == 200);
    CHECK(binned.binned == 2);
    const auto f2 = findStars(binned);
    REQUIRE(f2.stars.size() == 1);
    CHECK(f2.stars[0].x == Approx(201).margin(0.2));
    CHECK(f2.stars[0].y == Approx(99.5).margin(0.2));
}

TEST_CASE("The index: built from a catalogue, saved and read back the same", "[platesolve]") {
    const SolveIndex& ix = skyIndex();
    REQUIRE(ix.stars() == 400'000);
    CHECK(ix.bands().size() == 7);
    CHECK(ix.quads() > 50'000);
    for (const auto& b : ix.bands()) CHECK(b.quads.size() == b.codes.size());
    // the brightest stars near a place: brightest first, all within the distance
    const Vec3 c = unitVector(120, 30);
    const auto near = ix.brightest(c, 3 * kPi / 180, 25);
    REQUIRE(near.size() == 25);
    for (std::size_t k = 1; k < near.size(); ++k) CHECK(ix.magnitude(near[k - 1]) <= ix.magnitude(near[k]));
    for (auto id : near) CHECK(angleBetween(ix.star(id), c) <= 3 * kPi / 180 + 1e-6);

    const auto file = std::filesystem::temp_directory_path() / "slopcap-test-index.bin";
    std::string err;
    REQUIRE(ix.save(file, &err));
    const auto back = SolveIndex::load(file, &err);
    REQUIRE(back);
    CHECK(back->stars() == ix.stars());
    CHECK(back->quads() == ix.quads());
    CHECK(arcsecBetween(back->star(1234), ix.star(1234)) == 0);
    // cut short: read as broken, not as an index
    std::filesystem::resize_file(file, std::filesystem::file_size(file) / 2);
    CHECK_FALSE(SolveIndex::load(file, &err));
    CHECK_FALSE(err.empty());
    std::filesystem::remove(file);
}

TEST_CASE("Pictures are solved: where, the scale, the angle, mirrored or not", "[platesolve]") {
    const SolveIndex& ix = skyIndex();
    struct Case {
        double ra, dec, scale, angle;
        bool mirrored, told;
        const char* what;
    };
    const Case cases[] = {
        {83.8, -5.4, 9.0, 12.0, false, false, "blind"},
        {210.2, 54.3, 7.5, 251.0, true, false, "blind, mirrored"},
        {359.95, 0.2, 10.0, 90.0, false, true, "across RA 0, told where"},
        {17.0, 88.9, 8.0, 300.0, true, true, "at the pole, mirrored, told where"},
        {300.0, -60.0, 14.0, 45.0, false, true, "told where"},
    };
    int seed = 1;
    for (const auto& c : cases) {
        const int w = 1280, h = 960;
        const Wcs truth = Wcs::make(unitVector(c.ra, c.dec), w / 2.0, h / 2.0, c.scale, c.angle, c.mirrored);
        const Picture pic = render(ix, truth, w, h, static_cast<unsigned>(seed++));
        const auto found = findStars(pic);
        SolveRequest req;
        req.width = w, req.height = h;
        if (c.told) {
            req.near = unitVector(c.ra + 2, c.dec - 1.5);   // a mount a few degrees off
            req.nearRadiusDeg = 10;
            req.scaleLow = c.scale * 0.9, req.scaleHigh = c.scale * 1.1;
        }
        const Solution s = solve(ix, found.stars, req);
        INFO(c.what << ": " << describe(s) << " (" << found.stars.size() << " stars found, " << s.quads << " quads)");
        REQUIRE(s.solved);
        CHECK(arcsecBetween(unitVector(s.raDeg, s.decDeg), unitVector(c.ra, c.dec)) < 0.5 * c.scale);
        CHECK(s.scale == Approx(c.scale).epsilon(0.002));
        CHECK(std::abs(std::remainder(s.angle - c.angle, 360.0)) < 0.05);
        CHECK(s.mirrored == c.mirrored);
        CHECK(s.matched >= 15);
        CHECK(s.rmsArcsec < 0.3 * c.scale);
        // the solution's pixels and the sky agree with the truth's across the picture
        for (const auto& [x, y] : {std::pair{0.0, 0.0}, std::pair{1279.0, 959.0}, std::pair{100.0, 900.0}})
            CHECK(arcsecBetween(s.wcs.sky(x, y), truth.sky(x, y)) < 0.5 * c.scale);
        if (c.told) CHECK(s.seconds < 2);
    }
}

TEST_CASE("A picture of stars that aren't in the catalogue isn't solved", "[platesolve]") {
    const SolveIndex& ix = skyIndex();
    // a picture of a different made-up sky
    static const SolveIndex other = [] {
        const Catalogue c = madeUpSky(400'000, 99);
        SolveIndexOptions how;
        how.smallestQuad = 40, how.bandCount = 1;
        return SolveIndex::build(c.ra, c.dec, c.mag, how);
    }();
    const Picture pic = render(other, Wcs::make(unitVector(40, 20), 640, 480, 9, 30, false), 1280, 960, 5);
    SolveRequest req;
    req.width = 1280, req.height = 960;
    req.most = 25;
    req.limit = std::chrono::seconds(20);
    const Solution s = solve(ix, findStars(pic).stars, req);
    INFO(s.why << ", " << s.quads << " quads in " << s.seconds << " s");
    CHECK_FALSE(s.solved);
    CHECK(s.why.find("no match") != std::string::npos);

    // and too few stars to try
    const std::vector<FoundStar> three(3);
    CHECK(solve(ix, three, req).why.find("four at least") != std::string::npos);
    CHECK(solve(SolveIndex{}, three, req).why.find("download") != std::string::npos);
}

namespace {
/// The real index, built once from SLOPCAP_TYCHO2 (nullptr without it).
const SolveIndex* tychoIndex() {
    static const std::unique_ptr<SolveIndex> ix = []() -> std::unique_ptr<SolveIndex> {
        const char* path = std::getenv("SLOPCAP_TYCHO2");
        if (!path || !*path) return nullptr;
        std::string err;
        const auto t0 = std::chrono::steady_clock::now();
        const auto table = fits::readTable(std::filesystem::path(path), {}, &err);
        if (!table) return nullptr;
        const auto ra = table->doubles(*table->column("RA")), dec = table->doubles(*table->column("DEC"));
        const auto mag = table->floats(*table->column("MAG"));
        const auto t1 = std::chrono::steady_clock::now();
        auto built = std::make_unique<SolveIndex>(SolveIndex::build(ra, dec, mag));
        const auto t2 = std::chrono::steady_clock::now();
        WARN("Tycho-2: read " << ra.size() << " stars in " << std::chrono::duration<double>(t1 - t0).count() << " s; index of "
                              << built->quads() << " quads, " << built->bytes() / 1'000'000 << " MB, in "
                              << std::chrono::duration<double>(t2 - t1).count() << " s");
        return built;
    }();
    return ix.get();
}
}  // namespace

TEST_CASE("Tycho-2: the real index, and a picture made from it solved", "[platesolve][tycho2]") {
    const SolveIndex* ix = tychoIndex();
    if (!ix) SKIP("SLOPCAP_TYCHO2 isn't set (the path of astrometry.net's tycho2-cut.fits)");
    for (const auto& [r, d, scale, mirrored] : {std::tuple{83.82, -5.39, 3.8, false}, std::tuple{279.23, 38.78, 2.0, true}, std::tuple{10.68, 41.27, 6.5, false}}) {
        const Wcs truth = Wcs::make(unitVector(r, d), 640, 480, scale, 33, mirrored);
        const Picture pic = render(*ix, truth, 1280, 960, 3);
        SolveRequest req;
        req.width = 1280, req.height = 960;
        const Solution blind = solve(*ix, findStars(pic).stars, req);
        req.near = unitVector(r + 1, d + 1);
        req.scaleLow = scale * 0.9, req.scaleHigh = scale * 1.1;
        const Solution told = solve(*ix, findStars(pic).stars, req);
        WARN("blind: " << describe(blind) << " (" << blind.quads << " quads); told: " << describe(told));
        CHECK(blind.solved);
        CHECK(told.solved);
        CHECK(arcsecBetween(unitVector(told.raDeg, told.decDeg), unitVector(r, d)) < scale);
    }
}

// Real pictures (SLOPCAP_SOLVE_FRAMES: a folder of FITS frames as N.I.N.A. saves them, which say where the mount
// pointed and the focal length and pixel size): each solved blind and told, against what its header says.
TEST_CASE("Tycho-2: real frames solved", "[platesolve][tycho2]") {
    const SolveIndex* ix = tychoIndex();
    const char* dir = std::getenv("SLOPCAP_SOLVE_FRAMES");
    if (!ix || !dir || !*dir) SKIP("SLOPCAP_TYCHO2 and SLOPCAP_SOLVE_FRAMES aren't both set");
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        if (e.path().extension() != ".fits" && e.path().extension() != ".fit") continue;
        std::string err;
        const auto t0 = std::chrono::steady_clock::now();
        const auto im = fits::readImage(e.path(), &err);
        REQUIRE(im);
        Picture pic;
        pic.width = im->width, pic.height = im->height, pic.pixels = im->pixels, pic.saturation = 65535;
        const auto t1 = std::chrono::steady_clock::now();
        const auto found = findStars(pic);
        const auto t2 = std::chrono::steady_clock::now();
        const double scale = 206.265 * im->number("XPIXSZ").value_or(0) * im->number("XBINNING").value_or(1) / im->number("FOCALLEN").value_or(1);
        const double ra = im->number("RA").value_or(0), dec = im->number("DEC").value_or(0);
        SolveRequest req;
        req.width = im->width, req.height = im->height;
        const Solution blind = solve(*ix, found.stars, req);
        req.near = unitVector(ra, dec), req.nearRadiusDeg = 5;
        req.scaleLow = scale * 0.9, req.scaleHigh = scale * 1.1;
        const Solution told = solve(*ix, found.stars, req);
        const double off = arcsecBetween(unitVector(told.raDeg, told.decDeg), unitVector(ra, dec)) / 60;
        WARN(e.path().filename().string() << ": " << im->width << " x " << im->height << ", read in "
             << std::chrono::duration<double>(t1 - t0).count() << " s, " << found.stars.size() << " stars found in "
             << std::chrono::duration<double>(t2 - t1).count() * 1000 << " ms\n  blind: " << describe(blind) << " (" << blind.quads
             << " quads)\n  told:  " << describe(told) << "; " << off << "' from the mount, scale " << told.scale / scale << " of the header's");
        CHECK(blind.solved);
        CHECK(told.solved);
        if (told.solved) {
            CHECK(off < 15);
            CHECK(told.scale == Approx(scale).epsilon(0.06));   // (a header's focal length is the scope's nominal one: a reducer or the focus moves it by a few per cent)
        }
    }
}

// Narrow fields: astrometry.net's Gaia index files (SLOPCAP_GAIA_TILES: a folder of index-52xx-yy.fits) and frames
// taken through a long-focus telescope (SLOPCAP_SOLVE_FRAMES_SCT), each solved told where and knowing nothing.
TEST_CASE("Gaia tiles: frames through a long-focus telescope solved", "[platesolve][gaia]") {
    const char* tiles = std::getenv("SLOPCAP_GAIA_TILES");
    const char* dir = std::getenv("SLOPCAP_SOLVE_FRAMES_SCT");
    if (!tiles || !*tiles || !dir || !*dir) SKIP("SLOPCAP_GAIA_TILES and SLOPCAP_SOLVE_FRAMES_SCT aren't both set");
    std::vector<SolveIndex> indexes;
    for (const auto& e : std::filesystem::directory_iterator(tiles)) {
        if (e.path().extension() != ".fits") continue;
        std::string err;
        const auto t0 = std::chrono::steady_clock::now();
        auto ix = SolveIndex::readAstrometryNet(e.path(), &err);
        INFO(err);
        REQUIRE(ix);
        WARN(e.path().filename().string() << ": " << ix->stars() << " stars, " << ix->quads() << " quads, quads "
             << ix->bands()[0].lo * 180 / kPi * 60 << "-" << ix->bands()[0].hi * 180 / kPi * 60 << "', read in "
             << std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() << " s");
        indexes.push_back(std::move(*ix));
    }
    REQUIRE_FALSE(indexes.empty());
    std::vector<const SolveIndex*> all;
    for (const auto& ix : indexes) all.push_back(&ix);
    if (const SolveIndex* t = tychoIndex()) all.push_back(t);
    for (const auto& e : std::filesystem::directory_iterator(dir)) {
        if (e.path().extension() != ".fits") continue;
        std::string err;
        const auto im = fits::readImage(e.path(), &err);
        REQUIRE(im);
        Picture pic;
        pic.width = im->width, pic.height = im->height, pic.pixels = im->pixels, pic.saturation = 65535;
        const auto t1 = std::chrono::steady_clock::now();
        const auto found = findStars(pic);
        const auto t2 = std::chrono::steady_clock::now();
        const double scale = 206.265 * im->number("XPIXSZ").value_or(0) * im->number("XBINNING").value_or(1) / im->number("FOCALLEN").value_or(1);
        const double ra = im->number("RA").value_or(0), dec = im->number("DEC").value_or(0);
        SolveRequest req;
        req.width = im->width, req.height = im->height;
        req.near = unitVector(ra, dec), req.nearRadiusDeg = 2;
        req.scaleLow = scale * 0.9, req.scaleHigh = scale * 1.1;
        const Solution told = solve(all, found.stars, req);
        req.near.reset();
        req.scaleLow = req.scaleHigh = 0;
        req.limit = std::chrono::seconds(30);
        const Solution blind = solve(all, found.stars, req);
        const double off = arcsecBetween(unitVector(told.raDeg, told.decDeg), unitVector(ra, dec)) / 60;
        WARN(e.path().filename().string() << ": " << found.stars.size() << " stars found in "
             << std::chrono::duration<double>(t2 - t1).count() * 1000 << " ms (scale " << scale << "\"/px by the header)\n  told:  "
             << describe(told) << " (" << told.quads << " quads); " << off << "' from the mount\n  blind: " << describe(blind) << " ("
             << blind.quads << " quads)");
        CHECK(told.solved);
        CHECK(blind.solved);
        if (told.solved) {
            CHECK(off < 10);
            CHECK(told.scale == Approx(scale).epsilon(0.15));   // (headers give the nominal focal length: a reducer moves it)
            CHECK(told.rmsArcsec < 1.0);
        }
    }
}

TEST_CASE("The sky's 48 parts, numbered as astrometry.net's index files are", "[platesolve][gaia]") {
    // places well inside each part (stars sampled from astrometry.net's own index-5206-NN; each file also has a margin
    // of stars from the parts around it, so a place near an edge is in two), and the targets tried
    const struct {
        double ra, dec;
        int part;
    } places[] = {{299.9, 22.7, 12}, {328.3, 47.3, 14}, {340.0, -10.0, 17}, {23.45, -18.6, 18}, {20.0, 59.3, 1},  {70.0, 59.3, 2},
                  {45.0, 25.0, 0},   {89.9, 70.0, 3},   {157.1, 19.2, 4},  {110.3, 21.5, 5},   {224.9, -48.2, 40}, {7.0, -89.8, 32},
                  {295.0, -8.0, 30}, {90.0, -25.0, 20}, {359.7, 44.9, 14}, {135.0, 80.0, 7}};
    for (const auto& p : places) {
        CAPTURE(p.ra, p.dec);
        CHECK(astrometryNetPart(p.ra, p.dec) == p.part);
    }
}

TEST_CASE("astrometry.net's index format: a made-up file read, and a narrow picture solved with it", "[platesolve][gaia]") {
    const double ra0 = 299.9, dec0 = 22.7;
    const auto patch = test::madeUpPatch(ra0, dec0, 1.0, 3000, 5);
    const auto file = std::filesystem::temp_directory_path() / "slopcap-test-index-5299.fits";
    test::writeAstrometryIndex(file, patch, ra0, dec0, 1.0, 5.0, 8.0, astrometryNetPart(ra0, dec0));
    std::string err;
    const auto tile = SolveIndex::readAstrometryNet(file, &err);
    INFO(err);
    REQUIRE(tile);
    CHECK(tile->stars() == 3000);
    CHECK(tile->quads() > 1000);
    REQUIRE(tile->bands().size() == 1);
    CHECK(tile->bands()[0].lo * 180 / kPi * 60 == Approx(5.0));
    CHECK(tile->bands()[0].hi * 180 / kPi * 60 == Approx(8.0));
    // its stars where they were made (32-bit integers on a cube: to a few thousandths of an arcsecond)
    const auto near = tile->brightest(unitVector(ra0, dec0), 0.01, 1);
    REQUIRE(near.size() == 1);
    double best = 1e9;
    for (std::size_t i = 0; i < patch.ra.size(); ++i) best = std::min(best, arcsecBetween(tile->star(near[0]), unitVector(patch.ra[i], patch.dec[i])));
    CHECK(best < 0.01);
    // not one of astrometry.net's files: said
    CHECK_FALSE(SolveIndex::readAstrometryNet(std::filesystem::temp_directory_path() / "no-such-file.fits", &err));

    // a picture 25.6 x 19.2' at 1.2" a pixel, drawn from the same stars with their magnitudes, solved blind with the file
    SolveIndexOptions how;
    how.smallestQuad = 600, how.bandCount = 1;   // (only for its stars' brightness)
    const SolveIndex withMags = SolveIndex::build(patch.ra, patch.dec, patch.mag, how);
    const Wcs truth = Wcs::make(unitVector(ra0 + 0.1, dec0 - 0.05), 640, 480, 1.2, 75, false);
    const Picture pic = render(withMags, truth, 1280, 960, 9, 0);
    SolveRequest req;
    req.width = 1280, req.height = 960;
    const Solution s = solve(*tile, findStars(pic).stars, req);
    INFO(describe(s) << " (" << s.quads << " quads)");
    REQUIRE(s.solved);
    CHECK(arcsecBetween(unitVector(s.raDeg, s.decDeg), unitVector(ra0 + 0.1, dec0 - 0.05)) < 1);
    CHECK(s.scale == Approx(1.2).epsilon(0.002));
    CHECK(std::abs(std::remainder(s.angle - 75, 360.0)) < 0.1);
    std::filesystem::remove(file);
}
