// The rail's Plate solve page (Equipment): where the cameras point, from the stars in their pictures
// (app/plate_solver.hpp), the mount told so, and a target centred by it. Laid out as the device pages are:
//   a top row     which camera (the main one, or the second: a guide scope's or a finder's riding on the main
//                 telescope), Solve, Solve and sync (the mount is told it points where the picture does, so that its
//                 go-tos land from then on), and Solve both
//   the facts     the last solution: the centre (J2000, and of date as the mount has it), the scale, the angle, the
//                 field, how many stars matched and how closely, how far the mount was off, and how long it took;
//                 or why it didn't solve
//   Both cameras  where the main camera's middle is on the second camera's picture, and the angle between them, as
//                 Solve both learnt it: from then on a solve of the second camera (wide, easy) says where the main
//                 one points (narrow: a long-focus telescope's, or a planetary camera's with no stars in it at all).
//                 Centre: the mount sent to a target, the second camera solved, the main camera's place worked out,
//                 and the mount synced and sent again until the target is within so much of the main camera's middle
//   Solving       what helps: the second telescope's focal length (the main one's is in Options), to look near where
//                 the mount points and how far from there; the plate-solving stars' state (Options → Catalogues), and
//                 the narrow-field stars, downloaded here for the main camera's field around where the mount points
// A camera's scale, once solved, is kept and used as its hint from then on; so is the offset. Settings: QSettings,
// platesolve/...
#pragma once

#include "app/plate_solver.hpp"
#include "camera/camera.hpp"

#include <QTimer>
#include <QWidget>

#include <functional>
#include <optional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

namespace slopcap {
class LatestFrame;
}
namespace slopcap::devices {
class Mount;
}

namespace slopcap::app {

class FactsGrid;

/// A camera's scale as its last plate solve found it, arcsec per pixel of its own (unbinned); none before one.
std::optional<double> solvedScale(int which, const CameraInfo* info);

/// Where the main camera's middle is on the second camera's sensor, as Solve both found it.
struct CameraOffset {
    double x = 0, y = 0;      ///< the second camera's own pixels (unbinned), 0, 0 the middle of its top left one
    double angle = 0;         ///< degrees: the main camera's angle less the second's
    double secondScale = 0;   ///< arcsec per pixel of the second camera's own
    static std::optional<CameraOffset> saved();
    void save() const;
    static void forget();
};

/// A target by its name or place: a planet, the Moon or the Sun (where it is now), a deep-sky object ("M27", "C 19",
/// "NGC 7000"), a star of the Sky page's catalogue ("Vega"), or a place ("19h 59m 36s +22 43 16", "299.9 22.72").
/// J2000; none for a text it can't place.
std::optional<analysis::Vec3> targetPlace(const QString& text, double jdUtc);

class PlateSolvePane : public QWidget {
    Q_OBJECT
public:
    enum Which { Main = 0, Second = 1 };
    /// The cameras: each one's frames (nullptr while it isn't connected), what it is, and its telescope's focal
    /// length (mm; 0 not known).
    struct Camera {
        std::function<LatestFrame*()> frames;
        std::function<const CameraInfo*()> info;
        std::function<double()> focalLengthMm;
    };

    PlateSolvePane(devices::Mount& mount, Camera main, Camera second, QWidget* parent = nullptr);

    void solve(Which camera, bool sync);
    /// The second camera, then the main one near it: where the main camera's middle is on the second's picture.
    void solveBoth();
    /// The mount sent to `target` (targetPlace() reads it), and corrected until the main camera's middle is within the
    /// tolerance of it.
    void centre(const QString& target);
    void stop();
    bool busy() const { return solver_->busy() || both_ != 0 || centring_ != 0; }
    Which camera() const;
    void setCamera(Which c);
    const PlateSolver::Result& last() const { return last_; }
    QString status() const;                      ///< what the line under the buttons says
    QString navigation() const;                  ///< what the Both cameras part's line says
    QString fact(const QString& name) const;     ///< (tests) a fact as shown
    QPushButton* solveButton() const { return solve_; }
    QPushButton* syncButton() const { return sync_; }
    void setTolerance(double arcmin);            ///< for Centre
    /// The main camera's field across (its narrower side), arcmin, from its scale or its focal length; none unknown.
    std::optional<double> mainField() const;

signals:
    void solved(const PlateSolver::Result& result, int camera);
    void centred(bool ok, const QString& why);
    void message(const QString& text);           ///< for the status footer

private:
    void finished(const PlateSolver::Result& r);
    void refresh();
    void say(const QString& text);
    void sayNav(const QString& text);
    std::optional<double> scaleHint(Which c, double& spread) const;
    void start(Which c, bool sync, std::optional<analysis::Vec3> near, double radiusDeg);
    /// Where the main camera's middle is (J2000), from a solution of the second camera and the offset.
    std::optional<analysis::Vec3> mainThrough(const PlateSolver::Result& second) const;
    void centreStep();                           ///< the next step of centring, after a slew or a solve
    void downloadHere();

    devices::Mount& mount_;
    Camera cameras_[2];
    PlateSolver* solver_ = nullptr;
    QComboBox* which_ = nullptr;
    QPushButton *solve_ = nullptr, *sync_ = nullptr, *both_btn_ = nullptr;
    QLabel* status_ = nullptr;
    FactsGrid* facts_ = nullptr;
    QDoubleSpinBox* secondFocal_ = nullptr;
    QCheckBox* near_ = nullptr;
    QSpinBox* radius_ = nullptr;
    QLabel* stars_ = nullptr;
    QLabel* gaia_ = nullptr;
    QPushButton* download_ = nullptr;
    QLabel* offset_ = nullptr;
    QLineEdit* target_ = nullptr;
    QPushButton* centre_ = nullptr;
    QDoubleSpinBox* tolerance_ = nullptr;
    QLabel* nav_ = nullptr;
    PlateSolver::Result last_;
    Which solving_ = Main;
    bool syncAfter_ = false;
    std::optional<analysis::Vec3> mountAt_;      ///< where the mount said it pointed when the frame was asked for (J2000)

    // Solve both: 1 solving the second camera, 2 the main one
    int both_ = 0;
    PlateSolver::Result bothSecond_;
    // Centre: 1 slewing, 2 solving; the target (J2000), the tries made
    int centring_ = 0;
    analysis::Vec3 target_place_;
    QString targetName_;
    int tries_ = 0;
    QTimer slewWait_;
    int slewMs_ = 0, stillMs_ = 0;
};

}  // namespace slopcap::app
