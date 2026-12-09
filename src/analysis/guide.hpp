// Guiding: keeping a star where it was put on a guide camera by nudging the mount with guide pulses, as PHD2 does it,
// for guiding with the second camera (app/guider.hpp). What is here works on numbers alone; app/guider.hpp feeds it the
// camera's frames and sends its pulses.
//
//   the star      the brightest star of the picture that isn't clipped and stands well above the noise, away from the
//                 edges; then, frame after frame, the brightest one near where it was (within the search radius)
//   calibration   how the star moves on the camera for each millisecond of a pulse: west pulses until it has moved
//                 `distance` pixels, east as many back; north the same (after a few north pulses that only take up
//                 the gears' slack, as PHD2 does), south back. Two vectors, pixels per ms: the RA axis's and Dec's. RA's
//                 shrinks with the cosine of the declination (a pulse turns the RA axis by the same angle, which is less
//                 sky away from the equator), so a calibration is kept with the declination it was made at
//   corrections   the star's offset from the lock position, along the two axes; RA's smoothed with the last
//                 correction (hysteresis) and corrected by a share of it (aggressiveness); Dec's the same but only
//                 one way at a time, switching only when the star has gone the other way for three frames (Dec
//                 has backlash; RA doesn't, it is always turning); nothing for an offset under the minimum move; no
//                 pulse longer than the most
#pragma once

#include "analysis/star_detect.hpp"

#include <deque>
#include <optional>
#include <string>

namespace slopcap::analysis {

enum class GuideDir { North, South, East, West };
const char* guideDirName(GuideDir d);   ///< "North", "South", "East", "West"

/// The star to guide on: the brightest found that isn't clipped, with a signal at least `minSnr` times its noise, at
/// least `margin` pixels from the edges. None when there is no such star.
std::optional<FoundStar> pickGuideStar(const FoundStars& found, int width, int height, double minSnr = 10, double margin = 20);

/// The star near (x, y): the brightest found within `radius` pixels, in a part of the picture around it (fast, every
/// frame). None when there is none.
std::optional<FoundStar> locateStar(const Picture& pic, double x, double y, double radius);

/// How the star moves on the camera for each millisecond of a guide pulse.
struct GuideCalibration {
    double westX = 0, westY = 0;     ///< pixels per ms of a West pulse
    double northX = 0, northY = 0;   ///< pixels per ms of a North pulse
    double declination = 0;          ///< degrees, where it was made (0: not known)

    bool valid() const;
    double westRate() const;         ///< pixels per ms
    double northRate() const;
    double raAngle() const;          ///< degrees: the direction the star goes for a West pulse, from the camera's x axis
    double decAngle() const;         ///< ... for a North pulse
    /// How far from square the two axes are, degrees (PHD2 warns past 10-15: the mount moved meanwhile, or backlash).
    double orthogonalityError() const;
    /// The same calibration at another declination (RA's rate scales with the cosine; Dec's doesn't).
    GuideCalibration at(double declinationDeg) const;
    /// An offset of the star on the camera (pixels) as offsets along the axes, pixels: (dx, dy) = ra · west unit vector +
    /// dec · north unit vector. False when the axes are no axes.
    bool toAxes(double dx, double dy, double& ra, double& dec) const;
};

/// The calibration, one pulse at a time: give it where the star is after each pulse has been made and seen (or at the
/// start), and it says the next pulse, until it is done or has failed.
class GuideCalibrator {
public:
    struct Pulse {
        GuideDir dir;
        int ms;
    };
    GuideCalibrator(int pulseMs = 750, double distance = 25, int maxSteps = 60);

    /// The star where it is now (x, y), and the declination (for the result).
    void start(double x, double y, double declination = 0);
    /// Where the star is after the last pulse: the next one, or none when done (result()) or failed (why()).
    std::optional<Pulse> next(double x, double y);
    bool done() const { return phase_ == Phase::Done; }
    bool failed() const { return phase_ == Phase::Failed; }
    const std::string& why() const { return why_; }
    std::string phase() const;   ///< what it is doing, in a few words ("West, step 4")
    GuideCalibration result() const { return cal_; }

private:
    enum class Phase { West, East, Backlash, North, South, Done, Failed };
    void fail(const std::string& why);
    int pulseMs_, maxSteps_;
    double distance_;
    Phase phase_ = Phase::Done;
    int steps_ = 0, westSteps_ = 0, northSteps_ = 0;
    double x0_ = 0, y0_ = 0;
    double xs_ = 0, ys_ = 0;   ///< where north began: south brings it back there
    GuideCalibration cal_;
    std::string why_;
};

struct GuideSettings {
    double raAggressiveness = 0.7;   ///< the share of the (smoothed) RA offset corrected each frame
    double raHysteresis = 0.1;       ///< the share of the last RA correction kept in the next
    double decAggressiveness = 0.7;
    double minMove = 0.15;           ///< pixels: offsets smaller than this along an axis are left alone
    int maxPulseMs = 2000;
    enum class Dec { Auto, NorthOnly, SouthOnly, Off } dec = Dec::Auto;
};

/// What to send for one frame.
struct GuideCorrection {
    double ra = 0, dec = 0;           ///< the star's offset along the axes, pixels (+: where a West / North pulse takes it)
    double raGuide = 0, decGuide = 0; ///< what the algorithms made of them, pixels to correct
    int raMs = 0, decMs = 0;          ///< the pulses (0: none)
    GuideDir raDir = GuideDir::West, decDir = GuideDir::North;
    bool raLimited = false, decLimited = false;   ///< cut to the most a pulse may be
};

class GuideAlgorithm {
public:
    /// The star (dx, dy) pixels from the lock position: the pulses that take it back, for this calibration.
    GuideCorrection step(double dx, double dy, const GuideCalibration& cal, const GuideSettings& how);
    void reset();

private:
    double lastRa_ = 0;
    int decWay_ = 0;                  ///< +1 north, -1 south, 0 not yet
    std::deque<double> decLast_;      ///< the last three Dec offsets
};

}  // namespace slopcap::analysis
