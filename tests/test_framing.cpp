// The Framing page's geometry (analysis/framing.hpp): sky offsets and places, the frame at its angle, the camera's
// angle from the mount's pulses, the Moon's surface and the Sun's picture under the sky.
#include "analysis/framing.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace slopcap::analysis;
using Catch::Approx;

namespace {
constexpr double kPi = 3.14159265358979323846;
}

TEST_CASE("framing: offsets on the sky and places, both ways", "[framing]") {
    // a small step east at declination 60 is half as many arcseconds as the hour angle's
    auto o = offsetOf(10 + 1.0 / 3600, 60, 10, 60);
    REQUIRE(o);
    CHECK(o->east == Approx(15 * std::cos(60 * kPi / 180)).epsilon(1e-6));
    CHECK(o->north == Approx(0).margin(1e-3));   // (a parallel of declination is a curve in the tangent plane)
    o = offsetOf(10, 60 + 1.0 / 60, 10, 60);
    CHECK(o->north == Approx(60).epsilon(1e-6));
    CHECK(o->east == Approx(0).margin(1e-6));
    // there and back, near the pole and across 0 h
    for (const double dec0 : {-89.5, -30.0, 0.0, 45.0, 89.5})
        for (const double ra0 : {0.01, 6.0, 23.99}) {
            CAPTURE(ra0, dec0);
            double ra = 0, dec = 0;
            placeAt({1234.5, -876.5}, ra0, dec0, ra, dec);
            const auto back = offsetOf(ra, dec, ra0, dec0);
            REQUIRE(back);
            CHECK(back->east == Approx(1234.5).epsilon(1e-7));
            CHECK(back->north == Approx(-876.5).epsilon(1e-7));
            CHECK((ra >= 0 && ra < 24));
        }
    // the other side of the sky has no tangent-plane place
    CHECK_FALSE(offsetOf(22, -30, 10, 30));
}

TEST_CASE("framing: the frame at its angle, and the camera's angle from the mount's pulses", "[framing]") {
    // square with the sky: up is north, right is west (east is to the left, as the sky is seen)
    FrameGeometry f{600, 400, 0};
    auto c = frameCorners(f, {100, 50});
    CHECK(c[0].east == Approx(100 + 300));   // top left: east and north
    CHECK(c[0].north == Approx(50 + 200));
    CHECK(c[2].east == Approx(100 - 300));   // bottom right: west and south
    CHECK(c[2].north == Approx(50 - 200));
    CHECK(insideFrame(f, {100, 50}, {100 + 290, 50 + 190}));
    CHECK_FALSE(insideFrame(f, {100, 50}, {100 + 310, 50}));
    CHECK_FALSE(insideFrame(f, {100, 50}, {100, 50 + 210}));
    // turned so that up is east: the long side runs north-south
    f.angle = 90;
    c = frameCorners(f, {0, 0});
    CHECK(c[0].east == Approx(200).margin(1e-9));    // top left: east, and north (right is north now)
    CHECK(c[0].north == Approx(-300).margin(1e-9));
    CHECK(insideFrame(f, {0, 0}, {0, 290}));
    CHECK_FALSE(insideFrame(f, {0, 0}, {290, 0}));

    // the camera's angle: a picture with north up and east to the left moves right for a pulse east and down for one north
    CHECK(*cameraAngle(1, 0, 0, 1) == Approx(0).margin(1e-9));
    // turned a quarter, east up: a pulse east moves it down, a pulse north to the left
    CHECK(*cameraAngle(0, 1, -1, 0) == Approx(90));
    // upside down
    CHECK(*cameraAngle(-1, 0, 0, -1) == Approx(180));
    // 30 degrees, with the pulses' sizes different (east pulses move the picture less at high declination)
    const double t = 30 * kPi / 180;
    // the sky's north in the picture is the picture's up turned by -30 (toward its right): (sin t, -cos t)
    const double nx = std::sin(t), ny = -std::cos(t), ex = -std::cos(t), ey = -std::sin(t);
    CHECK(*cameraAngle(-ex * 0.3, -ey * 0.3, -nx * 2, -ny * 2) == Approx(30));
    CHECK_FALSE(cameraAngle(0, 0, 0, 1));
    CHECK_FALSE(cameraAngle(1, 0, 2, 0));   // (both the same way)
}

TEST_CASE("framing: the Moon's surface and the Sun's picture under the sky", "[framing]") {
    MoonView m{1800, 0, 0, 0, 90};   // full, face on, its pole straight up
    // the centre of the disc is the sub-observer point, in full sun
    auto p = moonPointAt({0, 0}, m);
    REQUIRE(p);
    CHECK(p->longitudeDeg == Approx(0).margin(1e-9));
    CHECK(p->latitudeDeg == Approx(0).margin(1e-9));
    CHECK(p->sunCos == Approx(1));
    // toward celestial west is the Moon's east (Mare Crisium's side); north is its north
    p = moonPointAt({-900 * std::sin(30 * kPi / 180), 0}, m);
    CHECK(p->longitudeDeg == Approx(30).margin(1e-6));
    p = moonPointAt({0, 900 * std::sin(40 * kPi / 180)}, m);
    CHECK(p->latitudeDeg == Approx(40).margin(1e-6));
    CHECK_FALSE(moonPointAt({0, 901}, m));
    // libration: the sub-observer point at 5 east, 3 south
    m.librationLongitudeDeg = 5, m.librationLatitudeDeg = -3;
    p = moonPointAt({0, 0}, m);
    CHECK(p->longitudeDeg == Approx(5).margin(1e-9));
    CHECK(p->latitudeDeg == Approx(-3).margin(1e-9));
    // the pole turned 20 degrees east of north: a step toward it is a step north on the Moon
    m.librationLongitudeDeg = 0, m.librationLatitudeDeg = 0, m.poleAngleDeg = 20;
    const double s = 900 * std::sin(25 * kPi / 180);
    p = moonPointAt({s * std::sin(20 * kPi / 180), s * std::cos(20 * kPi / 180)}, m);
    CHECK(p->latitudeDeg == Approx(25).margin(1e-6));
    CHECK(p->longitudeDeg == Approx(0).margin(1e-6));
    // first quarter (colongitude 0): the Moon's east half is day, its west half night
    m = {1800, 0, 0, 0, 0};
    CHECK(moonPointAt({-600, 0}, m)->sunCos > 0.5);   // (celestial west: the Moon's east)
    CHECK(moonPointAt({600, 0}, m)->sunCos < -0.5);
    CHECK(moonPointAt({0, 0}, m)->sunCos == Approx(0).margin(1e-9));   // (the terminator through the middle)

    // the Sun: celestial west is the picture's right (solar west) when its pole points north
    auto q = sunPictureAt({-960, 0}, 1920, 0);
    CHECK(q.east == Approx(1));
    CHECK(q.north == Approx(0).margin(1e-12));
    q = sunPictureAt({0, 480}, 1920, 0);
    CHECK(q.north == Approx(0.5));
    // its pole 90 degrees east of north: celestial east is the picture's top
    q = sunPictureAt({960, 0}, 1920, 90);
    CHECK(q.north == Approx(1));
    CHECK(q.east == Approx(0).margin(1e-12));
    // a pole angle of -20 (as 340): solar north 20 degrees west of celestial north
    q = sunPictureAt({-960 * std::sin(20 * kPi / 180), 960 * std::cos(20 * kPi / 180)}, 1920, 340);
    CHECK(q.north == Approx(1));
    CHECK(q.east == Approx(0).margin(1e-9));
}
