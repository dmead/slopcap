// Where the Sun, the Moon and the planets are, what they look like and when they are up: for the automatic target, a
// planning screen, the mount's go-to and planet-rate tracking, and a recording's sidecar.
//
// Positions come from Astronomy Engine (third_party/astronomy: truncated VSOP87 for the planets, a truncated lunar
// theory for the Moon, IAU 2006 precession and a short IAU 2000B nutation): apparent places, with light-time and
// aberration, from the Earth's centre or from a site. How good, as measured against JPL Horizons (DE441) at 11 dates
// from 2020 to 2035 and from two sites (tests/test_ephemeris.cpp holds it to a little more than this):
//   place                the Sun and the Moon within 2", Mercury, Mars and Jupiter within 7", Venus (when nearest),
//                        Saturn, Uranus and Neptune within 20"; altitude and azimuth the same
//   distance, size       1 part in 20,000 (the Moon: 50 km, 0.25" of its diameter)
//   lit fraction         0.0001; phase angle 0.01°
//   magnitude            0.2 (Astronomy Engine's formulae are older than Horizons')
//   rise, transit, set   in the minute Horizons marks; twilights within a second
//   own motion           0.06" an hour (the Moon: 0.2" of its ~2000" an hour)
//
// The physical ephemeris is worked out here, from the rotation models of the IAU Working Group on Cartographic
// Coordinates and Rotational Elements (WGCCRE, 2015 report, through Astronomy_RotationAxis) and its radii:
//   central meridians   the longitude at the centre of the disc as the observer sees it (the geometric disc: no
//                       correction for phase), for the moment the light left. PLANETOGRAPHIC, that is WEST,
//                       longitude on Mars, Jupiter and Saturn: it grows as the planet turns, and a feature at
//                       longitude L crosses the centre of the disc when the central meridian reads L.
//                       Mars, and System III of Jupiter and Saturn: the WGCCRE's prime meridians; within 0.01° of
//                       Horizons.
//                       Jupiter's Systems I and II: the IAU's W = 67.1° + 877.900° d and 43.3° + 870.270° d (d: days
//                       from J2000), about the same pole. Against Meeus's worked example (Astronomical Algorithms,
//                       43.a): System I within 0.01°, System II 0.06° under it, the IAU's 43.3 being his 43.36
//                       rounded.
//                       Saturn's System I: W = 227.2037° + 844.3° d (a turn in 10 h 14 m 00 s). The zero point is
//                       the Explanatory Supplement to the Astronomical Almanac's (1992) as remembered: it could not
//                       be looked up when this was written, so it stands on its check alone. Against the A.L.P.O.'s
//                       tables for 2020 and 2021 it keeps step with System III within their rounding (0.1°);
//                       Horizons has no System I to compare with.
//   the Moon            libration as the selenographic longitude (EAST positive, toward Mare Crisium) and latitude of
//                       the centre of the disc, from the site when one is given; the Sun's colongitude (0° at first
//                       quarter, 90° at full, 180° at last quarter: the morning terminator is at that WEST
//                       longitude). Within 0.01° of Horizons.
//   north pole          its position angle on the sky, from celestial north of date through east (within 0.02° of
//                       Horizons), and the planetocentric latitude of the centre of the disc (Saturn: the rings' tilt).
//
// Times are Julian dates in UTC. TT - UTC is taken as 69.184 s (37 leap seconds: right from 2017 until the next one,
// and what Horizons assumes for the future; before 2015 Espenak and Meeus's Delta T). "Of date" is the true equator
// and equinox of date, what mounts call JNow. Everything here may be called from any thread.
#pragma once

#include <chrono>
#include <optional>
#include <string_view>
#include <vector>

namespace slopcap::analysis {

/// (The first six keep their values: the automatic target's tables are indexed by them.)
enum class Body { Moon, Mars, Jupiter, Saturn, Uranus, Neptune, Sun, Mercury, Venus };
/// The six the automatic target tells apart (analysis/identify.hpp).
inline constexpr Body kBodies[] = {Body::Moon, Body::Mars, Body::Jupiter, Body::Saturn, Body::Uranus, Body::Neptune};
/// Every body there is an ephemeris for, as a list would show them.
inline constexpr Body kAllBodies[] = {Body::Sun,  Body::Moon,    Body::Mercury, Body::Venus,  Body::Mars,
                                      Body::Jupiter, Body::Saturn, Body::Uranus,  Body::Neptune};
const char* bodyName(Body b);   ///< "Moon", "Jupiter", "Sun", ...
/// The body of that name, whatever its case and with spaces around it ("jupiter", " Moon ", "SUN"); none for any
/// other text.
std::optional<Body> bodyFromName(std::string_view name);

/// Where the observer is.
struct Site {
    double latitude = 0, longitude = 0;   ///< degrees, north and east positive
};

struct BodyPosition {
    double ra = 0;              ///< hours, geocentric, apparent, equinox of date
    double dec = 0;             ///< degrees
    double distanceAu = 0;      ///< from Earth
    double diameterArcsec = 0;  ///< equatorial diameter of the globe (Saturn without its rings)
    double ringTiltDeg = 0;     ///< Saturn: the rings' opening as seen from Earth (0 = edge-on, + = north face); 0 for the others
    double illuminated = 1;     ///< fraction of the disc that is lit: the Moon's phase, Mars down to ~0.84
};

/// Julian date (UTC) of a time point, and back.
double julianDate(std::chrono::system_clock::time_point t);
std::chrono::system_clock::time_point timeOfJulianDate(double jdUtc);

/// Where the body is at `jdUtc`, seen from the Earth's centre (bodyState() says more, and for a site).
BodyPosition bodyPosition(Body b, double jdUtc);

/// Angle between two directions (RA in hours, Dec in degrees), in degrees.
double separationDeg(double ra1, double dec1, double ra2, double dec2);

/// Altitude above the horizon (degrees, no refraction) of RA/Dec of date, at a site (latitude, longitude east
/// positive, degrees).
double altitudeDeg(double ra, double dec, double jdUtc, double latitude, double longitude);

/// Local mean sidereal time, degrees 0..360, at a longitude (east positive).
double localSiderealDeg(double jdUtc, double longitude);

/// RA (hours) / Dec (degrees) between J2000 and the equator and equinox of date (for mounts that speak J2000):
/// precession and nutation, each the other's exact inverse.
void j2000ToDate(double& ra, double& dec, double jdUtc);
void dateToJ2000(double& ra, double& dec, double jdUtc);

// ---------------------------------------------------------------- a body at a moment

/// Where a body stands over a site's horizon.
struct SkyPosition {
    double altitudeDeg = 0;           ///< of the body's centre, as if there were no air
    double apparentAltitudeDeg = 0;   ///< as the air lifts it (Saemundsson's formula: 1010 hPa, 10 °C); means little below the horizon
    double azimuthDeg = 0;            ///< from north through east, 0..360 (refraction leaves it alone)
    double hourAngleHours = 0;        ///< -12..12: negative east of the meridian, positive west of it
    std::optional<double> airmass;    ///< Kasten and Young (1989) at the apparent altitude; none below the horizon
};

struct BodyState {
    Body body = Body::Moon;
    double jdUtc = 0;
    bool fromSite = false;        ///< seen from a site (else from the Earth's centre: up to 1° different for the Moon)

    // ---- where: the apparent place (light-time and aberration allowed for)
    double ra = 0;                ///< hours, of date (JNow): what Mount::goTo takes
    double dec = 0;               ///< degrees, of date
    double raJ2000 = 0;           ///< hours: the same direction on J2000 axes, what dateToJ2000() makes of ra / dec (so
    double decJ2000 = 0;          ///< within aberration, 20", of the place a J2000 chart shows)
    double distanceAu = 0;        ///< from the observer

    // ---- what it looks like
    double diameterArcsec = 0;    ///< equatorial diameter (WGCCRE radii; Saturn's globe, the Sun's photosphere)
    double magnitude = 0;         ///< visual (Saturn with its rings), as from the Earth's centre
    double illuminated = 1;       ///< lit fraction of the disc, 0..1
    double phaseAngleDeg = 0;     ///< Sun - body - observer, 0 = full (the Sun: 0)
    double ringTiltDeg = 0;       ///< Saturn: the rings' opening (0 = edge-on, + = their north face shows); 0 for the others
    double poleAngleDeg = 0;      ///< position angle of the body's north pole: from celestial north of date through east, 0..360
    double subEarthLatitudeDeg = 0;   ///< planetocentric latitude of the centre of the disc (+ = the north pole tips toward us)
    /// Central meridians, degrees 0..360, west longitudes (see the top of this file). Jupiter: Systems I, II and III;
    /// Saturn: I and III (no II); Mars: `cm`. None for the other bodies.
    std::optional<double> cm1, cm2, cm3, cm;
    /// The Moon only: libration (the selenographic longitude, east positive, -180..180, and latitude of the centre of
    /// the disc) and the Sun's selenographic colongitude, 0..360.
    std::optional<double> librationLongitudeDeg, librationLatitudeDeg, colongitudeDeg;

    // ---- over the site's horizon (only with a site)
    std::optional<SkyPosition> sky;

    // ---- its own motion against the stars, per SI second (from the site when one is given: the Moon's parallax
    //      changes as the Earth turns), from the apparent places 30 s before and after
    double raRate = 0;            ///< arcsec/s on the sky, east positive: dRA/dt · cos(Dec) (Horizons' dRA*cosD / 3600)
    double decRate = 0;           ///< arcsec/s, north positive: dDec/dt
    /// The same as Mount::setRateOffsets(ra, dec) takes them, to follow the body with the SIDEREAL rate chosen:
    /// arcsec per SI second, RA as an angle about the polar axis (15" = 1 s of time: dRA/dt, no cos Dec) and Dec,
    /// dDec/dt. POSITIVE WHEN THE COORDINATE GROWS: the Moon, moving east, has about +0.5 in RA, and the mount then
    /// turns west that much SLOWER than sidereal. That is the sign OnStepX gives :SXTR / :SXTD (its Mount.cpp takes
    /// the RA offset off the hour-angle rate), where the one driver with rate offsets sends these numbers as they
    /// are. Not yet tried on a mount.
    double mountRaOffset = 0, mountDecOffset = 0;
};

/// The body at `jdUtc`: from `site` when given, else from the Earth's centre (then without `sky`).
BodyState bodyState(Body b, double jdUtc, const std::optional<Site>& site = std::nullopt);

// ---------------------------------------------------------------- when

/// The next of each after a time (Julian dates, UTC). Rise and set: the upper limb of the Sun and the Moon, the
/// centre of a planet, on a sea horizon with 34' of refraction; none when it doesn't happen within `withinDays`
/// (the Sun near the poles). Transit: across the meridian, at its highest.
struct RiseTransitSet {
    std::optional<double> rise, transit, set;
    double transitAltitudeDeg = 0;   ///< at the transit, without refraction
};
RiseTransitSet riseTransitSet(Body b, double jdUtc, const Site& site, double withinDays = 2.0);

/// The Sun's part in a night: sunset and sunrise, and when the Sun's centre passes 6°, 12° and 18° below the horizon
/// (civil, nautical, astronomical twilight; no refraction, by convention). Julian dates, UTC; none for what doesn't
/// happen that night (a summer night that never gets that dark, the midnight Sun, the polar night).
struct Night {
    std::optional<double> sunset, civilDusk, nauticalDusk, astronomicalDusk;     ///< the evening, in this order
    std::optional<double> astronomicalDawn, nauticalDawn, civilDawn, sunrise;    ///< the morning after, in this order
    double sunAltitudeDeg = 0;   ///< the Sun's at `jdUtc`, no refraction (with no events: always dark, or always light?)
};
/// The night around `jdUtc`: from one local noon to the next, the one under way, or the coming one once the morning's
/// last event (sunrise, or the last dawn there is) has passed. Darkness for deep-sky standards runs from
/// astronomicalDusk to astronomicalDawn; planets are worked from sunset to sunrise, and before and after.
Night night(double jdUtc, const Site& site);

/// The body's altitude and azimuth (no refraction) at `samples` evenly spaced moments from `jdFrom` to `jdTo`
/// inclusive, for a graph. Fewer than 2 samples: one, at `jdFrom`.
struct SkyPoint {
    double jdUtc = 0, altitudeDeg = 0, azimuthDeg = 0;
};
std::vector<SkyPoint> altitudeCurve(Body b, const Site& site, double jdFrom, double jdTo, int samples);

// ---------------------------------------------------------------- how long a recording may be

/// What turns the detail on the disc, in hours: Mars 24.62, Jupiter 9.84 and Saturn 10.23 (their equatorial System I,
/// the fastest), Uranus 17.24, Neptune 16.11, Mercury 1407.5, and Venus 96: its cloud tops' four days, which is what
/// a camera sees, not the globe's 243 days. None for the Moon (libration is slow) and the Sun.
std::optional<double> rotationPeriodHours(Body b);

/// The smear a recording may have, arcseconds: the larger of the telescope's Dawes limit (116" / aperture in mm) and
/// `pixels` pixels at the image scale. A part that isn't known (0) is left out.
double allowedSmearArcsec(double apertureMm, double pixels, double arcsecPerPixel);

/// The longest recording, seconds, before rotation moves the centre of the disc by `smearArcsec`:
/// T = s · P / (π · D), with the body's rotation period P and apparent diameter D (the centre of the disc moves
/// π · D per turn). None for the Moon and the Sun, or without a diameter or a smear.
std::optional<double> longestRecordingSeconds(Body b, double diameterArcsec, double smearArcsec);

// ---------------------------------------------------------------- the whole sky at once

/// A direction on the sky as a unit vector. On equatorial axes: x to the equinox, y to RA 6 h, z to the north pole.
struct Direction {
    double x = 0, y = 0, z = 0;
};
/// The direction of RA (hours) / Dec (degrees), and back (RA 0..24).
Direction directionOf(double raHours, double decDegrees);
void raDecOf(const Direction& d, double& raHours, double& decDegrees);

/// The sky over a site at one moment, for a chart with thousands of stars (analysis/stars.hpp): three matrices worked
/// out once, after which a star costs one of them, not a precession, a nutation and a sidereal time of its own.
/// Rows are the new axes written on the old ones.
struct SkyFrame {
    double jdUtc = 0;
    double toDate[3][3] = {};          ///< J2000 axes to the true equator and equinox of date (precession and nutation)
    double toHorizon[3][3] = {};       ///< axes of date to the site's horizon: x north, y east, z up
    double j2000ToHorizon[3][3] = {};  ///< the two in one
    Direction aberration;              ///< the Earth's velocity over the speed of light, on J2000 axes (20" at most)

    /// A star's catalogue place (a J2000 direction) as it is seen now: with the annual aberration, on the axes of date
    /// (what Mount::goTo takes, through raDecOf()), and over the horizon. No proper motion, parallax or refraction.
    Direction starOfDate(const Direction& j2000) const;
    Direction starOverHorizon(const Direction& j2000) const;
    /// A place of date (a body's from bodyState(), the mount's) over the horizon.
    Direction overHorizon(const Direction& ofDate) const;
};
SkyFrame skyFrame(double jdUtc, const Site& site);

/// Of a direction over the horizon (x north, y east, z up): its altitude, and its azimuth from north through east,
/// 0..360, in degrees.
double altitudeOf(const Direction& overHorizon);
double azimuthOf(const Direction& overHorizon);

}  // namespace slopcap::analysis
