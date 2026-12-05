// A night laid out for a planetary observer: when it gets dark, and for the Moon and each planet how high it stands
// through the night, when it is highest, the stretch around then that is worth waiting for, what it will look like,
// how far the air will spread its colours, and how long a recording may be before its turning smears the detail.
// On analysis/ephemeris.hpp; for the window's Tonight page (app/tonight_page.hpp).
//
// The window is sunset to sunrise: planets are worked in twilight too, so darkness is not waited for. "Best" is about
// the air, the one thing that changes through a night: the stretch around a body's highest point during which it is
// seen through at most a tenth more air than at that point (airmass, Kasten and Young 1989). For a body that passes
// 60° up that is everything above 52°; for one that only reaches 30°, above 27°: low targets have short best
// stretches because every degree counts there. A body that stays under 10° has none.
#pragma once

#include "analysis/ephemeris.hpp"

#include <optional>
#include <vector>

namespace slopcap::analysis {

struct BodyPlan {
    Body body = Body::Moon;
    std::vector<SkyPoint> curve;   ///< its altitude (no refraction) at even steps from the window's start to its end
    bool up = false;               ///< above the horizon at some time in the window
    double highestDeg = 0;         ///< the highest it stands in the window (no refraction), and when
    double highestJd = 0;
    bool transits = false;         ///< that is its crossing of the meridian (else it is highest as the window opens or closes)
    std::optional<double> rise, set;   ///< within the window
    std::optional<double> bestFrom, bestTo;   ///< the best stretch (see above), cut to the window
    double bestAboveDeg = 0;       ///< the altitude that stretch is above
    BodyState atHighest;           ///< what it looks like at its highest, from the site
    double dispersionArcsec = 0;   ///< blue above red at its highest: what an ADC has to cancel
    /// The longest recording before the body's turning moves the centre of the disc by what the telescope and the
    /// camera can show (allowedSmearArcsec() with 2 pixels). None for the Moon, or without the optics.
    std::optional<double> longestRecordingSeconds;
};

struct NightPlan {
    Night night;                   ///< the Sun's part (analysis::night)
    double from = 0, to = 0;       ///< the window: sunset to sunrise. Where the Sun does neither, the 24 hours from the moment asked about
    bool sunStaysUp = false;       ///< the midnight Sun: no night
    bool sunStaysDown = false;     ///< the polar night
    /// The Moon and the planets (not the Sun): those that get 10° up first, in the order they stand highest through
    /// the night; then those that stay lower; then those that don't come up.
    std::vector<BodyPlan> bodies;
    double moonIlluminated = 0;    ///< the Moon's lit fraction in the middle of the window
    bool moonWaxing = false;
};

/// What of the telescope and camera the plan needs; 0: not known.
struct PlanOptics {
    double apertureMm = 0;
    double arcsecPerPixel = 0;
};

/// The night around `jdUtc` (the one under way, or the coming one: analysis::night) at a site. `samples`: points on
/// each altitude curve (at least 13).
NightPlan planNight(double jdUtc, const Site& site, const PlanOptics& optics = {}, int samples = 145);

/// Relative airmass at an altitude in degrees (Kasten and Young 1989); for the best stretch, and for a page that
/// wants to say how much air a target is seen through.
double airmassAtAltitude(double altitudeDeg);

}  // namespace slopcap::analysis
