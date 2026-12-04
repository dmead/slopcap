// analysis/disc.hpp: a frame's levels and the target's disc, on drawn Moons of every phase.
#include "analysis/disc.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <numbers>
#include <vector>

using namespace slopcap;
using namespace slopcap::analysis;
using Catch::Approx;

namespace {

/// A Moon of radius r at (cx, cy), lit from the direction `sun` (radians), `phase` of its width lit along that
/// direction (1: full, 0.5: half, 0.15: a thin crescent), brightest at the limb; sky at `sky`. 8- or 16-bit.
std::vector<std::byte> moon(int w, int h, double cx, double cy, double r, double phase, double sun, double bright, double sky, int bits = 8) {
    std::vector<std::byte> px(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * (bits > 8 ? 2 : 1));
    const double k = 2 * phase - 1;   // the terminator: an ellipse of half-width |k| r, on the dark side for k > 0
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const double dx = x - cx, dy = y - cy;
            const double u = dx * std::cos(sun) + dy * std::sin(sun), v = -dx * std::sin(sun) + dy * std::cos(sun);   // u: toward the sun
            double level = sky;
            if (u * u + v * v < r * r) {
                const double edge = -k * std::sqrt(std::max(0.0, r * r - v * v));   // lit where u > edge
                if (u > edge) level = bright * (0.75 + 0.25 * std::hypot(dx, dy) / r);
            }
            const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
            if (bits > 8) {
                const auto v16 = static_cast<uint16_t>(std::lround(std::min(1.0, level) * 65535));
                std::memcpy(px.data() + 2 * i, &v16, 2);
            } else {
                px[i] = static_cast<std::byte>(std::lround(std::min(1.0, level) * 255));
            }
        }
    return px;
}

}  // namespace

TEST_CASE("disc: the limb's circle at every phase, wherever the light comes from", "[disc]") {
    const int w = 1408, h = 1408;
    for (double phase : {1.0, 0.8, 0.5, 0.27, 0.12})
        for (double sun : {0.0, 2.1, 4.0}) {
            CAPTURE(phase, sun);
            const auto m = measureFrame(moon(w, h, 650, 760, 510, phase, sun, 0.8, 0.05), w, h, 8, Bayer::None);
            REQUIRE(m.target);
            REQUIRE(m.disc);
            CHECK(m.cx == Approx(650).margin(5));
            CHECK(m.cy == Approx(760).margin(5));
            CHECK(m.radius == Approx(510).margin(5));
            CHECK(m.lit == Approx(phase).margin(0.06));
            CHECK(m.peak == Approx(0.8).margin(0.01));
            CHECK(m.background == Approx(0.05).margin(0.01));
            CHECK(m.clipped == 0);
            CHECK_FALSE(m.cut);
        }
}

TEST_CASE("disc: a faint crescent on a bright sky, 16-bit, and a colour camera's mosaic", "[disc]") {
    // a crescent five times fainter, the dawn sky half its brightness: still found by its own level
    auto m = measureFrame(moon(1200, 900, 500, 420, 300, 0.2, 1.0, 0.16, 0.08), 1200, 900, 8, Bayer::None);
    REQUIRE(m.disc);
    CHECK(m.cx == Approx(500).margin(5));
    CHECK(m.cy == Approx(420).margin(5));
    CHECK(m.radius == Approx(300).margin(5));
    m = measureFrame(moon(1200, 900, 500, 420, 300, 0.6, 3.0, 0.7, 0.02, 16), 1200, 900, 16, Bayer::None);
    REQUIRE(m.disc);
    CHECK(m.cx == Approx(500).margin(5));
    CHECK(m.radius == Approx(300).margin(5));
    CHECK(m.peak == Approx(0.7).margin(0.01));
    // a mosaic: every other pixel dimmer, as a red or blue site is
    auto px = moon(800, 600, 420, 280, 150, 1.0, 0, 0.8, 0.04);
    for (int y = 0; y < 600; ++y)
        for (int x = 0; x < 800; ++x)
            if ((x + y) % 2) px[static_cast<std::size_t>(y) * 800 + static_cast<std::size_t>(x)] = static_cast<std::byte>(std::to_integer<int>(px[static_cast<std::size_t>(y) * 800 + static_cast<std::size_t>(x)]) / 2);
    m = measureFrame(px, 800, 600, 8, Bayer::RGGB);
    REQUIRE(m.disc);
    CHECK(m.cx == Approx(420).margin(4));
    CHECK(m.cy == Approx(280).margin(4));
    CHECK(m.radius == Approx(150).margin(4));
}

TEST_CASE("disc: off the frame's edge, clipped, specks, and nothing there", "[disc]") {
    // a third of the Moon outside the frame: the centre is still the Moon's, from the limb that is in view
    auto m = measureFrame(moon(1000, 800, 880, 300, 320, 1.0, 0, 0.7, 0.03), 1000, 800, 8, Bayer::None);
    REQUIRE(m.disc);
    CHECK(m.cut);
    CHECK(m.cx == Approx(880).margin(6));
    CHECK(m.cy == Approx(300).margin(6));
    CHECK(m.radius == Approx(320).margin(6));
    CHECK(m.x1 >= 990);
    // the centre itself outside
    m = measureFrame(moon(1000, 800, -60, 400, 320, 1.0, 0, 0.7, 0.03), 1000, 800, 8, Bayer::None);
    REQUIRE(m.disc);
    CHECK(m.cx == Approx(-60).margin(8));
    CHECK(m.radius == Approx(320).margin(8));

    // overexposed: said, and the peak is full scale
    m = measureFrame(moon(800, 600, 400, 300, 200, 1.0, 0, 1.4, 0.05), 800, 600, 8, Bayer::None);
    CHECK(m.peak == Approx(1.0));
    CHECK(m.clipped > 0.1);
    CHECK(m.disc);

    // hot pixels are the maximum, not the peak, and not a target
    auto px = moon(800, 600, 400, 300, 150, 1.0, 0, 0.5, 0.04);
    for (std::size_t i : {std::size_t{5} * 800 + 7, std::size_t{500} * 800 + 700, std::size_t{20} * 800 + 600}) px[i] = static_cast<std::byte>(255);
    m = measureFrame(px, 800, 600, 8, Bayer::None);
    CHECK(m.max == Approx(1.0));
    CHECK(m.peak == Approx(0.5).margin(0.01));
    CHECK(m.clipped < 0.0001);
    REQUIRE(m.disc);
    CHECK(m.cx == Approx(400).margin(4));

    // an empty sky; a frame too small; too little data
    std::vector<std::byte> sky(800 * 600, static_cast<std::byte>(12));
    m = measureFrame(sky, 800, 600, 8, Bayer::None);
    CHECK_FALSE(m.target);
    CHECK_FALSE(m.disc);
    CHECK(m.background == Approx(12 / 255.0));
    CHECK_FALSE(measureFrame(sky, 4, 4, 8, Bayer::None).target);
    CHECK(measureFrame(std::span(sky).first(100), 800, 600, 8, Bayer::None).width == 800);
    CHECK(measureFrame(std::span(sky).first(100), 800, 600, 8, Bayer::None).peak == 0);
    // something lit with no limb in view (the Moon filling the frame): a target, no disc
    std::vector<std::byte> all(800 * 600, static_cast<std::byte>(150));
    for (int y = 0; y < 300; ++y)
        for (int x = 0; x < 800; ++x) all[static_cast<std::size_t>(y) * 800 + static_cast<std::size_t>(x)] = static_cast<std::byte>(10);
    m = measureFrame(all, 800, 600, 8, Bayer::None);
    CHECK(m.target);
    CHECK_FALSE(m.disc);
}
