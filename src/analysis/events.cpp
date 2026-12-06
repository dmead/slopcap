#include "analysis/events.hpp"

#include <astronomy.h>

#include <algorithm>
#include <cmath>

namespace slopcap::analysis {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180.0;
constexpr double kJ2000 = 2451545.0;
constexpr double kArcsec = 180.0 * 3600.0 / kPi;                                           ///< arcseconds in a radian
constexpr double kJupiterRadius = JUPITER_EQUATORIAL_RADIUS_KM / KM_PER_AU;                ///< equatorial, AU
constexpr double kJupiterStretch = JUPITER_EQUATORIAL_RADIUS_KM / JUPITER_POLAR_RADIUS_KM; ///< what makes the globe a sphere
constexpr double kMoonRadiusKm = 1737.4;                                                   ///< the Moon's (IAU)
constexpr double kStep = 2.0 / 1440.0;         ///< days between the looks an event is caught by
constexpr double kFound = 0.25 / 86400.0;      ///< an event's time is closed in on to this
constexpr double kSystem2Rate = 870.27;        ///< degrees a day (the IAU's System II)

struct Vec {
    double x = 0, y = 0, z = 0;
};
Vec operator+(const Vec& a, const Vec& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec operator-(const Vec& a, const Vec& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec operator*(const Vec& a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double dot(const Vec& a, const Vec& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec cross(const Vec& a, const Vec& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double length(const Vec& a) { return std::sqrt(dot(a, a)); }
Vec unit(const Vec& a) { return a * (1.0 / length(a)); }
Vec vec(const astro_vector_t& v) { return {v.x, v.y, v.z}; }
Vec position(const astro_state_vector_t& s) { return {s.x, s.y, s.z}; }
Vec velocity(const astro_state_vector_t& s) { return {s.vx, s.vy, s.vz}; }

double wrap360(double deg) {
    const double w = std::fmod(deg, 360.0);
    return w < 0 ? w + 360.0 : w;
}
double wrap180(double deg) {
    const double w = wrap360(deg);
    return w > 180.0 ? w - 360.0 : w;
}

/// Astronomy Engine's time for a Julian date (UTC). The engine takes its TT - UT from a function ephemeris.cpp gives
/// it the first time it makes a time (69.184 s, where the engine's own guess is 75 s by 2026): one call into the
/// ephemeris first, so that it has been given whichever of the two files is used first.
astro_time_t timeAt(double jdUtc) {
    static const bool clockSet = (altitudeDeg(0.0, 0.0, kJ2000, 0.0, 0.0), true);
    (void)clockSet;
    return Astronomy_TimeFromDays(jdUtc - kJ2000);
}

// ---------------------------------------------------------------- Jupiter and its moons as the light shows them

/// Jupiter's globe is flattened. Stretched along its axis by a / c it is a sphere, and a straight line (a line of
/// sight, a ray of sunlight) stays one: the vector in that space, in equatorial radii.
struct Globe {
    Vec pole;
    Vec toSphere(const Vec& v) const { return (v + pole * ((kJupiterStretch - 1.0) * dot(v, pole))) * (1.0 / kJupiterRadius); }
    Vec fromSphere(const Vec& v) const { return (v + pole * ((1.0 / kJupiterStretch - 1.0) * dot(v, pole))) * kJupiterRadius; }
};

/// The straight line from one point to another against the unit sphere at the origin.
struct Pass {
    Vec from, along;
    double miss = 0;    ///< how far from the centre the line passes, radii
    double where = 0;   ///< where on the line it comes nearest: 0 at its start, 1 at its end
    bool hits() const { return miss < 1.0; }
    Vec entry() const { return from + along * (where - std::sqrt(1.0 - miss * miss) / length(along)); }   ///< (only when it hits)
};
Pass pass(const Vec& from, const Vec& to) {
    Pass p;
    p.from = from;
    p.along = to - from;
    p.where = -dot(from, p.along) / dot(p.along, p.along);
    p.miss = length(from + p.along * p.where);
    return p;
}

/// The Jovian system as an observer at the Earth's centre sees it at one moment. Vectors: AU, J2000 equatorial.
struct Scene {
    struct Moon {
        Vec seen;                  ///< from Jupiter's centre (as seen) to the moon (as seen)
        bool onDisc = false;       ///< the line of sight to it meets the globe
        bool inFront = false;      ///< it is nearer than the place the line of sight passes Jupiter's centre
        bool overDaylight = false; ///< in front of the globe where the cloud tops behind it are in sunlight
        bool eclipsed = false;
        bool shadowOnDisc = false;
        Vec shadow;                ///< from Jupiter's centre to the shadow on the cloud tops (with shadowOnDisc)
        bool transit() const { return overDaylight; }
        bool occulted() const { return onDisc && !inFront; }
    };
    Vec toJupiter;          ///< from the observer to Jupiter's centre where the light now arriving left it
    Vec east, north;        ///< on the sky at Jupiter, of date
    Moon moons[4];

    explicit Scene(double jdUtc) {
        astro_time_t now = timeAt(jdUtc);
        const Vec earth = vec(Astronomy_HelioVector(BODY_EARTH, now));

        // Jupiter when the light left it: the light-time and the place settle each other in a few rounds (Jupiter
        // moves 13 km a second: the third round changes nothing a clock could show)
        astro_state_vector_t jupiter{};
        astro_time_t left = now;
        for (int turn = 0; turn < 3; ++turn) {
            jupiter = Astronomy_HelioState(BODY_JUPITER, left);
            left = Astronomy_AddDays(now, -length(position(jupiter) - earth) / C_AUDAY);
        }
        jupiter = Astronomy_HelioState(BODY_JUPITER, left);
        const Vec fromSun = position(jupiter), jupiterMoves = velocity(jupiter);   // AU, AU a day
        toJupiter = fromSun - earth;
        const Vec toObserver = toJupiter * -1.0, toSun = fromSun * -1.0;
        const Vec sunward = unit(toSun), earthward = unit(toObserver);

        // north and east on the sky there, about the pole of date
        const astro_rotation_t r = Astronomy_Rotation_EQD_EQJ(&now);
        const Vec celestialPole{r.rot[2][0], r.rot[2][1], r.rot[2][2]}, line = unit(toJupiter);
        east = unit(cross(celestialPole, line));
        north = cross(line, east);

        const Globe globe{vec(Astronomy_RotationAxis(BODY_JUPITER, &left).north)};
        const Vec observerAt = globe.toSphere(toObserver), sunAt = globe.toSphere(toSun);

        const astro_jupiter_moons_t all = Astronomy_JupiterMoons(left);
        const astro_state_vector_t* states[4] = {&all.io, &all.europa, &all.ganymede, &all.callisto};
        for (int i = 0; i < 4; ++i) {
            const Vec at = position(*states[i]), moves = velocity(*states[i]);   // about Jupiter, when its light left
            Moon& m = moons[i];

            // Where the moon is seen: its light left later than Jupiter's centre's by the time light takes over
            // its distance this side of the centre (earlier, beyond it), and it, and Jupiter, moved meanwhile.
            const double later = dot(at, earthward) / C_AUDAY;
            m.seen = at + (moves + jupiterMoves) * later;
            const Pass sight = pass(observerAt, globe.toSphere(m.seen));
            m.onDisc = sight.hits();
            m.inFront = sight.where > 1.0;
            if (m.onDisc && m.inFront) {   // in transit, if what is behind it is lit: the dark sliver of the disc is not seen
                const Vec behindIt = sight.entry();
                m.overDaylight = dot(sunAt - behindIt, behindIt) > 0;
            }

            // In the shadow? The sunlight due at the moon at that moment passed Jupiter earlier, by the light-time
            // over the moon's distance behind it: the moon and the Sun against Jupiter where it was THEN.
            const double behind = -dot(m.seen, sunward) / C_AUDAY;
            if (behind > 0) {
                const Vec since = jupiterMoves * (behind - later);
                const Pass ray = pass(globe.toSphere(toSun + since), globe.toSphere(m.seen + since));
                m.eclipsed = ray.hits() && ray.where < 1.0;
            }

            // Its shadow on the cloud tops as seen now: cast by the moon where it was when the sunlight passed it,
            // earlier than the light left Jupiter by the light-time from the moon to the shadow (first taken as
            // the moon's distance sunward of the centre, then as it comes out).
            double before = dot(at, sunward) / C_AUDAY;
            for (int turn = 0; turn < 2 && before > 0; ++turn) {
                const Vec cast = at - (moves + jupiterMoves) * before;
                const Pass ray = pass(sunAt, globe.toSphere(cast));
                m.shadowOnDisc = false;
                if (!ray.hits() || ray.where < 1.0) break;
                const Vec spot = ray.entry();                                  // on the unit sphere: its own normal
                m.shadow = globe.fromSphere(spot);
                m.shadowOnDisc = dot(observerAt - spot, spot) > 0;             // on the side turned to us
                before = length(m.shadow - cast) / C_AUDAY;
            }
        }
    }

    /// A point given from Jupiter's centre, as an offset on the sky from the centre of the disc.
    DiscOffset offset(const Vec& fromCentre) const {
        const Vec line = unit(toJupiter), dir = toJupiter + fromCentre;
        const double range = dot(dir, line);
        const double e = dot(dir, east) / range, n = dot(dir, north) / range;   // the tangent plane's, radians
        const double radii = length(toJupiter) / kJupiterRadius;
        return {e * radii, n * radii, e * kArcsec, n * kArcsec};
    }
};

// ---------------------------------------------------------------- events

const char* possessive(JupiterMoon m) {
    switch (m) {
        case JupiterMoon::Io: return "Io's";
        case JupiterMoon::Europa: return "Europa's";
        case JupiterMoon::Ganymede: return "Ganymede's";
        case JupiterMoon::Callisto: return "Callisto's";
    }
    return "";
}

std::string eventText(SkyEventKind kind, std::optional<JupiterMoon> moon) {
    const std::string name = moon ? moonName(*moon) : "";
    switch (kind) {
        case SkyEventKind::ShadowIngress: return std::string(possessive(*moon)) + " shadow comes onto the disc";
        case SkyEventKind::ShadowEgress: return std::string(possessive(*moon)) + " shadow leaves the disc";
        case SkyEventKind::TransitIngress: return name + " moves onto the disc";
        case SkyEventKind::TransitEgress: return name + " moves off the disc";
        case SkyEventKind::EclipseDisappearance: return name + " fades into Jupiter's shadow";
        case SkyEventKind::EclipseReappearance: return name + " comes out of Jupiter's shadow";
        case SkyEventKind::OccultationDisappearance: return name + " goes behind Jupiter";
        case SkyEventKind::OccultationReappearance: return name + " comes out from behind Jupiter";
        case SkyEventKind::RedSpotAppears: return "The Great Red Spot comes into good view";
        case SkyEventKind::RedSpotTransit: return "The Great Red Spot crosses the central meridian";
        case SkyEventKind::RedSpotLeaves: return "The Great Red Spot passes out of good view";
    }
    return {};
}

/// The four things a moon does that have a beginning and an end.
enum Doing { kTransit, kOcculted, kEclipsed, kShadow, kDoings };
bool doing(const Scene::Moon& m, int what) {
    switch (what) {
        case kTransit: return m.transit();
        case kOcculted: return m.occulted();
        case kEclipsed: return m.eclipsed;
        default: return m.shadowOnDisc;
    }
}

void moonEvents(double jdFrom, double jdTo, const JupiterEventOptions& options, std::vector<SkyEvent>& out) {
    const bool wanted[kDoings] = {options.transits, options.occultations, options.eclipses, options.shadowTransits};
    if (!std::any_of(std::begin(wanted), std::end(wanted), [](bool w) { return w; })) return;
    const SkyEventKind begins[kDoings] = {SkyEventKind::TransitIngress, SkyEventKind::OccultationDisappearance,
                                          SkyEventKind::EclipseDisappearance, SkyEventKind::ShadowIngress};
    const SkyEventKind ends[kDoings] = {SkyEventKind::TransitEgress, SkyEventKind::OccultationReappearance,
                                        SkyEventKind::EclipseReappearance, SkyEventKind::ShadowEgress};
    const int steps = std::max(1, static_cast<int>(std::ceil((jdTo - jdFrom) / kStep)));
    Scene before(jdFrom);
    for (int k = 1; k <= steps; ++k) {
        const double t0 = jdFrom + (jdTo - jdFrom) * (k - 1) / steps, t1 = jdFrom + (jdTo - jdFrom) * k / steps;
        const Scene after(t1);
        for (int i = 0; i < 4; ++i) {
            for (int what = 0; what < kDoings; ++what) {
                const bool was = doing(before.moons[i], what);
                if (!wanted[what] || was == doing(after.moons[i], what)) continue;
                double lo = t0, hi = t1;   // it changes between the two: halve the time between until it is found
                Scene::Moon found = after.moons[i];
                while (hi - lo > kFound) {
                    const double mid = (lo + hi) / 2;
                    const Scene s(mid);
                    if (doing(s.moons[i], what) == was) lo = mid;
                    else hi = mid, found = s.moons[i];
                }
                // what cannot be seen: the shadow taking or giving back a moon behind the disc, the limb covering or
                // uncovering one that is in the shadow
                if (what == kEclipsed && found.occulted()) continue;
                if (what == kOcculted && found.eclipsed) continue;
                const SkyEventKind kind = was ? ends[what] : begins[what];
                out.push_back({(lo + hi) / 2, Body::Jupiter, kind, kJupiterMoons[i], eventText(kind, kJupiterMoons[i])});
            }
        }
        before = after;
    }
}

/// The times from `jdFrom` to `jdTo` at which the System II central meridian is `offsetDeg` past the spot.
void redSpotEvents(double jdFrom, double jdTo, const RedSpot& spot, double offsetDeg, SkyEventKind kind, std::vector<SkyEvent>& out) {
    const double perDay = kSystem2Rate - spot.driftDegPerMonth / 30.0;   // how fast the meridian gains on the spot
    auto past = [&](double jd) { return wrap180(redSpotOffsetDeg(jd, spot) - offsetDeg); };
    double t = jdFrom + wrap360(-past(jdFrom)) / perDay;   // the next time, were the Earth standing still
    while (t <= jdTo + 0.01) {
        for (int turn = 0; turn < 4; ++turn) t -= past(t) / perDay;
        if (t >= jdFrom && t <= jdTo) out.push_back({t, Body::Jupiter, kind, std::nullopt, eventText(kind, std::nullopt)});
        t += 360.0 / perDay;
    }
}

}  // namespace

const char* moonName(JupiterMoon m) {
    switch (m) {
        case JupiterMoon::Io: return "Io";
        case JupiterMoon::Europa: return "Europa";
        case JupiterMoon::Ganymede: return "Ganymede";
        case JupiterMoon::Callisto: return "Callisto";
    }
    return "";
}

const char* aspectName(MoonAspect a) {
    switch (a) {
        case MoonAspect::Clear: return "clear";
        case MoonAspect::Transit: return "in transit";
        case MoonAspect::Occulted: return "occulted";
        case MoonAspect::Eclipsed: return "eclipsed";
    }
    return "";
}

std::array<JupiterMoonState, 4> jupiterMoons(double jdUtc) {
    const Scene scene(jdUtc);
    std::array<JupiterMoonState, 4> out;
    for (std::size_t i = 0; i < 4; ++i) {
        const Scene::Moon& m = scene.moons[i];
        JupiterMoonState& s = out[i];
        s.moon = kJupiterMoons[i];
        s.place = scene.offset(m.seen);
        s.inFront = m.inFront;
        s.eclipsed = m.eclipsed;
        s.aspect = m.transit() ? MoonAspect::Transit : m.occulted() ? MoonAspect::Occulted : m.eclipsed ? MoonAspect::Eclipsed : MoonAspect::Clear;
        s.shadowOnDisc = m.shadowOnDisc;
        if (m.shadowOnDisc) s.shadow = scene.offset(m.shadow);
    }
    return out;
}

double RedSpot::longitudeAt(double jdUtc) const { return wrap360(longitudeDeg + driftDegPerMonth * (jdUtc - epochJd) / 30.0); }

double redSpotOffsetDeg(double jdUtc, const RedSpot& spot) {
    return wrap180(bodyState(Body::Jupiter, jdUtc).cm2.value_or(0.0) - spot.longitudeAt(jdUtc));
}

std::vector<SkyEvent> jupiterEvents(double jdFrom, double jdTo, const JupiterEventOptions& options) {
    std::vector<SkyEvent> out;
    if (!(jdTo > jdFrom)) return out;
    moonEvents(jdFrom, jdTo, options, out);
    if (options.redSpot) {
        redSpotEvents(jdFrom, jdTo, options.spot, 0.0, SkyEventKind::RedSpotTransit, out);
        if (options.redSpotWindowDeg > 0 && options.redSpotWindowDeg < 180) {
            redSpotEvents(jdFrom, jdTo, options.spot, -options.redSpotWindowDeg, SkyEventKind::RedSpotAppears, out);
            redSpotEvents(jdFrom, jdTo, options.spot, options.redSpotWindowDeg, SkyEventKind::RedSpotLeaves, out);
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const SkyEvent& a, const SkyEvent& b) { return a.jdUtc < b.jdUtc; });
    return out;
}

// ---------------------------------------------------------------- the Moon's terminator

namespace {

using enum LunarFeatureKind;

// LUNAR-FEATURES-BEGIN
const LunarFeature kLunarFeatures[] = {
    {"Grimaldi", Crater, -5.38, -68.36, 235.00, 1},
    {"Clavius", Crater, -58.62, -14.73, 230.77, 1},
    {"Petavius", Crater, -25.39, 60.78, 184.06, 1},
    {"Ptolemaeus", Crater, -9.16, -1.84, 153.67, 1},
    {"Langrenus", Crater, -8.86, 61.04, 131.98, 1},
    {"Gassendi", Crater, -17.55, -39.96, 111.39, 1},
    {"Alphonsus", Crater, -13.39, -2.85, 110.54, 1},
    {"Plato", Crater, 51.62, -9.38, 100.68, 1},
    {"Theophilus", Crater, -11.45, 26.28, 98.59, 1},
    {"Arzachel", Crater, -18.26, -1.93, 96.99, 1},
    {"Copernicus", Crater, 9.62, -20.08, 96.07, 1},
    {"Posidonius", Crater, 31.88, 29.99, 95.06, 1},
    {"Aristoteles", Crater, 50.24, 17.32, 87.57, 1},
    {"Tycho", Crater, -43.30, -11.22, 85.29, 1},
    {"Archimedes", Crater, 29.72, -3.99, 81.04, 1},
    {"Eratosthenes", Crater, 14.47, -11.32, 58.77, 1},
    {"Aristarchus", Crater, 23.73, -47.49, 39.99, 1},
    {"Kepler", Crater, 8.12, -38.01, 29.49, 1},
    {"Bailly", Crater, -66.82, -68.90, 300.56, 2},
    {"Schickard", Crater, -44.38, -55.11, 212.18, 2},
    {"Janssen", Crater, -44.96, 40.82, 200.65, 2},
    {"Schiller", Crater, -51.72, -39.78, 179.36, 2},
    {"Maginus", Crater, -50.03, -5.98, 155.58, 2},
    {"J. Herschel", Crater, 62.31, -41.86, 154.44, 2},
    {"Longomontanus", Crater, -49.55, -21.88, 145.50, 2},
    {"Pythagoras", Crater, 63.68, -62.98, 144.55, 2},
    {"Hipparchus", Crater, -5.36, 4.91, 143.95, 2},
    {"Vendelinus", Crater, -16.46, 61.55, 141.21, 2},
    {"Furnerius", Crater, -36.00, 60.54, 135.03, 2},
    {"Walther", Crater, -33.25, 0.62, 134.23, 2},
    {"Albategnius", Crater, -11.24, 4.01, 130.84, 2},
    {"Cleomedes", Crater, 27.60, 55.50, 130.77, 2},
    {"Stöfler", Crater, -41.24, 5.93, 129.87, 2},
    {"Regiomontanus", Crater, -28.28, -1.09, 126.64, 2},
    {"Endymion", Crater, 53.61, 56.48, 122.10, 2},
    {"Fracastorius", Crater, -21.36, 33.07, 120.58, 2},
    {"Maurolycus", Crater, -41.77, 13.92, 115.35, 2},
    {"Purbach", Crater, -25.51, -2.03, 114.97, 2},
    {"Moretus", Crater, -70.63, -5.95, 114.45, 2},
    {"Hevelius", Crater, 2.20, -67.46, 113.87, 2},
    {"Pitatus", Crater, -29.88, -13.53, 100.63, 2},
    {"Catharina", Crater, -17.98, 23.55, 98.77, 2},
    {"Cyrillus", Crater, -13.29, 24.07, 98.09, 2},
    {"Fra Mauro", Crater, -6.06, -16.97, 96.76, 2},
    {"Atlas", Crater, 46.74, 44.38, 88.12, 2},
    {"Piccolomini", Crater, -29.70, 32.20, 87.58, 2},
    {"Wargentin", Crater, -49.53, -60.44, 84.69, 2},
    {"Mersenius", Crater, -21.49, -49.34, 84.46, 2},
    {"Eudoxus", Crater, 44.27, 16.23, 70.16, 2},
    {"Hercules", Crater, 46.82, 39.21, 68.32, 2},
    {"Macrobius", Crater, 21.26, 45.97, 62.79, 2},
    {"Bullialdus", Crater, -20.75, -22.26, 60.72, 2},
    {"Cassini", Crater, 40.25, 4.64, 56.88, 2},
    {"Aristillus", Crater, 33.88, 1.21, 54.37, 2},
    {"Reinhold", Crater, 3.28, -22.86, 43.28, 2},
    {"Plinius", Crater, 15.36, 23.61, 41.31, 2},
    {"Autolycus", Crater, 30.68, 1.49, 38.88, 2},
    {"Manilius", Crater, 14.45, 9.07, 38.34, 2},
    {"Herodotus", Crater, 23.25, -49.84, 35.87, 2},
    {"Timocharis", Crater, 26.72, -13.10, 34.14, 2},
    {"Lambert", Crater, 25.77, -20.99, 30.12, 2},
    {"Proclus", Crater, 16.09, 46.89, 26.91, 2},
    {"Triesnecker", Crater, 4.18, 3.60, 24.97, 2},
    {"Messier", Crater, -1.90, 47.65, 13.80, 2},
    {"Gauss", Crater, 36.01, 79.08, 170.72, 3},
    {"Riccioli", Crater, -2.90, -74.42, 155.66, 3},
    {"Julius Caesar", Crater, 9.17, 15.21, 84.72, 3},
    {"Aliacensis", Crater, -30.60, 5.13, 79.65, 3},
    {"Philolaus", Crater, 72.22, -32.88, 71.44, 3},
    {"Gutenberg", Crater, -8.61, 41.25, 70.65, 3},
    {"Werner", Crater, -28.03, 3.29, 70.59, 3},
    {"Stadius", Crater, 10.48, -13.77, 68.48, 3},
    {"Taruntius", Crater, 5.50, 46.54, 57.32, 3},
    {"Thebit", Crater, -22.01, -4.02, 54.64, 3},
    {"Anaxagoras", Crater, 73.48, -10.17, 51.90, 3},
    {"Bürg", Crater, 45.07, 28.21, 41.04, 3},
    {"Marius", Crater, 11.90, -50.84, 40.09, 3},
    {"Davy", Crater, -11.85, -8.15, 33.94, 3},
    {"Menelaus", Crater, 16.26, 15.93, 27.13, 3},
    {"Euler", Crater, 23.26, -29.18, 26.03, 3},
    {"Mösting", Crater, -0.70, -5.88, 24.38, 3},
    {"Pytheas", Crater, 20.57, -20.59, 18.81, 3},
    {"Birt", Crater, -22.36, -8.59, 15.81, 3},
    {"Bessel", Crater, 21.73, 17.92, 15.56, 3},
    {"Hyginus", Crater, 7.76, 6.27, 8.70, 3},
    {"Linné", Crater, 27.75, 11.80, 2.23, 3},
    {"Montes Apenninus", Mountains, 19.87, 0.03, 599.67, 1},
    {"Montes Caucasus", Mountains, 37.52, 9.93, 443.51, 1},
    {"Montes Alpes", Mountains, 48.36, -0.58, 334.48, 1},
    {"Montes Jura", Mountains, 47.49, -36.11, 420.80, 2},
    {"Montes Carpatus", Mountains, 14.57, -23.62, 333.59, 2},
    {"Montes Recti", Mountains, 48.30, -19.72, 83.24, 2},
    {"Mons Rümker", Mountains, 40.76, -58.38, 73.25, 2},
    {"Mons Pico", Mountains, 45.82, -8.87, 24.42, 2},
    {"Mons Piton", Mountains, 40.72, -0.92, 22.50, 2},
    {"Montes Haemus", Mountains, 17.11, 12.03, 384.66, 3},
    {"Montes Pyrenaeus", Mountains, -14.05, 41.51, 251.33, 3},
    {"Montes Riphaeus", Mountains, -7.48, -27.60, 190.12, 3},
    {"Montes Teneriffe", Mountains, 47.89, -13.19, 111.98, 3},
    {"Montes Harbinger", Mountains, 26.89, -41.29, 92.70, 3},
    {"Montes Spitzbergen", Mountains, 34.47, -5.21, 59.19, 3},
    {"Mons Hadley", Mountains, 26.69, 4.12, 26.40, 3},
    {"Mons La Hire", Mountains, 27.66, -25.51, 21.71, 3},
    {"Vallis Schröteri", Valley, 26.16, -51.58, 185.32, 1},
    {"Vallis Alpes", Valley, 49.21, 3.63, 155.42, 1},
    {"Vallis Rheita", Valley, -42.51, 51.65, 509.07, 2},
    {"Rima Ariadaeus", Rille, 6.48, 13.44, 247.45, 1},
    {"Rima Hyginus", Rille, 7.62, 6.77, 203.96, 1},
    {"Rimae Sirsalis", Rille, -15.01, -61.36, 405.00, 2},
    {"Rimae Hippalus", Rille, -25.60, -29.36, 266.00, 2},
    {"Rimae Triesnecker", Rille, 5.10, 4.83, 200.00, 2},
    {"Rima Hadley", Rille, 25.72, 3.15, 116.09, 2},
    {"Rima Birt", Rille, -21.40, -9.28, 54.18, 3},
    {"Rupes Altai", Scarp, -24.32, 23.12, 545.19, 1},
    {"Rupes Recta", Scarp, -21.67, -7.70, 115.95, 1},
    {"Rupes Cauchy", Scarp, 9.31, 37.08, 169.85, 3},
    {"Sinus Iridum", Bay, 45.01, -31.67, 249.29, 1},
    {"Sinus Aestuum", Bay, 12.10, -8.34, 316.50, 3},
    {"Sinus Medii", Bay, 1.63, 1.03, 286.67, 3},
    {"Promontorium Laplace", Cape, 46.84, -25.51, 50.00, 2},
    {"Promontorium Agarum", Cape, 13.87, 65.73, 62.46, 3},
    {"Promontorium Heraclides", Cape, 40.60, -34.10, 50.00, 3},
    {"Mare Crisium", Sea, 16.18, 59.10, 555.92, 1},
    {"Mare Humorum", Sea, -24.48, -38.57, 419.67, 2},
    {"Mare Nectaris", Sea, -15.19, 34.60, 339.39, 2},
};
// LUNAR-FEATURES-END

}  // namespace

const char* lunarFeatureKindName(LunarFeatureKind k) {
    switch (k) {
        case LunarFeatureKind::Crater: return "crater";
        case LunarFeatureKind::Mountains: return "mountains";
        case LunarFeatureKind::Valley: return "valley";
        case LunarFeatureKind::Rille: return "rille";
        case LunarFeatureKind::Scarp: return "scarp";
        case LunarFeatureKind::Bay: return "bay";
        case LunarFeatureKind::Cape: return "cape";
        case LunarFeatureKind::Sea: return "sea";
    }
    return "";
}

std::span<const LunarFeature> lunarFeatures() { return kLunarFeatures; }

std::vector<TerminatorFeature> featuresNearTerminator(double colongitudeDeg, const TerminatorOptions& options) {
    // The Sun stands over longitude 90° - colongitude (east positive) and latitude `subSolarLatitudeDeg`; a point's
    // distance from the terminator is the Sun's altitude there. Unit vectors: x toward the mean centre of the disc,
    // y toward the east limb, z north.
    auto direction = [](double latitudeDeg, double longitudeDeg) {
        const double b = latitudeDeg * kDeg, l = longitudeDeg * kDeg;
        return Vec{std::cos(b) * std::cos(l), std::cos(b) * std::sin(l), std::sin(b)};
    };
    const double sunLongitude = 90.0 - colongitudeDeg;
    const Vec sun = direction(options.subSolarLatitudeDeg, sunLongitude);
    const Vec earth = direction(options.librationLatitudeDeg.value_or(0.0), options.librationLongitudeDeg.value_or(0.0));

    std::vector<TerminatorFeature> out;
    for (const LunarFeature& f : kLunarFeatures) {
        const Vec at = direction(f.latitudeDeg, f.longitudeDeg);
        if (dot(at, earth) <= 0) continue;   // turned out of sight
        const double altitude = std::asin(std::clamp(dot(at, sun), -1.0, 1.0)) / kDeg;
        const double halfWidth = f.diameterKm / 2.0 / kMoonRadiusKm / kDeg;   // of the feature, degrees on the Moon
        if (altitude + halfWidth <= 0 || altitude - halfWidth > options.withinDeg) continue;
        // the Sun crosses the sky westward there as here: west of where it stands overhead it is morning
        const Terminator which = wrap180(f.longitudeDeg - sunLongitude) < 0 ? Terminator::Morning : Terminator::Evening;
        out.push_back({&f, which, altitude});
    }
    std::stable_sort(out.begin(), out.end(), [](const TerminatorFeature& a, const TerminatorFeature& b) {
        return a.feature->rank != b.feature->rank ? a.feature->rank < b.feature->rank : a.feature->diameterKm > b.feature->diameterKm;
    });
    if (options.limit >= 0 && out.size() > static_cast<std::size_t>(options.limit)) out.resize(static_cast<std::size_t>(options.limit));
    return out;
}

}  // namespace slopcap::analysis
