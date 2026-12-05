// A night's plan (analysis/plan.hpp): the window, each body's altitude through it, its highest point and best
// stretch, and how long a recording may be. Held against the ephemeris it is built on (itself held against JPL
// Horizons in test_ephemeris.cpp) and against what follows from its own definitions.
#include "analysis/plan.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>

using namespace slopcap::analysis;
using Catch::Approx;

namespace {

// 2026-12-05 22:00 UTC, and Greenwich
constexpr double kJd = 2461380.416667;
constexpr Site kGreenwich{51.4779, -0.0015};

const BodyPlan& of(const NightPlan& plan, Body b) {
    for (const auto& p : plan.bodies)
        if (p.body == b) return p;
    FAIL("no such body in the plan");
    return plan.bodies.front();
}

}  // namespace

TEST_CASE("plan: airmass by altitude", "[plan]") {
    CHECK(airmassAtAltitude(90) == Approx(1.0).margin(0.001));
    CHECK(airmassAtAltitude(30) == Approx(1.995).margin(0.01));
    CHECK(airmassAtAltitude(10) == Approx(5.6).margin(0.1));
    CHECK(airmassAtAltitude(0) == Approx(38).margin(1));
    CHECK(airmassAtAltitude(-5) == airmassAtAltitude(0));   // (nothing is seen through more air than at the horizon)
    for (double h = 1; h < 90; h += 1) CHECK(airmassAtAltitude(h) > airmassAtAltitude(h + 1));
}

TEST_CASE("plan: a winter night at Greenwich", "[plan]") {
    const NightPlan plan = planNight(kJd, kGreenwich, {280, 0.1});

    // the window is the night under way: sunset before the moment asked about, sunrise after, some sixteen hours apart
    const Night n = night(kJd, kGreenwich);
    REQUIRE(n.sunset);
    REQUIRE(n.sunrise);
    CHECK(plan.from == *n.sunset);
    CHECK(plan.to == *n.sunrise);
    CHECK(plan.from < kJd);
    CHECK(plan.to > kJd);
    CHECK((plan.to - plan.from) * 24 == Approx(16.0).margin(0.4));
    // (in December the Sun sets at Greenwich a few minutes before four)
    CHECK(std::fmod(plan.from + 0.5, 1.0) * 24 == Approx(15.87).margin(0.1));
    CHECK_FALSE(plan.sunStaysUp);
    CHECK_FALSE(plan.sunStaysDown);

    // the Moon and the seven planets, no Sun; a few days before new Moon
    REQUIRE(plan.bodies.size() == 8);
    for (const auto& b : plan.bodies) CHECK(b.body != Body::Sun);
    CHECK(plan.moonIlluminated == Approx(bodyState(Body::Moon, 0.5 * (plan.from + plan.to)).illuminated));
    CHECK(plan.moonIlluminated < 0.2);
    CHECK_FALSE(plan.moonWaxing);

    // those worth looking at first, in the order they stand highest; then the low ones; then what doesn't come up
    auto rank = [](const BodyPlan& b) { return b.highestDeg >= 10 ? 0 : b.up ? 1 : 2; };
    for (std::size_t i = 1; i < plan.bodies.size(); ++i) {
        const auto &a = plan.bodies[i - 1], &b = plan.bodies[i];
        CHECK(rank(a) <= rank(b));
        if (rank(a) == rank(b) && rank(a) < 2) CHECK(a.highestJd <= b.highestJd);
    }

    for (const auto& b : plan.bodies) {
        CAPTURE(bodyName(b.body));
        // the curve: from the window's start to its end, evenly, and it is the ephemeris's altitude
        REQUIRE(b.curve.size() == 145);
        CHECK(b.curve.front().jdUtc == Approx(plan.from).margin(1e-9));
        CHECK(b.curve.back().jdUtc == Approx(plan.to).margin(1e-9));
        const auto& middle = b.curve[72];
        CHECK(middle.altitudeDeg == Approx(bodyState(b.body, middle.jdUtc, kGreenwich).sky->altitudeDeg).margin(1e-6));
        double top = -90;
        for (const auto& pt : b.curve) top = std::max(top, pt.altitudeDeg);
        CHECK(b.up == (top > 0));
        // the highest point is the curve's top, to the step between its points, and within the window
        CHECK(b.highestDeg >= top - 1e-9);
        CHECK(b.highestDeg <= top + 0.6);
        CHECK(b.highestJd >= plan.from - 1e-9);
        CHECK(b.highestJd <= plan.to + 1e-9);
        CHECK(b.atHighest.body == b.body);
        CHECK(b.atHighest.jdUtc == b.highestJd);
        CHECK(b.atHighest.fromSite);
        if (b.transits) {
            // on the meridian then: due south from Greenwich (or due north, for what passes north of the zenith)
            const double az = b.atHighest.sky->azimuthDeg;
            CHECK(std::min(std::abs(az - 180), std::min(az, 360 - az)) < 0.5);
            CHECK(std::abs(b.atHighest.sky->hourAngleHours) < 0.02);
        }
        if (b.rise) CHECK((*b.rise > plan.from && *b.rise <= plan.to));
        if (b.set) CHECK((*b.set > plan.from && *b.set <= plan.to));
        // the best stretch: around the highest point, above the altitude where the air is a tenth more
        if (b.highestDeg >= 10) {
            REQUIRE(b.bestFrom);
            REQUIRE(b.bestTo);
            CHECK(*b.bestFrom <= b.highestJd + 1e-9);
            CHECK(*b.bestTo >= b.highestJd - 1e-9);
            CHECK(*b.bestFrom >= plan.from - 1e-9);
            CHECK(*b.bestTo <= plan.to + 1e-9);
            CHECK(b.bestAboveDeg < b.highestDeg);
            CHECK(airmassAtAltitude(b.bestAboveDeg) == Approx(1.1 * airmassAtAltitude(b.highestDeg)).epsilon(1e-4));
            // at its ends the body is at that altitude, unless the window cut it
            for (const double end : {*b.bestFrom, *b.bestTo})
                if (end > plan.from + 1e-6 && end < plan.to - 1e-6)
                    CHECK(bodyState(b.body, end, kGreenwich).sky->altitudeDeg == Approx(b.bestAboveDeg).margin(0.15));
        } else {
            CHECK_FALSE(b.bestFrom);
            CHECK_FALSE(b.bestTo);
        }
        CHECK(b.dispersionArcsec >= 0);
        if (b.highestDeg > 60) CHECK(b.dispersionArcsec < 0.5);
        if (b.highestDeg > 5 && b.highestDeg < 25) CHECK(b.dispersionArcsec > 1.2);
    }

    // Jupiter that night: it rises in the evening and is highest before dawn, well up; Saturn is highest in the evening
    const auto& jupiter = of(plan, Body::Jupiter);
    CHECK(jupiter.up);
    CHECK(jupiter.transits);
    CHECK(jupiter.rise);
    CHECK(jupiter.highestDeg == Approx(riseTransitSet(Body::Jupiter, plan.from, kGreenwich).transitAltitudeDeg).margin(0.01));
    CHECK(jupiter.highestDeg > 45);
    CHECK(jupiter.atHighest.diameterArcsec == Approx(40).margin(3));
    const auto& saturn = of(plan, Body::Saturn);
    CHECK(saturn.transits);
    CHECK(saturn.highestJd < jupiter.highestJd);
    CHECK(saturn.set);

    // how long a recording may be: the telescope's limit (116" / 280 mm, more than two 0.1" pixels) against the turning
    REQUIRE(jupiter.longestRecordingSeconds);
    CHECK(*jupiter.longestRecordingSeconds ==
          Approx(*longestRecordingSeconds(Body::Jupiter, jupiter.atHighest.diameterArcsec, 116.0 / 280)).epsilon(1e-9));
    CHECK(*jupiter.longestRecordingSeconds > 60);
    CHECK(*jupiter.longestRecordingSeconds < 180);
    CHECK(*saturn.longestRecordingSeconds > *jupiter.longestRecordingSeconds);   // smaller, and it turns as fast
    CHECK_FALSE(of(plan, Body::Moon).longestRecordingSeconds);
    // ... and none without the optics
    const NightPlan bare = planNight(kJd, kGreenwich);
    CHECK_FALSE(of(bare, Body::Jupiter).longestRecordingSeconds);
    CHECK(of(bare, Body::Jupiter).highestJd == jupiter.highestJd);

    // asked in the afternoon before: the same night; asked the next afternoon: the next one
    const NightPlan before = planNight(plan.from - 0.1, kGreenwich);
    CHECK(before.from == Approx(plan.from).margin(1e-6));
    const NightPlan next = planNight(plan.to + 0.2, kGreenwich);
    CHECK(next.from == Approx(plan.from + 1.0).margin(0.01));
}

TEST_CASE("plan: where the Sun doesn't set, or doesn't rise", "[plan]") {
    const Site svalbard{78.22, 15.65};
    // midsummer: no night; the plan covers the day ahead all the same
    const double june = 2461213.0;   // 2026-06-21 12:00 UTC
    const NightPlan summer = planNight(june, svalbard);
    CHECK(summer.sunStaysUp);
    CHECK_FALSE(summer.sunStaysDown);
    CHECK(summer.from == june);
    CHECK(summer.to == june + 1.0);
    CHECK(summer.bodies.size() == 8);
    // midwinter: night all day
    const double december = 2461396.0;   // 2026-12-21 12:00 UTC
    const NightPlan winter = planNight(december, svalbard);
    CHECK(winter.sunStaysDown);
    CHECK_FALSE(winter.sunStaysUp);
    CHECK(winter.to - winter.from == Approx(1.0));
    for (const auto& b : winter.bodies) CHECK(b.curve.size() == 145);
}
