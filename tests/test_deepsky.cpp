// The deep-sky catalogue (analysis/deepsky.hpp): what is in it and how it is found, how much of a frame an outline
// takes and at what angle it takes the least, and the short list for a frame on a night.
#include "analysis/deepsky.hpp"
#include "analysis/ephemeris.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <set>
#include <string>
#include <tuple>

using namespace slopcap::analysis;
using Catch::Approx;

namespace {

constexpr Site kGreenwich{51.4779, -0.0015};
constexpr double kDec8Evening = 2461383.25;   // 2026-12-08 18:00 UTC

/// The whole list, not the best 20.
ShortListOptions everything() {
    ShortListOptions o;
    o.limit = 500;
    return o;
}

const ShortListEntry* entryFor(const ShortList& l, const DeepSkyObject* o) {
    for (const auto& e : l.entries)
        if (e.object == o) return &e;
    return nullptr;
}

}  // namespace

TEST_CASE("deep sky: the catalogue, and finding an object by any of its names", "[deepsky]") {
    const auto all = deepSkyObjects();
    CHECK(all.size() == 287);
    // every Messier object once, but M 40 (a double star: no outline) and M 102 (which object it was is argued over)
    std::set<int> messier, caldwell;
    for (const auto& o : all) {
        CHECK(o.major > 0);
        CHECK(o.minor > 0);
        CHECK(o.minor <= o.major);
        CHECK(o.ra >= 0);
        CHECK(o.ra < 24);
        CHECK(std::abs(o.dec) <= 90);
        if (o.messier) CHECK(messier.insert(o.messier).second);
        if (o.caldwell) CHECK(caldwell.insert(o.caldwell).second);
        CHECK((o.messier || o.caldwell || *o.name));
    }
    CHECK(messier.size() == 107);
    CHECK_FALSE(messier.contains(40));
    CHECK_FALSE(messier.contains(102));
    CHECK(caldwell.size() == 108);   // (all but C 99, the Coalsack: no size)

    const DeepSkyObject* m31 = findDeepSky("M31");
    REQUIRE(m31 != nullptr);
    CHECK(std::string(m31->designation) == "NGC 224");
    CHECK(m31->label() == "M 31");
    CHECK(m31->title() == "M 31 Andromeda Galaxy");
    CHECK(m31->kind == DeepSkyKind::Galaxy);
    CHECK(m31->ra == Approx(0.712320).margin(1e-5));   // 00:42:44.35
    CHECK(m31->dec == Approx(41.26906).margin(1e-4));   // +41:16:08.6
    CHECK(m31->major == Approx(177.83));
    CHECK(m31->minor == Approx(69.66));
    CHECK(m31->angle == Approx(35));
    CHECK(std::string(m31->constellation) == "And");
    for (const char* text : {"m 31", " M 31 ", "NGC224", "ngc 224", "Messier 31", "andromeda galaxy", "M 31 Andromeda Galaxy"}) {
        CAPTURE(text);
        CHECK(findDeepSky(text) == m31);
    }
    CHECK(findDeepSky("M 3") != m31);
    CHECK(findDeepSky("M 3")->messier == 3);
    CHECK(findDeepSky("M 37")->title() == "M 37 (NGC 2099)");   // (no name: the designation)
    CHECK(findDeepSky("M 37 (NGC 2099)") == findDeepSky("NGC 2099"));
    CHECK(findDeepSky("NGC 7000")->title() == "C 20 North America Nebula");
    CHECK(findDeepSky("M 1")->messier == 1);
    CHECK(std::string(findDeepSky("C11")->name) == "Bubble Nebula");
    CHECK(findDeepSky("Caldwell 11") == findDeepSky("NGC 7635"));
    CHECK(std::string(findDeepSky("horsehead nebula")->designation) == "B 33");
    CHECK(findDeepSky("Pleiades")->messier == 45);
    CHECK(findDeepSky("Running Man Nebula") != nullptr);   // ("the Running Man Nebula" in the source)
    CHECK(findDeepSky("M 40") == nullptr);
    CHECK(findDeepSky("Sirius") == nullptr);
    CHECK(findDeepSky("") == nullptr);
    CHECK(groupOf(DeepSkyKind::PlanetaryNebula) == DeepSkyGroup::Nebulae);
    CHECK(groupOf(DeepSkyKind::GlobularCluster) == DeepSkyGroup::Clusters);
    CHECK(std::string(kindName(DeepSkyKind::SupernovaRemnant)) == "supernova remnant");
}

TEST_CASE("deep sky: how much of the frame an outline takes, and the angle it fits best at", "[deepsky]") {
    // 60' across and 40' down, its top to the north
    const FrameGeometry frame{3600, 2400, 0};
    DeepSkyObject o;
    o.major = 30, o.minor = 10, o.angle = 0;   // long north to south: 30' of the 40' down, 10' of the 60' across
    CHECK(frameFill(frame, o) == Approx(0.75));
    o.angle = 90;                              // long east to west: 30' of the 60' across, 10' of the 40' down
    CHECK(frameFill(frame, o) == Approx(0.5));
    o.angle = 270;                             // (the same line)
    CHECK(frameFill(frame, o) == Approx(0.5));
    CHECK(frameFill({3600, 2400, 90}, o) == Approx(0.75));   // the camera turned with it
    o.angle = 45;                              // across and down alike: sqrt((15² + 5²) / 2) each way
    CHECK(frameFill(frame, o) == Approx(2 * std::sqrt((225 + 25) / 2.0) * 60 / 2400));
    auto [angle, fill] = bestFrameAngle(frame, o);
    CHECK(angle == Approx(135));               // its long axis along the frame's width
    CHECK(fill == Approx(0.5));
    std::tie(angle, fill) = bestFrameAngle({2400, 3600, 0}, o);   // a frame higher than it is wide: along its height
    CHECK(angle == Approx(45));
    CHECK(fill == Approx(0.5));
    // 66' long: too long for the 60' width; across a corner it fits (the frame's diagonal is 72')
    o.major = 66, o.minor = 6;
    std::tie(angle, fill) = bestFrameAngle(frame, o, 0.95);
    CHECK(fill <= 0.95);
    CHECK(fill == Approx(frameFill({3600, 2400, angle}, o)));
    CHECK(std::abs(std::fmod(angle - 135 + 180, 180.0)) > 5);   // (not along the width)
    for (int a = 0; a < 180; a += 5) CHECK(frameFill({3600, 2400, double(a)}, o) >= fill - 1e-3);
    o.major = 30, o.minor = 10;
    // no angle: as wide as it is long every way
    o.angle = kNoAngle;
    CHECK(frameFill(frame, o) == Approx(0.75));
    std::tie(angle, fill) = bestFrameAngle({3600, 2400, 12}, o);
    CHECK(angle == 12);
    CHECK(fill == Approx(0.75));
    CHECK(frameFill({}, o) == 0);
}

TEST_CASE("deep sky: the short list for a frame tonight", "[deepsky]") {
    // a 30' x 20' frame at Greenwich on the evening of 2026-12-08
    const FrameGeometry frame{1800, 1200, 0};
    const ShortList l = deepSkyShortList(kDec8Evening, kGreenwich, frame, everything());
    REQUIRE(l.dark);
    CHECK_FALSE(l.nautical);
    const Night n = night(kDec8Evening, kGreenwich);
    CHECK(l.from == Approx(*n.astronomicalDusk));
    CHECK(l.to == Approx(*n.astronomicalDawn));
    CHECK(l.moonIlluminated < 0.05);   // (new Moon on 2026-12-09)
    REQUIRE(l.candidates > 20);
    CHECK(l.entries.size() == l.candidates);
    for (std::size_t i = 0; i < l.entries.size(); ++i) {
        const auto& e = l.entries[i];
        CAPTURE(e.object->title());
        CHECK(e.fill >= 0.2);
        CHECK(e.fill <= 0.9);
        CHECK(e.hours >= 1);
        CHECK(e.from >= l.from);
        CHECK(e.to <= l.to + 1e-9);
        CHECK(e.highestDeg >= 30);
        if (i > 0) CHECK(e.score <= l.entries[i - 1].score);
        // its highest, worked out again
        const double alt = altitudeOf(skyFrame(e.highestJd, kGreenwich).starOverHorizon(directionOf(e.object->ra, e.object->dec)));
        CHECK(alt == Approx(e.highestDeg).margin(1e-6));
        CHECK(e.moonDeg > 0);
        if (!e.turnTo) CHECK(frameFill(frame, *e.object) == Approx(e.fill));
    }
    // the Bubble Nebula (15', no angle: 15' of the 20' down) stands high all evening; the Andromeda Galaxy is too big
    const auto* bubble = entryFor(l, findDeepSky("C 11"));
    REQUIRE(bubble != nullptr);
    CHECK(bubble->fill == Approx(0.75));
    CHECK_FALSE(bubble->turnTo);
    CHECK(bubble->hours > 6);
    CHECK(entryFor(l, findDeepSky("M 31")) == nullptr);
    // Orion's nebula (90' x 60') doesn't fit; the Crab (8' x 4') does but is small; a southern one never comes up
    CHECK(entryFor(l, findDeepSky("M 42")) == nullptr);
    CHECK(entryFor(l, findDeepSky("Omega Centauri")) == nullptr);

    // the default: the 20 best, from the same candidates
    const ShortList best = deepSkyShortList(kDec8Evening, kGreenwich, frame);
    CHECK(best.entries.size() == 20);
    CHECK(best.candidates == l.candidates);
    for (std::size_t i = 0; i < best.entries.size(); ++i) CHECK(best.entries[i].object == l.entries[i].object);

    // galaxies only
    const ShortList galaxies = deepSkyShortList(kDec8Evening, kGreenwich, frame, {.limit = 500, .group = DeepSkyGroup::Galaxies});
    CHECK(galaxies.candidates > 0);
    CHECK(galaxies.candidates < l.candidates);
    for (const auto& e : galaxies.entries) CHECK(groupOf(e.object->kind) == DeepSkyGroup::Galaxies);
}

TEST_CASE("deep sky: a frame that fits only turned; later in the night; a night that isn't dark", "[deepsky]") {
    // 200' x 150': the Andromeda Galaxy (178' x 70' at 35°) fits with its length along the frame's width: the
    // frame's top at 35 + 90 = 125° (across a corner it would take less, 76 %, but nobody frames a galaxy so)
    const ShortList wide = deepSkyShortList(kDec8Evening, kGreenwich, {12000, 9000, 0}, everything());
    const auto* m31 = entryFor(wide, findDeepSky("M 31"));
    REQUIRE(m31 != nullptr);
    REQUIRE(m31->turnTo);
    CHECK(*m31->turnTo == Approx(125));
    CHECK(m31->fill == Approx(177.83 / 200).epsilon(1e-3));
    CHECK(frameFill({12000, 9000, 0}, *m31->object) > 0.9);

    // at 01:00 UTC: what is left of the dark
    const double late = kDec8Evening + 7.0 / 24;
    const ShortList rest = deepSkyShortList(late, kGreenwich, {1800, 1200, 0});
    REQUIRE(rest.dark);
    CHECK(rest.from == Approx(late));
    for (const auto& e : rest.entries) CHECK(e.from >= late);
    // at 06:30 UTC, after the dark and before sunrise: the next night's
    const double dawn = kDec8Evening + 12.5 / 24;
    const ShortList next = deepSkyShortList(dawn, kGreenwich, {1800, 1200, 0});
    REQUIRE(next.dark);
    CHECK(next.from == Approx(*night(dawn + 0.5, kGreenwich).astronomicalDusk));

    // midsummer at Greenwich never gets astronomically dark: nautical twilight's dark; at 62° N not even that
    const double june = 2461213.4167;   // 2026-06-21 22:00 UTC
    const ShortList summer = deepSkyShortList(june, kGreenwich, {1800, 1200, 0});
    CHECK(summer.dark);
    CHECK(summer.nautical);
    const ShortList north = deepSkyShortList(june, {62, 10}, {1800, 1200, 0});
    CHECK_FALSE(north.dark);
    CHECK(north.entries.empty());
    // no frame: the dark, and nothing to fit in it
    const ShortList none = deepSkyShortList(kDec8Evening, kGreenwich, {});
    CHECK(none.dark);
    CHECK(none.entries.empty());
}
