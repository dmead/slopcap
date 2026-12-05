// The ephemeris (analysis/ephemeris, on Astronomy Engine) against JPL Horizons; the physical ephemeris worked out on
// top of it against Horizons too, and where Horizons has nothing (Jupiter's Systems I and II, Saturn's System I)
// against a worked example of Meeus's and the A.L.P.O.'s tables; and the sidecar's lines (analysis/sidecar).
//
// Horizons: https://ssd.jpl.nasa.gov/api/horizons.api, asked on 2026-12-04 (DE441; the planets' own satellite
// solutions for their centres), observer tables (EPHEM_TYPE=OBSERVER) with ANG_FORMAT=DEG, EXTRA_PREC=YES,
// REF_SYSTEM=ICRF, APPARENT=AIRLESS and QUANTITIES=1,2,3,4,7,8,9,10,13,14,15,17,20,24,30, for
//   the Earth's centre   CENTER=500@399
//   "Greenwich"          CENTER=coord@399, COORD_TYPE=GEODETIC, SITE_COORD='0,51.4779,0' (E-lon, lat, km)
//   a southern site      the same with SITE_COORD='-70.0,-30.0,0' (70° W, 30° S: a longitude's sign shows there)
// at TLIST = 2459288.625, 2461321.729166667, 2463770.427083333 (JD, UT: 2021-03-15 03:00, 2026-10-08 05:30,
// 2033-06-21 22:15). Its TDB - UT was 69.18 s at all three. The refracted elevation and the airmass are from the
// same requests with APPARENT=REFRACTED. The numbers below are Horizons' output, rounded as shown.
#include "analysis/ephemeris.hpp"
#include "analysis/sidecar.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace slopcap::analysis;
using Catch::Approx;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kNone = -999.0;   ///< Horizons printed "n.a."
constexpr double kMar2021 = 2459288.625, kOct2026 = 2461321.729166667, kJun2033 = 2463770.427083333;

enum Where { kCentre, kGreenwich, kSouth };
std::optional<Site> siteOf(Where w) {
    if (w == kGreenwich) return Site{51.4779, 0.0};
    if (w == kSouth) return Site{-30.0, -70.0};
    return std::nullopt;
}
const char* whereName(Where w) { return w == kGreenwich ? "Greenwich" : w == kSouth ? "30 S 70 W" : "geocentric"; }

struct Place {
    double ra, dec;           ///< apparent, of date ("a-app"), degrees
    double raIcrf, decIcrf;   ///< astrometric, ICRF, degrees
    double delta;             ///< AU
};
struct Look {
    double diameter;      ///< Ang-diam, arcsec
    double illuminated;   ///< Illu%, percent
    double magnitude;     ///< APmag
    double phase;         ///< S-T-O, degrees
};
struct Disc {
    double subLon, subLat;   ///< ObsSub-LON / -LAT: planetodetic, west positive but on the Sun, Moon, Venus and Uranus
    double sunLon;           ///< SunSub-LON
    double poleAngle;        ///< NP.ang
};
struct Motion {
    double raCosDec, dec;   ///< dRA*cosD, d(DEC)/dt: arcsec per HOUR
};
struct Sky {
    double azimuth = kNone, elevation = kNone;   ///< airless
    double refracted = kNone, airmass = kNone;   ///< (airmass: only above the horizon)
};
struct Row {
    Body body;
    Where where;
    double jd;
    Place place;
    Look look;
    Disc disc;
    Motion motion;
    Sky sky;
};

const Row kHorizons[] = {
    {Body::Sun, kCentre, kMar2021, {355.179807, -2.086306, 354.917165, -2.199761, 0.9944681178}, {1929.134, 100.0000, -26.75, 0.000},
     {37.086, -7.168, kNone, 335.546}, {137.284, 59.268}, {}},
    {Body::Sun, kCentre, kOct2026, {193.774026, -5.893226, 193.430838, -5.749145, 0.9993008288}, {1919.805, 100.0000, -26.74, 0.000},
     {198.975, 6.348, kNone, 26.239}, {136.586, -57.213}, {}},
    {Body::Sun, kCentre, kJun2033, {90.920125, 23.429613, 90.415045, 23.434369, 1.0162891437}, {1887.713, 100.0000, -26.71, 0.000},
     {281.151, 1.830, kNone, 353.347}, {143.146, -0.920}, {}},
    {Body::Sun, kGreenwich, kMar2021, {355.180808, -2.088175, 354.918206, -2.201632, 0.9944888508}, {1929.094, 100.0000, -26.75, 0.000},
     {37.086, -7.166, kNone, 335.546}, {138.345, 59.231}, {50.90080, -29.04445, -28.39783, kNone}},
    {Body::Sun, kGreenwich, kOct2026, {193.775550, -5.895102, 193.432365, -5.751027, 0.9993062747}, {1919.794, 100.0000, -26.74, 0.000},
     {198.977, 6.349, kNone, 26.239}, {136.696, -57.360}, {90.24202, -7.35073, -6.70412, kNone}},
    {Body::Sun, kGreenwich, kJun2033, {90.919335, 23.427373, 90.414318, 23.432116, 1.0162977438}, {1887.697, 100.0000, -26.71, 0.000},
     {281.150, 1.832, kNone, 353.346}, {144.411, -1.172}, {335.07594, -11.49398, -10.84737, kNone}},
    {Body::Sun, kSouth, kMar2021, {355.178763, -2.085018, 354.916190, -2.198472, 0.9945001799}, {1929.072, 100.0000, -26.75, 0.000},
     {37.085, -7.169, kNone, 335.546}, {139.069, 59.299}, {223.87299, -48.70169, -48.05508, kNone}},
    {Body::Sun, kSouth, kOct2026, {193.774523, -5.891806, 193.431411, -5.747727, 0.9993340586}, {1919.741, 100.0000, -26.74, 0.000},
     {198.975, 6.347, kNone, 26.239}, {138.510, -57.266}, {154.78605, -51.11524, -50.46862, kNone}},
    {Body::Sun, kSouth, kJun2033, {90.917880, 23.430837, 90.412786, 23.435555, 1.0162935829}, {1887.705, 100.0000, -26.71, 0.000},
     {281.149, 1.828, kNone, 353.346}, {142.914, -1.695}, {293.60931, -6.05423, -5.40762, kNone}},
    {Body::Moon, kCentre, kMar2021, {14.527974, 1.493303, 14.264677, 1.382721, 0.0026801949}, {1787.576, 2.9354, -5.84, 160.275},
     {2.603, 5.718, 163.278, 338.057}, {1648.768, 776.128}, {}},
    {Body::Moon, kCentre, kOct2026, {165.725395, 4.561566, 165.381584, 4.704245, 0.0025349896}, {1889.970, 6.6827, -6.83, 150.032},
     {4.694, 1.916, 214.658, 21.227}, {1802.228, -943.070}, {}},
    {Body::Moon, kCentre, kJun2033, {24.883444, 9.577752, 24.442145, 9.409820, 0.0024712970}, {1938.680, 28.4156, -9.05, 115.572},
     {1.112, 0.953, 245.552, 337.355}, {2046.522, 591.936}, {}},
    {Body::Moon, kGreenwich, kMar2021, {14.751974, 0.776486, 14.489065, 0.666039, 0.0027039719}, {1771.857, 2.9661, -5.83, 160.171},
     {2.543, 6.467, 163.278, 338.055}, {2123.928, 772.664}, {28.41975, -34.18390, -33.53729, kNone}},
    {Body::Moon, kGreenwich, kOct2026, {166.280383, 3.828769, 165.937178, 3.971789, 0.0025220388}, {1899.675, 6.3514, -6.78, 150.801},
     {5.476, 2.399, 214.658, 21.297}, {1585.969, -913.044}, {106.07863, 17.21444, 17.26781, 3.336}},
    {Body::Moon, kGreenwich, kJun2033, {25.276196, 8.744194, 24.835992, 8.576746, 0.0024863989}, {1926.905, 28.3743, -9.04, 115.625},
     {1.150, 1.872, 245.552, 337.419}, {2485.633, 641.646}, {41.70108, -21.11023, -20.46362, kNone}},
    {Body::Moon, kSouth, kMar2021, {13.959237, 1.927752, 13.695838, 1.816881, 0.0027063449}, {1770.303, 2.7976, -5.78, 160.748},
     {2.237, 5.103, 163.278, 338.005}, {2146.508, 750.853}, {246.15454, -38.15964, -37.51303, kNone}},
    {Body::Moon, kSouth, kOct2026, {166.297532, 4.985947, 165.953639, 5.129036, 0.0025635288}, {1868.929, 6.5168, -6.77, 150.415},
     {5.071, 1.314, 214.658, 21.285}, {2350.859, -888.259}, {112.98636, -42.35212, -41.70551, kNone}},
    {Body::Moon, kSouth, kJun2033, {24.445374, 9.934335, 24.003815, 9.765821, 0.0025062674}, {1911.629, 28.6298, -9.04, 115.300},
     {0.851, 0.457, 245.552, 337.278}, {2706.765, 516.814}, {240.94071, -55.38269, -54.73608, kNone}},
    {Body::Mercury, kCentre, kMar2021, {331.649407, -13.366092, 331.373534, -13.466085, 1.0665148122}, {6.310, 68.3907, 0.04, 68.414},
     {205.108, -5.306, 273.432, 338.223}, {188.853, 54.065}, {}},
    {Body::Mercury, kCentre, kOct2026, {216.395800, -17.107147, 216.029303, -16.986382, 1.0719934820}, {6.278, 68.3064, -0.02, 68.528},
     {194.376, 3.615, 125.900, 25.658}, {157.263, -68.548}, {}},
    {Body::Mercury, kCentre, kJun2033, {109.178278, 20.499399, 108.687857, 20.561864, 0.6158698269}, {10.928, 11.8115, 2.19, 139.803},
     {218.238, 7.806, 77.809, 3.890}, {-11.034, -39.905}, {}},
    {Body::Mercury, kGreenwich, kMar2021, {331.650729, -13.367683, 331.374878, -13.467689, 1.0665328967}, {6.310, 68.3903, 0.04, 68.415},
     {205.107, -5.304, 273.432, 338.222}, {189.390, 53.782}, {79.68684, -25.12211, -24.47549, kNone}},
    {Body::Mercury, kGreenwich, kOct2026, {216.397099, -17.108639, 216.030625, -16.987890, 1.0720148104}, {6.278, 68.3079, -0.02, 68.526},
     {194.374, 3.616, 125.900, 25.658}, {157.874, -68.901}, {79.58017, -30.04307, -29.39645, kNone}},
    {Body::Mercury, kGreenwich, kJun2033, {109.176368, 20.495907, 108.685999, 20.558353, 0.6158758220}, {10.928, 11.8110, 2.19, 139.804},
     {218.239, 7.809, 77.809, 3.889}, {-9.383, -40.492}, {318.02139, -7.96364, -7.31703, kNone}},
    {Body::Mercury, kSouth, kMar2021, {331.649196, -13.364528, 331.373403, -13.464519, 1.0665457883}, {6.310, 68.3903, 0.04, 68.414},
     {205.107, -5.308, 273.432, 338.223}, {190.720, 54.088}, {185.24604, -46.48834, -45.84173, kNone}},
    {Body::Mercury, kSouth, kOct2026, {216.395467, -17.105491, 216.029053, -16.984722, 1.0720223049}, {6.278, 68.3057, -0.02, 68.529},
     {194.377, 3.614, 125.900, 25.658}, {159.110, -68.476}, {189.10994, -42.41038, -41.76376, kNone}},
    {Body::Mercury, kSouth, kJun2033, {109.174987, 20.501780, 108.684521, 20.564210, 0.6158626135}, {10.928, 11.8095, 2.19, 139.807},
     {218.241, 7.803, 77.809, 3.888}, {-12.414, -40.931}, {300.56209, 9.65684, 9.74991, 5.719}},
    {Body::Venus, kCentre, kMar2021, {353.166340, -4.515984, 352.902937, -4.628985, 1.7181947409}, {9.713, 99.8580, -3.90, 4.314},
     {320.081, 0.467, 316.257, 337.500}, {171.627, 74.065}, {}},
    {Body::Venus, kCentre, kOct2026, {213.044429, -21.281286, 212.673923, -21.155593, 0.3117523149}, {53.531, 8.7057, -4.61, 145.683},
     {317.868, 8.747, 105.200, 19.818}, {-28.995, 4.918}, {}},
    {Body::Venus, kCentre, kJun2033, {44.850058, 14.226091, 44.390300, 14.095859, 0.8839250123}, {18.880, 60.8136, -4.20, 77.506},
     {173.676, 1.470, 96.114, 343.265}, {154.165, 45.322}, {}},
    {Body::Venus, kGreenwich, kMar2021, {353.166927, -4.517035, 352.903563, -4.630039, 1.7182161866}, {9.713, 99.8580, -3.90, 4.314},
     {320.081, 0.468, 316.257, 337.500}, {172.220, 74.017}, {54.29359, -30.15791, -29.51130, kNone}},
    {Body::Venus, kGreenwich, kOct2026, {213.049211, -21.286240, 212.678718, -21.160572, 0.3117743273}, {53.527, 8.7089, -4.61, 145.677},
     {317.874, 8.750, 105.200, 19.817}, {-27.128, 3.370}, {85.53232, -31.13714, -30.49053, kNone}},
    {Body::Venus, kGreenwich, kJun2033, {44.850592, 14.223601, 44.390894, 14.093374, 0.8839411919}, {18.880, 60.8138, -4.20, 77.505},
     {173.676, 1.472, 96.114, 343.265}, {155.700, 45.456}, {20.26350, -22.17826, -21.53165, kNone}},
    {Body::Venus, kSouth, kMar2021, {353.165743, -4.515195, 352.902410, -4.628192, 1.7182263977}, {9.713, 99.8580, -3.90, 4.315},
     {320.081, 0.466, 316.257, 337.500}, {172.678, 74.102}, {219.30032, -47.87131, -47.22470, kNone}},
    {Body::Venus, kSouth, kOct2026, {213.043879, -21.275199, 212.673466, -21.149503, 0.3117789889}, {53.526, 8.7037, -4.61, 145.688},
     {317.865, 8.742, 105.200, 19.817}, {-22.589, 5.079}, {184.38201, -38.60311, -37.95649, kNone}},
    {Body::Venus, kSouth, kJun2033, {44.848096, 14.227064, 44.388387, 14.096813, 0.8839529146}, {18.879, 60.8148, -4.20, 77.504},
     {173.675, 1.468, 96.114, 343.264}, {155.597, 44.890}, {262.83307, -40.90789, -40.26127, kNone}},
    {Body::Mars, kCentre, kMar2021, {64.283773, 22.828664, 63.974323, 22.777326, 1.6027367726}, {5.843, 90.3522, 1.05, 36.194},
     {223.143, -8.864, 190.594, 324.231}, {86.973, 15.460}, {}},
    {Body::Mars, kCentre, kOct2026, {128.518225, 19.915416, 128.131913, 20.006217, 1.6147375560}, {5.800, 90.1542, 1.03, 36.572},
     {48.855, 16.843, 82.764, 354.144}, {83.116, -18.491}, {}},
    {Body::Mars, kCentre, kJun2033, {279.574004, -27.362713, 279.042273, -27.395927, 0.4372089856}, {21.421, 99.7153, -2.49, 6.122},
     {164.062, -3.018, 170.181, 21.948}, {-41.441, -12.073}, {}},
    {Body::Mars, kGreenwich, kMar2021, {64.283261, 22.827249, 63.973868, 22.775901, 1.6027458689}, {5.843, 90.3519, 1.05, 36.194},
     {223.144, -8.864, 190.594, 324.231}, {87.779, 15.307}, {335.26567, -12.17503, -11.52842, kNone}},
    {Body::Mars, kGreenwich, kOct2026, {128.518765, 19.914580, 128.132404, 20.005391, 1.6147044001}, {5.800, 90.1538, 1.03, 36.573},
     {48.855, 16.844, 82.764, 354.144}, {82.338, -18.344}, {133.21603, 51.06912, 51.08280, 1.284}},
    {Body::Mars, kGreenwich, kJun2033, {279.576329, -27.367869, 279.044527, -27.401105, 0.4372049845}, {21.421, 99.7150, -2.49, 6.126},
     {164.058, -3.014, 170.181, 21.946}, {-44.126, -12.955}, {148.89162, 5.23085, 5.38669, 9.689}},
    {Body::Mars, kSouth, kMar2021, {64.282357, 22.829449, 63.972897, 22.778079, 1.6027412307}, {5.843, 90.3516, 1.05, 36.195},
     {223.144, -8.866, 190.594, 324.231}, {86.836, 14.978}, {292.89888, -6.07389, -5.42727, kNone}},
    {Body::Mars, kSouth, kOct2026, {128.519588, 19.916026, 128.133289, 20.006856, 1.6147502998}, {5.800, 90.1536, 1.04, 36.574},
     {48.854, 16.842, 82.764, 354.145}, {83.313, -18.074}, {76.65151, -17.44523, -16.79862, kNone}},
    {Body::Mars, kSouth, kJun2033, {279.579238, -27.359621, 279.047544, -27.392887, 0.4372079605}, {21.421, 99.7151, -2.49, 6.125},
     {164.059, -3.023, 170.181, 21.945}, {-40.221, -14.100}, {121.07470, 1.45719, 1.77885, 20.674}},
    {Body::Jupiter, kCentre, kMar2021, {322.358694, -15.469875, 322.075926, -15.559748, 5.8539643406}, {33.677, 99.6824, -2.01, 6.457},
     {219.331, -0.104, 225.791, 339.537}, {30.829, 9.858}, {}},
    {Body::Jupiter, kCentre, kOct2026, {143.443191, 15.129255, 143.076462, 15.247044, 5.8329155742}, {33.799, 99.4149, -1.90, 8.771},
     {168.792, 0.052, 177.563, 20.751}, {24.024, -7.661}, {}},
    {Body::Jupiter, kCentre, kJun2033, {339.389954, -9.789805, 338.946550, -9.966320, 4.5363794355}, {43.459, 99.1343, -2.54, 10.680},
     {98.677, 1.138, 109.343, 335.925}, {2.045, 0.046}, {}},
    {Body::Jupiter, kGreenwich, kMar2021, {322.358941, -15.470157, 322.076187, -15.560045, 5.8539795836}, {33.677, 99.6824, -2.01, 6.457},
     {219.331, -0.104, 225.791, 339.537}, {30.890, 9.795}, {88.67203, -20.98723, -20.34062, kNone}},
    {Body::Jupiter, kGreenwich, kOct2026, {143.443421, 15.128979, 143.076651, 15.246778, 5.8328884563}, {33.799, 99.4149, -1.90, 8.771},
     {168.792, 0.053, 177.563, 20.751}, {23.846, -7.616}, {119.51040, 39.50507, 39.52555, 1.569}},
    {Body::Jupiter, kGreenwich, kJun2033, {339.390288, -9.790204, 338.946890, -9.966728, 4.5363874656}, {43.459, 99.1343, -2.54, 10.680},
     {98.677, 1.139, 109.343, 335.925}, {2.074, -0.008}, {92.08780, -10.88638, -10.23976, kNone}},
    {Body::Jupiter, kSouth, kMar2021, {322.358651, -15.469577, 322.075963, -15.559453, 5.8539941355}, {33.677, 99.6824, -2.01, 6.457},
     {219.331, -0.104, 225.791, 339.537}, {31.169, 9.849}, {172.48629, -44.21333, -43.56671, kNone}},
    {Body::Jupiter, kSouth, kOct2026, {143.443502, 15.129399, 143.076805, 15.247207, 5.8329356582}, {33.799, 99.4148, -1.90, 8.771},
     {168.792, 0.052, 177.563, 20.751}, {24.164, -7.579}, {88.10588, -28.13264, -27.48603, kNone}},
    {Body::Jupiter, kSouth, kJun2033, {339.389999, -9.789461, 338.946672, -9.965979, 4.5364110421}, {43.459, 99.1343, -2.54, 10.680},
     {98.677, 1.138, 109.343, 335.925}, {2.471, 0.027}, {158.04445, -47.74499, -47.09838, kNone}},
    {Body::Saturn, kCentre, kMar2021, {312.483551, -18.233503, 312.191691, -18.310073, 10.6554517750}, {15.597, 99.8761, 0.74, 4.029},
     {69.856, 21.778, 73.802, 6.705}, {13.886, 3.601}, {}},
    {Body::Saturn, kCentre, kOct2026, {11.184623, 1.858859, 10.833460, 1.709032, 8.4363006891}, {19.700, 99.9981, 0.35, 0.502},
     {12.440, -8.966, 12.190, 3.254}, {-10.823, -4.579}, {}},
    {Body::Saturn, kCentre, kJun2033, {100.196809, 22.574198, 99.696165, 22.608675, 10.0227840604}, {16.582, 99.9930, 0.08, 0.967},
     {262.702, -30.723, 261.665, 354.038}, {19.350, -1.133}, {}},
    {Body::Saturn, kGreenwich, kMar2021, {312.483697, -18.233652, 312.191841, -18.310239, 10.6554641669}, {15.597, 99.8761, 0.74, 4.029},
     {69.856, 21.778, 73.802, 6.705}, {13.897, 3.559}, {98.17422, -16.95762, -16.31101, kNone}},
    {Body::Saturn, kGreenwich, kOct2026, {11.184444, 1.858636, 10.833279, 1.708807, 8.4362987738}, {19.700, 99.9981, 0.35, 0.502},
     {12.440, -8.966, 12.190, 3.254}, {-10.828, -4.585}, {269.73863, 2.58397, 2.83192, 15.745}},
    {Body::Saturn, kGreenwich, kJun2033, {100.196663, 22.573988, 99.696069, 22.608452, 10.0227911849}, {16.582, 99.9930, 0.08, 0.967},
     {262.702, -30.723, 261.665, 354.038}, {19.466, -1.166}, {326.59123, -9.48464, -8.83803, kNone}},
    {Body::Saturn, kSouth, kMar2021, {312.483529, -18.233328, 312.191747, -18.309904, 10.6554789747}, {15.597, 99.8761, 0.74, 4.029},
     {69.856, 21.778, 73.802, 6.705}, {14.067, 3.586}, {160.84504, -39.52037, -38.87376, kNone}},
    {Body::Saturn, kSouth, kOct2026, {11.184617, 1.859012, 10.833382, 1.709184, 8.4362662868}, {19.700, 99.9981, 0.35, 0.502},
     {12.440, -8.966, 12.190, 3.254}, {-11.048, -4.581}, {328.18881, 53.71814, 53.73058, 1.239}},
    {Body::Saturn, kSouth, kJun2033, {100.196612, 22.574361, 99.695945, 22.608809, 10.0227827721}, {16.582, 99.9930, 0.08, 0.967},
     {262.702, -30.723, 261.665, 354.038}, {19.295, -1.207}, {297.39349, 1.65146, 1.95798, 19.659}},
    {Body::Uranus, kCentre, kMar2021, {35.949964, 13.839257, 35.669924, 13.745838, 20.4728539065}, {3.443, 99.9701, 5.88, 1.985},
     {276.643, 51.018, 277.255, 262.703}, {6.415, 2.239}, {}},
    {Body::Uranus, kCentre, kOct2026, {63.494070, 21.048709, 63.094010, 20.978588, 18.7879667758}, {3.751, 99.9607, 5.64, 2.276},
     {54.050, 75.941, 49.954, 291.056}, {-3.290, -0.586}, {}},
    {Body::Uranus, kCentre, kJun2033, {91.921111, 23.642872, 91.415118, 23.650822, 20.0027376830}, {3.524, 100.0000, 5.72, 0.054},
     {120.156, 74.925, 120.208, 60.203}, {8.974, -0.099}, {}},
    {Body::Uranus, kGreenwich, kMar2021, {35.949909, 13.839149, 35.669927, 13.745730, 20.4728717845}, {3.443, 99.9701, 5.88, 1.986},
     {276.642, 51.018, 277.254, 262.702}, {6.485, 2.240}, {2.12575, -24.65997, -24.01335, kNone}},
    {Body::Uranus, kGreenwich, kOct2026, {63.494067, 21.048649, 63.093960, 20.978517, 18.7879347306}, {3.751, 99.9607, 5.64, 2.276},
     {54.049, 75.941, 49.954, 291.056}, {-3.352, -0.602}, {236.06901, 48.76241, 48.77724, 1.328}},
    {Body::Uranus, kGreenwich, kJun2033, {91.921018, 23.642769, 91.415080, 23.650708, 20.0027459387}, {3.524, 100.0000, 5.72, 0.055},
     {120.157, 74.925, 120.208, 60.203}, {9.038, -0.112}, {334.24387, -11.02088, -10.37427, kNone}},
    {Body::Uranus, kSouth, kMar2021, {35.949835, 13.839323, 35.669826, 13.745886, 20.4728724092}, {3.443, 99.9701, 5.88, 1.986},
     {276.643, 51.018, 277.254, 262.703}, {6.451, 2.218}, {271.61406, -25.75082, -25.10421, kNone}},
    {Body::Uranus, kSouth, kOct2026, {63.494206, 21.048787, 63.094078, 20.978682, 18.7879458354}, {3.751, 99.9607, 5.64, 2.276},
     {54.050, 75.941, 49.954, 291.056}, {-3.378, -0.564}, {36.89899, 29.30763, 29.33758, 2.035}},
    {Body::Uranus, kSouth, kJun2033, {91.921007, 23.642964, 91.415003, 23.650883, 20.0027416135}, {3.524, 100.0000, 5.72, 0.054},
     {120.156, 74.925, 120.208, 60.203}, {8.961, -0.138}, {294.25971, -5.36723, -4.72062, kNone}},
    {Body::Neptune, kCentre, kMar2021, {351.959487, -4.633290, 351.695866, -4.745953, 30.9175075132}, {2.209, 99.9999, 7.83, 0.132},
     {348.376, -23.696, 348.525, 321.056}, {5.233, 2.214}, {}},
    {Body::Neptune, kCentre, kOct2026, {3.009177, -0.243622, 2.658998, -0.395676, 28.9010747128}, {2.363, 99.9987, 7.68, 0.405},
     {16.335, -19.628, 15.914, 316.324}, {-3.717, -1.598}, {}},
    {Body::Neptune, kCentre, kJun2033, {18.935454, 6.283681, 18.500252, 6.108065, 30.1590664439}, {2.264, 99.9740, 7.77, 1.844},
     {283.945, -12.650, 285.668, 312.767}, {2.360, 0.810}, {}},
    {Body::Neptune, kGreenwich, kMar2021, {351.959484, -4.633345, 351.695902, -4.746012, 30.9175286257}, {2.209, 99.9999, 7.83, 0.132},
     {348.376, -23.696, 348.524, 321.056}, {5.265, 2.212}, {55.55537, -29.64242, -28.99581, kNone}},
    {Body::Neptune, kGreenwich, kOct2026, {3.009118, -0.243688, 2.658946, -0.395741, 28.9010778056}, {2.363, 99.9987, 7.68, 0.405},
     {16.335, -19.628, 15.914, 316.324}, {-3.712, -1.598}, {274.83298, -4.14784, -3.50123, kNone}},
    {Body::Neptune, kGreenwich, kJun2033, {18.935450, 6.283610, 18.500288, 6.107999, 30.1590814351}, {2.264, 99.9740, 7.77, 1.844},
     {283.945, -12.650, 285.668, 312.767}, {2.394, 0.814}, {48.89399, -20.50662, -19.86001, kNone}},
    {Body::Neptune, kSouth, kMar2021, {351.959388, -4.633248, 351.695838, -4.745909, 30.9175394446}, {2.209, 99.9999, 7.83, 0.132},
     {348.375, -23.696, 348.524, 321.056}, {5.292, 2.217}, {217.68859, -48.42232, -47.77571, kNone}},
    {Body::Neptune, kSouth, kOct2026, {3.009213, -0.243580, 2.658966, -0.395634, 28.9010415122}, {2.363, 99.9987, 7.68, 0.405},
     {16.335, -19.628, 15.914, 316.324}, {-3.779, -1.598}, {315.01960, 51.08612, 51.09979, 1.284}},
    {Body::Neptune, kSouth, kJun2033, {18.935354, 6.283717, 18.500222, 6.108099, 30.1591021174}, {2.264, 99.9740, 7.77, 1.844},
     {283.945, -12.650, 285.668, 312.767}, {2.421, 0.807}, {229.42905, -56.76052, -56.11391, kNone}},
};

/// Horizons' sub-observer point from the Earth's centre at more dates (same settings; TLIST = the Julian dates here).
struct DiscRow {
    Body body;
    double jd;
    double subLon, subLat, sunLon, poleAngle;
};
const DiscRow kMoreDiscs[] = {
    {Body::Mars, 2459000.5, 11.344, -24.091, 58.480, 342.896},
    {Body::Mars, 2459800.75, 298.177, -11.596, 344.902, 322.161},
    {Body::Mars, 2460310.25, 303.351, -1.297, 310.677, 27.910},
    {Body::Mars, 2460676.5, 87.826, 12.829, 100.660, 352.187},
    {Body::Mars, 2461100.375, 292.675, -23.310, 301.175, 351.324},
    {Body::Mars, 2462000.5, 279.919, 10.311, 300.404, 343.184},
    {Body::Mars, 2462888.125, 232.927, 18.796, 271.698, 37.444},
    {Body::Mars, 2464000.625, 194.177, -24.431, 158.814, 325.665},
    {Body::Jupiter, 2459000.5, 346.233, -1.433, 354.449, 347.253},
    {Body::Jupiter, 2459800.75, 321.885, 2.976, 331.133, 334.904},
    {Body::Jupiter, 2460310.25, 311.841, 3.492, 301.597, 339.471},
    {Body::Jupiter, 2460676.5, 149.428, 3.214, 144.281, 353.089},
    {Body::Jupiter, 2461100.375, 113.773, 1.631, 104.850, 7.863},
    {Body::Jupiter, 2462000.5, 263.444, -2.169, 257.498, 25.520},
    {Body::Jupiter, 2462888.125, 333.086, -3.111, 340.163, 4.016},
    {Body::Jupiter, 2464000.625, 322.263, 1.350, 317.610, 335.265},
    {Body::Saturn, 2459000.5, 114.246, 24.855, 118.879, 6.760},
    {Body::Saturn, 2459800.75, 213.981, 16.708, 214.579, 6.374},
    {Body::Saturn, 2460310.25, 16.658, 11.246, 12.444, 5.881},
    {Body::Saturn, 2460676.5, 320.946, 5.228, 316.267, 5.231},
    {Body::Saturn, 2461100.375, 179.140, -4.469, 177.103, 4.030},
    {Body::Saturn, 2462000.5, 244.642, -23.118, 250.755, 0.262},
    {Body::Saturn, 2462888.125, 265.978, -29.473, 260.135, 357.801},
    {Body::Saturn, 2464000.625, 67.623, -29.663, 63.998, 353.699},
    {Body::Moon, 2459000.5, 356.274, -6.697, 74.912, 23.648},
    {Body::Moon, 2459800.75, 357.580, 4.920, 37.220, 355.876},
    {Body::Moon, 2460310.25, 0.366, -4.919, 307.169, 20.364},
    {Body::Moon, 2460676.5, 355.378, 6.051, 162.189, 350.247},
    {Body::Moon, 2461100.375, 3.693, -3.553, 36.444, 13.693},
    {Body::Moon, 2462000.5, 353.443, -1.788, 220.590, 1.808},
    {Body::Moon, 2462888.125, 359.534, -3.697, 201.560, 357.252},
    {Body::Moon, 2464000.625, 2.627, 0.329, 319.915, 24.981},
};

double wrap180(double deg) {
    deg = std::fmod(deg, 360.0);
    return deg > 180 ? deg - 360 : deg < -180 ? deg + 360 : deg;
}

/// Horizons' planetodetic latitude as a planetocentric one: tan(centric) = (polar / equatorial radius)² tan(detic),
/// with the radii its output's header names (the same as the WGCCRE's).
double planetocentric(Body b, double detic) {
    const double ratio = b == Body::Mars      ? 3376.2 / 3396.19
                         : b == Body::Jupiter ? 66854.0 / 71492.0
                         : b == Body::Saturn  ? 54364.0 / 60268.0
                         : b == Body::Uranus  ? 24973.0 / 25559.0
                         : b == Body::Neptune ? 24341.0 / 24764.0
                         : b == Body::Mercury ? 2438.26 / 2440.53
                                              : 1.0;
    return std::atan(ratio * ratio * std::tan(detic * kPi / 180)) * 180 / kPi;
}

/// A day and time of October 2026 as a Julian date.
double oct2026(int day, int hour, int minute) { return 2461314.5 + (day - 1) + (hour + minute / 60.0) / 24.0; }

std::string info(const Row& r) { return std::string(bodyName(r.body)) + ", " + whereName(r.where) + ", JD " + std::to_string(r.jd); }

}  // namespace

TEST_CASE("ephemeris: all nine bodies where Horizons has them, from the Earth's centre and from two sites", "[ephemeris]") {
    for (const auto& r : kHorizons) {
        INFO(info(r));
        const auto s = bodyState(r.body, r.jd, siteOf(r.where));
        CHECK(s.body == r.body);
        CHECK(s.fromSite == (r.where != kCentre));
        // the apparent place of date: the Sun and the Moon within 5", the planets within half an arcminute (the worst
        // measured: Venus near the Earth, Saturn, Uranus and Neptune, 17-19"; the others under 7")
        const double arcsec = separationDeg(s.ra, s.dec, r.place.ra / 15, r.place.dec) * 3600;
        const bool sunOrMoon = r.body == Body::Sun || r.body == Body::Moon;
        CHECK(arcsec < (sunOrMoon ? 5.0 : 30.0));
        // on J2000 axes it is Horizons' astrometric place but for aberration (20") and the above
        CHECK(separationDeg(s.raJ2000, s.decJ2000, r.place.raIcrf / 15, r.place.decIcrf) * 3600 < 60.0);
        double ra = s.ra, dec = s.dec;
        dateToJ2000(ra, dec, r.jd);
        CHECK(separationDeg(ra, dec, s.raJ2000, s.decJ2000) * 3600 < 0.001);
        CHECK(s.distanceAu == Approx(r.place.delta).epsilon(2e-4));
    }
    // (the topocentric Moon is among them: a degree from the geocentric one)
    const auto centre = bodyState(Body::Moon, kOct2026), site = bodyState(Body::Moon, kOct2026, Site{51.4779, 0.0});
    CHECK(separationDeg(centre.ra, centre.dec, site.ra, site.dec) > 0.5);

    // bodyPosition(): the same, from the Earth's centre
    const auto p = bodyPosition(Body::Saturn, kOct2026);
    const auto s = bodyState(Body::Saturn, kOct2026);
    CHECK(p.ra == s.ra);
    CHECK(p.dec == s.dec);
    CHECK(p.distanceAu == s.distanceAu);
    CHECK(p.diameterArcsec == s.diameterArcsec);
    CHECK(p.ringTiltDeg == s.ringTiltDeg);
    CHECK(p.illuminated == s.illuminated);
    CHECK_FALSE(s.sky);
}

TEST_CASE("ephemeris: size, phase and brightness as Horizons has them", "[ephemeris]") {
    for (const auto& r : kHorizons) {
        INFO(info(r));
        const auto s = bodyState(r.body, r.jd, siteOf(r.where));
        CHECK(s.diameterArcsec == Approx(r.look.diameter).epsilon(2e-4).margin(0.002));
        CHECK(s.illuminated == Approx(r.look.illuminated / 100).margin(0.0003));
        CHECK(s.phaseAngleDeg == Approx(r.look.phase).margin(0.02));
        // loosely: Astronomy Engine's magnitudes are older formulae than Horizons' (measured: within 0.17)
        CHECK(s.magnitude == Approx(r.look.magnitude).margin(0.25));
    }
}

TEST_CASE("ephemeris: the centre of the disc, the pole and the Moon's libration as Horizons has them", "[ephemeris]") {
    auto check = [](const BodyState& s, const Disc& d) {
        CHECK(wrap180(s.poleAngleDeg - d.poleAngle) == Approx(0).margin(0.03));
        CHECK(s.subEarthLatitudeDeg == Approx(planetocentric(s.body, d.subLat)).margin(0.01));
        switch (s.body) {
            case Body::Jupiter:   // Horizons: System III, west longitude
            case Body::Saturn:
                REQUIRE(s.cm3);
                CHECK(wrap180(*s.cm3 - d.subLon) == Approx(0).margin(0.02));
                CHECK(s.cm1);
                CHECK(s.cm2.has_value() == (s.body == Body::Jupiter));
                CHECK_FALSE(s.cm);
                break;
            case Body::Mars:      // west longitude
                REQUIRE(s.cm);
                CHECK(wrap180(*s.cm - d.subLon) == Approx(0).margin(0.02));
                CHECK_FALSE(s.cm3);
                break;
            case Body::Moon:      // east longitude; the colongitude is 90° - the sub-solar longitude
                REQUIRE(s.librationLongitudeDeg);
                CHECK(wrap180(*s.librationLongitudeDeg - d.subLon) == Approx(0).margin(0.02));
                CHECK(s.librationLatitudeDeg.value() == Approx(d.subLat).margin(0.02));
                CHECK(wrap180(s.colongitudeDeg.value() - (90 - d.sunLon)) == Approx(0).margin(0.02));
                break;
            default:
                CHECK_FALSE(s.cm1);
                CHECK_FALSE(s.cm3);
                CHECK_FALSE(s.cm);
                CHECK_FALSE(s.librationLongitudeDeg);
                CHECK_FALSE(s.colongitudeDeg);
        }
        CHECK(s.ringTiltDeg == (s.body == Body::Saturn ? s.subEarthLatitudeDeg : 0.0));
    };
    for (const auto& r : kHorizons) {
        INFO(info(r));
        check(bodyState(r.body, r.jd, siteOf(r.where)), r.disc);
    }
    for (const auto& r : kMoreDiscs) {
        INFO(bodyName(r.body) << ", JD " << std::to_string(r.jd));
        check(bodyState(r.body, r.jd), Disc{r.subLon, r.subLat, r.sunLon, r.poleAngle});
    }
    // from a site the Moon's libration differs from the geocentric one by up to a degree, and Horizons has that too
    // (the rows above); here only that the site is used
    const auto centre = bodyState(Body::Moon, kOct2026), site = bodyState(Body::Moon, kOct2026, Site{51.4779, 0.0});
    CHECK(std::abs(*centre.librationLatitudeDeg - *site.librationLatitudeDeg) > 0.3);
}

TEST_CASE("ephemeris: Jupiter's Systems I and II against Meeus's worked example", "[ephemeris]") {
    // Jean Meeus, Astronomical Algorithms (2nd ed., 1998), chapter 43, Example 43.a (p. 295): 1992 December 16, 0h UT
    // (JDE 2448972.50068): D_E = -2.48°, omega1 = 268.06°, omega2 = 72.74°, P = 24.80°. (The same figures are the
    // documented output of a Go translation of the book's algorithms: "Example 43.a, p. 295" of jupiter.Physical at
    // pkg.go.dev/github.com/mooncaker816/learnmeeus/v3/jupiter.)
    // His omegas are for the ILLUMINATED disc: the geometric central meridian plus the correction for phase,
    // C = sin²(i / 2) radians, added before opposition as here (the dark sliver is on the preceding limb).
    const auto s = bodyState(Body::Jupiter, 2448972.5);
    const double c = std::pow(std::sin(s.phaseAngleDeg * kPi / 360), 2) * 180 / kPi;
    CHECK(c == Approx(0.43).margin(0.01));
    CHECK(*s.cm1 + c == Approx(268.06).margin(0.02));
    // System II: 0.06° under Meeus, as it should be. His W2 is 43.36° at J2000 (16.838° + 870.27003539° a day from
    // 1950); the IAU's expression, used here, rounds that to 43.3° (and his 67.11° for System I to 67.1°).
    CHECK(*s.cm2 + c == Approx(72.74 - 0.06).margin(0.02));
    CHECK(s.subEarthLatitudeDeg == Approx(-2.48).margin(0.01));
    CHECK(s.poleAngleDeg == Approx(24.80).margin(0.01));
    // System III against Horizons is in the test above; the three differ by the IAU's expressions alone
    const double days = 2448972.50068 - 2451545.0 - s.distanceAu * 0.0057755183;   // TT from J2000, when the light left
    CHECK(wrap180(*s.cm1 - *s.cm3 - (67.1 - 284.95 + (877.900 - 870.536) * days)) == Approx(0).margin(0.001));
    CHECK(wrap180(*s.cm2 - *s.cm3 - (43.3 - 284.95 + (870.270 - 870.536) * days)) == Approx(0).margin(0.001));
}

TEST_CASE("ephemeris: Saturn's System I against the A.L.P.O.'s tables", "[ephemeris]") {
    // "Ephemeris for Physical Observations of Saturn (0 hr U.T.)" for 2020 and for 2021, compiled by Jeffrey D. Beish,
    // A.L.P.O. (https://alpo-astronomy.org/content/Saturn/Ephemeris-Saturn-2020.pdf and ...-2021.pdf): the columns
    // CMI and CMIII, given to 0.1°. Their System III sits 0.85-0.97° under Horizons' (and so under ours) on every
    // date, and their System I 0.89-1.02° under ours: an offset of the tables' own. What is tested is therefore
    // System I AGAINST System III, which Horizons has (the test above): the difference of the two columns, within the
    // rounding of two figures. No other published value for Saturn's System I was found (Horizons has none), so its
    // zero point rests on these tables alone.
    struct Ref {
        double jd, cm1, cm3;
    };
    const Ref refs[] = {{2458891.5, 33.8, 295.1},    // 2020-Feb-12
                        {2458997.5, 251.4, 200.7},   // 2020-May-28
                        {2459088.5, 49.2, 189.5},    // 2020-Aug-27
                        {2459175.5, 55.5, 160.9},    // 2020-Nov-22
                        {2459211.5, 204.8, 184.1},   // 2020-Dec-28
                        {2459257.5, 157.0, 35.0},    // 2021-Feb-12
                        {2459356.5, 222.2, 22.9},    // 2021-May-22
                        {2459443.5, 243.7, 9.2},     // 2021-Aug-17
                        {2459487.5, 312.8, 44.2},    // 2021-Sep-30
                        {2459578.5, 93.0, 15.6}};    // 2021-Dec-30
    for (const auto& r : refs) {
        INFO("JD " << std::to_string(r.jd));
        const auto s = bodyState(Body::Saturn, r.jd);
        CHECK(wrap180((*s.cm1 - *s.cm3) - (r.cm1 - r.cm3)) == Approx(0).margin(0.12));   // (measured: -0.02 to +0.09)
        CHECK(wrap180(*s.cm3 - r.cm3) == Approx(0.92).margin(0.15));                       // the tables' own offset
        CHECK(wrap180(*s.cm1 - r.cm1) == Approx(0.95).margin(0.15));
        CHECK_FALSE(s.cm2);
    }
}

TEST_CASE("ephemeris: altitude, azimuth, refraction and airmass at two sites", "[ephemeris]") {
    int above = 0;
    for (const auto& r : kHorizons) {
        if (r.where == kCentre) continue;
        INFO(info(r));
        const auto site = siteOf(r.where).value();
        const auto s = bodyState(r.body, r.jd, site);
        REQUIRE(s.sky);
        const double limit = (r.body == Body::Sun || r.body == Body::Moon ? 6.0 : 30.0) / 3600;   // as the positions are
        CHECK(s.sky->altitudeDeg == Approx(r.sky.elevation).margin(limit));
        CHECK(wrap180(s.sky->azimuthDeg - r.sky.azimuth) * std::cos(r.sky.elevation * kPi / 180) == Approx(0).margin(limit));
        CHECK(altitudeDeg(s.ra, s.dec, r.jd, site.latitude, site.longitude) == Approx(s.sky->altitudeDeg).margin(1e-9));
        if (r.sky.airmass != kNone) {   // above the horizon: what the air does, as Horizons has it
            ++above;
            REQUIRE(s.sky->airmass);
            CHECK(s.sky->apparentAltitudeDeg - s.sky->altitudeDeg == Approx(r.sky.refracted - r.sky.elevation).margin(3.0 / 3600));
            CHECK(*s.sky->airmass == Approx(r.sky.airmass).epsilon(0.003));
        } else {
            CHECK(s.sky->altitudeDeg < 0);
        }
    }
    CHECK(above >= 10);
    // under the horizon there is no airmass; the hour angle is the sidereal time less the right ascension
    const auto sun = bodyState(Body::Sun, kOct2026, Site{-30.0, -70.0});   // 01:30 at night there
    CHECK_FALSE(sun.sky->airmass);
    const auto jupiter = bodyState(Body::Jupiter, kOct2026, Site{51.4779, 0.0});
    CHECK(jupiter.sky->hourAngleHours == Approx(6.6246744 - 143.443421 / 15).margin(0.001));   // Horizons' L_Ap_Sid_Time
    CHECK(jupiter.sky->hourAngleHours < 0);   // east of the meridian: it transits at 08:25
}

TEST_CASE("ephemeris: the rates of motion as Horizons has them, and as the mount takes them", "[ephemeris]") {
    for (const auto& r : kHorizons) {
        INFO(info(r));
        const auto s = bodyState(r.body, r.jd, siteOf(r.where));
        // arcsec per hour: the planets within 0.1 (measured: 0.06 at worst), the Moon within 0.3 of its ~2000
        const double limit = r.body == Body::Moon ? 0.3 : 0.1;
        CHECK(s.raRate * 3600 == Approx(r.motion.raCosDec).margin(limit));
        CHECK(s.decRate * 3600 == Approx(r.motion.dec).margin(limit));
        // for the mount: RA as an angle about the polar axis (no cos Dec), positive when the RA grows
        CHECK(s.mountRaOffset == Approx(s.raRate / std::cos(s.dec * kPi / 180)).epsilon(1e-9));
        CHECK(s.mountDecOffset == s.decRate);
    }
    // The Moon moves east against the stars, about 0.5" a second (Horizons: 1802.23" an hour at Dec +3.8° from the
    // Earth's centre): its RA grows, and a mount following it turns that much slower than sidereal (the "lunar rate"
    // is 14.685"/s against 15.041). From a site the parallax changes as the Earth turns, and the rate with it.
    const auto centre = bodyState(Body::Moon, kOct2026), site = bodyState(Body::Moon, kOct2026, Site{51.4779, 0.0});
    CHECK(centre.mountRaOffset == Approx(1802.23 / 3600 / std::cos(centre.dec * kPi / 180)).margin(0.0001));
    CHECK(centre.mountRaOffset > 0.4);
    CHECK(centre.mountRaOffset < 0.7);
    CHECK(centre.mountDecOffset == Approx(-943.07 / 3600).margin(0.0001));   // moving south
    CHECK(std::abs(site.mountRaOffset - centre.mountRaOffset) > 0.03);
    // Mars in retrograde (June 2033) moves west: its RA shrinks
    CHECK(bodyState(Body::Mars, kJun2033).mountRaOffset < 0);
}

TEST_CASE("ephemeris: rise, transit and set against Horizons", "[ephemeris]") {
    // Horizons, the same sites, START_TIME='2026-10-08 05:30', STEP_SIZE='1 m', R_T_S_ONLY='TVH' (the true visual
    // horizon: refraction, the upper limb of the Sun and Moon), APPARENT='REFRACTED': the first minute of its table
    // at or after each event, and the refracted elevation at the transit.
    struct Ref {
        Body body;
        Where where;
        double rise, transit, transitElevation, set;
    };
    const Ref refs[] = {
        {Body::Sun, kGreenwich, oct2026(8, 6, 13), oct2026(8, 11, 48), 32.553, oct2026(8, 17, 23)},
        {Body::Moon, kGreenwich, oct2026(9, 4, 47), oct2026(8, 10, 4), 41.184, oct2026(8, 16, 24)},
        {Body::Venus, kGreenwich, oct2026(8, 8, 57), oct2026(8, 13, 4), 17.298, oct2026(8, 17, 10)},
        {Body::Mars, kGreenwich, oct2026(8, 23, 34), oct2026(8, 7, 27), 58.437, oct2026(8, 15, 19)},
        {Body::Jupiter, kGreenwich, oct2026(9, 1, 1), oct2026(8, 8, 26), 53.657, oct2026(8, 15, 49)},
        {Body::Saturn, kGreenwich, oct2026(8, 17, 23), oct2026(8, 23, 35), 40.377, oct2026(8, 5, 51)},
        {Body::Sun, kSouth, oct2026(8, 10, 10), oct2026(8, 16, 28), 66.074, oct2026(8, 22, 46)},
        {Body::Moon, kSouth, oct2026(8, 8, 51), oct2026(8, 14, 53), 57.398, oct2026(8, 21, 3)},
        {Body::Venus, kSouth, oct2026(8, 10, 49), oct2026(8, 17, 43), 81.261, oct2026(9, 0, 36)},
        {Body::Mars, kSouth, oct2026(8, 6, 52), oct2026(8, 12, 7), 40.137, oct2026(8, 17, 21)},
        {Body::Jupiter, kSouth, oct2026(8, 7, 40), oct2026(8, 13, 6), 44.903, oct2026(8, 18, 32)},
        {Body::Saturn, kSouth, oct2026(8, 22, 16), oct2026(9, 4, 14), 58.180, oct2026(8, 10, 15)},
    };
    REQUIRE(oct2026(8, 5, 30) == Approx(kOct2026).margin(1e-8));
    for (const auto& r : refs) {
        INFO(bodyName(r.body) << ", " << whereName(r.where));
        const auto e = riseTransitSet(r.body, kOct2026, siteOf(r.where).value());
        REQUIRE(e.rise);
        REQUIRE(e.transit);
        REQUIRE(e.set);
        // an event falls in the minute before Horizons' mark (measured: all 36 do; a quarter of a minute allowed
        // either side)
        auto inMarkedMinute = [](double jd, double mark) { return std::abs((mark - jd) * 1440 - 0.5) < 0.75; };
        CHECK(inMarkedMinute(*e.rise, r.rise));
        CHECK(inMarkedMinute(*e.transit, r.transit));
        CHECK(inMarkedMinute(*e.set, r.set));
        CHECK(*e.rise > kOct2026);
        CHECK(*e.set > kOct2026);
        CHECK(*e.transit > kOct2026);
        // (ours is without refraction: under 0.06° lower, at 17° up)
        CHECK(e.transitAltitudeDeg == Approx(r.transitElevation).margin(0.07));
        CHECK(e.transitAltitudeDeg <= r.transitElevation + 0.01);
    }
    // where it doesn't happen: the Sun at 80° north in June neither rises nor sets, and still transits
    const auto polar = riseTransitSet(Body::Sun, kJun2033, Site{80.0, 0.0});
    CHECK_FALSE(polar.rise);
    CHECK_FALSE(polar.set);
    CHECK(polar.transit);
    CHECK(polar.transitAltitudeDeg == Approx(90 - 80 + 23.43).margin(0.05));
}

TEST_CASE("ephemeris: the night's twilights against Horizons", "[ephemeris]") {
    // Where the Sun's airless elevation in Horizons' one-minute tables (QUANTITIES=4, APPARENT=AIRLESS, from
    // 2026-10-08 12:00 UT) passes -6°, -12° and -18°, interpolated; sunset and sunrise from the rise / set marks of
    // the test above (the minute at or after the event).
    struct Ref {
        Where where;
        double sunsetMark, civil, nautical, astronomical, astronomicalDawn, nauticalDawn, civilDawn, sunriseMark;
    };
    const Ref refs[] = {
        {kGreenwich, oct2026(8, 17, 23), 2461322.24682, 2461322.27357, 2461322.30066, 2461322.68237, 2461322.70952, 2461322.73633, oct2026(9, 6, 14)},
        {kSouth, oct2026(8, 22, 46), 2461322.46512, 2461322.48485, 2461322.50494, 2461322.86612, 2461322.88620, 2461322.90591, oct2026(9, 10, 9)},
    };
    const double minute = 1.0 / 1440, tenSeconds = 10.0 / 86400;   // (measured: within a second of Horizons)
    for (const auto& r : refs) {
        INFO(whereName(r.where));
        const Site site = siteOf(r.where).value();
        // asked in the afternoon, in the middle of the night, and in the morning before sunrise: the same night
        for (double jd : {r.sunsetMark - 0.1, (r.astronomical + r.astronomicalDawn) / 2, r.sunriseMark - 5 * minute}) {
            INFO("asked at JD " << std::to_string(jd));
            const Night n = night(jd, site);
            REQUIRE(n.sunset);
            REQUIRE(n.sunrise);
            CHECK(std::abs((r.sunsetMark - *n.sunset) * 1440 - 0.5) < 0.75);    // in the minute Horizons marks
            CHECK(std::abs((r.sunriseMark - *n.sunrise) * 1440 - 0.5) < 0.75);
            CHECK(n.civilDusk.value() == Approx(r.civil).margin(tenSeconds));
            CHECK(n.nauticalDusk.value() == Approx(r.nautical).margin(tenSeconds));
            CHECK(n.astronomicalDusk.value() == Approx(r.astronomical).margin(tenSeconds));
            CHECK(n.astronomicalDawn.value() == Approx(r.astronomicalDawn).margin(tenSeconds));
            CHECK(n.nauticalDawn.value() == Approx(r.nauticalDawn).margin(tenSeconds));
            CHECK(n.civilDawn.value() == Approx(r.civilDawn).margin(tenSeconds));
            CHECK(n.sunAltitudeDeg == Approx(bodyState(Body::Sun, jd, site).sky->altitudeDeg).margin(1e-9));
        }
        // once the Sun is up it is the coming night; the Sun's altitude at each twilight is what defines it
        const Night next = night(r.sunriseMark + 10 * minute, site);
        CHECK(next.sunset.value() == Approx(r.sunsetMark + 1).margin(5 * minute));
        CHECK(next.sunAltitudeDeg > 0);
        CHECK(bodyState(Body::Sun, *next.civilDusk, site).sky->altitudeDeg == Approx(-6).margin(0.01));
        CHECK(bodyState(Body::Sun, *next.nauticalDawn, site).sky->altitudeDeg == Approx(-12).margin(0.01));
        CHECK(bodyState(Body::Sun, *next.astronomicalDusk, site).sky->altitudeDeg == Approx(-18).margin(0.01));
    }
    // A June night at 52° north never gets astronomically dark (the Sun stops 14.6° down); at 80° north the Sun
    // doesn't set at all, and in December it doesn't rise there: 13° down at noon, the sky no brighter than
    // astronomical twilight
    const Night summer = night(kJun2033, Site{52.0, 0.0});
    CHECK(summer.sunset);
    CHECK(summer.nauticalDusk);
    CHECK_FALSE(summer.astronomicalDusk);
    CHECK_FALSE(summer.astronomicalDawn);
    CHECK(summer.sunrise);
    const Night midnightSun = night(kJun2033, Site{80.0, 0.0});
    CHECK_FALSE(midnightSun.sunset);
    CHECK_FALSE(midnightSun.civilDusk);
    CHECK_FALSE(midnightSun.sunrise);
    CHECK(midnightSun.sunAltitudeDeg > 0);
    const Night polarNight = night(kJun2033 + 183, Site{80.0, 0.0});
    CHECK_FALSE(polarNight.sunset);
    CHECK_FALSE(polarNight.sunrise);
    CHECK_FALSE(polarNight.civilDusk);
    CHECK_FALSE(polarNight.nauticalDawn);
    CHECK(polarNight.astronomicalDusk);
    CHECK(polarNight.astronomicalDawn);
    CHECK(polarNight.sunAltitudeDeg < -18);
}

TEST_CASE("ephemeris: the altitude curve", "[ephemeris]") {
    const Site site{51.4779, 0.0};
    const auto curve = altitudeCurve(Body::Jupiter, site, kOct2026, kOct2026 + 0.5, 25);
    REQUIRE(curve.size() == 25);
    CHECK(curve.front().jdUtc == kOct2026);
    CHECK(curve.back().jdUtc == Approx(kOct2026 + 0.5).margin(1e-9));
    for (std::size_t i = 0; i < curve.size(); ++i) {
        CHECK(curve[i].jdUtc == Approx(kOct2026 + 0.5 * static_cast<double>(i) / 24).margin(1e-9));
        const auto s = bodyState(Body::Jupiter, curve[i].jdUtc, site);
        CHECK(curve[i].altitudeDeg == Approx(s.sky->altitudeDeg).margin(1e-9));
        CHECK(curve[i].azimuthDeg == Approx(s.sky->azimuthDeg).margin(1e-9));
    }
    // it peaks at the transit (08:25 UT, 53.6° up) and is down by the evening
    const auto top = std::max_element(curve.begin(), curve.end(), [](const SkyPoint& a, const SkyPoint& b) { return a.altitudeDeg < b.altitudeDeg; });
    CHECK(top->jdUtc == Approx(oct2026(8, 8, 26)).margin(0.5 / 24));
    CHECK(top->altitudeDeg == Approx(53.6).margin(0.5));
    CHECK(curve.back().altitudeDeg < 0);
    CHECK(altitudeCurve(Body::Moon, site, kOct2026, kOct2026 + 1, 1).size() == 1);
    CHECK(altitudeCurve(Body::Moon, site, kOct2026, kOct2026 + 1, 0).size() == 1);
    CHECK(altitudeCurve(Body::Moon, site, kOct2026, kOct2026 + 1, 2).back().jdUtc == Approx(kOct2026 + 1).margin(1e-9));
}

TEST_CASE("ephemeris: how long a recording may be before rotation smears it", "[ephemeris]") {
    // the smear allowed: Dawes' limit, or so many pixels, whichever is larger
    CHECK(allowedSmearArcsec(280, 2, 0.1) == Approx(116.0 / 280));   // 0.414" against 0.2"
    CHECK(allowedSmearArcsec(280, 2, 0.3) == Approx(0.6));
    CHECK(allowedSmearArcsec(0, 2, 0.3) == Approx(0.6));             // no aperture given
    CHECK(allowedSmearArcsec(100, 0, 0) == Approx(1.16));
    CHECK(allowedSmearArcsec(0, 0, 0) == 0);
    // T = s P / (pi D): Jupiter 45" across, turning once in 9 h 50.5 m, on a 280 mm telescope
    const double t = longestRecordingSeconds(Body::Jupiter, 45.0, 116.0 / 280).value();
    CHECK(t == Approx((116.0 / 280) * (9 * 3600 + 50.5 * 60) / (kPi * 45.0)).epsilon(1e-4));
    CHECK(t == Approx(103.8).margin(0.1));
    // twice the smear, twice as long; twice the disc, half as long; Mars turns slower than Jupiter
    CHECK(longestRecordingSeconds(Body::Jupiter, 45.0, 2 * 116.0 / 280).value() == Approx(2 * t));
    CHECK(longestRecordingSeconds(Body::Jupiter, 90.0, 116.0 / 280).value() == Approx(t / 2));
    CHECK(longestRecordingSeconds(Body::Mars, 45.0, 116.0 / 280).value() == Approx(t * 24.6229 / 9.8417));
    CHECK(longestRecordingSeconds(Body::Saturn, 18.0, 0.5).value() == Approx(0.5 * 10.2333 * 3600 / (kPi * 18.0)));
    // none for the Moon and the Sun, nor without a size or a smear
    CHECK_FALSE(longestRecordingSeconds(Body::Moon, 1900, 0.5));
    CHECK_FALSE(longestRecordingSeconds(Body::Sun, 1900, 0.5));
    CHECK_FALSE(longestRecordingSeconds(Body::Jupiter, 0, 0.5));
    CHECK_FALSE(longestRecordingSeconds(Body::Jupiter, 45, 0));
    CHECK_FALSE(rotationPeriodHours(Body::Moon));
    CHECK_FALSE(rotationPeriodHours(Body::Sun));
    for (auto b : {Body::Mercury, Body::Venus, Body::Mars, Body::Jupiter, Body::Saturn, Body::Uranus, Body::Neptune}) CHECK(rotationPeriodHours(b).value() > 9);
    // with the real thing: Jupiter in June 2033, 43.5" across
    const auto jupiter = bodyState(Body::Jupiter, kJun2033);
    CHECK(longestRecordingSeconds(Body::Jupiter, jupiter.diameterArcsec, 0.5).value() == Approx(0.5 * 9.8417 * 3600 / (kPi * 43.459)).epsilon(1e-3));
}

TEST_CASE("ephemeris: bodies by name, and the six the automatic target tells apart", "[ephemeris]") {
    CHECK(bodyFromName("jupiter") == Body::Jupiter);
    CHECK(bodyFromName("Moon") == Body::Moon);
    CHECK(bodyFromName("sun") == Body::Sun);
    CHECK(bodyFromName("  SATURN ") == Body::Saturn);
    CHECK(bodyFromName("mErCuRy") == Body::Mercury);
    for (auto b : kAllBodies) CHECK(bodyFromName(bodyName(b)) == b);
    CHECK_FALSE(bodyFromName(""));
    CHECK_FALSE(bodyFromName("Target"));
    CHECK_FALSE(bodyFromName("Jupiter 2"));
    CHECK_FALSE(bodyFromName("Jup"));
    CHECK_FALSE(bodyFromName("Pluto"));
    CHECK(std::size(kAllBodies) == 9);
    // the automatic target's six, unchanged and with the values its tables are indexed by
    REQUIRE(std::size(kBodies) == 6);
    const Body six[] = {Body::Moon, Body::Mars, Body::Jupiter, Body::Saturn, Body::Uranus, Body::Neptune};
    for (std::size_t i = 0; i < 6; ++i) {
        CHECK(kBodies[i] == six[i]);
        CHECK(static_cast<std::size_t>(kBodies[i]) == i);
    }
    CHECK(std::string(bodyName(Body::Venus)) == "Venus");
}

TEST_CASE("ephemeris: of date and J2000, sidereal time, Julian dates", "[ephemeris]") {
    // precession since 2000 at the equinox point: +3.075 s a year in RA, +20.04" a year in Dec, and up to 17" of
    // nutation
    const double years = (kOct2026 - 2451545.0) / 365.25;
    double ra = 0, dec = 0;
    j2000ToDate(ra, dec, kOct2026);
    CHECK(ra * 15 == Approx(years * 3.075 * 15 / 3600).margin(0.007));
    CHECK(dec == Approx(years * 20.04 / 3600).margin(0.007));
    // and back, exactly
    for (auto [a, d] : {std::pair{0.0, 0.0}, std::pair{6.0, 22.0}, std::pair{17.5, -89.0}, std::pair{23.99, 60.0}}) {
        ra = a, dec = d;
        j2000ToDate(ra, dec, kJun2033);
        dateToJ2000(ra, dec, kJun2033);
        CHECK(separationDeg(ra, dec, a, d) * 3600 < 1e-6);
    }
    // local MEAN sidereal time against Horizons' apparent one (L_Ap_Sid_Time, hours), which differs by the equation
    // of the equinoxes, at most 1.2 s (1.3 allowed); 70° west is 4 h 40 m behind Greenwich
    CHECK(localSiderealDeg(kOct2026, 0.0) / 15 == Approx(6.6246744).margin(1.3 / 3600));
    CHECK(localSiderealDeg(kOct2026, -70.0) / 15 == Approx(1.9580008).margin(1.3 / 3600));
    CHECK(localSiderealDeg(kMar2021, 0.0) / 15 == Approx(14.5292992).margin(1.3 / 3600));
    // Julian dates
    const auto t = std::chrono::system_clock::time_point(std::chrono::seconds(1791437400));   // 2026-10-08 05:30:00 UTC
    CHECK(julianDate(t) == Approx(kOct2026).margin(1e-8));
    CHECK(std::chrono::abs(timeOfJulianDate(julianDate(t)) - t) < std::chrono::milliseconds(1));
    CHECK(std::chrono::abs(timeOfJulianDate(kOct2026) - t) < std::chrono::milliseconds(1));
}

TEST_CASE("sidecar: what a recording's text says about its target", "[ephemeris][sidecar]") {
    using Lines = std::vector<std::pair<std::string, std::string>>;
    auto keys = [](const Lines& lines) {
        std::string s;
        for (const auto& l : lines) s += (s.empty() ? "" : " ") + l.first;
        return s;
    };
    auto value = [](const Lines& lines, const std::string& key) {
        for (const auto& l : lines)
            if (l.first == key) return l.second;
        return std::string("(none)");
    };
    auto number = [&](const Lines& lines, const std::string& key) { return std::stod(value(lines, key)); };
    const Site greenwich{51.4779, 0.0};

    // Jupiter from Greenwich on 2026-10-08 05:30 UT, 2.9 µm pixels at 2800 mm: Horizons' row above
    const Lines jupiter = targetSidecarLines("jupiter", kOct2026, greenwich, 2800.0, 2.9, 1);
    CHECK(keys(jupiter) == "Site Altitude Azimuth Airmass Distance Diameter Magnitude Illuminated CM1 CM2 CM3 PoleAngle SubEarthLat ImageScale");
    CHECK(value(jupiter, "Site") == "51.4779, 0.0000 deg");
    CHECK(value(jupiter, "Altitude").ends_with(" deg"));
    CHECK(number(jupiter, "Altitude") == Approx(39.526).margin(0.02));    // refracted
    CHECK(number(jupiter, "Azimuth") == Approx(119.510).margin(0.02));
    CHECK(number(jupiter, "Airmass") == Approx(1.569).margin(0.002));
    CHECK(value(jupiter, "Distance").ends_with(" AU"));
    CHECK(number(jupiter, "Distance") == Approx(5.8329).margin(0.0002));
    CHECK(value(jupiter, "Diameter").ends_with(" arcsec"));
    CHECK(number(jupiter, "Diameter") == Approx(33.80).margin(0.011));
    CHECK(number(jupiter, "Magnitude") == Approx(-1.9).margin(0.11));
    CHECK(value(jupiter, "Illuminated") == "99.4 %");
    CHECK(number(jupiter, "CM3") == Approx(168.8).margin(0.11));
    CHECK(number(jupiter, "CM1") == Approx(bodyState(Body::Jupiter, kOct2026, greenwich).cm1.value()).margin(0.051));
    CHECK(number(jupiter, "PoleAngle") == Approx(20.8).margin(0.11));
    CHECK(number(jupiter, "SubEarthLat") == Approx(0.0).margin(0.11));
    CHECK(value(jupiter, "ImageScale") == "0.2136 arcsec/px");   // 206.265 x 2.9 / 2800
    // binned 2x2: twice that
    CHECK(value(targetSidecarLines("Jupiter", kOct2026, greenwich, 2800.0, 2.9, 2), "ImageScale") == "0.4273 arcsec/px");

    // no site, no focal length: what the clock alone tells
    const Lines bare = targetSidecarLines("Jupiter", kOct2026, std::nullopt, std::nullopt, 2.9, 1);
    CHECK(keys(bare) == "Distance Diameter Magnitude Illuminated CM1 CM2 CM3 PoleAngle SubEarthLat");
    CHECK(keys(targetSidecarLines("Jupiter", kOct2026, std::nullopt, 0.0, 2.9, 1)) == keys(bare));    // focal length not set
    CHECK(keys(targetSidecarLines("Jupiter", kOct2026, std::nullopt, 2800.0, 0.0, 1)) == keys(bare)); // pixel size unknown

    // each body has its own: Saturn two systems and its rings, Mars one meridian, the Moon its libration, the Sun no phase
    const Lines saturn = targetSidecarLines("Saturn", kOct2026, std::nullopt, std::nullopt, 2.9, 1);
    CHECK(keys(saturn) == "Distance Diameter Magnitude Illuminated CM1 CM3 RingTilt PoleAngle SubEarthLat");
    CHECK(number(saturn, "RingTilt") == Approx(-7.3).margin(0.11));
    CHECK(keys(targetSidecarLines("mars", kOct2026, std::nullopt, std::nullopt, 2.9, 1)) ==
          "Distance Diameter Magnitude Illuminated CM PoleAngle SubEarthLat");
    const Lines moon = targetSidecarLines("Moon", kOct2026, greenwich, std::nullopt, 2.9, 1);
    CHECK(keys(moon) == "Site Altitude Azimuth Airmass Distance Diameter Magnitude Illuminated PoleAngle LibrationLon LibrationLat Colongitude");
    CHECK(value(moon, "Distance").ends_with(" km"));
    CHECK(number(moon, "Distance") == Approx(0.0025220388 * 149597870.7).margin(30));
    CHECK(number(moon, "LibrationLon") == Approx(5.476).margin(0.03));       // topocentric, as Horizons has it
    CHECK(number(moon, "LibrationLat") == Approx(2.399).margin(0.03));
    CHECK(number(moon, "Colongitude") == Approx(360 + 90 - 214.658).margin(0.03));
    CHECK(number(moon, "Illuminated") == Approx(6.35).margin(0.06));
    CHECK(keys(targetSidecarLines("Sun", kOct2026, std::nullopt, std::nullopt, 2.9, 1)) == "Distance Diameter Magnitude PoleAngle SubEarthLat");
    CHECK(keys(targetSidecarLines("Venus", kOct2026, std::nullopt, std::nullopt, 2.9, 1)) ==
          "Distance Diameter Magnitude Illuminated PoleAngle SubEarthLat");
    // under the horizon: no airmass (the Sun at Greenwich at 05:30 in October)
    CHECK(keys(targetSidecarLines("Sun", kOct2026, greenwich, std::nullopt, 2.9, 1)) == "Site Altitude Azimuth Distance Diameter Magnitude PoleAngle SubEarthLat");

    // a target that is no body gets nothing at all
    CHECK(targetSidecarLines("Target", kOct2026, greenwich, 2800.0, 2.9, 1).empty());
    CHECK(targetSidecarLines("", kOct2026, greenwich, 2800.0, 2.9, 1).empty());
    CHECK(targetSidecarLines("M13", kOct2026, greenwich, 2800.0, 2.9, 1).empty());

    CHECK(imageScale(2800.0, 2.9, 1).value() == Approx(0.213632).epsilon(1e-5));
    CHECK_FALSE(imageScale(std::nullopt, 2.9, 1));
    CHECK_FALSE(imageScale(0.0, 2.9, 1));
    CHECK_FALSE(imageScale(2800.0, 0.0, 1));
    CHECK(imageScale(2800.0, 2.9, 0).value() == imageScale(2800.0, 2.9, 1).value());   // binning 0 means none
}
