#include "analysis/align.hpp"

#include <cmath>
#include <cstdio>

namespace slopcap::analysis {

namespace {
constexpr double kPi = 3.14159265358979323846;
/// Arcminutes of axis error per arcsecond a minute of drift: 1 / (902.46" a minute x 1' in radians).
constexpr double kArcminPerRate = 1.0 / (15.041067 * 60 * (kPi / 180 / 60));

std::string arcmin(double v) {
    char b[32];
    if (v >= 60) std::snprintf(b, sizeof b, "%.1f°", v / 60);
    else std::snprintf(b, sizeof b, "%.0f′", std::max(1.0, std::round(v)));
    return b;
}
}  // namespace

DriftFit fitDrift(std::span<const DriftSample> s) {
    DriftFit f;
    if (s.size() < 3) return f;
    const double n = static_cast<double>(s.size());
    double st = 0, sn = 0, se = 0;
    for (const auto& p : s) st += p.seconds, sn += p.north, se += p.east;
    const double mt = st / n, mn = sn / n, me = se / n;
    double stt = 0, stn = 0, ste = 0;
    for (const auto& p : s) {
        stt += (p.seconds - mt) * (p.seconds - mt);
        stn += (p.seconds - mt) * (p.north - mn);
        ste += (p.seconds - mt) * (p.east - me);
    }
    if (stt <= 0) return f;
    f.samples = static_cast<int>(s.size());
    f.span = s.back().seconds - s.front().seconds;
    const double bn = stn / stt, be = ste / stt;   // arcsec a second
    double rss = 0;
    for (const auto& p : s) {
        const double r = p.north - (mn + bn * (p.seconds - mt));
        rss += r * r;
    }
    f.northRate = bn * 60, f.eastRate = be * 60;
    f.northScatter = std::sqrt(rss / n);
    f.northRateError = s.size() > 2 ? std::sqrt(rss / (n - 2) / stt) * 60 : 0;
    return f;
}

const char* driftPlaceName(DriftPlace p) {
    switch (p) {
        case DriftPlace::Meridian: return "meridian";
        case DriftPlace::East: return "east";
        case DriftPlace::West: return "west";
        case DriftPlace::Between: return "between";
        case DriftPlace::TooLow: return "too low";
    }
    return "";
}

PolarAdvice polarAdvice(double rate, double hourAngle, double altitude, double latitude, double rateError) {
    PolarAdvice a;
    const double h = hourAngle * 15 * kPi / 180;
    const double c = std::cos(h), s = std::sin(h);
    // (in the southern hemisphere north and south change places: the formula is the same with the drift's sign turned)
    const double r = latitude < 0 ? -rate : rate;
    const bool none = std::abs(rate) < 2 * rateError;
    if (altitude < 15) {
        a.place = DriftPlace::TooLow;
        a.text = "The target is too low: under 15° the air bends its light by an amount that changes as it moves, and the drift is "
                 "no longer the mount's. Take one higher up.";
        return a;
    }
    if (std::abs(c) >= 0.85 && c > 0) {   // within 2.1 hours of the upper meridian
        a.place = DriftPlace::Meridian;
        const double e = -r * kArcminPerRate / c;
        a.eastArcmin = none ? 0.0 : e;
        a.azimuthTurnArcmin = none ? 0.0 : std::abs(e) / std::max(0.05, std::cos(latitude * kPi / 180));
        if (none) {
            a.text = "No drift in declination that the seeing doesn't hide: the azimuth is right to within what this measurement can tell. "
                     "Measure for longer to be sure, then go to a target low in the east or the west for the altitude.";
        } else {
            a.text = std::string("The polar axis points about ") + arcmin(std::abs(e)) + (e > 0 ? " east" : " west") +
                     " of the pole: turn the mount's azimuth so that it moves " + (e > 0 ? "west" : "east") + " by about " +
                     arcmin(*a.azimuthTurnArcmin) + ", then measure again.";
        }
        return a;
    }
    if (std::abs(s) >= 0.7) {   // 3 to 9 hours from the meridian
        a.place = s < 0 ? DriftPlace::East : DriftPlace::West;
        const double l = r * kArcminPerRate / s;
        a.lowArcmin = none ? 0.0 : l;
        if (none) {
            a.text = "No drift in declination that the seeing doesn't hide: the altitude is right to within what this measurement can tell.";
        } else {
            a.text = std::string("The polar axis is about ") + arcmin(std::abs(l)) + (l > 0 ? " too low: raise" : " too high: lower") +
                     " it by about " + arcmin(std::abs(l)) + " with the altitude adjuster, then measure again.";
        }
        return a;
    }
    a.place = DriftPlace::Between;
    a.text = "Here the azimuth's error and the altitude's both make the target drift, and one measurement can't tell them apart. For the "
             "azimuth take a target near the meridian (within two hours of it); for the altitude one three to nine hours east or west.";
    return a;
}

}  // namespace slopcap::analysis
