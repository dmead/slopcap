// The star catalogue (analysis/stars) and the whole sky at once (analysis/ephemeris' SkyFrame): that the tables are
// whole, that well-known stars are where and as bright as SIMBAD has them, that a star stands over a site's horizon
// where the U.S. Naval Observatory says it does, and that the constellations' lines join real stars.
//
// SIMBAD: https://simbad.harvard.edu/simbad/sim-id?Ident=NAME, asked on 2026-12-05: "Coordinates(ICRS,ep=J2000,eq=2000)"
// and "Flux V".
// USNO: the Astronomical Applications Department's celestial navigation data,
// https://aa.usno.navy.mil/api/celnav?date=DATE&time=TIME&coords=LAT,LON, asked on 2026-12-05 for the ephemeris tests'
// moments and sites: each navigational star's computed altitude (hc: no refraction) and azimuth (zn), in degrees. It
// allows for the stars' proper motions, which the catalogue here does not have: the test says how much that is.
#include "analysis/ephemeris.hpp"
#include "analysis/stars.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <set>
#include <string>

using namespace slopcap::analysis;
using Catch::Approx;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kMar2021 = 2459288.625, kOct2026 = 2461321.729166667, kJun2033 = 2463770.427083333;
const Site kGreenwich{51.4779, 0.0}, kSouth{-30.0, -70.0};

double hours(int h, int m, double s) { return h + m / 60.0 + s / 3600.0; }
double degrees(int sign, int d, int m, double s) { return sign * (d + m / 60.0 + s / 3600.0); }

/// Arcseconds between two places over a horizon, each an altitude and an azimuth in degrees.
double apart(double alt1, double az1, double alt2, double az2) { return separationDeg(az1 / 15, alt1, az2 / 15, alt2) * 3600; }

const Star& star(const char* name) {
    const Star* s = findStar(name);
    REQUIRE(s);
    return *s;
}

int indexOf(const char* name) { return static_cast<int>(&star(name) - stars().data()); }

bool joined(const Constellation& c, const char* a, const char* b) {
    const int i = indexOf(a), j = indexOf(b);
    const auto lines = c.lines();
    return std::any_of(lines.begin(), lines.end(), [&](const ConstellationLine& l) { return (l.from == i && l.to == j) || (l.from == j && l.to == i); });
}

const Constellation& constellation(const char* name) {
    for (const auto& c : constellations())
        if (std::string(c.name) == name) return c;
    FAIL("no constellation " << name);
    return constellations().front();
}

}  // namespace

TEST_CASE("stars: the catalogue is whole: every star to magnitude 6.5, the brightest first, each on the sky", "[stars]") {
    const auto all = stars();
    CHECK(all.size() == 8876);
    std::set<int> numbers;
    int named = 0, designated = 0, coloured = 0, faint = 0;
    for (std::size_t i = 0; i < all.size(); ++i) {
        const Star& s = all[i];
        INFO("HIP " << s.hip);
        CHECK(numbers.insert(s.hip).second);   // each once
        CHECK(s.hip > 0);
        CHECK((s.ra >= 0 && s.ra < 24));
        CHECK((s.dec >= -90 && s.dec <= 90));
        CHECK((s.magnitude > -1.5f && s.magnitude < 6.7f));
        if (i > 0) CHECK(s.magnitude >= all[i - 1].magnitude);
        faint += s.magnitude > 6.5f;
        if (s.colour != kNoColour) {
            CHECK((s.colour > -0.5f && s.colour < 3.6f));
            ++coloured;
        }
        named += !s.name().empty();
        designated += !s.designation().empty();
        // what to call it: its name before its designation before its number
        CHECK(s.label() == (!s.name().empty() ? std::string(s.name()) : !s.designation().empty() ? std::string(s.designation()) : "HIP " + std::to_string(s.hip)));
    }
    CHECK(faint == 2);   // (the two a line ends on)
    CHECK(coloured == 8872);
    CHECK(named == 339);
    CHECK(designated == 3955);
    // the sky's stars thin out as a sky's do: about three times as many per magnitude
    auto brighterThan = [&](float m) { return std::count_if(all.begin(), all.end(), [m](const Star& s) { return s.magnitude <= m; }); };
    CHECK(brighterThan(1.5f) == 23);   // the first-magnitude stars, Rigil Kentaurus and Toliman each counted
    CHECK((brighterThan(3.0f) > 150 && brighterThan(3.0f) < 200));
    CHECK((brighterThan(5.0f) > 1500 && brighterThan(5.0f) < 1800));
    CHECK((brighterThan(6.0f) > 4800 && brighterThan(6.0f) < 5300));
    // and are on both halves of it
    CHECK(std::count_if(all.begin(), all.end(), [](const Star& s) { return s.dec < 0; }) > 4000);
    CHECK(std::count_if(all.begin(), all.end(), [](const Star& s) { return s.dec > 0; }) > 4000);
}

TEST_CASE("stars: well-known stars are where and as bright as SIMBAD has them", "[stars]") {
    struct Known {
        const char* name;
        const char* designation;
        int hip;
        double ra, dec;   ///< SIMBAD: ICRS, epoch 2000
        double v;         ///< SIMBAD: V
    };
    const Known known[] = {
        {"Sirius", "α CMa", 32349, hours(6, 45, 8.91728), degrees(-1, 16, 42, 58.0171), -1.46},
        {"Vega", "α Lyr", 91262, hours(18, 36, 56.33635), degrees(+1, 38, 47, 1.2802), 0.03},
        {"Polaris", "α UMi", 11767, hours(2, 31, 49.09456), degrees(+1, 89, 15, 50.7923), 2.02},
        {"Arcturus", "α Boo", 69673, hours(14, 15, 39.67207), degrees(+1, 19, 10, 56.6730), -0.05},
        {"Canopus", "α Car", 30438, hours(6, 23, 57.10988), degrees(-1, 52, 41, 44.3810), -0.74},
    };
    for (const auto& k : known) {
        INFO(k.name);
        const Star& s = star(k.name);
        CHECK(s.hip == k.hip);
        CHECK(s.name() == k.name);
        CHECK(s.designation() == k.designation);
        CHECK(s.label() == k.name);
        // the place: the catalogue's is rounded to 0.0001 degrees
        const double arcsec = separationDeg(s.ra, s.dec, k.ra, k.dec) * 3600;
        CAPTURE(arcsec);
        CHECK(arcsec < 0.4);
        // the brightness: Hipparcos' V here, ground-based photometry at SIMBAD (Canopus the furthest apart)
        CHECK(s.magnitude == Approx(k.v).margin(k.hip == 30438 ? 0.13 : 0.06));
        // found by any spelling of its name, and by its designation
        std::string upper = k.name, lower = k.name;
        std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        CHECK(findStar(upper) == &s);
        CHECK(findStar("  " + lower + " ") == &s);
        CHECK(findStar(k.designation) == &s);
    }
    CHECK(stars().front().name() == "Sirius");   // the brightest of all
    CHECK(star("Sirius").colour == Approx(0.0).margin(0.05));        // white
    CHECK(star("Betelgeuse").colour > 1.4f);                         // red
    CHECK(star("Rigel").colour < 0.05f);                             // blue-white
    // names of more than a word, stars with a designation and no name, and with neither
    CHECK(star("rigil kentaurus").designation() == "α¹ Cen");
    CHECK(star("Kaus Australis").designation() == "ε Sgr");
    CHECK(star("61 Cyg").name().empty());
    CHECK(star("61 cyg").label() == "61 Cyg");
    CHECK(star("π³ Ori").hip == 22449);
    CHECK_FALSE(findStar(""));
    CHECK_FALSE(findStar("   "));
    CHECK_FALSE(findStar("Jupiter"));
    CHECK_FALSE(findStar("Siriu"));
    const auto all = stars();
    const auto nameless = std::find_if(all.begin(), all.end(), [](const Star& s) { return s.name().empty() && s.designation().empty(); });
    REQUIRE(nameless != all.end());
    CHECK(nameless->label() == "HIP " + std::to_string(nameless->hip));
    // every name finds its own star
    for (const Star& s : all)
        if (!s.name().empty()) CHECK(findStar(s.name()) == &s);
}

TEST_CASE("stars: over a site's horizon where the U.S. Naval Observatory has them", "[stars]") {
    struct Row {
        const char* name;
        double jd;
        Site site;
        double altitude, azimuth;   ///< USNO: hc, zn
        double within;              ///< arcseconds: half of one for a star that stands still, more for one that moves
    };
    const Row rows[] = {
        // (measured: Rigel 0.13", Alnilam 0.06", Deneb 0.17", Adhara 0.17"; the others what their proper motions
        // come to, up to Achernar's 2.6")
        {"Rigel", kOct2026, kGreenwich, 27.817148, 202.972232, 0.5},
        {"Betelgeuse", kOct2026, kGreenwich, 45.135646, 194.429674, 3},
        {"Bellatrix", kOct2026, kGreenwich, 42.568186, 204.254975, 1},
        {"Alnilam", kOct2026, kGreenwich, 35.831298, 198.578310, 0.5},
        {"Deneb", kOct2026, kGreenwich, 10.531183, 338.266231, 0.5},
        {"Polaris", kOct2026, kGreenwich, 51.858383, 359.198746, 3},
        {"Mirfak", kOct2026, kGreenwich, 60.238962, 286.222861, 3},
        {"Adhara", kOct2026, kGreenwich, 9.370074, 175.081127, 0.5},
        {"Achernar", kOct2026, kSouth, 62.705501, 185.545130, 4},
        {"Rigel", kOct2026, kSouth, 38.809444, 75.295211, 0.5},
        {"Canopus", kOct2026, kSouth, 37.210330, 135.641994, 3},
        {"Acrux", kOct2026, kSouth, 4.929839, 170.103932, 3},
        {"Adhara", kOct2026, kSouth, 25.557793, 110.151432, 0.5},
        {"Spica", kMar2021, kGreenwich, 25.667228, 197.849005, 3},
        {"Antares", kMar2021, kGreenwich, 7.774661, 153.379882, 3},
        {"Deneb", kMar2021, kGreenwich, 32.467288, 56.315460, 0.5},
        {"Polaris", kMar2021, kGreenwich, 50.837933, 359.888044, 3},
        {"Canopus", kJun2033, kSouth, 30.453771, 223.419794, 3},
        {"Spica", kJun2033, kSouth, 58.317458, 59.780442, 3},
        {"Antares", kJun2033, kSouth, 26.142601, 106.894128, 3},
        {"Hadar", kJun2033, kSouth, 50.692919, 151.864972, 3},
        {"Acrux", kJun2033, kSouth, 55.689605, 169.699576, 3},
        {"Shaula", kJun2033, kSouth, 17.702434, 123.177919, 3},
        // the fast ones: off by their proper motion since 2000 (Vega 0.35" a year, Sirius 1.3", Arcturus 2.3", Rigil
        // Kentaurus 3.7"), and by no more
        {"Vega", kMar2021, kGreenwich, 46.224436, 81.771451, 9},
        {"Sirius", kOct2026, kGreenwich, 21.745541, 177.717258, 38},
        {"Arcturus", kMar2021, kGreenwich, 57.455865, 186.654980, 51},
        {"Arcturus", kJun2033, kSouth, 27.590822, 43.435832, 79},
        {"Rigil Kentaurus", kOct2026, kSouth, 1.388435, 185.309137, 102},
    };
    for (const auto& r : rows) {
        INFO(r.name << " at JD " << r.jd << " from latitude " << r.site.latitude);
        const Star& s = star(r.name);
        const SkyFrame frame = skyFrame(r.jd, r.site);
        const Direction up = frame.starOverHorizon(directionOf(s.ra, s.dec));
        const double arcsec = apart(altitudeOf(up), azimuthOf(up), r.altitude, r.azimuth);
        CAPTURE(altitudeOf(up), azimuthOf(up), arcsec);
        CHECK(arcsec < r.within);
        if (r.within > 30) CHECK(arcsec > r.within * 0.85);   // (the proper motion is what it is off by)

        // the same place by way of the axes of date, and through the functions a single place goes through
        double ra = 0, dec = 0;
        raDecOf(frame.starOfDate(directionOf(s.ra, s.dec)), ra, dec);
        const Direction again = frame.overHorizon(directionOf(ra, dec));
        CHECK(apart(altitudeOf(again), azimuthOf(again), altitudeOf(up), azimuthOf(up)) < 0.001);
        CHECK(altitudeOf(up) == Approx(altitudeDeg(ra, dec, r.jd, r.site.latitude, r.site.longitude)).margin(1e-7));
        // of date it is the catalogue's place precessed and nutated, but for the aberration: 20.5" at most
        double plainRa = s.ra, plainDec = s.dec;
        j2000ToDate(plainRa, plainDec, r.jd);
        const double aberration = separationDeg(ra, dec, plainRa, plainDec) * 3600;
        CAPTURE(aberration);
        CHECK(aberration < 20.6);
    }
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
    // the pole star stands as high as the site's latitude, to within its distance from the pole, in the north
    const Star& polaris = star("Polaris");
    const Direction up = skyFrame(kOct2026, kGreenwich).starOverHorizon(directionOf(polaris.ra, polaris.dec));
    CHECK(altitudeOf(up) == Approx(kGreenwich.latitude).margin(0.75));
    CHECK(std::cos(azimuthOf(up) * kPi / 180) > 0.999);
}

TEST_CASE("stars: the constellations' lines join real stars", "[stars]") {
    const auto all = stars();
    const auto figures = constellations();
    CHECK(figures.size() == 89);   // the 88, Serpens in its two halves
    std::set<std::string> names, abbreviations;
    std::size_t total = 0, ownLetters = 0;
    int first = 0, next = 0;
    for (const auto& c : figures) {
        INFO(c.name);
        CHECK(names.insert(c.name).second);
        abbreviations.insert(c.abbreviation);
        CHECK(std::string(c.abbreviation).size() == 3);
        CHECK((c.rank >= 1 && c.rank <= 3));
        first += c.rank == 1;
        CHECK((c.labelRa >= 0 && c.labelRa < 24));
        CHECK((c.labelDec >= -90 && c.labelDec <= 90));
        const auto lines = c.lines();
        CHECK(lines.size() == c.lineCount);
        CHECK(c.firstLine == next);   // one after another in the table, none shared
        next += c.lineCount;
        REQUIRE(!lines.empty());
        total += lines.size();
        double nearest = 180;
        for (const auto& l : lines) {
            REQUIRE(l.from < all.size());
            REQUIRE(l.to < all.size());
            CHECK(l.from != l.to);
            const Star &a = all[l.from], &b = all[l.to];
            INFO(a.label() << " to " << b.label());
            // stars one can see, and a line no longer than the longest there is (in Hydra and the Giraffe: 25 degrees)
            CHECK(a.magnitude < 6.7f);
            CHECK(b.magnitude < 6.7f);
            CHECK(separationDeg(a.ra, a.dec, b.ra, b.dec) < 30);
            CHECK(separationDeg(a.ra, a.dec, b.ra, b.dec) > 0.05);
            nearest = std::min({nearest, separationDeg(c.labelRa, c.labelDec, a.ra, a.dec), separationDeg(c.labelRa, c.labelDec, b.ra, b.dec)});
        }
        CHECK(nearest < 15);   // the name is written by its figure
        // a figure's stars carry its letters ("α UMa" in Ursa Major), but for the few borrowed from next door (the
        // Serpent's tail starts in Ophiuchus' hands): the lines are this constellation's
        const auto own = std::count_if(lines.begin(), lines.end(), [&](const ConstellationLine& l) {
            const auto d = all[l.from].designation();
            return d.size() > 3 && d.substr(d.size() - 3) == c.abbreviation;
        });
        CAPTURE(own, lines.size());
        CHECK(own * 3 >= static_cast<std::ptrdiff_t>(lines.size()));
        ownLetters += static_cast<std::size_t>(own);
    }
    CAPTURE(ownLetters);
    CHECK(ownLetters > total * 9 / 10);
    CHECK(names.size() == 89);
    CHECK(abbreviations.size() == 88);
    CHECK(first == 22);
    CHECK(total == 743);

    // figures everyone knows
    const auto& orion = constellation("Orion");
    CHECK(std::string(orion.abbreviation) == "Ori");
    CHECK(orion.rank == 1);
    CHECK(joined(orion, "Alnitak", "Alnilam"));   // the belt
    CHECK(joined(orion, "Alnilam", "Mintaka"));
    CHECK_FALSE(joined(orion, "Betelgeuse", "Rigel"));
    const auto& bear = constellation("Ursa Major");
    CHECK(joined(bear, "Dubhe", "Merak"));        // the pointers
    CHECK(joined(bear, "Mizar", "Alkaid"));       // the handle
    CHECK(joined(constellation("Crux"), "Acrux", "Gacrux"));
    CHECK(joined(constellation("Cassiopeia"), "Schedar", "Caph"));
    CHECK(constellation("Serpens Caput").lines().data() != constellation("Serpens Cauda").lines().data());
    CHECK(std::string(constellation("Serpens Cauda").abbreviation) == "Ser");
}
