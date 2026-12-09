// Guiding with the second camera (a guide scope's): SlopCap's own guider, for those who'd rather not run PHD2. It takes
// the second camera's frames (BinocularPanel's guide tap: copied only while it asks), finds the guide star in each,
// and steers the mount with guide pulses, by analysis/guide.hpp's calibration and algorithms:
//   Loop         frames are looked at, the guide star picked (the brightest that isn't clipped and stands well clear
//                of the noise, away from the edges; or the one clicked), nothing sent
//   Calibrate    west and east, north and south pulses, to learn how the star moves for each (kept for the next run,
//                with the declination and the pier side it was made on; used at another declination with RA's rate
//                scaled, and after a meridian flip turned round)
//   Guide        calibrated first if it isn't; then each frame's offset of the star from the lock position (where it
//                was when guiding began) corrected; Dither moves the lock position by a few random pixels and waits
//                until the star has settled there
// A pulse's effect is judged on a frame exposed after it ended: frames taken while pulses run, and the next one, are
// only looked at. Each guide step is kept as PHD2's are (devices::Phd2::GuideStep), so the Guiding pane's graph draws
// either.
#pragma once

#include "analysis/guide.hpp"
#include "camera/camera.hpp"
#include "devices/phd2.hpp"

#include <QImage>
#include <QObject>
#include <QPointF>
#include <QTimer>

#include <chrono>
#include <deque>
#include <functional>
#include <optional>

namespace slopcap {
class LatestFrame;
}
namespace slopcap::devices {
class Mount;
}

namespace slopcap::app {

class Guider : public QObject {
    Q_OBJECT
public:
    enum class State { Idle, Looping, Calibrating, Guiding };
    struct Camera {
        std::function<LatestFrame*()> frames;          ///< nullptr: no second camera
        std::function<const CameraInfo*()> info;
        std::function<std::optional<double>()> arcsecPerPixel;   ///< its scale (its own pixels, unbinned), where plate solving has learnt it
    };
    struct Settle {
        double pixels = 1.5;   ///< within this of the lock position
        double seconds = 10;   ///< for this long
        double timeout = 60;   ///< given up after
    };

    Guider(devices::Mount& mount, Camera camera, QObject* parent = nullptr);
    ~Guider() override;

    void loop();
    void calibrate();
    void guide();
    void stop();
    void setPaused(bool on);
    /// The lock position moved by up to `pixels` each way (along RA only: `raOnly`), then settled.
    void dither(double pixels, bool raOnly);
    /// Guide on the star nearest (x, y) (the camera's pixels), from the next frame.
    void selectStar(double x, double y);
    void clearCalibration();

    State state() const { return state_; }
    bool paused() const { return paused_; }
    bool settling() const { return settling_; }
    std::optional<QPointF> star() const { return star_; }
    std::optional<QPointF> lock() const { return lock_; }
    double snr() const { return snr_; }
    bool calibrated() const { return calibration_.valid(); }
    const analysis::GuideCalibration& calibration() const { return calibration_; }
    const std::deque<devices::Phd2::GuideStep>& steps() const { return steps_; }
    /// of the frames' pixels (the camera's, times their binning), where plate solving has learnt it
    std::optional<double> arcsecPerPixel() const {
        const auto s = camera_.arcsecPerPixel ? camera_.arcsecPerPixel() : std::nullopt;
        return s ? std::optional<double>(*s * bin_) : std::nullopt;
    }
    QString status() const { return status_; }
    /// The last frame, its levels stretched for the eye, at most 640 pixels wide; and how much smaller than the
    /// camera's it is.
    QImage picture() const { return picture_; }
    double pictureScale() const { return pictureScale_; }
    /// Frames since it last started from stopped (Loop, Calibrate or Guide); of those, the ones worked on (not only
    /// looked at), how long each took on average (the last ten or so), and the longest.
    int frames() const { return frames_; }
    int processed() const { return processed_; }
    double processMs() const { return processMs_; }
    double processMaxMs() const { return processMaxMs_; }

    analysis::GuideSettings settings;
    int calibrationStepMs = 750;
    double calibrationDistance = 25;
    double searchRadius = 15;
    Settle settle;

    /// The RMS of the last `n` guide steps that weren't settling, pixels: RA, Dec and both.
    struct Rms {
        double ra = 0, dec = 0, total = 0;
        int steps = 0;
    };
    Rms rms(int n = 100) const;

signals:
    void changed();
    void message(const QString& text);
    void settled(bool ok, const QString& why);

private:
    void poll();
    void process(const std::vector<std::byte>& pixels, const FrameInfo& info);
    void say(const QString& text);
    void send(analysis::GuideDir d, int ms);
    void startLooking();
    void finishCalibration();
    void saveCalibration();
    void loadCalibration();
    analysis::GuideCalibration calibrationNow() const;   ///< at the mount's declination and pier side
    void setPicture(const analysis::Picture& pic);

    devices::Mount& mount_;
    Camera camera_;
    QTimer poll_;
    State state_ = State::Idle;
    bool paused_ = false, guideAfterCalibration_ = false;
    std::optional<QPointF> star_, lock_, wanted_;
    double snr_ = 0;
    int lost_ = 0;
    int frames_ = 0;
    int processed_ = 0;
    double processMs_ = 0, processMaxMs_ = 0;
    int bin_ = 1;                                          ///< the last frame's binning
    std::chrono::steady_clock::time_point busyUntil_{};   ///< pulses run until then
    int skip_ = 0;                                         ///< frames still to pass over after them
    analysis::GuideCalibrator calibrator_;
    analysis::GuideCalibration calibration_;
    int calibrationPier_ = 0;                              ///< mounts::PierSide it was made on (0: not known)
    analysis::GuideAlgorithm algorithm_;
    std::deque<devices::Phd2::GuideStep> steps_;
    std::chrono::steady_clock::time_point guideStart_{};
    int frame_ = 0;
    bool settling_ = false;
    std::chrono::steady_clock::time_point settleStart_{};
    std::optional<std::chrono::steady_clock::time_point> settleSince_;
    QString status_;
    QImage picture_;
    double pictureScale_ = 1;
};

}  // namespace slopcap::app
