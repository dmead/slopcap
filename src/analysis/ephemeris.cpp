#include "analysis/ephemeris.hpp"

#include <astronomy.h>

#include <algorithm>
#include <cctype>
#include <cmath>

// TT - UT in seconds for Astronomy Engine, in place of its extrapolation (75 s by 2026, where the clocks say 69.184):
// 69.184 s (TAI - UTC = 37 s, + 32.184 s) since 2017 and until the next leap second, Espenak and Meeus's Delta T
// before it reaches that value (2015), so the function has no step in it. The Moon moves 0.5" a second.
extern "C" {
static double slopcapTtMinusUt(double ut) {
    const double model = Astronomy_DeltaT_EspenakMeeus(ut);
    return ut > 0 ? std::min(model, 69.184) : model;   // (ut: days from J2000; before 2000 the model alone)
}
}

namespace slopcap::analysis {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180.0;
constexpr double kJ2000 = 2451545.0;
constexpr double kRateSpan = 60.0;   ///< seconds between the two places a rate of motion is taken from

struct Vec {
    double x = 0, y = 0, z = 0;
};
Vec operator-(const Vec& a, const Vec& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec operator*(const Vec& a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec cross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double length(const Vec& a) { return std::sqrt(dot(a, a)); }
Vec unit(const Vec& a) { return a * (1.0 / length(a)); }
Vec vec(const astro_vector_t& v) { return {v.x, v.y, v.z}; }

double wrap360(double deg) {
    const double w = std::fmod(deg, 360.0);
    return w < 0 ? w + 360.0 : w;
}
double wrap180(double deg) {
    const double w = wrap360(deg);
    return w > 180.0 ? w - 360.0 : w;
}
double wrap24(double hours) {
    const double w = std::fmod(hours, 24.0);
    return w < 0 ? w + 24.0 : w;
}

/// Equatorial radius, km: the IAU WGCCRE's (2015 report; the Sun's is the IAU's nominal radius).
double equatorialRadiusKm(Body b) {
    switch (b) {
        case Body::Sun: return 695700.0;
        case Body::Moon: return 1737.4;
        case Body::Mercury: return 2440.53;
        case Body::Venus: return 6051.8;
        case Body::Mars: return 3396.19;
        case Body::Jupiter: return 71492.0;
        case Body::Saturn: return 60268.0;
        case Body::Uranus: return 25559.0;
        case Body::Neptune: return 24764.0;
    }
    return 0;
}

astro_body_t astroBody(Body b) {
    switch (b) {
        case Body::Sun: return BODY_SUN;
        case Body::Moon: return BODY_MOON;
        case Body::Mercury: return BODY_MERCURY;
        case Body::Venus: return BODY_VENUS;
        case Body::Mars: return BODY_MARS;
        case Body::Jupiter: return BODY_JUPITER;
        case Body::Saturn: return BODY_SATURN;
        case Body::Uranus: return BODY_URANUS;
        case Body::Neptune: return BODY_NEPTUNE;
    }
    return BODY_INVALID;
}

/// Astronomy Engine's time for a Julian date (UTC), with the TT - UT above.
astro_time_t timeAt(double jdUtc) {
    static const bool set = (Astronomy_SetDeltaTFunction(slopcapTtMinusUt), true);
    (void)set;
    return Astronomy_TimeFromDays(jdUtc - kJ2000);
}
double julianDateOf(const astro_time_t& t) { return t.ut + kJ2000; }

astro_observer_t observerAt(const Site& s) { return Astronomy_MakeObserver(s.latitude, s.longitude, 0.0); }

/// From the observer (the site, else the Earth's centre) to the body, AU on J2000 axes: where the light arriving at
/// `t` left it, with or without aberration.
Vec toBody(astro_body_t body, astro_time_t& t, const std::optional<Site>& site, astro_aberration_t aberration) {
    Vec v = vec(Astronomy_GeoVector(body, t, aberration));
    if (site) v = v - vec(Astronomy_ObserverVector(&t, observerAt(*site), EQUATOR_J2000));
    return v;
}

Vec rotate(const astro_rotation_t& r, const Vec& v) {
    return {r.rot[0][0] * v.x + r.rot[1][0] * v.y + r.rot[2][0] * v.z, r.rot[0][1] * v.x + r.rot[1][1] * v.y + r.rot[2][1] * v.z,
            r.rot[0][2] * v.x + r.rot[1][2] * v.y + r.rot[2][2] * v.z};
}

struct RaDec {
    double ra = 0, dec = 0;   ///< hours 0..24, degrees
};
RaDec raDec(const Vec& v) {
    return {wrap24(std::atan2(v.y, v.x) / kDeg / 15.0), std::asin(std::clamp(v.z / length(v), -1.0, 1.0)) / kDeg};
}
Vec direction(double raHours, double decDeg) {
    const double a = raHours * 15.0 * kDeg, d = decDeg * kDeg;
    return {std::cos(d) * std::cos(a), std::cos(d) * std::sin(a), std::sin(d)};
}

/// The apparent place of date: from the site, else the Earth's centre.
RaDec apparentOfDate(astro_body_t body, astro_time_t& t, const std::optional<Site>& site) {
    return raDec(rotate(Astronomy_Rotation_EQJ_EQD(&t), toBody(body, t, site, ABERRATION)));
}

/// Altitude and azimuth of a place of date over a site, no refraction.
astro_horizon_t horizon(astro_time_t& t, const Site& site, const RaDec& p) {
    return Astronomy_Horizon(&t, observerAt(site), p.ra, p.dec, REFRACTION_NONE);
}

/// Relative airmass at an apparent altitude (Kasten and Young, Applied Optics 28, 4735, 1989).
double airmassAt(double apparentAltitudeDeg) {
    const double h = apparentAltitudeDeg;
    return 1.0 / (std::sin(h * kDeg) + 0.50572 * std::pow(h + 6.07995, -1.6364));
}

/// A direction in a body's own frame: the angle from the ascending node of its equator on the J2000 equator, eastward
/// about its north pole (the angle the prime meridian's W is counted from), and the planetocentric latitude. Degrees.
struct BodyFrame {
    Vec north, node, east;   ///< the pole; the node; 90° on from the node along the equator
    double w = 0;            ///< the prime meridian's angle from the node, degrees (the WGCCRE's W)
    double nodeAngle(const Vec& dir) const { return std::atan2(dot(dir, east), dot(dir, node)) / kDeg; }
    double latitude(const Vec& dir) const { return std::asin(std::clamp(dot(dir, north), -1.0, 1.0)) / kDeg; }
};
BodyFrame bodyFrame(astro_body_t body, astro_time_t& t) {
    const astro_axis_t axis = Astronomy_RotationAxis(body, &t);
    BodyFrame f;
    f.north = vec(axis.north);
    const double a0 = axis.ra * 15.0 * kDeg;
    f.node = {-std::sin(a0), std::cos(a0), 0.0};
    f.east = cross(f.north, f.node);
    f.w = axis.spin;
    return f;
}

std::optional<double> found(const astro_search_result_t& r) {
    return r.status == ASTRO_SUCCESS ? std::optional<double>(julianDateOf(r.time)) : std::nullopt;
}

/// The night between the Sun's upper culmination at `noon` and the next one.
Night nightAfter(astro_time_t noon, const astro_observer_t& obs) {
    Night n;
    const auto midnight = Astronomy_SearchHourAngleEx(BODY_SUN, obs, 12.0, noon, +1);
    if (midnight.status != ASTRO_SUCCESS) return n;
    const auto nextNoon = Astronomy_SearchHourAngleEx(BODY_SUN, obs, 0.0, midnight.time, +1);
    if (nextNoon.status != ASTRO_SUCCESS) return n;
    const double evening = midnight.time.ut - noon.ut, morning = nextNoon.time.ut - midnight.time.ut;
    auto down = [&](double altitude) { return found(Astronomy_SearchAltitude(BODY_SUN, obs, DIRECTION_SET, noon, evening, altitude)); };
    auto up = [&](double altitude) { return found(Astronomy_SearchAltitude(BODY_SUN, obs, DIRECTION_RISE, midnight.time, morning, altitude)); };
    n.sunset = found(Astronomy_SearchRiseSet(BODY_SUN, obs, DIRECTION_SET, noon, evening));
    n.civilDusk = down(-6.0);
    n.nauticalDusk = down(-12.0);
    n.astronomicalDusk = down(-18.0);
    n.astronomicalDawn = up(-18.0);
    n.nauticalDawn = up(-12.0);
    n.civilDawn = up(-6.0);
    n.sunrise = found(Astronomy_SearchRiseSet(BODY_SUN, obs, DIRECTION_RISE, midnight.time, morning));
    return n;
}

}  // namespace

const char* bodyName(Body b) {
    switch (b) {
        case Body::Moon: return "Moon";
        case Body::Mars: return "Mars";
        case Body::Jupiter: return "Jupiter";
        case Body::Saturn: return "Saturn";
        case Body::Uranus: return "Uranus";
        case Body::Neptune: return "Neptune";
        case Body::Sun: return "Sun";
        case Body::Mercury: return "Mercury";
        case Body::Venus: return "Venus";
    }
    return "";
}

std::optional<Body> bodyFromName(std::string_view name) {
    auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    while (!name.empty() && space(name.front())) name.remove_prefix(1);
    while (!name.empty() && space(name.back())) name.remove_suffix(1);
    for (auto b : kAllBodies) {
        const std::string_view n = bodyName(b);
        if (std::equal(n.begin(), n.end(), name.begin(), name.end(), [](char x, char y) {
                return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
            }))
            return b;
    }
    return std::nullopt;
}

double julianDate(std::chrono::system_clock::time_point t) {
    const double s = std::chrono::duration<double>(t.time_since_epoch()).count();
    return 2440587.5 + s / 86400.0;   // the Unix epoch
}

std::chrono::system_clock::time_point timeOfJulianDate(double jdUtc) {
    const std::chrono::duration<double> s((jdUtc - 2440587.5) * 86400.0);
    return std::chrono::system_clock::time_point(std::chrono::duration_cast<std::chrono::system_clock::duration>(s));
}

BodyState bodyState(Body b, double jdUtc, const std::optional<Site>& site) {
    const astro_body_t body = astroBody(b);
    astro_time_t t = timeAt(jdUtc);
    BodyState out;
    out.body = b;
    out.jdUtc = jdUtc;
    out.fromSite = site.has_value();

    // ---- where
    const astro_rotation_t toDate = Astronomy_Rotation_EQJ_EQD(&t);
    const Vec apparent = toBody(body, t, site, ABERRATION);
    const RaDec ofDate = raDec(rotate(toDate, apparent)), j2000 = raDec(apparent);
    out.ra = ofDate.ra, out.dec = ofDate.dec;
    out.raJ2000 = j2000.ra, out.decJ2000 = j2000.dec;
    const Vec line = toBody(body, t, site, NO_ABERRATION);   // the geometry of what is seen: light-time only
    out.distanceAu = length(line);
    out.diameterArcsec = 2.0 * std::asin(std::min(1.0, equatorialRadiusKm(b) / (out.distanceAu * KM_PER_AU))) / kDeg * 3600.0;

    // ---- what it looks like: the body as it was when the light left it
    astro_time_t left = Astronomy_AddDays(t, -out.distanceAu / C_AUDAY);
    const Vec toObserver = unit(line) * -1.0;
    Vec toSun{};
    if (b != Body::Sun) {
        toSun = unit(vec(Astronomy_HelioVector(body, left))) * -1.0;
        out.phaseAngleDeg = std::acos(std::clamp(dot(toSun, toObserver), -1.0, 1.0)) / kDeg;
        out.illuminated = (1.0 + std::cos(out.phaseAngleDeg * kDeg)) / 2.0;
    }
    if (const astro_illum_t illum = Astronomy_Illumination(body, t); illum.status == ASTRO_SUCCESS) out.magnitude = illum.mag;

    const BodyFrame frame = bodyFrame(body, left);
    out.subEarthLatitudeDeg = frame.latitude(toObserver);
    const double node = frame.nodeAngle(toObserver);   // of the meridian facing the observer
    const double days = left.tt;                       // from J2000, as the IAU's W expressions count them
    switch (b) {
        case Body::Jupiter:
            out.cm1 = wrap360(67.1 + 877.900 * days - node);
            out.cm2 = wrap360(43.3 + 870.270 * days - node);
            out.cm3 = wrap360(frame.w - node);
            break;
        case Body::Saturn:
            out.ringTiltDeg = out.subEarthLatitudeDeg;
            out.cm1 = wrap360(227.2037 + 844.3 * days - node);
            out.cm3 = wrap360(frame.w - node);
            break;
        case Body::Mars: out.cm = wrap360(frame.w - node); break;
        case Body::Moon:
            out.librationLongitudeDeg = wrap180(node - frame.w);
            out.librationLatitudeDeg = out.subEarthLatitudeDeg;
            out.colongitudeDeg = wrap360(90.0 - (frame.nodeAngle(toSun) - frame.w));
            break;
        case Body::Sun:
        case Body::Mercury:
        case Body::Venus:
        case Body::Uranus:
        case Body::Neptune: break;
    }
    // The pole's position angle: its direction against north and east on the sky at the body's place, of date.
    {
        const double a = out.ra * 15.0 * kDeg, d = out.dec * kDeg;
        const Vec pole = rotate(toDate, frame.north);
        const Vec east{-std::sin(a), std::cos(a), 0.0}, north{-std::sin(d) * std::cos(a), -std::sin(d) * std::sin(a), std::cos(d)};
        out.poleAngleDeg = wrap360(std::atan2(dot(pole, east), dot(pole, north)) / kDeg);
    }

    // ---- over the horizon
    if (site) {
        const astro_horizon_t h = horizon(t, *site, ofDate);
        SkyPosition sky;
        sky.altitudeDeg = h.altitude;
        sky.azimuthDeg = h.azimuth;
        sky.apparentAltitudeDeg = h.altitude + Astronomy_Refraction(REFRACTION_NORMAL, h.altitude);
        const double ha = wrap24(Astronomy_SiderealTime(&t) + site->longitude / 15.0 - out.ra);
        sky.hourAngleHours = ha > 12.0 ? ha - 24.0 : ha;
        if (sky.apparentAltitudeDeg >= 0) sky.airmass = airmassAt(sky.apparentAltitudeDeg);
        out.sky = sky;
    }

    // ---- its own motion: the apparent place a little before and a little after
    {
        astro_time_t t1 = timeAt(jdUtc - kRateSpan / 2 / 86400.0), t2 = timeAt(jdUtc + kRateSpan / 2 / 86400.0);
        const RaDec p1 = apparentOfDate(body, t1, site), p2 = apparentOfDate(body, t2, site);
        const double dRa = wrap180((p2.ra - p1.ra) * 15.0) * 3600.0 / kRateSpan;   // arcsec of RA per second
        out.decRate = (p2.dec - p1.dec) * 3600.0 / kRateSpan;
        out.raRate = dRa * std::cos(out.dec * kDeg);
        out.mountRaOffset = dRa;   // (the sign OnStepX's :SXTR takes: see the header)
        out.mountDecOffset = out.decRate;
    }
    return out;
}

BodyPosition bodyPosition(Body b, double jdUtc) {
    const BodyState s = bodyState(b, jdUtc);
    BodyPosition out;
    out.ra = s.ra, out.dec = s.dec;
    out.distanceAu = s.distanceAu;
    out.diameterArcsec = s.diameterArcsec;
    out.ringTiltDeg = s.ringTiltDeg;
    out.illuminated = s.illuminated;
    return out;
}

double separationDeg(double ra1, double dec1, double ra2, double dec2) {
    const double a1 = ra1 * 15 * kDeg, d1 = dec1 * kDeg, a2 = ra2 * 15 * kDeg, d2 = dec2 * kDeg;
    // haversine: stable for small angles
    const double h = std::pow(std::sin((d2 - d1) / 2), 2) + std::cos(d1) * std::cos(d2) * std::pow(std::sin((a2 - a1) / 2), 2);
    return 2 * std::asin(std::min(1.0, std::sqrt(h))) / kDeg;
}

double localSiderealDeg(double jdUtc, double longitude) {
    // Greenwich mean sidereal time (IAU 1982, as in Meeus 12.4)
    const double t = (jdUtc - kJ2000) / 36525.0;
    const double gmst = 280.46061837 + 360.98564736629 * (jdUtc - kJ2000) + 0.000387933 * t * t - t * t * t / 38710000.0;
    return wrap360(gmst + longitude);
}

double altitudeDeg(double ra, double dec, double jdUtc, double latitude, double longitude) {
    astro_time_t t = timeAt(jdUtc);
    return horizon(t, Site{latitude, longitude}, RaDec{ra, dec}).altitude;
}

void j2000ToDate(double& ra, double& dec, double jdUtc) {
    astro_time_t t = timeAt(jdUtc);
    const RaDec p = raDec(rotate(Astronomy_Rotation_EQJ_EQD(&t), direction(ra, dec)));
    ra = p.ra, dec = p.dec;
}

void dateToJ2000(double& ra, double& dec, double jdUtc) {
    astro_time_t t = timeAt(jdUtc);
    const RaDec p = raDec(rotate(Astronomy_Rotation_EQD_EQJ(&t), direction(ra, dec)));
    ra = p.ra, dec = p.dec;
}

RiseTransitSet riseTransitSet(Body b, double jdUtc, const Site& site, double withinDays) {
    const astro_body_t body = astroBody(b);
    const astro_observer_t obs = observerAt(site);
    const astro_time_t t = timeAt(jdUtc);
    RiseTransitSet out;
    out.rise = found(Astronomy_SearchRiseSet(body, obs, DIRECTION_RISE, t, withinDays));
    out.set = found(Astronomy_SearchRiseSet(body, obs, DIRECTION_SET, t, withinDays));
    if (auto transit = Astronomy_SearchHourAngleEx(body, obs, 0.0, t, +1); transit.status == ASTRO_SUCCESS) {
        out.transit = julianDateOf(transit.time);
        out.transitAltitudeDeg = horizon(transit.time, site, apparentOfDate(body, transit.time, site)).altitude;
    }
    return out;
}

Night night(double jdUtc, const Site& site) {
    const astro_observer_t obs = observerAt(site);
    astro_time_t t = timeAt(jdUtc);
    Night n;
    const auto noon = Astronomy_SearchHourAngleEx(BODY_SUN, obs, 0.0, t, -1);   // the Sun's last upper culmination
    if (noon.status == ASTRO_SUCCESS) {
        n = nightAfter(noon.time, obs);
        // once the morning's last event has passed, it is the coming night that matters
        const auto last = n.sunrise ? n.sunrise : n.civilDawn ? n.civilDawn : n.nauticalDawn ? n.nauticalDawn : n.astronomicalDawn;
        if (last && jdUtc > *last) {
            const auto nextNoon = Astronomy_SearchHourAngleEx(BODY_SUN, obs, 0.0, t, +1);
            if (nextNoon.status == ASTRO_SUCCESS) n = nightAfter(nextNoon.time, obs);
        }
    }
    n.sunAltitudeDeg = horizon(t, site, apparentOfDate(BODY_SUN, t, site)).altitude;
    return n;
}

std::vector<SkyPoint> altitudeCurve(Body b, const Site& site, double jdFrom, double jdTo, int samples) {
    const astro_body_t body = astroBody(b);
    const int n = std::max(1, samples);
    std::vector<SkyPoint> out;
    out.reserve(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double jd = n > 1 ? jdFrom + (jdTo - jdFrom) * i / (n - 1) : jdFrom;
        astro_time_t t = timeAt(jd);
        const astro_horizon_t h = horizon(t, site, apparentOfDate(body, t, site));
        out.push_back({jd, h.altitude, h.azimuth});
    }
    return out;
}

std::optional<double> rotationPeriodHours(Body b) {
    switch (b) {
        case Body::Mercury: return 1407.51;   // 58.646 days
        case Body::Venus: return 96.0;        // the cloud tops' retrograde super-rotation, about four days
        case Body::Mars: return 24.6229;      // 24 h 37 m 22.7 s
        case Body::Jupiter: return 9.8417;    // System I: 9 h 50 m 30.0 s
        case Body::Saturn: return 10.2333;    // System I: 10 h 14 m 00 s
        case Body::Uranus: return 17.24;
        case Body::Neptune: return 16.11;
        case Body::Moon:
        case Body::Sun: break;
    }
    return std::nullopt;
}

double allowedSmearArcsec(double apertureMm, double pixels, double arcsecPerPixel) {
    const double dawes = apertureMm > 0 ? 116.0 / apertureMm : 0.0;
    const double sampled = pixels > 0 && arcsecPerPixel > 0 ? pixels * arcsecPerPixel : 0.0;
    return std::max(dawes, sampled);
}

std::optional<double> longestRecordingSeconds(Body b, double diameterArcsec, double smearArcsec) {
    const auto period = rotationPeriodHours(b);
    if (!period || !(diameterArcsec > 0) || !(smearArcsec > 0)) return std::nullopt;
    return smearArcsec * *period * 3600.0 / (kPi * diameterArcsec);
}

// ---------------------------------------------------------------- the whole sky at once

namespace {

Direction apply(const double m[3][3], const Direction& d) {
    return {m[0][0] * d.x + m[0][1] * d.y + m[0][2] * d.z, m[1][0] * d.x + m[1][1] * d.y + m[1][2] * d.z,
            m[2][0] * d.x + m[2][1] * d.y + m[2][2] * d.z};
}

Direction aberrated(const Direction& d, const Direction& v) {
    const Vec u = unit({d.x + v.x, d.y + v.y, d.z + v.z});
    return {u.x, u.y, u.z};
}

}  // namespace

Direction directionOf(double raHours, double decDegrees) {
    const Vec v = direction(raHours, decDegrees);
    return {v.x, v.y, v.z};
}

void raDecOf(const Direction& d, double& raHours, double& decDegrees) {
    const RaDec p = raDec({d.x, d.y, d.z});
    raHours = p.ra, decDegrees = p.dec;
}

Direction SkyFrame::starOfDate(const Direction& j2000) const { return apply(toDate, aberrated(j2000, aberration)); }

Direction SkyFrame::starOverHorizon(const Direction& j2000) const { return apply(j2000ToHorizon, aberrated(j2000, aberration)); }

Direction SkyFrame::overHorizon(const Direction& ofDate) const { return apply(toHorizon, ofDate); }

SkyFrame skyFrame(double jdUtc, const Site& site) {
    astro_time_t t = timeAt(jdUtc);
    SkyFrame f;
    f.jdUtc = jdUtc;
    // (Astronomy Engine's matrices are indexed [column][row], and its horizon's y axis points west)
    const astro_rotation_t date = Astronomy_Rotation_EQJ_EQD(&t), local = Astronomy_Rotation_EQD_HOR(&t, observerAt(site));
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col) {
            f.toDate[row][col] = date.rot[col][row];
            f.toHorizon[row][col] = (row == 1 ? -1.0 : 1.0) * local.rot[col][row];
        }
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col)
            f.j2000ToHorizon[row][col] =
                f.toHorizon[row][0] * f.toDate[0][col] + f.toHorizon[row][1] * f.toDate[1][col] + f.toHorizon[row][2] * f.toDate[2][col];
    const astro_state_vector_t earth = Astronomy_BaryState(BODY_EARTH, t);   // (AU a day, on J2000 axes)
    if (earth.status == ASTRO_SUCCESS) f.aberration = {earth.vx / C_AUDAY, earth.vy / C_AUDAY, earth.vz / C_AUDAY};
    return f;
}

double altitudeOf(const Direction& overHorizon) { return std::asin(std::clamp(overHorizon.z, -1.0, 1.0)) / kDeg; }

double azimuthOf(const Direction& overHorizon) { return wrap360(std::atan2(overHorizon.y, overHorizon.x) / kDeg); }

}  // namespace slopcap::analysis
