// Guiding's logic (analysis/guide.hpp) against a mount made of numbers: the camera turned 35° on it, RA moving the star
// 0.02 px a millisecond and Dec 0.015, Dec with 400 ms of backlash; then guiding it against a drift, a periodic error
// and seeing, and the star found and followed in pictures.
#include "analysis/guide.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>

using namespace slopcap::analysis;
using Catch::Approx;

namespace {

constexpr double kPi = 3.14159265358979323846;

/// Where the star is on the camera, as pulses and time move the mount.
struct ModelMount {
    double angle = 35 * kPi / 180;
    double westRate = 0.02, northRate = 0.015;   // px per ms
    double backlashMs = 400;
    double ra = 0, dec = 0;                      // ms of pulse, net (west +, north +)
    double decSlack = 0;                         // how much of the backlash is taken up, -backlash..+backlash
    double x0 = 300, y0 = 200;

    void pulse(GuideDir d, int ms) {
        switch (d) {
            case GuideDir::West: ra += ms; break;
            case GuideDir::East: ra -= ms; break;
            case GuideDir::North:
            case GuideDir::South: {
                // the first part of a pulse the other way only takes up the slack
                const double sign = d == GuideDir::North ? 1 : -1;
                double left = ms;
                const double toTake = sign > 0 ? backlashMs - decSlack : backlashMs + decSlack;
                const double taken = std::min(left, toTake);
                decSlack += sign * taken;
                left -= taken;
                dec += sign * left;
                break;
            }
        }
    }
    /// plus whatever the sky adds: in RA and Dec, ms of pulse
    std::pair<double, double> star(double raExtra = 0, double decExtra = 0) const {
        const double w = (ra + raExtra) * westRate, n = (dec + decExtra) * northRate;
        // west along the camera's (cos a, sin a), north square to it
        return {x0 + w * std::cos(angle) - n * std::sin(angle), y0 + w * std::sin(angle) + n * std::cos(angle)};
    }
};

}  // namespace

TEST_CASE("Guiding: a calibration measures both axes, after Dec's backlash", "[guide]") {
    ModelMount m;
    GuideCalibrator cal(500, 25, 60);
    auto [x, y] = m.star();
    cal.start(x, y, 30);
    int pulses = 0;
    while (auto p = cal.next(x, y)) {
        m.pulse(p->dir, p->ms);
        std::tie(x, y) = m.star();
        ++pulses;
        REQUIRE(pulses < 400);
    }
    INFO(cal.why());
    REQUIRE(cal.done());
    const auto c = cal.result();
    CHECK(c.valid());
    CHECK(c.westRate() == Approx(0.02).epsilon(0.01));
    CHECK(c.northRate() == Approx(0.015).epsilon(0.01));
    CHECK(c.raAngle() == Approx(35).margin(0.5));
    CHECK(c.decAngle() == Approx(125).margin(0.5));
    CHECK(c.orthogonalityError() < 1);
    CHECK(c.declination == 30);
    // back about where it started (west undone exactly; north and south each took up the slack once)
    const auto [xe, ye] = m.star();
    CHECK(std::hypot(xe - m.x0, ye - m.y0) < 2);

    // RA's rate at another declination: as the cosine
    const auto at60 = c.at(60);
    CHECK(at60.westRate() == Approx(c.westRate() * std::cos(60 * kPi / 180) / std::cos(30 * kPi / 180)));
    CHECK(at60.northRate() == Approx(c.northRate()));
    // offsets along the axes, and back
    double ra = 0, dec = 0;
    REQUIRE(c.toAxes(3 * std::cos(m.angle) - 2 * std::sin(m.angle), 3 * std::sin(m.angle) + 2 * std::cos(m.angle), ra, dec));
    CHECK(ra == Approx(3).margin(0.05));
    CHECK(dec == Approx(2).margin(0.05));
}

TEST_CASE("Guiding: a mount that doesn't move fails the calibration, and says why", "[guide]") {
    GuideCalibrator cal(500, 25, 10);
    cal.start(100, 100);
    int n = 0;
    while (cal.next(100.2, 100.1)) ++n;
    CHECK(cal.failed());
    CHECK(n == 10);
    CHECK(cal.why().find("west pulses") != std::string::npos);
}

TEST_CASE("Guiding: the star held against a drift, a periodic error and seeing", "[guide]") {
    ModelMount m;
    m.backlashMs = 200;
    GuideCalibration c;
    c.westX = m.westRate * std::cos(m.angle), c.westY = m.westRate * std::sin(m.angle);
    c.northX = -m.northRate * std::sin(m.angle), c.northY = m.northRate * std::cos(m.angle);
    GuideAlgorithm g;
    GuideSettings how;
    std::mt19937 rng(4);
    std::normal_distribution<double> seeing(0, 0.25);
    const auto [lx, ly] = m.star();
    double sum2 = 0, unguided2 = 0;
    int n = 0, decSwitches = 0;
    GuideDir lastDec = GuideDir::North;
    bool decSent = false;
    for (int frame = 0; frame < 600; ++frame) {
        const double t = frame * 2.0;   // a frame every 2 s
        // the sky: RA drifts 0.4 px a minute and swings ±4 px over 8 minutes; Dec drifts north 0.2 px a minute
        const double raSky = (0.4 / 60 * t + 4 * std::sin(2 * kPi * t / 480)) / m.westRate;
        const double decSky = (0.2 / 60 * t) / m.northRate;
        auto [x, y] = m.star(raSky, decSky);
        x += seeing(rng), y += seeing(rng);
        const auto corr = g.step(x - lx, y - ly, c, how);
        if (corr.raMs) m.pulse(corr.raDir, corr.raMs);
        if (corr.decMs) {
            if (decSent && corr.decDir != lastDec) ++decSwitches;
            m.pulse(corr.decDir, corr.decMs), lastDec = corr.decDir, decSent = true;
        }
        if (frame >= 60) {   // after the first two minutes
            sum2 += (x - lx) * (x - lx) + (y - ly) * (y - ly);
            const auto [ux, uy] = ModelMount{}.star(raSky, decSky);
            unguided2 += (ux - lx) * (ux - lx) + (uy - ly) * (uy - ly);
            ++n;
        }
    }
    const double rms = std::sqrt(sum2 / n), unguided = std::sqrt(unguided2 / n);
    INFO("guided RMS " << rms << " px, unguided " << unguided << " px, Dec switched " << decSwitches << " times");
    CHECK(rms < 0.6);
    CHECK(unguided > 5);
    // Dec doesn't flap: seeing (0.25 px) beyond the minimum move (0.15) puts the star south of the lock now and then
    // for real (a south pulse sent for jitter), so a switch back is due a few times in twenty minutes, not every few frames
    CHECK(decSwitches <= 15);
}

TEST_CASE("Guiding: the guide star picked and followed in pictures", "[guide]") {
    Picture p;
    p.width = 320, p.height = 240, p.saturation = 65535;
    auto draw = [&](double sx, double sy) {
        p.pixels.assign(320 * 240, 500.0f);
        std::mt19937 rng(1);
        std::normal_distribution<double> noise(0, 6);
        for (auto& v : p.pixels) v += static_cast<float>(noise(rng));
        const std::pair<double, double> stars[] = {{sx, sy}, {sx + 60, sy - 40}, {10, 10}, {250, 200}};
        const double flux[] = {40000, 15000, 90000, 5000};
        for (int k = 0; k < 4; ++k)
            for (int y = 0; y < 240; ++y)
                for (int x = 0; x < 320; ++x) {
                    const double dx = x - stars[k].first, dy = y - stars[k].second;
                    p.pixels[static_cast<std::size_t>(y * 320 + x)] += static_cast<float>(flux[k] / (2 * kPi * 2.25) * std::exp(-(dx * dx + dy * dy) / 4.5));
                }
    };
    draw(150.3, 120.6);
    const auto found = findStars(p);
    const auto star = pickGuideStar(found, 320, 240);
    REQUIRE(star);
    // the brightest is at the edge (10, 10): passed over for the next
    CHECK(star->x == Approx(150.3).margin(0.1));
    CHECK(star->y == Approx(120.6).margin(0.1));
    // moved 4 px: found near where it was, not its neighbour
    draw(153.1, 118.2);
    const auto again = locateStar(p, star->x, star->y, 15);
    REQUIRE(again);
    CHECK(again->x == Approx(153.1).margin(0.1));
    CHECK(again->y == Approx(118.2).margin(0.1));
    // gone further than the search radius: not found
    CHECK_FALSE(locateStar(p, 100, 60, 15));
}
