// Binocular mode: one picture from two cameras on two telescopes side by side, pointed at the same planet. Typically a
// colour camera on one side and a mono camera behind a near-infrared filter on the other: the infrared side is blurred
// less by the seeing, the colour side has the colours. Each camera's frames go into a live stack of their own
// (analysis/livestack: the two telescopes look through different air, so they can't share an alignment), the stacks
// are registered to each other, and the picture is the colour camera's, with the mono camera's fine detail added
// (analysis/fusion). With one camera it is that camera's live stack, sharpened.
//
// The first camera is the one the Capture tab runs (its frames come through tap()); the second is opened here and only
// stacked, never recorded. Stacking runs on a thread per camera and the fusion on a third, a few times a second; the
// window's thread only draws. left() holds the cameras' state and the stack, right() the picture's controls, view() the
// picture. Which camera the second one is, its facts and its settings are shown by the rail's Cameras page
// (app/cameras_page.hpp), which asks here: second...().
#pragma once

#include "analysis/fusion.hpp"
#include "analysis/livestack.hpp"
#include "app/cameras_page.hpp"
#include "camera/camera.hpp"
#include "pipeline/capture_session.hpp"
#include "preview/latest_frame.hpp"

#include <QImage>
#include <QObject>
#include <QString>
#include <QWidget>

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

class QButtonGroup;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;

namespace slopcap::app {

/// The picture, fitted to the widget; in Compare, the cameras' own frames in a column on its left, joined to the
/// picture by lines that meet and point into it: two views in, one out. There, a click on a frame or on the picture
/// gives it the whole view (a click anywhere brings the three back), and a double click anywhere asks for full
/// screen, with whatever has the view keeping it.
class StackedView : public QWidget {
    Q_OBJECT
public:
    struct Pane {
        QImage image;
        QString caption;
    };

    explicit StackedView(QWidget* parent = nullptr);
    /// With frames beside it and no picture yet (null), `caption` is said where the picture will be.
    void present(const QImage& picture, const QString& caption, const std::vector<Pane>& beside = {});
    void setMessage(const QString& text);   ///< shown while there is nothing to draw
    const QImage& picture() const { return picture_; }
    const std::vector<Pane>& beside() const { return beside_; }
    /// What has the whole view: a frame beside the picture (its index), the picture (beside().size()), or -1: all of them.
    int alone() const;
    /// Where a frame (its index) or the picture (beside().size()) is drawn; null: not showing.
    QRectF drawnAt(int pane) const;

signals:
    void fullViewRequested();   ///< a double click: full screen, or back from it

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;

private:
    QImage picture_;
    std::vector<Pane> beside_;
    QString caption_, message_;
    /// Where each frame, then the picture, goes (null: not showing); pictureRoom: the room kept for the picture.
    std::vector<QRectF> placed(QRectF* pictureRoom = nullptr) const;
    static constexpr double kJoin = 56;   ///< between the frames and the picture: the lines that join them
    int alone_ = -1, aloneBeforeClick_ = -1;
};

class BinocularPanel : public QObject {
    Q_OBJECT
public:
    enum View { Fused = 0, Compare = 1, ColourOnly = 2, DetailOnly = 3 };

    explicit BinocularPanel(QObject* parent = nullptr);
    ~BinocularPanel() override;

    QWidget* left() const { return left_; }
    QWidget* right() const { return right_; }
    StackedView* view() const { return view_; }

    /// Where the first camera's frames go (CaptureOptions::stack). Copies are only asked for while the mode shows.
    LatestFrame* tap();
    /// The second camera's frames for plate solving and for the guider (copied only when asked for); nullptr while
    /// there is no second camera.
    LatestFrame* secondSolveTap() { return secondSession_ ? &secondSolve_ : nullptr; }
    LatestFrame* secondGuideTap() { return secondSession_ ? &secondGuide_ : nullptr; }
    /// The Capture tab's camera, connected or gone (nullptr).
    void setFirstCamera(const ICamera* camera);
    /// Stacking and drawing while Binocular mode shows.
    void setActive(bool on);
    bool active() const { return active_; }
    /// Open the second telescope's camera and stack it ("asi:1", "qhy", "sim-loop:FILE.ser", ...); empty: close it.
    void connectSecond(const QString& spec);
    bool hasSecond() const { return static_cast<bool>(secondSession_); }
    // The second camera, for the Cameras page:
    QString secondSpec() const { return secondSpec_; }     ///< as it was opened; empty: none
    QString secondError() const { return secondError_; }   ///< why the last one asked for didn't open; empty: it did
    const CameraInfo* secondInfo() const;                  ///< nullptr: none
    const std::vector<ControlInfo>& secondControls() const { return secondControls_; }
    std::optional<double> secondValue(const std::string& name) const;   ///< a control, as read on connecting or set since
    /// Set one of its controls (on its capture thread); kept for this camera, as the first camera's are.
    void setSecondControl(const std::string& name, double value);
    CameraNow secondNow();                                 ///< what it is doing, for its facts
    void startAgain();                        ///< empty both stacks
    void setView(View v);
    QString summary() const;                  ///< one line: what is stacked and how the cameras are registered

signals:
    void message(const QString& text);
    void howRequested();   ///< "How this works": the tips window (app/tips_window.hpp) at this screen's part
    void secondChanged();  ///< the second camera was connected, is gone, or could not be opened

private:
    class Feeder;
    struct Shared;   ///< what the fusion thread and the window's thread pass each other

    void buildLeft();
    void buildRight();
    void fusionLoop();
    void settingsChanged();
    void showResult();
    void refresh();
    void autoBalance();

    QWidget* left_ = nullptr;
    QWidget* right_ = nullptr;
    StackedView* view_ = nullptr;
    QLabel *firstName_ = nullptr, *firstState_ = nullptr, *secondState_ = nullptr, *registration_ = nullptr;
    QButtonGroup *window_ = nullptr, *viewGroup_ = nullptr;
    QSlider *detail_ = nullptr, *sharpen_ = nullptr, *gamma_ = nullptr;
    QLabel *detailValue_ = nullptr, *sharpenValue_ = nullptr, *gammaValue_ = nullptr;
    QDoubleSpinBox *wbR_ = nullptr, *wbB_ = nullptr;
    QLabel *framesValue_ = nullptr, *timeValue_ = nullptr, *shiftValue_ = nullptr, *fusionValue_ = nullptr, *blurValue_ = nullptr;

    bool active_ = false;
    QString firstModel_, secondModel_;
    QString secondSpec_, secondError_;
    std::vector<ControlInfo> secondControls_;          ///< asked once, on connecting
    std::map<std::string, double> secondValues_;
    Roi secondRoi_;
    int secondBits_ = 0;
    std::shared_ptr<CameraReadings> secondReadings_;   ///< what it reports now and then, read on its capture thread
    std::unique_ptr<Feeder> first_, second_;
    std::unique_ptr<ICamera> secondCamera_;
    LatestFrame secondSolve_, secondGuide_;   // (before the session, which copies into them: they go after it)
    std::unique_ptr<CaptureSession> secondSession_;
    std::unique_ptr<Shared> shared_;
    std::thread fusion_;
};

}  // namespace slopcap::app
