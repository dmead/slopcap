#include "analysis/plan.hpp"

#include "analysis/dispersion.hpp"

#include <algorithm>
#include <cmath>

namespace slopcap::analysis {

double airmassAtAltitude(double altitudeDeg) {
    const double h = std::max(altitudeDeg, 0.0);
    return 1.0 / (std::sin(h * 3.14159265358979323846 / 180.0) + 0.50572 * std::pow(h + 6.07995, -1.6364));
}

namespace {

constexpr double kWorthDeg = 10;      // under this a planet is a boiling blob: no best stretch
constexpr double kAirTolerance = 1.1; // the best stretch: at most this much more air than at the highest point

/// The altitude at which the airmass is `air` (it falls as the altitude grows).
double altitudeOfAirmass(double air) {
    double lo = 0, hi = 90;
    for (int i = 0; i < 40; ++i) {
        const double mid = 0.5 * (lo + hi);
        (airmassAtAltitude(mid) > air ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

/// Where the curve crosses `level` between two of its points (a straight line between them: they are minutes apart).
double crossing(const SkyPoint& a, const SkyPoint& b, double level) {
    const double span = b.altitudeDeg - a.altitudeDeg;
    if (std::abs(span) < 1e-12) return a.jdUtc;
    return a.jdUtc + (b.jdUtc - a.jdUtc) * std::clamp((level - a.altitudeDeg) / span, 0.0, 1.0);
}

BodyPlan planBody(Body body, const Site& site, double from, double to, const PlanOptics& optics, int samples) {
    BodyPlan p;
    p.body = body;
    p.curve = altitudeCurve(body, site, from, to, samples);
    std::size_t top = 0;
    for (std::size_t i = 0; i < p.curve.size(); ++i) {
        if (p.curve[i].altitudeDeg > p.curve[top].altitudeDeg) top = i;
        if (p.curve[i].altitudeDeg > 0) p.up = true;
    }
    p.highestDeg = p.curve[top].altitudeDeg;
    p.highestJd = p.curve[top].jdUtc;
    const auto rts = riseTransitSet(body, from, site, to - from);
    if (rts.rise && *rts.rise <= to) p.rise = rts.rise;
    if (rts.set && *rts.set <= to) p.set = rts.set;
    // its crossing of the meridian, where that is within the window and is the highest point (it is, but for the Moon
    // on some nights by a whisker: the curve's own top is then within a step of it)
    if (rts.transit && *rts.transit <= to && rts.transitAltitudeDeg >= p.highestDeg - 0.5) {
        p.transits = true;
        p.highestJd = *rts.transit;
        p.highestDeg = std::max(p.highestDeg, rts.transitAltitudeDeg);
    }
    p.atHighest = bodyState(body, p.highestJd, site);
    p.dispersionArcsec = p.highestDeg > 0 ? dispersionArcsec(p.highestDeg) : 0;
    if (const double smear = allowedSmearArcsec(optics.apertureMm, 2, optics.arcsecPerPixel); smear > 0)
        p.longestRecordingSeconds = longestRecordingSeconds(body, p.atHighest.diameterArcsec, smear);

    if (p.highestDeg >= kWorthDeg) {
        p.bestAboveDeg = altitudeOfAirmass(kAirTolerance * airmassAtAltitude(p.highestDeg));
        std::size_t a = top, b = top;
        while (a > 0 && p.curve[a - 1].altitudeDeg >= p.bestAboveDeg) --a;
        while (b + 1 < p.curve.size() && p.curve[b + 1].altitudeDeg >= p.bestAboveDeg) ++b;
        p.bestFrom = a > 0 ? crossing(p.curve[a - 1], p.curve[a], p.bestAboveDeg) : p.curve.front().jdUtc;
        p.bestTo = b + 1 < p.curve.size() ? crossing(p.curve[b], p.curve[b + 1], p.bestAboveDeg) : p.curve.back().jdUtc;
    }
    return p;
}

/// 0: gets 10° up, 1: comes up but stays lower, 2: doesn't come up.
int rank(const BodyPlan& p) { return p.highestDeg >= kWorthDeg ? 0 : p.up ? 1 : 2; }

}  // namespace

NightPlan planNight(double jdUtc, const Site& site, const PlanOptics& optics, int samples) {
    NightPlan plan;
    plan.night = night(jdUtc, site);
    if (plan.night.sunset && plan.night.sunrise) {
        plan.from = *plan.night.sunset;
        plan.to = *plan.night.sunrise;
    } else {
        plan.from = jdUtc;
        plan.to = jdUtc + 1.0;
        (plan.night.sunAltitudeDeg > 0 ? plan.sunStaysUp : plan.sunStaysDown) = true;
    }
    samples = std::max(samples, 13);
    for (const Body b : kAllBodies)
        if (b != Body::Sun) plan.bodies.push_back(planBody(b, site, plan.from, plan.to, optics, samples));
    std::stable_sort(plan.bodies.begin(), plan.bodies.end(), [](const BodyPlan& a, const BodyPlan& b) {
        if (rank(a) != rank(b)) return rank(a) < rank(b);
        return rank(a) < 2 && a.highestJd < b.highestJd;
    });
    const double middle = 0.5 * (plan.from + plan.to);
    plan.moonIlluminated = bodyState(Body::Moon, middle).illuminated;
    plan.moonWaxing = bodyState(Body::Moon, middle + 0.25).illuminated > bodyState(Body::Moon, middle - 0.25).illuminated;
    return plan;
}

}  // namespace slopcap::analysis
