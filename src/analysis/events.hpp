// What happens on a planet tonight, beyond where it is: Jupiter's four big moons against its disc and their
// shadows on it, the Great Red Spot's crossings of the central meridian, and what stands on the Moon's terminator.
// For a planning page ("22:40 Io's shadow leaves the disc"). On analysis/ephemeris and Astronomy Engine.
//
// JUPITER'S MOONS. Astronomy_JupiterMoons gives Io, Europa, Ganymede and Callisto about Jupiter's centre (the
// IMCCE's L1.2 theory, Lainey, Duriez and Vienne 2006); Jupiter and the Earth about the Sun are the engine's VSOP87.
// How the light's travel is allowed for (the header's "how"):
//   - Jupiter is where it was when the light now arriving left its centre (some 35 to 50 minutes ago).
//   - A moon nearer to us than Jupiter's centre is seen where it was a little LATER than that (up to 6 s for
//     Callisto), one beyond it a little earlier: each moon is moved along its own motion, and Jupiter's about the
//     Sun, by that much.
//   - A moon is eclipsed when the sunlight that would have reached it at that moment was stopped by Jupiter on its
//     way, Jupiter being where it was when that light passed it.
//   - A shadow seen on the cloud tops now was cast by the moon where it was when the sunlight passed IT, the moon's
//     distance from the cloud tops earlier in light-time (1.4 s for Io, 6 s for Callisto).
//   The Sun is a point (its centre): a shadow's place is the middle of the shadow, an eclipse's time the middle of
//   the fading (half the light gone). Jupiter is the IAU's flattened globe (71492 km by 66854 km) about the IAU's
//   pole: stretched along its axis into a sphere, where straight lines stay straight, every question of what is in
//   front of, behind, or in the shadow of the globe is one of a line and a sphere. A moon is a point too: its
//   CENTRE crosses the limb at the times given, as almanacs have it; the whole moon takes 3.5 minutes (Io) to 8
//   (Ganymede) to cross, longer when it grazes.
//   From the Earth's centre. A site changes nothing one could see: a moon's parallax against Jupiter is under
//   0.01", an event's time moves by under a second.
// How good (tests/test_events.cpp):
//   a moon's place       against JPL Horizons at 14 moments from 2024 to 2030: Io within 0.045", Europa 0.037",
//                        Ganymede 0.091", Callisto 0.132" (Astronomy Engine's theory of the moons against JPL's)
//   a shadow's place     within 0.0026 of Jupiter's radius (Callisto 0.0049), some 0.06", of a separate working
//                        from Horizons' state vectors (Horizons gives no shadow places)
//   event times          against the IMCCE's 141 phenomena of 2024 to 2030: Io -1 to +10 s, Europa -7 to +6 s,
//                        Ganymede -37 to +19 s, Callisto -48 to -3 s
//   Red Spot crossings   within 1.1 s of the IMCCE's for the same longitude; what matters is the longitude (below)
//   the terminator       a feature's sunrise within 0.84 of a day of the RASC's "Explore the Moon" list
//
// THE GREAT RED SPOT crosses the central meridian when Jupiter's System II central meridian (ephemeris.hpp: of the
// geometric disc, no correction for phase) reads the spot's longitude. THE SPOT DRIFTS, so its longitude is a
// parameter (RedSpot) with a default that will go stale: see RedSpot.
//
// THE MOON'S TERMINATOR: a table of well-known features from the IAU's Gazetteer of Planetary Nomenclature, and the
// ones the Sun is rising or setting on at a given colongitude.
//
// SATURN: nothing here. Astronomy Engine has no theory of Saturn's moons (only Jupiter's four), so Titan's place
// would need one written and checked from scratch; it is left out.
//
// Times are Julian dates in UTC, as in ephemeris.hpp. Everything here may be called from any thread.
#pragma once

#include "analysis/ephemeris.hpp"

#include <array>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace slopcap::analysis {

// ---------------------------------------------------------------- Jupiter's moons at a moment

enum class JupiterMoon { Io, Europa, Ganymede, Callisto };
inline constexpr JupiterMoon kJupiterMoons[] = {JupiterMoon::Io, JupiterMoon::Europa, JupiterMoon::Ganymede, JupiterMoon::Callisto};
const char* moonName(JupiterMoon m);   ///< "Io", "Europa", "Ganymede", "Callisto"

/// What a moon is doing. Behind the disc AND in the shadow at once counts as Occulted (`eclipsed` says the rest).
enum class MoonAspect {
    Clear,      ///< beside the planet, in sunlight
    Transit,    ///< in front of the disc
    Occulted,   ///< behind the disc
    Eclipsed,   ///< in Jupiter's shadow, clear of the disc: where it would be seen, nothing is
};
const char* aspectName(MoonAspect a);   ///< "clear", "in transit", "occulted", "eclipsed"

/// A place against Jupiter's disc as the observer sees it: from the centre of the disc toward celestial east and
/// north of date (the frame BodyState::poleAngleDeg is given in).
struct DiscOffset {
    double eastRadii = 0, northRadii = 0;     ///< in Jupiter's EQUATORIAL radii as they appear (the limb is 1 at the equator, 0.935 at the poles)
    double eastArcsec = 0, northArcsec = 0;   ///< the same on the sky
};

struct JupiterMoonState {
    JupiterMoon moon = JupiterMoon::Io;
    DiscOffset place;               ///< the moon's centre
    MoonAspect aspect = MoonAspect::Clear;
    bool inFront = false;           ///< nearer to us than Jupiter's centre (the half of its orbit on which it moves west)
    bool eclipsed = false;          ///< in Jupiter's shadow, whether or not the disc hides it as well
    bool shadowOnDisc = false;      ///< its shadow falls on the cloud tops where we can see them
    DiscOffset shadow;              ///< where (only with shadowOnDisc)
};

/// The four moons at `jdUtc`, in kJupiterMoons' order.
std::array<JupiterMoonState, 4> jupiterMoons(double jdUtc);

// ---------------------------------------------------------------- the Great Red Spot

/// Where the Great Red Spot is: a longitude in System II at some date, and how fast it drifts.
///
/// The default is read off the JUPOS project's chart "Longitude of Jupiter's Great Red Spot" (https://jupos.org,
/// rGrs.htm, the chart dated 2026 November 27; measurements by the JUPOS team on amateur images): a straight line
/// through the spot's centre from October to late November 2026 gives 98° on 2026 December 1 (the measurements
/// scatter 0.7° about it) and +1.5° per 30 days; over the whole year before, +1.6°.
///
/// HOW STALE IT MAY BE: the drift is not steady. Over 2025-2026 it ran between +1.3° and +1.8° per 30 days with a
/// wobble of about a degree every three months, and in earlier years it has been anything from 0 to +2.5°. A year
/// on, the default may well be 5° out, and each degree is 1.65 minutes of the crossing's time. The date the spot
/// was measured should be shown beside its times, and the longitude set from a current source when there is one
/// (JUPOS, the B.A.A. Jupiter Section's reports, the A.L.P.O., WinJUPOS).
struct RedSpot {
    double longitudeDeg = 98.0;       ///< System II (west longitude, as central meridians are), at `epochJd`
    double epochJd = 2461375.5;       ///< when it was there: 2026 December 1, 0h UT
    double driftDegPerMonth = 1.55;   ///< per 30 days; + = toward growing longitude (it crosses later each day)
    double longitudeAt(double jdUtc) const;   ///< 0..360
};

/// How far the spot is past the central meridian at `jdUtc`, degrees -180..180: 0 as it crosses, negative before
/// (it is then on the following side of the disc, celestial east), positive after. It turns 36.26° an hour.
double redSpotOffsetDeg(double jdUtc, const RedSpot& spot = {});

// ---------------------------------------------------------------- what happens, and when

enum class SkyEventKind {
    ShadowIngress,              ///< a moon's shadow comes onto the disc
    ShadowEgress,               ///< and leaves it
    TransitIngress,             ///< a moon moves onto the disc
    TransitEgress,              ///< and off it
    EclipseDisappearance,       ///< a moon fades into Jupiter's shadow
    EclipseReappearance,        ///< and comes out of it
    OccultationDisappearance,   ///< a moon goes behind the disc
    OccultationReappearance,    ///< and comes out
    RedSpotAppears,             ///< the Great Red Spot comes within the chosen angle of the central meridian
    RedSpotTransit,             ///< it crosses the central meridian
    RedSpotLeaves,              ///< it passes the chosen angle on the other side
};

/// One thing that happens at one moment; a list of them, sorted by time, is what a page prints.
struct SkyEvent {
    double jdUtc = 0;
    Body body = Body::Jupiter;         ///< whose event it is
    SkyEventKind kind = SkyEventKind::RedSpotTransit;
    std::optional<JupiterMoon> moon;   ///< the moon it is about, for the moons' events
    std::string text;                  ///< for the observer: "Io's shadow leaves the disc"
};

struct JupiterEventOptions {
    bool shadowTransits = true;
    bool transits = true;
    bool eclipses = true;
    bool occultations = true;
    bool redSpot = true;
    RedSpot spot;                      ///< where the Red Spot is taken to be
    /// The spot is "well seen" within this many degrees of the central meridian (50°: 83 minutes either side);
    /// 0 leaves RedSpotAppears and RedSpotLeaves out.
    double redSpotWindowDeg = 50.0;
};

/// Everything of Jupiter's from `jdFrom` to `jdTo`, sorted by time: an event is listed when its moment is in the
/// span (a transit under way at `jdFrom` gives its egress alone; jupiterMoons(jdFrom) says what is under way).
/// Times are found to under a second of what the ephemeris gives. Of eclipses and occultations only what can be
/// seen is listed: no disappearance into the shadow of a moon already behind the disc, no reappearance from behind
/// the disc of a moon still in the shadow (before opposition Io and Europa go into the shadow and come out from
/// behind the disc; after it, the other way round). A moon that grazes the limb or the shadow's edge for under two
/// minutes may be missed: by then the ephemeris no longer says whether it happens at all.
/// Whether Jupiter is up, and whether it is dark, is not looked at here.
std::vector<SkyEvent> jupiterEvents(double jdFrom, double jdTo, const JupiterEventOptions& options = {});

// ---------------------------------------------------------------- the Moon's terminator

enum class LunarFeatureKind { Crater, Mountains, Valley, Rille, Scarp, Bay, Cape, Sea };
const char* lunarFeatureKindName(LunarFeatureKind k);   ///< "crater", "mountains", "valley", "rille", "scarp", "bay", "cape", "sea"

struct LunarFeature {
    const char* name;         ///< the IAU's name, UTF-8 ("Stöfler", "Vallis Schröteri")
    LunarFeatureKind kind;
    double latitudeDeg;       ///< selenographic, of its centre; north positive
    double longitudeDeg;      ///< EAST positive (toward Mare Crisium), -180..180, as the libration is in ephemeris.hpp
    double diameterKm;        ///< the Gazetteer's "diameter": a crater's, else the longest dimension
    int rank;                 ///< 1: a showpiece anyone looks for; 2: well known; 3: for a longer look
};

/// The table: about a hundred of the best-known features of the near side.
std::span<const LunarFeature> lunarFeatures();

enum class Terminator {
    Morning,   ///< the Sun is rising there: the terminator of the waxing Moon
    Evening,   ///< the Sun is setting there: the terminator of the waning Moon
};

struct TerminatorFeature {
    const LunarFeature* feature = nullptr;
    Terminator terminator = Terminator::Morning;
    /// The Sun's altitude at the feature's centre, degrees, which is the centre's distance from the terminator:
    /// small and positive is the low light that shows relief; negative: the centre is still (or already) in the
    /// dark and only part of the feature, or its peaks, are lit.
    double sunAltitudeDeg = 0;
};

struct TerminatorOptions {
    double withinDeg = 8.0;   ///< how far into the daylight from the terminator a feature may be
    int limit = 12;           ///< at most this many (the best)
    /// The libration (BodyState's), to leave out what is turned out of sight beyond the limb; without it the Moon
    /// is taken face-on.
    std::optional<double> librationLongitudeDeg, librationLatitudeDeg;
    double subSolarLatitudeDeg = 0;   ///< the Sun's selenographic latitude (within ±1.6°), when it is known
};

/// The features near the terminator when the Sun's colongitude is `colongitudeDeg` (BodyState::colongitudeDeg).
/// A feature counts when some of it is in sunlight and its nearest part is within `withinDeg` of the terminator
/// on the lit side: a crater's far wall catching the first light, the Apennines for the days the line runs along
/// them. Best first: by rank, then the larger.
std::vector<TerminatorFeature> featuresNearTerminator(double colongitudeDeg, const TerminatorOptions& options = {});

}  // namespace slopcap::analysis
