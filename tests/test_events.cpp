// analysis/events: Jupiter's moons against JPL Horizons, the times of their phenomena and of the Great Red Spot's
// crossings against the IMCCE's, and the Moon's terminator against the Gazetteer's figures and the RASC's list.
// All of it was asked on 2026-12-05; the numbers below are the services' output, rounded as shown.
//
// Horizons (https://ssd.jpl.nasa.gov/api/horizons.api; DE441 and the satellite solution jup365): observer tables
// (EPHEM_TYPE=OBSERVER) for 599 and 501-504 from the Earth's centre (CENTER=500@399) with ANG_FORMAT=DEG,
// EXTRA_PREC=YES, QUANTITIES=1,2,6,12,13,14,17,20, at the fourteen moments of kHorizonsMoons (TLIST = the Julian
// dates there). Its visibility code says what a moon is doing, "limb to limb" and on a round Jupiter: t in transit,
// O occulted, u in the umbra, U both, * clear; the moments are away from the minutes in which that changes.
// Horizons has no place for a moon's SHADOW. kShadowPlaces was worked out from its state vectors (EPHEM_TYPE=VECTORS,
// CENTER=500@10, REF_PLANE=FRAME, VEC_CORR=NONE: the Earth at each moment, Jupiter and the moon when Horizons' own
// light-time says Jupiter's light left) by a separate program in another language, sharing nothing with events.cpp:
// the moon moved back along its velocity by the light-time from it to its shadow, the ray from the Sun through it
// met with the ellipsoid (71492 km, 66854 km, the IAU's pole) by the quadratic, the hit kept when the ellipsoid's
// normal there has the Earth on its side, and its right ascension and declination of date against Jupiter's. That
// program's moons are within 0.004" of Horizons' own table where a moon is near the disc; it finds a shadow on the
// visible disc for the same twelve moons at the same moments, and no other.
//
// The IMCCE's phenomena (https://opale.imcce.fr/api/v1/phenomena/satellites/599, the service behind
// https://ssp.imcce.fr/forms/satellites-events; ephemerides INPOP19A and NOE-5-2021): date=<day>T00:00:00, nbd=2,
// timescale=UTC, for the twelve days of kImcceWindows. Of each phenomenon of Io, Europa, Ganymede or Callisto with
// Jupiter (the mutual ones and the small inner moons' left out) the "greatest" instant: the moon's disc cut in two
// by the limb, or half its light gone. EVERY such phenomenon of those 24 days is in kImcceEvents.
//
// The IMCCE's Red Spot transits (https://ssp.imcce.fr/webservices/vo-tools/jgrs/transit/<day>): the moments, and the
// System II longitude of the central meridian at each ("SEP long"), which is the longitude the service took the spot
// to have (it interpolates JUPOS's measurements and extrapolates them into the future).
//
// The Moon: the Gazetteer of Planetary Nomenclature (IAU / USGS, https://planetarynames.wr.usgs.gov) for the
// features' figures, and the Royal Astronomical Society of Canada's "Explore the Moon" (telescope version, 2019,
// https://rasc.ca/sites/default/files/EtM_Telescope_V3.pdf) for the day on which the sunrise terminator reaches
// each: its "Q-Day", counted from First Quarter.
#include "analysis/events.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace slopcap::analysis;
using Catch::Approx;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180.0;
constexpr double kSecond = 1.0 / 86400.0, kMinute = 1.0 / 1440.0;

/// "2026-12-05T16:42:54.374", or "2026-12-05" for 0h, as a Julian date (UTC).
double jdOf(const char* iso) {
    int y = 0, mo = 0, d = 0, h = 0, mi = 0;
    double s = 0;
    const int fields = std::sscanf(iso, "%d-%d-%dT%d:%d:%lf", &y, &mo, &d, &h, &mi, &s);
    REQUIRE((fields == 3 || fields == 6));
    const int a = (14 - mo) / 12, yy = y + 4800 - a, mm = mo + 12 * a - 3;
    const int day = d + (153 * mm + 2) / 5 + 365 * yy + yy / 4 - yy / 100 + yy / 400 - 32045;
    return day - 0.5 + (h + mi / 60.0 + s / 3600.0) / 24.0;
}

double wrap180(double deg) {
    deg = std::fmod(deg, 360.0);
    return deg > 180 ? deg - 360 : deg < -180 ? deg + 360 : deg;
}

struct Place {
    double ra, dec;   ///< apparent, of date ("a-app"), degrees
};
struct MoonRow {
    Place place;
    double x, y;   ///< X_(sat-prim), Y_(sat-prim): arcseconds
    char vis;      ///< the visibility code
};
struct MoonsRow {
    double jd;
    Place jupiter;
    double diameter, poleAngle, subLat;   ///< Jupiter's Ang-diam (arcsec), NP.ang, ObsSub-LAT (planetodetic)
    const char* shadows;                  ///< whose shadow is on the disc then, by the IMCCE's times below: "I", "E", "G", "C"
    MoonRow moons[4];                     ///< Io, Europa, Ganymede, Callisto
};

// HORIZONS-MOONS-BEGIN
const MoonsRow kHorizonsMoons[] = {
    // 2024-Nov-05 14:30
    {2460620.104166667, {79.299357469, 22.357061727}, 46.57832, 356.2229, 3.298544, "I",
     {{{79.301248909, 22.355275168}, 6.297, -6.432, 't'},
      {{79.255248374, 22.356846589}, -146.857, -0.774, '*'},
      {{79.206000297, 22.353555057}, -310.823, -12.624, '*'},
      {{79.118829245, 22.347016172}, -601.049, -36.164, '*'}}},
    // 2025-Mar-15 17:00
    {2460750.208333333, {72.408240582, 22.099348665}, 37.81122, 353.3096, 2.926317, "E",
     {{{72.417834309, 22.101705109}, 32.000, 8.483, 'u'},
      {{72.397763188, 22.096205148}, -34.948, -11.317, '*'},
      {{72.421560375, 22.104458877}, 44.428, 18.397, 'u'},
      {{72.333394942, 22.086406959}, -249.649, -46.590, '*'}}},
    // 2025-Oct-10 03:30
    {2460958.645833333, {115.339429683, 21.435630571}, 37.93623, 11.3779, 1.740700, "",
     {{{115.306711261, 21.441778675}, -109.639, 22.133, '*'},
      {{115.374999982, 21.429539124}, 119.195, -21.929, '*'},
      {{115.365026746, 21.433026293}, 85.775, -9.375, '*'},
      {{115.311397909, 21.443964765}, -93.934, 30.003, 'u'}}},
    // 2025-Oct-10 16:00
    {2460959.166666667, {115.393963928, 21.427909796}, 37.99465, 11.3992, 1.737886, "",
     {{{115.404200513, 21.426800910}, 34.304, -3.992, '*'},
      {{115.445868172, 21.417831342}, 173.939, -36.282, '*'},
      {{115.451790799, 21.418682626}, 193.787, -33.218, '*'},
      {{115.394191629, 21.431096701}, 0.763, 11.473, 'O'}}},
    // 2025-Oct-11 10:48
    {2460959.950000000, {115.474557517, 21.416501982}, 38.08295, 11.4306, 1.733687, "IE",
     {{{115.475861782, 21.415414908}, 4.371, -3.913, 't'},
      {{115.479452548, 21.414552951}, 16.405, -7.017, 't'},
      {{115.557440490, 21.401106594}, 277.776, -55.423, '*'},
      {{115.517078976, 21.411709147}, 142.507, -17.254, '*'}}},
    // 2026-Jan-10 09:00
    {2461050.875000000, {111.793124360, 22.191257623}, 46.58609, 9.9737, 1.589344, "C",
     {{{111.769301434, 22.195893270}, -79.410, 16.688, '*'},
      {{111.832314598, 22.185575818}, 130.634, -20.454, '*'},
      {{111.761872571, 22.198845012}, -104.173, 27.315, '*'},
      {{111.792417394, 22.187839742}, -2.357, -12.304, 't'}}},
    // 2026-Oct-08 05:30
    {2461321.729166667, {143.443191047, 15.129254640}, 33.79881, 20.7513, 0.052418, "",
     {{{143.428962565, 15.134490897}, -49.447, 18.851, '*'},
      {{143.484572278, 15.114225621}, 143.809, -54.104, '*'},
      {{143.376318337, 15.153808060}, -232.398, 88.392, '*'},
      {{143.348519610, 15.163513191}, -329.004, 123.331, '*'}}},
    // 2026-Dec-06 14:30
    {2461381.104166667, {149.460459489, 13.301700539}, 39.84509, 22.2117, -0.447872, "I",
     {{{149.468870738, 13.298573191}, 29.468, -11.258, '*'},
      {{149.456333754, 13.302524637}, -14.454, 2.967, 'U'},
      {{149.462096680, 13.300549252}, 5.736, -4.145, 'O'},
      {{149.588821066, 13.250771781}, 449.704, -183.344, '*'}}},
    // 2027-Feb-12 10:00
    {2461448.916666667, {144.577498131, 15.221409554}, 45.20011, 21.0447, -0.492118, "G",
     {{{144.543635221, 15.233892816}, -117.630, 44.940, '*'},
      {{144.611215001, 15.208174878}, 117.123, -47.645, '*'},
      {{144.579823777, 15.221151729}, 8.079, -0.928, 't'},
      {{144.737967048, 15.162649033}, 557.422, -211.538, '*'}}},
    // 2027-Jun-02 05:00
    {2461558.708333333, {143.284040784, 15.530879688}, 34.85847, 20.7093, -0.314825, "",
     {{{143.262794118, 15.538537375}, -73.695, 27.568, '*'},
      {{143.289370078, 15.528344136}, 18.485, -9.128, 'u'},
      {{143.225839491, 15.552047147}, -201.874, 76.203, '*'},
      {{143.183273313, 15.566554775}, -349.517, 128.430, '*'}}},
    // 2028-Mar-12 13:00
    {2461843.041666667, {173.806238403, 4.326801305}, 44.39855, 25.4515, -2.359259, "IG",
     {{{173.807518553, 4.327651055}, 4.595, 3.059, 't'},
      {{173.804507173, 4.325045669}, -6.215, -6.320, 'U'},
      {{173.808398363, 4.329443728}, 7.754, 9.513, 't'},
      {{173.664844326, 4.391212416}, -507.568, 231.880, '*'}}},
    // 2029-Jan-16 07:00
    {2462152.791666667, {205.006663992, -8.970239998}, 36.75159, 22.6144, -3.397490, "I",
     {{{205.010185121, -8.969984557}, 12.521, 0.920, 't'},
      {{205.037412064, -8.984457379}, 109.339, -51.183, '*'},
      {{204.939504664, -8.941039652}, -238.817, 105.121, '*'},
      {{205.132157749, -9.020932447}, 446.252, -182.493, '*'}}},
    // 2030-May-13 07:45
    {2462634.822916667, {230.704891725, -17.312811291}, 44.95441, 15.1848, -3.806744, "",
     {{{230.679491195, -17.307878670}, -87.299, 17.757, '*'},
      {{230.646928800, -17.298897660}, -199.213, 50.089, '*'},
      {{230.702792781, -17.318102548}, -7.214, -19.049, 'U'},
      {{230.773002007, -17.338591669}, 234.088, -92.809, '*'}}},
    // 2030-Aug-16 04:45
    {2462729.697916667, {227.062137563, -16.719822265}, 36.85176, 16.4441, -3.373513, "IE",
     {{{227.059560699, -16.717498569}, -8.885, 8.365, 't'},
      {{227.057274463, -16.716198029}, -16.767, 13.047, '*'},
      {{227.138331685, -16.740911287}, 262.702, -75.920, '*'},
      {{226.927095258, -16.682632594}, -465.599, 133.883, '*'}}},
};
// HORIZONS-MOONS-END

/// Where the shadows are at those moments, in equatorial radii east and north of the disc's centre: not Horizons'
/// output (it has none for shadows) but worked out from its state vectors by a separate program, as the top of this
/// file says.
struct ShadowRow {
    double jd;
    JupiterMoon moon;
    double east, north;
};
const ShadowRow kShadowPlaces[] = {
    {2460620.104166667, JupiterMoon::Io, -0.3130, -0.3095},       {2460750.208333333, JupiterMoon::Europa, -0.2595, -0.4081},
    {2460959.950000000, JupiterMoon::Io, -0.7813, -0.0300},       {2460959.950000000, JupiterMoon::Europa, -0.8592, -0.0697},
    {2461050.875000000, JupiterMoon::Callisto, -0.1030, -0.5500}, {2461381.104166667, JupiterMoon::Io, 0.6455, -0.2654},
    {2461448.916666667, JupiterMoon::Ganymede, 0.4106, -0.1099},  {2461843.041666667, JupiterMoon::Io, 0.1962, 0.1166},
    {2461843.041666667, JupiterMoon::Ganymede, 0.3175, 0.3679},   {2462152.791666667, JupiterMoon::Io, -0.1671, 0.3780},
    {2462729.697916667, JupiterMoon::Io, 0.4335, 0.1973},         {2462729.697916667, JupiterMoon::Europa, 0.7068, 0.2548},
};

struct EventRow {
    const char* when;
    SkyEventKind kind;
    JupiterMoon moon;
};
const char* const kImcceWindows[] = {"2024-11-05", "2025-03-15", "2025-10-10", "2026-01-10", "2026-10-07", "2026-12-05",
                                     "2027-02-11", "2027-06-01", "2028-03-12", "2029-01-15", "2030-05-13", "2030-08-15"};

// IMCCE-EVENTS-BEGIN
const EventRow kImcceEvents[] = {
    // two days from 2024-11-05
    {"2024-11-05T12:54:45.957", SkyEventKind::ShadowIngress, JupiterMoon::Io},
    {"2024-11-05T13:41:45.783", SkyEventKind::TransitIngress, JupiterMoon::Io},
    {"2024-11-05T15:05:48.492", SkyEventKind::ShadowEgress, JupiterMoon::Io},
    {"2024-11-05T15:52:21.440", SkyEventKind::TransitEgress, JupiterMoon::Io},
    {"2024-11-05T21:38:55.713", SkyEventKind::EclipseDisappearance, JupiterMoon::Europa},
    {"2024-11-06T01:44:37.739", SkyEventKind::OccultationReappearance, JupiterMoon::Europa},
    {"2024-11-06T10:14:49.954", SkyEventKind::EclipseDisappearance, JupiterMoon::Io},
    {"2024-11-06T13:12:44.544", SkyEventKind::OccultationReappearance, JupiterMoon::Io},
    {"2024-11-06T16:28:28.439", SkyEventKind::EclipseDisappearance, JupiterMoon::Ganymede},
    {"2024-11-06T18:35:34.989", SkyEventKind::EclipseReappearance, JupiterMoon::Ganymede},
    {"2024-11-06T19:38:12.575", SkyEventKind::OccultationDisappearance, JupiterMoon::Ganymede},
    {"2024-11-06T21:37:03.963", SkyEventKind::OccultationReappearance, JupiterMoon::Ganymede},
    // two days from 2025-03-15
    {"2025-03-15T11:16:53.797", SkyEventKind::OccultationDisappearance, JupiterMoon::Ganymede},
    {"2025-03-15T12:59:05.448", SkyEventKind::TransitIngress, JupiterMoon::Europa},
    {"2025-03-15T13:42:50.735", SkyEventKind::OccultationReappearance, JupiterMoon::Ganymede},
    {"2025-03-15T13:53:15.236", SkyEventKind::OccultationDisappearance, JupiterMoon::Io},
    {"2025-03-15T15:30:13.847", SkyEventKind::ShadowIngress, JupiterMoon::Europa},
    {"2025-03-15T15:33:09.910", SkyEventKind::TransitEgress, JupiterMoon::Europa},
    {"2025-03-15T16:30:07.408", SkyEventKind::EclipseDisappearance, JupiterMoon::Ganymede},
    {"2025-03-15T17:23:04.128", SkyEventKind::EclipseReappearance, JupiterMoon::Io},
    {"2025-03-15T18:06:21.880", SkyEventKind::ShadowEgress, JupiterMoon::Europa},
    {"2025-03-15T19:00:26.583", SkyEventKind::EclipseReappearance, JupiterMoon::Ganymede},
    {"2025-03-16T11:07:59.565", SkyEventKind::TransitIngress, JupiterMoon::Io},
    {"2025-03-16T12:25:00.627", SkyEventKind::ShadowIngress, JupiterMoon::Io},
    {"2025-03-16T13:20:01.600", SkyEventKind::TransitEgress, JupiterMoon::Io},
    {"2025-03-16T14:37:18.828", SkyEventKind::ShadowEgress, JupiterMoon::Io},
    // two days from 2025-10-10
    {"2025-10-10T02:14:45.282", SkyEventKind::EclipseDisappearance, JupiterMoon::Callisto},
    {"2025-10-10T05:23:44.497", SkyEventKind::EclipseReappearance, JupiterMoon::Callisto},
    {"2025-10-10T11:25:51.504", SkyEventKind::EclipseDisappearance, JupiterMoon::Io},
    {"2025-10-10T14:19:05.349", SkyEventKind::OccultationDisappearance, JupiterMoon::Callisto},
    {"2025-10-10T15:01:15.578", SkyEventKind::OccultationReappearance, JupiterMoon::Io},
    {"2025-10-10T18:03:41.655", SkyEventKind::OccultationReappearance, JupiterMoon::Callisto},
    {"2025-10-11T08:05:14.620", SkyEventKind::ShadowIngress, JupiterMoon::Europa},
    {"2025-10-11T08:42:23.034", SkyEventKind::ShadowIngress, JupiterMoon::Io},
    {"2025-10-11T09:58:23.765", SkyEventKind::TransitIngress, JupiterMoon::Io},
    {"2025-10-11T10:42:36.770", SkyEventKind::TransitIngress, JupiterMoon::Europa},
    {"2025-10-11T10:53:05.510", SkyEventKind::ShadowEgress, JupiterMoon::Europa},
    {"2025-10-11T10:56:00.988", SkyEventKind::ShadowEgress, JupiterMoon::Io},
    {"2025-10-11T12:12:44.913", SkyEventKind::TransitEgress, JupiterMoon::Io},
    {"2025-10-11T13:32:47.798", SkyEventKind::TransitEgress, JupiterMoon::Europa},
    // two days from 2026-01-10
    {"2026-01-10T01:38:48.726", SkyEventKind::OccultationReappearance, JupiterMoon::Europa},
    {"2026-01-10T07:00:54.610", SkyEventKind::TransitIngress, JupiterMoon::Callisto},
    {"2026-01-10T07:02:27.989", SkyEventKind::ShadowIngress, JupiterMoon::Callisto},
    {"2026-01-10T10:55:08.577", SkyEventKind::ShadowEgress, JupiterMoon::Callisto},
    {"2026-01-10T10:56:07.805", SkyEventKind::TransitEgress, JupiterMoon::Callisto},
    {"2026-01-10T12:07:51.881", SkyEventKind::OccultationDisappearance, JupiterMoon::Io},
    {"2026-01-10T14:24:49.858", SkyEventKind::EclipseReappearance, JupiterMoon::Io},
    {"2026-01-10T15:53:49.608", SkyEventKind::OccultationDisappearance, JupiterMoon::Ganymede},
    {"2026-01-10T19:14:17.231", SkyEventKind::EclipseReappearance, JupiterMoon::Ganymede},
    {"2026-01-11T09:14:45.025", SkyEventKind::TransitIngress, JupiterMoon::Io},
    {"2026-01-11T09:16:23.931", SkyEventKind::ShadowIngress, JupiterMoon::Io},
    {"2026-01-11T11:30:53.947", SkyEventKind::TransitEgress, JupiterMoon::Io},
    {"2026-01-11T11:32:36.513", SkyEventKind::ShadowEgress, JupiterMoon::Io},
    {"2026-01-11T17:50:40.365", SkyEventKind::TransitIngress, JupiterMoon::Europa},
    {"2026-01-11T17:55:07.210", SkyEventKind::ShadowIngress, JupiterMoon::Europa},
    {"2026-01-11T20:41:40.353", SkyEventKind::TransitEgress, JupiterMoon::Europa},
    {"2026-01-11T20:46:17.299", SkyEventKind::ShadowEgress, JupiterMoon::Europa},
    // two days from 2026-10-07
    {"2026-10-07T02:01:05.972", SkyEventKind::EclipseDisappearance, JupiterMoon::Europa},
    {"2026-10-07T06:56:33.766", SkyEventKind::OccultationReappearance, JupiterMoon::Europa},
    {"2026-10-07T09:59:09.584", SkyEventKind::ShadowIngress, JupiterMoon::Io},
    {"2026-10-07T10:59:40.605", SkyEventKind::TransitIngress, JupiterMoon::Io},
    {"2026-10-07T12:16:07.814", SkyEventKind::ShadowEgress, JupiterMoon::Io},
    {"2026-10-07T13:16:42.986", SkyEventKind::TransitEgress, JupiterMoon::Io},
    {"2026-10-08T07:06:05.240", SkyEventKind::EclipseDisappearance, JupiterMoon::Io},
    {"2026-10-08T10:27:02.563", SkyEventKind::OccultationReappearance, JupiterMoon::Io},
    {"2026-10-08T20:12:47.967", SkyEventKind::ShadowIngress, JupiterMoon::Europa},
    {"2026-10-08T22:18:26.245", SkyEventKind::TransitIngress, JupiterMoon::Europa},
    {"2026-10-08T23:06:03.222", SkyEventKind::ShadowEgress, JupiterMoon::Europa},
    // two days from 2026-12-05
    {"2026-12-05T16:42:54.374", SkyEventKind::EclipseDisappearance, JupiterMoon::Io},
    {"2026-12-05T20:14:25.428", SkyEventKind::OccultationReappearance, JupiterMoon::Io},
    {"2026-12-06T07:09:17.674", SkyEventKind::EclipseDisappearance, JupiterMoon::Ganymede},
    {"2026-12-06T10:49:31.375", SkyEventKind::EclipseReappearance, JupiterMoon::Ganymede},
    {"2026-12-06T11:44:57.249", SkyEventKind::EclipseDisappearance, JupiterMoon::Europa},
    {"2026-12-06T12:02:20.158", SkyEventKind::OccultationDisappearance, JupiterMoon::Ganymede},
    {"2026-12-06T14:00:46.968", SkyEventKind::ShadowIngress, JupiterMoon::Io},
    {"2026-12-06T15:10:59.112", SkyEventKind::TransitIngress, JupiterMoon::Io},
    {"2026-12-06T15:41:40.508", SkyEventKind::OccultationReappearance, JupiterMoon::Ganymede},
    {"2026-12-06T16:17:13.889", SkyEventKind::ShadowEgress, JupiterMoon::Io},
    {"2026-12-06T16:57:58.062", SkyEventKind::OccultationReappearance, JupiterMoon::Europa},
    {"2026-12-06T17:27:16.064", SkyEventKind::TransitEgress, JupiterMoon::Io},
    // two days from 2027-02-11
    {"2027-02-11T01:04:20.643", SkyEventKind::EclipseReappearance, JupiterMoon::Io},
    {"2027-02-11T19:55:11.182", SkyEventKind::TransitIngress, JupiterMoon::Io},
    {"2027-02-11T19:56:24.590", SkyEventKind::ShadowIngress, JupiterMoon::Io},
    {"2027-02-11T22:12:32.278", SkyEventKind::TransitEgress, JupiterMoon::Io},
    {"2027-02-11T22:14:01.029", SkyEventKind::ShadowEgress, JupiterMoon::Io},
    {"2027-02-11T23:59:06.572", SkyEventKind::OccultationDisappearance, JupiterMoon::Europa},
    {"2027-02-12T02:53:13.002", SkyEventKind::EclipseReappearance, JupiterMoon::Europa},
    {"2027-02-12T08:49:31.762", SkyEventKind::TransitIngress, JupiterMoon::Ganymede},
    {"2027-02-12T08:57:28.461", SkyEventKind::ShadowIngress, JupiterMoon::Ganymede},
    {"2027-02-12T12:26:18.171", SkyEventKind::TransitEgress, JupiterMoon::Ganymede},
    {"2027-02-12T12:36:00.777", SkyEventKind::ShadowEgress, JupiterMoon::Ganymede},
    {"2027-02-12T17:11:42.638", SkyEventKind::OccultationDisappearance, JupiterMoon::Io},
    {"2027-02-12T19:32:54.902", SkyEventKind::EclipseReappearance, JupiterMoon::Io},
    // two days from 2027-06-01
    {"2027-06-01T12:24:03.822", SkyEventKind::TransitIngress, JupiterMoon::Io},
    {"2027-06-01T13:35:27.373", SkyEventKind::ShadowIngress, JupiterMoon::Io},
    {"2027-06-01T14:41:19.076", SkyEventKind::TransitEgress, JupiterMoon::Io},
    {"2027-06-01T15:52:25.626", SkyEventKind::ShadowEgress, JupiterMoon::Io},
    {"2027-06-02T01:50:15.737", SkyEventKind::OccultationDisappearance, JupiterMoon::Europa},
    {"2027-06-02T07:08:30.903", SkyEventKind::EclipseReappearance, JupiterMoon::Europa},
    {"2027-06-02T09:43:49.554", SkyEventKind::OccultationDisappearance, JupiterMoon::Io},
    {"2027-06-02T13:12:54.100", SkyEventKind::EclipseReappearance, JupiterMoon::Io},
    // two days from 2028-03-12
    {"2028-03-12T11:38:59.260", SkyEventKind::ShadowIngress, JupiterMoon::Ganymede},
    {"2028-03-12T11:44:59.253", SkyEventKind::TransitIngress, JupiterMoon::Ganymede},
    {"2028-03-12T11:50:37.804", SkyEventKind::EclipseDisappearance, JupiterMoon::Europa},
    {"2028-03-12T12:01:16.271", SkyEventKind::ShadowIngress, JupiterMoon::Io},
    {"2028-03-12T12:01:50.600", SkyEventKind::TransitIngress, JupiterMoon::Io},
    {"2028-03-12T14:15:38.757", SkyEventKind::TransitEgress, JupiterMoon::Io},
    {"2028-03-12T14:16:07.325", SkyEventKind::ShadowEgress, JupiterMoon::Io},
    {"2028-03-12T14:31:53.090", SkyEventKind::EclipseReappearance, JupiterMoon::Europa},
    {"2028-03-12T14:43:19.539", SkyEventKind::TransitEgress, JupiterMoon::Ganymede},
    {"2028-03-12T14:48:51.764", SkyEventKind::ShadowEgress, JupiterMoon::Ganymede},
    {"2028-03-13T09:14:17.482", SkyEventKind::OccultationDisappearance, JupiterMoon::Io},
    {"2028-03-13T11:31:03.609", SkyEventKind::EclipseReappearance, JupiterMoon::Io},
    // two days from 2029-01-15
    {"2029-01-15T08:01:50.524", SkyEventKind::EclipseDisappearance, JupiterMoon::Io},
    {"2029-01-15T11:26:37.708", SkyEventKind::OccultationReappearance, JupiterMoon::Io},
    {"2029-01-15T16:42:01.087", SkyEventKind::EclipseDisappearance, JupiterMoon::Europa},
    {"2029-01-15T21:42:44.801", SkyEventKind::OccultationReappearance, JupiterMoon::Europa},
    {"2029-01-16T05:23:21.845", SkyEventKind::ShadowIngress, JupiterMoon::Io},
    {"2029-01-16T06:36:47.473", SkyEventKind::TransitIngress, JupiterMoon::Io},
    {"2029-01-16T07:34:21.764", SkyEventKind::ShadowEgress, JupiterMoon::Io},
    {"2029-01-16T08:46:12.144", SkyEventKind::TransitEgress, JupiterMoon::Io},
    // two days from 2030-05-13
    {"2030-05-13T07:06:14.981", SkyEventKind::EclipseDisappearance, JupiterMoon::Ganymede},
    {"2030-05-13T08:41:00.535", SkyEventKind::EclipseReappearance, JupiterMoon::Ganymede},
    {"2030-05-13T11:38:22.351", SkyEventKind::EclipseDisappearance, JupiterMoon::Io},
    {"2030-05-13T13:48:37.717", SkyEventKind::EclipseReappearance, JupiterMoon::Io},
    {"2030-05-14T00:21:10.011", SkyEventKind::EclipseDisappearance, JupiterMoon::Europa},
    {"2030-05-14T02:53:29.791", SkyEventKind::EclipseReappearance, JupiterMoon::Europa},
    {"2030-05-14T08:58:29.447", SkyEventKind::TransitIngress, JupiterMoon::Io},
    {"2030-05-14T08:59:11.656", SkyEventKind::ShadowIngress, JupiterMoon::Io},
    {"2030-05-14T11:06:56.000", SkyEventKind::TransitEgress, JupiterMoon::Io},
    {"2030-05-14T11:09:01.356", SkyEventKind::ShadowEgress, JupiterMoon::Io},
    // two days from 2030-08-15
    {"2030-08-15T05:43:31.538", SkyEventKind::OccultationDisappearance, JupiterMoon::Io},
    {"2030-08-15T09:12:15.355", SkyEventKind::EclipseReappearance, JupiterMoon::Io},
    {"2030-08-16T01:54:36.043", SkyEventKind::TransitIngress, JupiterMoon::Europa},
    {"2030-08-16T03:00:32.193", SkyEventKind::TransitIngress, JupiterMoon::Io},
    {"2030-08-16T04:15:46.564", SkyEventKind::ShadowIngress, JupiterMoon::Io},
    {"2030-08-16T04:29:03.611", SkyEventKind::TransitEgress, JupiterMoon::Europa},
    {"2030-08-16T04:30:43.898", SkyEventKind::ShadowIngress, JupiterMoon::Europa},
    {"2030-08-16T05:09:42.565", SkyEventKind::TransitEgress, JupiterMoon::Io},
    {"2030-08-16T06:24:30.695", SkyEventKind::ShadowEgress, JupiterMoon::Io},
    {"2030-08-16T07:04:26.446", SkyEventKind::ShadowEgress, JupiterMoon::Europa},
};
// IMCCE-EVENTS-END

struct RedSpotRow {
    const char* when;
    double longitude;   ///< "SEP long": System II, degrees
    double latitude;    ///< "SEP lat" (not used)
};

// IMCCE-REDSPOT-BEGIN
const RedSpotRow kImcceRedSpot[] = {
    {"2024-11-04T23:54:23.924", 62.5051, 3.298},
    {"2024-11-05T09:50:01.072", 62.5244, 3.298},
    {"2024-11-05T19:45:38.141", 62.5432, 3.298},
    {"2025-03-15T07:23:55.209", 70.8849, 2.928},
    {"2025-03-15T17:19:46.160", 70.9068, 2.926},
    {"2025-10-10T06:25:01.412", 81.9715, 1.740},
    {"2025-10-10T16:20:45.095", 81.9935, 1.738},
    {"2026-01-10T02:19:52.161", 86.8437, 1.589},
    {"2026-01-10T12:15:29.490", 86.8656, 1.589},
    {"2026-01-10T22:11:06.846", 86.8876, 1.590},
    {"2026-12-05T00:39:03.843", 104.2955, -0.439},
    {"2026-12-05T10:34:44.571", 104.3175, -0.441},
    {"2026-12-05T20:30:25.250", 104.3394, -0.444},
    {"2027-06-01T07:46:28.379", 113.7554, -0.311},
    {"2027-06-01T17:42:19.674", 113.7773, -0.313},
    {"2028-03-11T23:20:36.614", 128.8578, -2.362},
    {"2028-03-12T09:16:14.024", 128.8798, -2.360},
    {"2028-03-12T19:11:51.459", 128.9017, -2.358},
    {"2030-05-13T06:11:04.719", 170.8937, -3.807},
    {"2030-05-13T16:06:42.198", 170.9156, -3.806},
};
// IMCCE-REDSPOT-END

/// How far from the IMCCE's time an event of each moon may be, seconds. Measured over kImcceEvents: Io -1 to +10
/// (73 events), Europa -7 to +6 (36), Ganymede -37 to +19 (24), Callisto -48 to -3 (8).
double timeLimit(JupiterMoon m) {
    switch (m) {
        case JupiterMoon::Io: return 15;
        case JupiterMoon::Europa: return 12;
        case JupiterMoon::Ganymede: return 50;
        case JupiterMoon::Callisto: return 65;
    }
    return 0;
}

/// The offset of a place from another on the sky, in the tangent plane at the second: east and north, arcseconds.
std::pair<double, double> tangentOffset(const Place& p, const Place& centre) {
    const double a = (p.ra - centre.ra) * kDeg, d = p.dec * kDeg, d0 = centre.dec * kDeg;
    const double cosc = std::sin(d0) * std::sin(d) + std::cos(d0) * std::cos(d) * std::cos(a);
    const double xi = std::cos(d) * std::sin(a) / cosc, eta = (std::cos(d0) * std::sin(d) - std::sin(d0) * std::cos(d) * std::cos(a)) / cosc;
    return {xi / kDeg * 3600, eta / kDeg * 3600};
}

/// Which way a far place lies on the sky as seen from another (along the great circle): east and north parts of a
/// unit vector, and the angle between the two places, degrees.
struct Toward {
    double east, north, angle;
};
Toward toward(const Place& p, const Place& from) {
    const double a = (p.ra - from.ra) * kDeg, d = p.dec * kDeg, d0 = from.dec * kDeg;
    const double e = std::cos(d) * std::sin(a), n = std::cos(d0) * std::sin(d) - std::sin(d0) * std::cos(d) * std::cos(a);
    const double cosc = std::sin(d0) * std::sin(d) + std::cos(d0) * std::cos(d) * std::cos(a);
    return {e / std::hypot(e, n), n / std::hypot(e, n), std::acos(std::clamp(cosc, -1.0, 1.0)) / kDeg};
}

/// How far along Jupiter's equator the node on the Earth's equator of date lies behind the node on J2000's, degrees
/// (IAU 1976 precession; Jupiter's pole from the WGCCRE): what a central meridian reads less when the IAU's W is
/// counted from the node of date.
double nodeOfDateDeg(double jd) {
    struct V {
        double x, y, z;
    };
    auto cross = [](const V& a, const V& b) { return V{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; };
    auto dot = [](const V& a, const V& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    const double t = (jd - 2451545.0) / 36525.0;
    const double zeta = (2306.2181 * t + 0.30188 * t * t) / 3600 * kDeg, theta = (2004.3109 * t - 0.42665 * t * t) / 3600 * kDeg;
    const V poleOfDate{std::sin(theta) * std::cos(zeta), -std::sin(theta) * std::sin(zeta), std::cos(theta)};
    const double a0 = 268.056595 * kDeg, d0 = 64.495303 * kDeg;
    const V jupiter{std::cos(d0) * std::cos(a0), std::cos(d0) * std::sin(a0), std::sin(d0)};
    const V ofDate = cross(poleOfDate, jupiter), ofJ2000 = cross(V{0, 0, 1}, jupiter);
    return std::atan2(dot(jupiter, cross(ofDate, ofJ2000)), dot(ofDate, ofJ2000)) / kDeg;
}

const char* kindName(SkyEventKind k) {
    switch (k) {
        case SkyEventKind::ShadowIngress: return "shadow ingress";
        case SkyEventKind::ShadowEgress: return "shadow egress";
        case SkyEventKind::TransitIngress: return "transit ingress";
        case SkyEventKind::TransitEgress: return "transit egress";
        case SkyEventKind::EclipseDisappearance: return "eclipse disappearance";
        case SkyEventKind::EclipseReappearance: return "eclipse reappearance";
        case SkyEventKind::OccultationDisappearance: return "occultation disappearance";
        case SkyEventKind::OccultationReappearance: return "occultation reappearance";
        case SkyEventKind::RedSpotAppears: return "Red Spot appears";
        case SkyEventKind::RedSpotTransit: return "Red Spot transit";
        case SkyEventKind::RedSpotLeaves: return "Red Spot leaves";
    }
    return "";
}
bool ofTheRedSpot(SkyEventKind k) {
    return k == SkyEventKind::RedSpotAppears || k == SkyEventKind::RedSpotTransit || k == SkyEventKind::RedSpotLeaves;
}

JupiterEventOptions moonsOnly() {
    JupiterEventOptions o;
    o.redSpot = false;
    return o;
}
JupiterEventOptions redSpotOnly(const RedSpot& spot, double windowDeg) {
    JupiterEventOptions o;
    o.shadowTransits = o.transits = o.eclipses = o.occultations = false;
    o.spot = spot;
    o.redSpotWindowDeg = windowDeg;
    return o;
}

const LunarFeature* featureNamed(std::string_view name) {
    for (const auto& f : lunarFeatures())
        if (name == f.name) return &f;
    return nullptr;
}

/// The feature's entry in the list for a colongitude, with no cap on the list's length.
std::optional<TerminatorFeature> onTerminator(std::string_view name, double colongitude, TerminatorOptions options = {}) {
    options.limit = 1000;
    for (const auto& t : featuresNearTerminator(colongitude, options))
        if (name == t.feature->name) return t;
    return std::nullopt;
}

}  // namespace

TEST_CASE("events: Jupiter's moons where Horizons has them", "[events]") {
    // arcseconds on the sky. Measured over the 14 moments: Io 0.045 at worst, Europa 0.037, Ganymede 0.091,
    // Callisto 0.132 (1" there is 3000 to 4200 km): Astronomy Engine's theory of the moons against JPL's.
    const double limits[4] = {0.07, 0.07, 0.13, 0.18};
    std::set<char> codes;
    int shadows = 0, sunward = 0;
    for (const auto& r : kHorizonsMoons) {
        const auto moons = jupiterMoons(r.jd);
        const BodyState sunState = bodyState(Body::Sun, r.jd);
        const Toward sun = toward({sunState.ra * 15, sunState.dec}, r.jupiter);
        for (std::size_t i = 0; i < 4; ++i) {
            const JupiterMoonState& m = moons[i];
            const MoonRow& h = r.moons[i];
            INFO("JD " << std::to_string(r.jd) << ", " << moonName(m.moon));
            CHECK(m.moon == kJupiterMoons[i]);
            const auto [east, north] = tangentOffset(h.place, r.jupiter);
            // (the test's own arithmetic: beside the planet Horizons' differences of the coordinates are the same)
            if (std::hypot(h.x, h.y) < 60) {
                CHECK(east == Approx(h.x).margin(0.003));
                CHECK(north == Approx(h.y).margin(0.003));
            }
            CHECK(m.place.eastArcsec == Approx(east).margin(limits[i]));
            CHECK(m.place.northArcsec == Approx(north).margin(limits[i]));
            // in radii: over the equatorial radius as it appears (half Horizons' diameter)
            CHECK(m.place.eastRadii == Approx(m.place.eastArcsec / (r.diameter / 2)).epsilon(3e-4).margin(1e-6));
            CHECK(m.place.northRadii == Approx(m.place.northArcsec / (r.diameter / 2)).epsilon(3e-4).margin(1e-6));

            // what it is doing, as Horizons' code has it
            codes.insert(h.vis);
            CHECK((m.aspect == MoonAspect::Transit) == (h.vis == 't'));
            CHECK((m.aspect == MoonAspect::Occulted) == (h.vis == 'O' || h.vis == 'U'));
            CHECK((m.aspect == MoonAspect::Eclipsed) == (h.vis == 'u'));
            CHECK((m.aspect == MoonAspect::Clear) == (h.vis == '*'));
            CHECK(m.eclipsed == (h.vis == 'u' || h.vis == 'U'));
            if (m.aspect == MoonAspect::Transit) CHECK(m.inFront);
            if (m.aspect == MoonAspect::Occulted || m.eclipsed) CHECK_FALSE(m.inFront);

            // its shadow: on the disc between the IMCCE's ingress and egress; where the separate working-out from
            // Horizons' vectors puts it (measured: within 0.0026 radii, Callisto's 0.0049: as far as the moons
            // themselves are from Horizons'; a radius is 19" to 23"); and, but near opposition when it is all but
            // under the moon, on the side of the moon away from the Sun
            const bool expected = std::string_view(r.shadows).find(moonName(m.moon)[0]) != std::string_view::npos;
            CHECK(m.shadowOnDisc == expected);
            if (m.shadowOnDisc) {
                ++shadows;
                CHECK(m.inFront);
                const auto place = std::find_if(std::begin(kShadowPlaces), std::end(kShadowPlaces),
                                                [&](const ShadowRow& s) { return s.jd == r.jd && s.moon == m.moon; });
                REQUIRE(place != std::end(kShadowPlaces));
                const double limit = m.moon == JupiterMoon::Callisto ? 0.008 : 0.004;
                CHECK(m.shadow.eastRadii == Approx(place->east).margin(limit));
                CHECK(m.shadow.northRadii == Approx(place->north).margin(limit));
                CHECK(m.shadow.eastArcsec == Approx(m.shadow.eastRadii * r.diameter / 2).epsilon(3e-4));
                CHECK(m.shadow.northArcsec == Approx(m.shadow.northRadii * r.diameter / 2).epsilon(3e-4));
                if (sun.angle < 170) {
                    ++sunward;
                    const double de = m.shadow.eastRadii - m.place.eastRadii, dn = m.shadow.northRadii - m.place.northRadii;
                    CHECK(de * sun.east + dn * sun.north < -0.98 * std::hypot(de, dn));   // (within 11° of straight away)
                }
            }
        }
    }
    CHECK(codes == std::set<char>{'*', 'O', 'U', 't', 'u'});
    CHECK(shadows == 12);
    CHECK(sunward >= 7);
}

TEST_CASE("events: on the disc is inside the flattened limb", "[events]") {
    // The limb the other way round: on the sky it is an ellipse about the pole's direction, 1 by
    // sqrt(1 - (1 - (c/a)²) cos² D) equatorial radii for a centre of the disc at planetocentric latitude D, with
    // the pole's position angle and D from the ephemeris. A moon is in front of or behind the disc inside it, and
    // nowhere else. (In front of the disc's dark sliver, at most 1 - cos 12° = 0.022 radii wide, it counts as clear.)
    const double ratio = 66854.0 / 71492.0;
    int inside = 0, transits = 0, occulted = 0, sliver = 0;
    for (double jd : {2460676.5, 2461100.5, 2461381.5, 2462000.5, 2462634.5}) {   // 2025 to 2030, D from +3.3° to -3.4°
        for (int k = 0; k < 600; ++k) {
            const double t = jd + k * 7.0 * kMinute;
            const BodyState jupiter = bodyState(Body::Jupiter, t);
            const double p = jupiter.poleAngleDeg * kDeg, d = jupiter.subEarthLatitudeDeg * kDeg;
            const double polar = std::sqrt(1.0 - (1.0 - ratio * ratio) * std::cos(d) * std::cos(d));
            for (const auto& m : jupiterMoons(t)) {
                INFO("JD " << std::to_string(t) << ", " << moonName(m.moon));
                const double alongPole = m.place.eastRadii * std::sin(p) + m.place.northRadii * std::cos(p);
                const double alongEquator = m.place.eastRadii * std::cos(p) - m.place.northRadii * std::sin(p);
                const double f = std::hypot(alongEquator, alongPole / polar);
                const bool onDisc = m.aspect == MoonAspect::Transit || m.aspect == MoonAspect::Occulted;
                if (f > 1.0005) CHECK_FALSE(onDisc);
                if (f < 0.9995 && !m.inFront) CHECK(m.aspect == MoonAspect::Occulted);
                if (f < 0.9995 - 0.022) CHECK(onDisc);
                if (f < 0.9995 && !onDisc) ++sliver;
                inside += f < 1;
                transits += m.aspect == MoonAspect::Transit;
                occulted += m.aspect == MoonAspect::Occulted;
            }
        }
    }
    CHECK(inside > 300);
    CHECK(transits > 100);
    CHECK(occulted > 100);
    CHECK(sliver < 10);
}

TEST_CASE("events: the times of the moons' phenomena as the IMCCE has them", "[events]") {
    int count[11] = {};
    for (const auto& r : kImcceEvents) {
        INFO(r.when << ": " << moonName(r.moon) << ", " << kindName(r.kind));
        const double jd = jdOf(r.when);
        int found = 0;
        for (const auto& e : jupiterEvents(jd - 10 * kMinute, jd + 10 * kMinute, moonsOnly())) {
            if (e.kind != r.kind || e.moon != r.moon) continue;
            ++found;
            CHECK(std::abs(e.jdUtc - jd) / kSecond < timeLimit(r.moon));
            CHECK(e.body == Body::Jupiter);
            CHECK(e.text.find(moonName(r.moon)) == 0);
        }
        CHECK(found == 1);
        ++count[static_cast<int>(r.kind)];
    }
    for (int k = 0; k < 8; ++k) CHECK(count[k] >= 12);   // every kind of phenomenon, a dozen times or more
}

TEST_CASE("events: every phenomenon the IMCCE lists, and no other", "[events]") {
    // Two days at a time, twelve times from 2024 to 2030, before and after opposition and at quadrature: the same
    // phenomena, one for one. That is also what is left out because it cannot be seen (Io's reappearance from an
    // eclipse behind the disc, and the like), and that a transit begins and ends at the SUNLIT disc's edge: timed
    // at the limb itself, ten of these transits' ends were 30 to 93 s off.
    std::size_t total = 0;
    for (const char* day : kImcceWindows) {
        INFO("two days from " << day);
        const double from = jdOf(day), to = from + 2.0;
        std::vector<EventRow> theirs;
        for (const auto& r : kImcceEvents)
            if (const double jd = jdOf(r.when); jd >= from && jd < to) theirs.push_back(r);
        const auto ours = jupiterEvents(from, to, moonsOnly());
        REQUIRE(ours.size() == theirs.size());
        std::vector<bool> taken(ours.size(), false);
        for (const auto& r : theirs) {
            INFO(r.when << ": " << moonName(r.moon) << ", " << kindName(r.kind));
            bool matched = false;
            for (std::size_t i = 0; i < ours.size() && !matched; ++i) {
                if (taken[i] || ours[i].kind != r.kind || ours[i].moon != r.moon) continue;
                if (std::abs(ours[i].jdUtc - jdOf(r.when)) / kSecond > timeLimit(r.moon)) continue;
                taken[i] = matched = true;
            }
            CHECK(matched);
        }
        CHECK(std::is_sorted(ours.begin(), ours.end(), [](const SkyEvent& a, const SkyEvent& b) { return a.jdUtc < b.jdUtc; }));
        total += ours.size();
    }
    CHECK(total == std::size(kImcceEvents));
    CHECK(total == 141);
}

TEST_CASE("events: the Great Red Spot's crossings as the IMCCE has them", "[events]") {
    // Ours come 32 s (2024) to 38 s (2030) BEFORE the IMCCE's, a second more each year: the service's System II
    // reads 0.33° to 0.38° under ours. That is, to a second, what counting the IAU's W = 43.3° + 870.270° d from
    // the node of Jupiter's equator on the Earth's equator OF DATE gives, where the expression is for the node on
    // J2000's (nodeOfDateDeg() above; the service works in the frame of date). Ours is the IAU's, and Meeus's
    // within 0.06° (tests/test_ephemeris.cpp): in the frame of date he turns System II 870.27003539° a day, which
    // is that node's 0.0129° a year put back. With the node allowed for, ours and the IMCCE's are within 1.1 s.
    for (const auto& r : kImcceRedSpot) {
        INFO(r.when);
        const double jd = jdOf(r.when);
        const RedSpot spot{r.longitude, jd, 0.0};   // where the IMCCE took it to be at that moment
        const auto events = jupiterEvents(jd - 30 * kMinute, jd + 30 * kMinute, redSpotOnly(spot, 0.0));
        REQUIRE(events.size() == 1);
        CHECK(events[0].kind == SkyEventKind::RedSpotTransit);
        CHECK_FALSE(events[0].moon);
        const double early = (jd - events[0].jdUtc) / kSecond, node = nodeOfDateDeg(jd);
        CHECK(early > 31);
        CHECK(early < 39);
        CHECK(node == Approx(0.0129 * (jd - 2451545.0) / 365.25).margin(0.003));
        CHECK(early == Approx(node / 870.27 * 86400).margin(1.5));
        CHECK(redSpotOffsetDeg(jd, spot) == Approx(node).margin(0.015));
        CHECK(redSpotOffsetDeg(events[0].jdUtc, spot) == Approx(0).margin(1e-6));
    }
}

TEST_CASE("events: the Red Spot's default, its drift and its time in good view", "[events]") {
    // the default: 98° on 2026 December 1, +1.55° per 30 days (JUPOS; see RedSpot)
    const RedSpot spot;
    CHECK(spot.epochJd == jdOf("2026-12-01"));
    CHECK(spot.longitudeAt(spot.epochJd) == Approx(98.0));
    CHECK(spot.longitudeAt(spot.epochJd + 60) == Approx(101.1));
    CHECK(spot.longitudeAt(spot.epochJd - 300) == Approx(82.5));
    CHECK(RedSpot{350.0, 2461000.5, 3.0}.longitudeAt(2461000.5 + 150) == Approx(5.0));   // around the globe
    CHECK(RedSpot{5.0, 2461000.5, 3.0}.longitudeAt(2461000.5 - 100) == Approx(355.0));

    // Three nights: it comes into view, crosses 50° of longitude later (83 minutes: System II turns 36.26° an hour)
    // and leaves after as long again, every 9 h 55.7 m
    const double from = jdOf("2026-12-05T12:00:00"), to = from + 3.0;
    const auto events = jupiterEvents(from, to, redSpotOnly(spot, 50.0));
    std::vector<double> crossings;
    for (std::size_t i = 0; i < events.size(); ++i) {
        const SkyEvent& e = events[i];
        INFO(std::to_string(e.jdUtc) << ": " << e.text);
        CHECK(e.jdUtc >= from);
        CHECK(e.jdUtc <= to);
        CHECK(e.body == Body::Jupiter);
        CHECK_FALSE(e.moon);
        const double offset = redSpotOffsetDeg(e.jdUtc, spot);
        if (e.kind == SkyEventKind::RedSpotTransit) {
            CHECK(offset == Approx(0).margin(1e-6));
            CHECK(bodyState(Body::Jupiter, e.jdUtc).cm2.value() == Approx(spot.longitudeAt(e.jdUtc)).margin(1e-6));
            CHECK(e.text == "The Great Red Spot crosses the central meridian");
            crossings.push_back(e.jdUtc);
        } else if (e.kind == SkyEventKind::RedSpotAppears) {
            CHECK(offset == Approx(-50).margin(1e-6));
            CHECK(e.text == "The Great Red Spot comes into good view");
        } else {
            CHECK(e.kind == SkyEventKind::RedSpotLeaves);
            CHECK(offset == Approx(50).margin(1e-6));
            CHECK(e.text == "The Great Red Spot passes out of good view");
        }
        if (i > 0) {   // in turn: appears, crosses, leaves, each 82.7 minutes after the last; then 7 h 30 m of nothing
            CHECK(e.jdUtc > events[i - 1].jdUtc);
            const double minutes = (e.jdUtc - events[i - 1].jdUtc) / kMinute;
            if (e.kind == SkyEventKind::RedSpotAppears) {
                CHECK(events[i - 1].kind == SkyEventKind::RedSpotLeaves);
                CHECK(minutes == Approx(595.68 - 2 * 82.73).margin(0.3));
            } else {
                CHECK(events[i - 1].kind == (e.kind == SkyEventKind::RedSpotTransit ? SkyEventKind::RedSpotAppears : SkyEventKind::RedSpotTransit));
                CHECK(minutes == Approx(82.73).margin(0.1));
            }
        }
    }
    REQUIRE(crossings.size() == 7);   // 72 hours of a 9.93-hour turn
    for (std::size_t i = 1; i < crossings.size(); ++i) CHECK((crossings[i] - crossings[i - 1]) / kMinute == Approx(595.68).margin(0.3));
    // The first of them, on 2026 December 5: 20:19:46 UT with the default (98.25° by then). The IMCCE's service
    // says 20:30:25 for the same crossing: it takes the spot at 104.34°, where its extrapolation of JUPOS's older
    // measurements puts it (6.09°: ten minutes), and its System II reads 0.35° under ours (35 s: the test above).
    CHECK((crossings[0] - jdOf("2026-12-05T20:19:46")) / kSecond == Approx(0).margin(3));
    CHECK((jdOf("2026-12-05T20:30:25.250") - crossings[0]) / kMinute ==
          Approx((104.3394 - spot.longitudeAt(crossings[0]) + nodeOfDateDeg(crossings[0])) / 870.27 * 1440).margin(0.03));

    // before it crosses it is on the following side: the offset runs from -180 through 0 to 180, 36.26° an hour
    const double before = redSpotOffsetDeg(crossings[0] - 1.0 / 24, spot), after = redSpotOffsetDeg(crossings[0] + 1.0 / 24, spot);
    CHECK(before == Approx(-36.26).margin(0.03));
    CHECK(after == Approx(36.26).margin(0.03));

    // no window: the crossings alone; a later longitude: later, 1.65 minutes a degree
    const auto alone = jupiterEvents(from, to, redSpotOnly(spot, 0.0));
    REQUIRE(alone.size() == crossings.size());
    RedSpot further = spot;
    further.longitudeDeg += 10.0;
    const auto later = jupiterEvents(from, to, redSpotOnly(further, 0.0));
    REQUIRE(!later.empty());
    CHECK((later[0].jdUtc - alone[0].jdUtc) / kMinute == Approx(16.55).margin(0.05));
}

TEST_CASE("events: the list is in order of time, and the options choose what is in it", "[events]") {
    const double from = jdOf("2026-12-05"), to = from + 2.0;
    const auto all = jupiterEvents(from, to);
    CHECK(all.size() == 12 + 14);   // the IMCCE's twelve of the moons, and nearly five turns of the Red Spot
    CHECK(std::is_sorted(all.begin(), all.end(), [](const SkyEvent& a, const SkyEvent& b) { return a.jdUtc < b.jdUtc; }));
    for (const auto& e : all) {
        CHECK(e.jdUtc >= from);
        CHECK(e.jdUtc <= to);
        CHECK(e.moon.has_value() == !ofTheRedSpot(e.kind));
        CHECK_FALSE(e.text.empty());
    }
    auto count = [&](const JupiterEventOptions& o, std::initializer_list<SkyEventKind> kinds) {
        int n = 0;
        for (const auto& e : jupiterEvents(from, to, o)) {
            CHECK(std::find(kinds.begin(), kinds.end(), e.kind) != kinds.end());
            ++n;
        }
        return n;
    };
    JupiterEventOptions o;
    o.shadowTransits = o.transits = o.eclipses = o.occultations = o.redSpot = false;
    CHECK(count(o, {}) == 0);
    o.shadowTransits = true;
    CHECK(count(o, {SkyEventKind::ShadowIngress, SkyEventKind::ShadowEgress}) == 2);
    o.shadowTransits = false, o.transits = true;
    CHECK(count(o, {SkyEventKind::TransitIngress, SkyEventKind::TransitEgress}) == 2);
    o.transits = false, o.eclipses = true;
    CHECK(count(o, {SkyEventKind::EclipseDisappearance, SkyEventKind::EclipseReappearance}) == 4);
    o.eclipses = false, o.occultations = true;
    CHECK(count(o, {SkyEventKind::OccultationDisappearance, SkyEventKind::OccultationReappearance}) == 4);
    o.occultations = false, o.redSpot = true;
    CHECK(count(o, {SkyEventKind::RedSpotAppears, SkyEventKind::RedSpotTransit, SkyEventKind::RedSpotLeaves}) == 14);

    // what a page prints for the evening of 2026 December 6 (the IMCCE: Io's shadow on the disc from 14:00:47 to
    // 16:17:14, Io itself from 15:10:59 to 17:27:16)
    std::vector<std::string> lines;
    for (const auto& e : jupiterEvents(jdOf("2026-12-06T13:30:00"), jdOf("2026-12-06T16:30:00"), moonsOnly())) {
        const int minuteOfDay = static_cast<int>(std::floor((e.jdUtc - jdOf("2026-12-06")) * 1440.0));
        lines.push_back(std::format("{:02d}:{:02d} {}", minuteOfDay / 60, minuteOfDay % 60, e.text));
    }
    CHECK(lines == std::vector<std::string>{"14:00 Io's shadow comes onto the disc", "15:11 Io moves onto the disc",
                                            "15:41 Ganymede comes out from behind Jupiter", "16:17 Io's shadow leaves the disc"});
    // a transit under way when the span begins gives its end alone, and the moons at that moment say why
    const auto late = jupiterEvents(jdOf("2026-12-06T16:30:00"), jdOf("2026-12-06T18:00:00"), moonsOnly());
    REQUIRE(late.size() == 2);
    CHECK(late[0].text == "Europa comes out from behind Jupiter");
    CHECK(late[1].text == "Io moves off the disc");
    CHECK(late[1].kind == SkyEventKind::TransitEgress);
    const auto moons = jupiterMoons(jdOf("2026-12-06T16:30:00"));
    CHECK(moons[0].aspect == MoonAspect::Transit);
    CHECK_FALSE(moons[0].shadowOnDisc);
    CHECK(moons[1].aspect == MoonAspect::Occulted);
    CHECK_FALSE(moons[1].eclipsed);   // out of the shadow, still behind the disc: its reappearance from eclipse is not listed
    CHECK(moons[2].aspect == MoonAspect::Clear);

    // the other texts
    const auto eclipses = jupiterEvents(jdOf("2026-12-06T07:00:00"), jdOf("2026-12-06T12:10:00"), moonsOnly());
    REQUIRE(eclipses.size() == 4);
    CHECK(eclipses[0].text == "Ganymede fades into Jupiter's shadow");
    CHECK(eclipses[1].text == "Ganymede comes out of Jupiter's shadow");
    CHECK(eclipses[2].text == "Europa fades into Jupiter's shadow");
    CHECK(eclipses[3].text == "Ganymede goes behind Jupiter");

    // no span, no events
    CHECK(jupiterEvents(from, from).empty());
    CHECK(jupiterEvents(to, from).empty());

    CHECK(std::string(moonName(JupiterMoon::Io)) == "Io");
    CHECK(std::string(moonName(JupiterMoon::Callisto)) == "Callisto");
    CHECK(std::string(aspectName(MoonAspect::Clear)) == "clear");
    CHECK(std::string(aspectName(MoonAspect::Transit)) == "in transit");
    CHECK(std::string(aspectName(MoonAspect::Occulted)) == "occulted");
    CHECK(std::string(aspectName(MoonAspect::Eclipsed)) == "eclipsed");
}

TEST_CASE("events: the Moon's features are the Gazetteer's", "[events]") {
    const auto features = lunarFeatures();
    CHECK(features.size() == 125);
    std::set<std::string> names;
    std::set<LunarFeatureKind> kinds;
    int ranks[4] = {};
    for (const auto& f : features) {
        INFO(f.name);
        CHECK(names.insert(f.name).second);
        kinds.insert(f.kind);
        CHECK(std::abs(f.latitudeDeg) < 75);
        CHECK(std::abs(f.longitudeDeg) < 80);   // the near side, clear of the limb
        CHECK(f.diameterKm > 2);   // (the smallest: Linné, 2.2 km, famous for more than its size)
        CHECK(f.diameterKm < 700);
        REQUIRE(f.rank >= 1);
        REQUIRE(f.rank <= 3);
        ++ranks[f.rank];
        CHECK_FALSE(std::string(lunarFeatureKindName(f.kind)).empty());
    }
    CHECK(kinds.size() == 8);
    CHECK(ranks[1] == 29);
    CHECK(ranks[2] == 60);
    CHECK(ranks[3] == 36);

    // The Gazetteer's figures (https://planetarynames.wr.usgs.gov/Feature/<id>): centre latitude, centre longitude
    // (planetographic, +East, -180 to 180), diameter in km
    struct Ref {
        const char* name;
        int id;
        LunarFeatureKind kind;
        double latitude, longitude, diameter;
    };
    const Ref refs[] = {
        {"Copernicus", 1296, LunarFeatureKind::Crater, 9.62, -20.08, 96.07},
        {"Tycho", 6163, LunarFeatureKind::Crater, -43.30, -11.22, 85.29},
        {"Plato", 4757, LunarFeatureKind::Crater, 51.62, -9.38, 100.68},
        {"Clavius", 1236, LunarFeatureKind::Crater, -58.62, -14.73, 230.77},
        {"Montes Apenninus", 4004, LunarFeatureKind::Mountains, 19.87, 0.03, 599.67},
        {"Vallis Alpes", 6290, LunarFeatureKind::Valley, 49.21, 3.63, 155.42},
        {"Rupes Recta", 5230, LunarFeatureKind::Scarp, -21.67, -7.70, 115.95},
        {"Sinus Iridum", 5565, LunarFeatureKind::Bay, 45.01, -31.67, 249.29},
        {"Mare Crisium", 3671, LunarFeatureKind::Sea, 16.18, 59.10, 555.92},
    };
    for (const auto& r : refs) {
        INFO(r.name);
        const LunarFeature* f = featureNamed(r.name);
        REQUIRE(f);
        CHECK(f->kind == r.kind);
        CHECK(f->latitudeDeg == r.latitude);
        CHECK(f->longitudeDeg == r.longitude);
        CHECK(f->diameterKm == r.diameter);
        CHECK(f->rank == 1);
    }
    CHECK(featureNamed("Rima Hyginus")->kind == LunarFeatureKind::Rille);
    CHECK(featureNamed("Promontorium Laplace")->kind == LunarFeatureKind::Cape);
    CHECK(featureNamed("Stöfler"));   // names as the IAU writes them, in UTF-8
    CHECK(featureNamed("Vallis Schröteri"));
    CHECK(std::string(lunarFeatureKindName(LunarFeatureKind::Crater)) == "crater");
    CHECK(std::string(lunarFeatureKindName(LunarFeatureKind::Mountains)) == "mountains");
}

TEST_CASE("events: what stands on the Moon's terminator", "[events]") {
    // The Sun rises on a feature when the colongitude reaches its west longitude: Copernicus at 20°, Tycho at 11°,
    // Plato at 9°, and sets on it half a turn later.
    struct Ref {
        const char* name;
        double sunrise;   ///< colongitude: the Gazetteer's longitude, west
    };
    for (const Ref& r : {Ref{"Copernicus", 20.08}, Ref{"Tycho", 11.22}, Ref{"Plato", 9.38}, Ref{"Theophilus", 360 - 26.28}, Ref{"Grimaldi", 68.36}}) {
        INFO(r.name);
        const LunarFeature* f = featureNamed(r.name);
        REQUIRE(f);
        const double cosLatitude = std::cos(f->latitudeDeg * kDeg);
        // on the line: the Sun on the horizon at its centre, rising
        auto at = onTerminator(r.name, r.sunrise);
        REQUIRE(at);
        CHECK(at->feature == f);
        CHECK(at->terminator == Terminator::Morning);
        CHECK(at->sunAltitudeDeg == Approx(0).margin(0.01));
        // 3° of colongitude (six hours) later the Sun is that high less the latitude's foreshortening
        at = onTerminator(r.name, r.sunrise + 3);
        REQUIRE(at);
        CHECK(at->terminator == Terminator::Morning);
        CHECK(at->sunAltitudeDeg == Approx(std::asin(cosLatitude * std::sin(3 * kDeg)) / kDeg).margin(1e-9));
        CHECK(at->sunAltitudeDeg > 1.8);
        // a degree before, the centre is still in the dark, the far wall lit (these are 85 km across and more)
        at = onTerminator(r.name, r.sunrise - 1);
        REQUIRE(at);
        CHECK(at->sunAltitudeDeg < 0);
        // well before, and with the Sun more than 8° up (a day later at the equator), it is not listed
        CHECK_FALSE(onTerminator(r.name, r.sunrise - 6));
        CHECK_FALSE(onTerminator(r.name, r.sunrise + 9 / cosLatitude + 4));
        // sunset: the evening terminator, the Sun as high 3° before it as 3° after sunrise
        at = onTerminator(r.name, r.sunrise + 180 - 3);
        REQUIRE(at);
        CHECK(at->terminator == Terminator::Evening);
        CHECK(at->sunAltitudeDeg == Approx(std::asin(cosLatitude * std::sin(3 * kDeg)) / kDeg).margin(1e-9));
        CHECK_FALSE(onTerminator(r.name, r.sunrise + 180 + 6));
        CHECK_FALSE(onTerminator(r.name, r.sunrise + 90));   // at its noon
    }

    // The RASC's list: the day from First Quarter ("Q-Day") on which the sunrise terminator reaches each feature,
    // in whole days. The colongitude grows 12.19° a day from 0° at First Quarter: the day the Sun rises on the
    // feature's centre here is the RASC's within a day (measured: 0.84 at worst, for the two seas, which are wide;
    // the craters within 0.67). The names are the IAU's for the RASC's English ones.
    struct Day {
        const char* name;
        int qDay;
    };
    const Day days[] = {
        {"Endymion", -5}, {"Cleomedes", -5}, {"Mare Crisium", -5}, {"Langrenus", -5}, {"Vendelinus", -5}, {"Petavius", -5},
        {"Furnerius", -5}, {"Macrobius", -4}, {"Taruntius", -4}, {"Vallis Rheita", -4}, {"Atlas", -3}, {"Hercules", -3},
        {"Montes Pyrenaeus", -3}, {"Fracastorius", -3}, {"Piccolomini", -3}, {"Posidonius", -2}, {"Plinius", -2}, {"Theophilus", -2},
        {"Cyrillus", -2}, {"Catharina", -2}, {"Mare Nectaris", -2}, {"Rupes Altai", -2}, {"Aristoteles", -1}, {"Eudoxus", -1},
        {"Bessel", -1}, {"Montes Haemus", -1}, {"Manilius", -1}, {"Julius Caesar", -1}, {"Maurolycus", -1}, {"Vallis Alpes", 0},
        {"Montes Alpes", 0}, {"Cassini", 0}, {"Montes Caucasus", 0}, {"Aristillus", 0}, {"Autolycus", 0}, {"Montes Apenninus", 0},
        {"Sinus Medii", 0}, {"Hipparchus", 0}, {"Albategnius", 0}, {"Ptolemaeus", 0}, {"Alphonsus", 0}, {"Arzachel", 0},
        {"Plato", 1}, {"Montes Teneriffe", 1}, {"Montes Spitzbergen", 1}, {"Archimedes", 1}, {"Timocharis", 1}, {"Eratosthenes", 1},
        {"Sinus Aestuum", 1}, {"Rupes Recta", 1}, {"Tycho", 1}, {"Maginus", 1}, {"Clavius", 1}, {"Montes Recti", 2},
        {"Montes Carpatus", 2}, {"Copernicus", 2}, {"Reinhold", 2}, {"Montes Riphaeus", 2}, {"Bullialdus", 2}, {"Longomontanus", 2},
        {"Montes Jura", 3}, {"Sinus Iridum", 3}, {"Kepler", 3}, {"Gassendi", 3}, {"Schiller", 3}, {"Aristarchus", 4},
        {"Mare Humorum", 4}, {"Mersenius", 4}, {"Schickard", 5}, {"Hevelius", 6}, {"Grimaldi", 6},
    };
    const double perDay = 360.0 / 29.530589;
    for (const auto& d : days) {
        INFO(d.name);
        REQUIRE(featureNamed(d.name));
        // the colongitude at which the Sun comes up on its centre, to 0.05°, looked for through the day before to the day after
        std::optional<double> sunrise;
        for (double c = (d.qDay - 1.0) * perDay; c <= (d.qDay + 1.0) * perDay && !sunrise; c += 0.05) {
            const auto at = onTerminator(d.name, c);
            if (at && at->terminator == Terminator::Morning && at->sunAltitudeDeg >= 0) sunrise = c;
        }
        REQUIRE(sunrise);
        CHECK(*sunrise / perDay == Approx(d.qDay).margin(0.9));
        CHECK(wrap180(*sunrise + featureNamed(d.name)->longitudeDeg) == Approx(0).margin(0.06));
    }

    // Just after First Quarter (colongitude 3°) the list is what every guide names for that evening: the chain
    // Ptolemaeus - Alphonsus - Arzachel, the Apennines, the Alps and their valley, with the showpieces first
    const auto firstQuarter = featuresNearTerminator(3.0);
    REQUIRE(firstQuarter.size() == 12);   // the default cap
    std::set<std::string> listed;
    for (std::size_t i = 0; i < firstQuarter.size(); ++i) {
        const auto& t = firstQuarter[i];
        listed.insert(t.feature->name);
        CHECK(t.terminator == Terminator::Morning);
        CHECK(t.sunAltitudeDeg < 8.0 + t.feature->diameterKm / 2 / 1737.4 / kDeg);
        if (i > 0) {   // best first: by rank, then the larger
            const LunarFeature &a = *firstQuarter[i - 1].feature, &b = *t.feature;
            CHECK((a.rank < b.rank || (a.rank == b.rank && a.diameterKm >= b.diameterKm)));
        }
    }
    for (const char* name : {"Ptolemaeus", "Alphonsus", "Arzachel", "Montes Apenninus", "Montes Alpes", "Vallis Alpes", "Montes Caucasus"}) {
        INFO(name);
        CHECK(listed.count(name) == 1);
    }
    CHECK(firstQuarter[0].feature->rank == 1);
    CHECK(std::string(firstQuarter[0].feature->name) == "Montes Apenninus");   // the largest of the showpieces there

    // the cap, and how far from the line counts
    TerminatorOptions o;
    o.limit = 3;
    CHECK(featuresNearTerminator(3.0, o).size() == 3);
    o.limit = 0;
    CHECK(featuresNearTerminator(3.0, o).empty());
    o.limit = 1000;
    const std::size_t within8 = featuresNearTerminator(3.0, o).size();
    o.withinDeg = 3.0;
    const std::size_t within3 = featuresNearTerminator(3.0, o).size();
    o.withinDeg = 20.0;
    const std::size_t within20 = featuresNearTerminator(3.0, o).size();
    CHECK(within8 > 12);
    CHECK(within3 < within8);
    CHECK(within20 > within8);
    // at Full Moon the two lines are at the limbs, and little of the table is near them
    o.withinDeg = 8.0;
    CHECK(featuresNearTerminator(90.0, o).size() < 6);
    // one line crosses the near side at a time: the morning one at colongitude 75° (it is at 75° W, beyond Grimaldi,
    // the daylight to its east), the evening one at the same place half a turn later (the daylight to its west)
    const auto gibbous = featuresNearTerminator(75.0, o), waning = featuresNearTerminator(255.0, o);
    CHECK(gibbous.size() >= 3);
    CHECK(waning.size() >= 1);
    CHECK(waning.size() < gibbous.size());
    for (const auto& t : gibbous) CHECK(t.terminator == Terminator::Morning);
    for (const auto& t : waning) CHECK(t.terminator == Terminator::Evening);

    // The Sun's latitude tilts the line: 1.5° north, the Sun rises on Plato (51.6° N) nearly two degrees of
    // colongitude sooner
    TerminatorOptions north;
    north.subSolarLatitudeDeg = 1.5;
    CHECK(onTerminator("Plato", 9.38 - 1.89, north)->sunAltitudeDeg == Approx(0).margin(0.01));
    CHECK(onTerminator("Plato", 9.38, north)->sunAltitudeDeg > 1.0);

    // Libration: Gauss (36° N, 79° E) is on the morning terminator of a day-old crescent; with the Moon turned 8°
    // west and 6.9° south (about as far as it goes) it is beyond the limb
    REQUIRE(onTerminator("Gauss", 283.0));
    TerminatorOptions turned;
    turned.librationLongitudeDeg = -8.0;
    turned.librationLatitudeDeg = -6.9;
    CHECK_FALSE(onTerminator("Gauss", 283.0, turned));
    CHECK(onTerminator("Langrenus", 300.0, turned));   // (61° E: still in sight)
    turned.librationLongitudeDeg = 8.0;
    CHECK(onTerminator("Gauss", 283.0, turned));
}

TEST_CASE("events: residuals", "[.events-report]") {
    // ./slopcap-tests "[.events-report]" prints what the tests above hold to limits
    std::printf("moons against Horizons, ours - Horizons, arcsec east and north\n");
    for (const auto& r : kHorizonsMoons) {
        const auto moons = jupiterMoons(r.jd);
        for (std::size_t i = 0; i < 4; ++i) {
            const auto [e, n] = tangentOffset(r.moons[i].place, r.jupiter);
            const auto& m = moons[i];
            std::printf("JD %.4f %-9s %c %-10s %+7.3f %+7.3f   at %9.4f %9.4f radii%s\n", r.jd, moonName(m.moon), r.moons[i].vis, aspectName(m.aspect),
                        m.place.eastArcsec - e, m.place.northArcsec - n, m.place.eastRadii, m.place.northRadii, m.shadowOnDisc ? ", shadow on the disc" : "");
        }
    }
    std::printf("phenomena against the IMCCE, ours - IMCCE, seconds\n");
    for (const auto& r : kImcceEvents) {
        const double jd = jdOf(r.when);
        for (const auto& e : jupiterEvents(jd - 10 * kMinute, jd + 10 * kMinute, moonsOnly()))
            if (e.kind == r.kind && e.moon == r.moon) std::printf("%s %-9s %-26s %+6.1f\n", r.when, moonName(r.moon), kindName(r.kind), (e.jdUtc - jd) / kSecond);
    }
    std::printf("Red Spot crossings against the IMCCE, ours - IMCCE, seconds\n");
    for (const auto& r : kImcceRedSpot) {
        const double jd = jdOf(r.when);
        for (const auto& e : jupiterEvents(jd - 30 * kMinute, jd + 30 * kMinute, redSpotOnly(RedSpot{r.longitude, jd, 0.0}, 0.0)))
            std::printf("%s %+6.1f\n", r.when, (e.jdUtc - jd) / kSecond);
    }
}
