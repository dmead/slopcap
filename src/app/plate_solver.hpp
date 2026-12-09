// One plate solve of a camera's live picture, for the Plate solve page (app/plate_solve_pane.hpp) and the guider: the
// next frame the camera delivers (so nothing from before the button was pressed), its stars (analysis/star_detect.hpp)
// and where it points (analysis/platesolve.hpp), on a thread of its own so the window carries on.
//
// Told where the picture should be (the mount's coordinates) and its scale, the solve looks there first; if that
// fails, it tries again knowing nothing (blind), in the time left. Without the plate-solving stars (Options →
// Catalogues) it says so; with them downloaded but the index not made yet, it makes the index first.
#pragma once

#include "analysis/platesolve.hpp"
#include "camera/camera.hpp"

#include <QObject>
#include <QString>
#include <QTimer>

#include <atomic>
#include <memory>
#include <optional>

namespace slopcap {
class LatestFrame;
}

namespace slopcap::app {

class PlateSolver : public QObject {
    Q_OBJECT
public:
    struct Job {
        LatestFrame* frames = nullptr;           ///< the camera's (a CaptureSession's `solve` tap)
        Bayer bayer = Bayer::None;
        std::optional<analysis::Vec3> near;      ///< where it should be, J2000
        double nearRadiusDeg = 15;
        double scaleLow = 0, scaleHigh = 0;      ///< arcsec per pixel of the camera's own, unbinned; 0, 0: not known
        int frameWaitMs = 30000;                 ///< for the next frame (a long exposure's)
        std::chrono::milliseconds limit{20'000}; ///< for the solving
    };
    struct Result {
        analysis::Solution solution;
        int starsFound = 0;
        double findSeconds = 0;     ///< finding the stars
        bool blind = false;         ///< solved (or tried) without the hints, after they failed
        int width = 0, height = 0;  ///< the frame's
        int bin = 1;                ///< and its binning
    };

    explicit PlateSolver(QObject* parent = nullptr);
    ~PlateSolver() override;

    void start(const Job& job);
    void cancel();
    bool busy() const { return busy_; }

signals:
    void progress(const QString& what);   ///< "Waiting for a frame…", "Getting the stars ready…", "Solving…"
    void finished(const PlateSolver::Result& result);

private:
    void poll();
    void run();
    void fail(const QString& why);

    Job job_;
    bool busy_ = false;
    QTimer poll_;
    int waited_ = 0;
    std::vector<std::byte> pixels_;
    FrameInfo info_;
    std::shared_ptr<std::atomic<bool>> cancel_;
    QMetaObject::Connection waitingForIndex_, waitingForTiles_;
};

}  // namespace slopcap::app

Q_DECLARE_METATYPE(slopcap::app::PlateSolver::Result)
