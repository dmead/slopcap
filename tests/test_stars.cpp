// The star catalogue's tables (analysis/stars) and the whole sky at once (analysis/ephemeris' SkyFrame). The catalogue
// is an optional download (app/star_catalogue.hpp), so these hold what is done with one: none until one is installed,
// a star found by its name or designation, what it is called, a constellation's lines, and that what was had from one
// catalogue stays good when another comes. They use the tests' own sky (tests/star_fixture.hpp);
// tests/test_app_star_catalogue.cpp builds the real one and holds it to SIMBAD and the U.S. Naval Observatory.
#include "analysis/ephemeris.hpp"
#include "analysis/stars.hpp"
#include "star_fixture.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <string>

using namespace slopcap::analysis;
using Catch::Approx;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMar2021 = 2459288.625, kOct2026 = 2461321.729166667, kJun2033 = 2463770.427083333;
const Site kGreenwich{51.4779, 0.0}, kSouth{-30.0, -70.0};

/// Arcseconds between two places over a horizon, each an altitude and an azimuth in degrees.
double apart(double alt1, double az1, double alt2, double az2) { return separationDeg(az1 / 15, alt1, az2 / 15, alt2) * 3600; }

const Star& star(const char* name) {
    const Star* s = findStar(name);
    REQUIRE(s);
    return *s;
}

const Constellation& constellation(const char* name) {
    for (const auto& c : constellations())
        if (std::string(c.name) == name) return c;
    FAIL("no constellation " << name);
    return constellations().front();
}

}  // namespace

TEST_CASE("stars: none until a catalogue is installed", "[stars]") {
    const int before = starsGeneration();
    installStars(nullptr);
    CHECK(starsGeneration() == before + 1);
    CHECK(stars().empty());
    CHECK(constellations().empty());
    CHECK_FALSE(findStar("Vega"));
    CHECK_FALSE(findStar("α Lyr"));
    slopcap::test::installTestStars();
    CHECK(starsGeneration() == before + 2);
    CHECK_FALSE(stars().empty());
}

TEST_CASE("stars: a star by its name or designation, what it is called, and the constellations' lines", "[stars]") {
    slopcap::test::installTestStars();
    const auto all = stars();
    REQUIRE(all.size() > 8000);
    for (std::size_t i = 1; i < all.size(); ++i) CHECK(all[i].magnitude >= all[i - 1].magnitude);   // the brightest first
    CHECK(all.front().name() == "Sirius");

    // by any spelling of the name, with spaces around it, and by the designation
    const Star& vega = star("Vega");
    CHECK(findStar("VEGA") == &vega);
    CHECK(findStar("  vega ") == &vega);
    CHECK(findStar("α Lyr") == &vega);
    CHECK(vega.name() == "Vega");
    CHECK(vega.designation() == "α Lyr");
    CHECK(vega.label() == "Vega");
    CHECK(vega.hip == 91262);
    CHECK_FALSE(findStar(""));
    CHECK_FALSE(findStar("   "));
    CHECK_FALSE(findStar("Jupiter"));
    CHECK_FALSE(findStar("Veg"));
    // a designation and no name; neither
    CHECK(star("61 cyg").name().empty());
    CHECK(star("61 cyg").label() == "61 Cyg");
    const auto nameless = std::find_if(all.begin(), all.end(), [](const Star& s) { return s.name().empty() && s.designation().empty(); });
    REQUIRE(nameless != all.end());
    CHECK(nameless->label() == "HIP " + std::to_string(nameless->hip));
    CHECK_FALSE(findStar(nameless->label()));   // (a number finds nothing: only names and designations do)

    // the figures: names, and lines between two of the stars by their index
    const auto& orion = constellation("Orion");
    CHECK(std::string(orion.abbreviation) == "Ori");
    CHECK(orion.rank == 1);
    REQUIRE(orion.lines().size() == 1);
    const auto line = orion.lines().front();
    CHECK(all[line.from].label() + " " + all[line.to].label() == "Rigel Betelgeuse");
    std::size_t next = 0;
    for (const auto& c : constellations()) {   // one after another in the table
        CHECK(c.firstLine == next);
        next += c.lineCount;
    }
}

TEST_CASE("stars: what was had from one catalogue stays good when another is installed", "[stars]") {
    slopcap::test::installTestStars();
    const Star* vega = findStar("Vega");
    REQUIRE(vega);
    const auto lines = constellation("Lyra").lines();
    const int was = starsGeneration();

    auto c = std::make_unique<StarCatalogue>();
    Star s;
    s.ra = 1;
    s.dec = 2;
    s.hip = 7;
    s.nameAt = c->text("Lonely");
    CHECK(c->text("Lonely") == s.nameAt);   // a text is kept once
    CHECK(c->text("") == 0);
    c->stars.push_back(s);
    installStars(std::move(c));
    CHECK(starsGeneration() == was + 1);
    REQUIRE(stars().size() == 1);
    CHECK(stars().front().label() == "Lonely");
    CHECK(constellations().empty());
    CHECK_FALSE(findStar("Vega"));
    // the old star and lines are still there to be read
    CHECK(vega->name() == "Vega");
    CHECK(vega->designation() == "α Lyr");
    CHECK(lines.size() == 1);
    slopcap::test::installTestStars();
}

TEST_CASE("stars: the sky's frame agrees with the ephemeris of one body at a time", "[stars][ephemeris]") {
    for (const double jd : {kMar2021, kOct2026, kJun2033})
        for (const Site& site : {kGreenwich, kSouth}) {
            const SkyFrame frame = skyFrame(jd, site);
            CHECK(frame.jdUtc == jd);
            // three rotations: rows of length one, at right angles
            for (const auto& m : {frame.toDate, frame.toHorizon, frame.j2000ToHorizon})
                for (int i = 0; i < 3; ++i)
                    for (int j = 0; j < 3; ++j) {
                        const double dot = m[i][0] * m[j][0] + m[i][1] * m[j][1] + m[i][2] * m[j][2];
                        CHECK(dot == Approx(i == j ? 1.0 : 0.0).margin(1e-12));
                    }
            // the Earth moves at a ten-thousandth of the speed of light
            const double speed = std::sqrt(frame.aberration.x * frame.aberration.x + frame.aberration.y * frame.aberration.y +
                                           frame.aberration.z * frame.aberration.z);
            CHECK(speed == Approx(0.9936e-4).epsilon(0.02));
            for (const Body b : kAllBodies) {
                INFO(bodyName(b) << " at JD " << jd << " from latitude " << site.latitude);
                const BodyState s = bodyState(b, jd, site);
                REQUIRE(s.sky);
                const Direction up = frame.overHorizon(directionOf(s.ra, s.dec));
                CHECK(altitudeOf(up) == Approx(s.sky->altitudeDeg).margin(1e-7));
                CHECK(apart(altitudeOf(up), azimuthOf(up), s.sky->altitudeDeg, s.sky->azimuthDeg) < 0.001);
            }
        }
    // a direction and its RA / Dec, both ways; north, east and up
    double ra = 0, dec = 0;
    raDecOf(directionOf(18.5, -33.25), ra, dec);
    CHECK(ra == Approx(18.5).margin(1e-12));
    CHECK(dec == Approx(-33.25).margin(1e-12));
    CHECK(directionOf(6, 0).y == Approx(1));
    CHECK(directionOf(0, 90).z == Approx(1));
    CHECK(altitudeOf({0, 0, 1}) == Approx(90));
    CHECK(altitudeOf({1, 0, 0}) == Approx(0).margin(1e-12));
    CHECK(azimuthOf({1, 0, 0}) == Approx(0).margin(1e-12));
    CHECK(azimuthOf({0, 1, 0}) == Approx(90));
    CHECK(azimuthOf({-1, 0, 0}) == Approx(180));
    CHECK(azimuthOf({0, -1, 0}) == Approx(270));
    // the pole star (SIMBAD's place) stands as high as the site's latitude, to within its distance from the pole, in
    // the north
    const Direction up = skyFrame(kOct2026, kGreenwich).starOverHorizon(directionOf(2 + 31 / 60.0 + 49.09456 / 3600, 89 + 15 / 60.0 + 50.7923 / 3600));
    CHECK(altitudeOf(up) == Approx(kGreenwich.latitude).margin(0.75));
    CHECK(std::cos(azimuthOf(up) * kPi / 180) > 0.999);
}
