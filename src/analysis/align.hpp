// Drift alignment: how far the mount's polar axis is from the celestial pole, from how a target drifts in
// declination while the mount tracks it. The method astronomers have used since the 19th century, and the one that
// needs no view of the pole: a polar axis that is off by a small angle makes everything the mount tracks wander north
// or south, at a rate that depends on where in the sky it is.
//
// Let the polar axis be displaced from the pole by `e` toward the east and by `l` below it (both small angles on the
// sky). A target at hour angle H then sits, in the mount's frame, at declination  dec - e sin H - l cos H, so it
// drifts in declination at
//     d(dec)/dt = w (-e cos H + l sin H),       w: the Earth's turn, 15.04" a second, 902.5" a minute.
// On the meridian (H = 0) only `e` shows: a southward drift says the axis is too far east. Low in the east (H = -6 h)
// only `l` shows: a southward drift says it is too low; in the west (H = +6 h) the same drift says too high. These are
// the classic rules (for the northern hemisphere; in the southern one north and south change places), and the numbers
// follow from the formula: an axis 1' out makes a target on the meridian or at the east or west point drift 0.2625" a
// minute, so 1" a minute is 3.81' of error. Turning the mount in azimuth by A moves its axis by A cos(latitude), so the
// azimuth turn is e / cos(latitude); the altitude turn is l itself. To first order none of it depends on the target's
// declination, but the higher a target stands the less the air bends its path: below about 15 degrees refraction
// changes with the hour and the method is no good.
//
// The drift is measured on the camera's picture: which way north is there comes from the mount's guide pulses
// (app/automation.hpp's calibration), how many arcseconds a pixel is from the focal length and the pixel size.
#pragma once

#include <optional>
#include <span>
#include <string>

namespace slopcap::analysis {

/// Where the target was, seen against the frame: arcseconds north and east of where it started, at so many seconds.
struct DriftSample {
    double seconds = 0;
    double north = 0, east = 0;
};

struct DriftFit {
    int samples = 0;
    double span = 0;                    ///< seconds from the first sample to the last
    double northRate = 0, eastRate = 0; ///< arcseconds a minute: the slopes of straight lines through the samples
    double northScatter = 0;            ///< arcseconds: the samples' RMS about the north line (the seeing, mostly)
    /// The north rate's standard error, arcseconds a minute: how far the rate itself may be off, from the scatter
    /// and how many samples over how long. A rate smaller than about twice this is no drift at all.
    double northRateError = 0;
};

/// Straight lines through the samples by least squares. Fewer than 3 samples, or all at one moment: samples < 3 and
/// the rest 0.
DriftFit fitDrift(std::span<const DriftSample> samples);

enum class DriftPlace {
    Meridian,   ///< within about 2 hours of the meridian: the azimuth shows
    East,       ///< 3 to 9 hours east of it: the altitude shows
    West,       ///< 3 to 9 hours west
    Between,    ///< in between: both errors mix, and one measurement can't tell them apart
    TooLow,     ///< under 15 degrees up: the air's refraction spoils it
};
const char* driftPlaceName(DriftPlace p);   ///< "meridian", "east", "west", "between", "too low"

struct PolarAdvice {
    DriftPlace place = DriftPlace::Between;
    /// The polar axis's error found, arcminutes: east of the pole positive (turn the mount west), and below it positive
    /// (raise it). Only the one the place shows.
    std::optional<double> eastArcmin, lowArcmin;
    std::optional<double> azimuthTurnArcmin;   ///< |east| / cos(latitude): how far to turn the mount in azimuth
    std::string text;                           ///< what to do, in words
};

/// The advice for a declination drift (arcseconds a minute, north positive, of the target against the mount's frame
/// with its own motion against the stars taken out) measured at an hour angle (hours, -12..12, negative east) and
/// altitude (degrees) from a latitude (degrees, north positive). `rateError`: the rate's standard error; a drift
/// within twice it is reported as none.
PolarAdvice polarAdvice(double northRateArcsecPerMin, double hourAngleHours, double altitudeDeg, double latitudeDeg, double rateError = 0);

}  // namespace slopcap::analysis
