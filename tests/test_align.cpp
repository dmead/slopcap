// Drift alignment's arithmetic (analysis/align.hpp): the fit, and the advice against the classic rules and the
// formula they come from.
#include "analysis/align.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>
#include <vector>

using namespace slopcap::analysis;
using Catch::Approx;

namespace {
constexpr double kPi = 3.14159265358979323846;
/// The declination drift, arcsec a minute, of a target at hour angle H for an axis `east` and `low` arcminutes off.
double driftFor(double east, double low, double hourAngle) {
    const double h = hourAngle * 15 * kPi / 180, w = 15.041067 * 60;   // arcsec a minute
    const double rad = kPi / 180 / 60;
    return w * (-east * rad * std::cos(h) + low * rad * std::sin(h));
}
}  // namespace

TEST_CASE("align: a straight line through the target's places", "[align]") {
    std::vector<DriftSample> s;
    CHECK(fitDrift(s).samples == 0);
    s = {{0, 1, 1}, {10, 2, 0}};
    CHECK(fitDrift(s).samples == 0);   // (two points make no fit to trust)
    s = {{5, 1, 1}, {5, 2, 0}, {5, 3, 3}};
    CHECK(fitDrift(s).samples == 0);   // (all at one moment)
    // a clean drift of 3" a minute north and 6" a minute west
    s.clear();
    for (int i = 0; i <= 60; ++i) s.push_back({i * 2.0, 0.05 * i * 2.0, -0.1 * i * 2.0});
    auto f = fitDrift(s);
    CHECK(f.samples == 61);
    CHECK(f.span == 120);
    CHECK(f.northRate == Approx(3.0));
    CHECK(f.eastRate == Approx(-6.0));
    CHECK(f.northScatter == Approx(0).margin(1e-9));
    CHECK(f.northRateError == Approx(0).margin(1e-9));
    // the seeing on top: the rate comes through, and its error says how far it may be off
    std::mt19937 rng(7);
    std::normal_distribution<double> seeing(0, 1.0);   // 1" of jitter
    for (auto& p : s) p.north += seeing(rng);
    f = fitDrift(s);
    CHECK(f.northRate == Approx(3.0).margin(3 * f.northRateError));
    CHECK(f.northScatter == Approx(1.0).margin(0.25));
    CHECK(f.northRateError > 0.1);
    CHECK(f.northRateError < 0.5);
}

TEST_CASE("align: the classic rules, and the numbers from the formula", "[align]") {
    const double lat = 51.5;
    // ---- on the meridian the azimuth shows: a southward drift is an axis too far east, to be turned west
    for (const double east : {-30.0, -5.0, 5.0, 30.0}) {
        CAPTURE(east);
        const double rate = driftFor(east, 0, 0);
        if (east > 0) CHECK(rate < 0);   // (too far east: drifts south)
        const auto a = polarAdvice(rate, 0, 40, lat);
        CHECK(a.place == DriftPlace::Meridian);
        REQUIRE(a.eastArcmin);
        CHECK(*a.eastArcmin == Approx(east).epsilon(1e-6));
        CHECK_FALSE(a.lowArcmin);
        CHECK(*a.azimuthTurnArcmin == Approx(std::abs(east) / std::cos(lat * kPi / 180)).epsilon(1e-6));
        CHECK(a.text.find(east > 0 ? "east of the pole" : "west of the pole") != std::string::npos);
        CHECK(a.text.find(east > 0 ? "moves west" : "moves east") != std::string::npos);
    }
    // 1" a minute is 3.81' of axis error
    CHECK(*polarAdvice(-1, 0, 40, lat).eastArcmin == Approx(3.81).margin(0.01));
    // ... and an hour off the meridian, the altitude's part creeps in: a small error, said as the meridian's
    CHECK(polarAdvice(driftFor(10, 0, 1.0), 1.0, 40, lat).place == DriftPlace::Meridian);
    CHECK(*polarAdvice(driftFor(10, 0, 1.0), 1.0, 40, lat).eastArcmin == Approx(10).epsilon(1e-6));

    // ---- east and west the altitude shows: in the east a southward drift is an axis too low, in the west too high
    for (const double low : {-20.0, 8.0}) {
        CAPTURE(low);
        const double east = driftFor(0, low, -6), west = driftFor(0, low, 6);
        if (low > 0) {
            CHECK(east < 0);   // too low: drifts south in the east
            CHECK(west > 0);   // and north in the west
        }
        const auto e = polarAdvice(east, -6, 25, lat), w = polarAdvice(west, 6, 25, lat);
        CHECK(e.place == DriftPlace::East);
        CHECK(w.place == DriftPlace::West);
        REQUIRE(e.lowArcmin);
        REQUIRE(w.lowArcmin);
        CHECK(*e.lowArcmin == Approx(low).epsilon(1e-6));
        CHECK(*w.lowArcmin == Approx(low).epsilon(1e-6));
        CHECK_FALSE(e.eastArcmin);
        CHECK(e.text.find(low > 0 ? "too low: raise" : "too high: lower") != std::string::npos);
        // the azimuth's error doesn't show there
        CHECK(*polarAdvice(driftFor(15, low, -6), -6, 25, lat).lowArcmin == Approx(low).margin(0.01));
    }
    CHECK(polarAdvice(driftFor(0, 10, -4), -4, 25, lat).place == DriftPlace::East);
    CHECK(polarAdvice(driftFor(0, 10, 8.5), 8.5, 25, lat).place == DriftPlace::West);

    // ---- in between, and too low, it says what to do instead
    CHECK(polarAdvice(1, -2.8, 40, lat).place == DriftPlace::Between);
    CHECK(polarAdvice(1, 11, 40, lat).place == DriftPlace::Between);   // (below the pole: no)
    CHECK_FALSE(polarAdvice(1, -2.8, 40, lat).eastArcmin);
    CHECK(polarAdvice(1, 0, 10, lat).place == DriftPlace::TooLow);
    CHECK(polarAdvice(1, 0, 10, lat).text.find("too low") != std::string::npos);

    // ---- a drift the seeing hides is none
    const auto calm = polarAdvice(0.3, 0, 40, lat, 0.2);
    CHECK(*calm.eastArcmin == 0);
    CHECK(calm.text.find("No drift") == 0);

    // ---- the southern hemisphere: north and south change places
    const auto south = polarAdvice(-1, 0, 40, -33.9);
    CHECK(*south.eastArcmin == Approx(-3.81).margin(0.01));
    CHECK(south.text.find("west of the pole") != std::string::npos);
    CHECK(*polarAdvice(-1, -6, 30, -33.9).lowArcmin == Approx(-3.81).margin(0.01));
    CHECK(driftPlaceName(DriftPlace::Meridian) == std::string("meridian"));
}
