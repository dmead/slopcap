// SlopCap's main window: a header (target, filter, camera), the rail down the left edge (app/device_rail.hpp: the one
// menu, in the order of a night; a pane per device with its connection and all its settings, pages of their own such
// as Options, and the tabs below; an open pane is a page that takes the three columns' place), three columns whose
// side panels change with the tab, and a status footer. The tabs (the rail's "Set up" and "Image" entries):
//   Capture    camera + capture settings | live preview with toolbar and histogram | target, focuser, mount, raw histogram
//   Focus      sweep settings | per-channel focus curves | best focus per channel, strategy, go to
//   Collimate  method | live preview with ring/shadow overlay | offset readouts
//   ADC        steps | live preview with the colour channels' offset | residual, guidance, what the air does
//   Live stack (Binocular in the code: it began as two cameras on a binocular) the two cameras and the stack | the
//              live stack of both, fused | the picture's controls
//   Sequence   the plan: filters, amounts, rounds | live preview | how the run is going (app/sequence_panel.hpp)
//   Align      drift alignment: what to do, Measure, what to turn | live preview | the drift, where the mount points
//   Mosaic     the Moon or the Sun in tiles: the plan | live preview | the tiles over the disc, the run
#pragma once

#include "analysis/disc.hpp"
#include "analysis/frame_gate.hpp"
#include "analysis/plan.hpp"
#include "app/settings.hpp"
#include "camera/camera.hpp"
#include "pipeline/capture_session.hpp"
#include "preview/latest_frame.hpp"
#include "preview/render_cpu.hpp"
#include "util/cpu_time.hpp"

#include <QDateTime>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QMainWindow>
#include <QPoint>
#include <QTimer>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFrame;
class QLabel;
class QSpinBox;
class QPushButton;
class QScreen;
class QSettings;
class QShortcut;
class QSlider;
class QStackedWidget;
class QVBoxLayout;

namespace slopcap::preview {
class HistogramWidget;
class PreviewWidget;
}
namespace slopcap::devices {
class FilterWheel;
class Mount;
}
namespace slopcap::net {
class Discovery;
class RemoteClient;
class RemoteServer;
}

namespace slopcap::app {

class AdcPanel;
class AlignPanel;
class MosaicPanel;
class Automation;
class BinocularPanel;
class CamerasPage;
struct CameraReadings;
class TipsWindow;
class CollimationPanel;
class DeviceRail;
class FilterWheelPane;
class FocusChartPanel;
class FocusController;
class FocusCurveInset;
class FocusResultsPanel;
class FocuserPane;
class FullViewBar;
class LiveInset;
class MountPane;
class MountSection;
class OptionsPane;
class RawHistogramSection;
class SequencePanel;
class Seeing;
class SeeingGraph;
class SessionPage;
class SkyPage;
class FramingPage;
class GuidingPane;
class PlateSolvePane;
class Guider;
class SweepPanel;
class TonightPage;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    enum Mode { Capture = 0, Focus = 1, Collimate = 2, Adc = 3, Binocular = 4, Align = 5, Sequence = 6, Mosaic = 7 };

    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    void connectCamera(const QString& spec);
    void setOutputDir(const QString& dir);
    void toggleRecording();
    void stopCapture() { stopSession(); }
    void printSummary() const;                   ///< status to stdout (smoke tests)
    void showTab(const QString& name);           ///< capture / focus / collimate / adc / align / livestack (or binocular) / sequence / mosaic
    /// Open one of the rail's panes: cameras, wheel, focuser, mount or options; empty: close the open one.
    /// mount:settings and mount:log open the Mount pane at that part.
    void showPane(const QString& name);
    /// What each screen is for (app/tips_window.hpp), at `screen`'s part (showTab's names; empty: the screen showing).
    void showTips(const QString& screen = {});
    void showTipsAtStart();                      ///< the same, unless "Don't show again" was ticked
    void connectSecondCamera(const QString& spec);   ///< Binocular mode's other camera (app/binocular_panel.hpp)
    void setMode(Mode m);
    /// Connect the focuser (an INDI server's HOST:PORT, or a focuser's name: indi, eaf, eaf:1, sim); optionally start a
    /// sweep around its position once it's ready (0 = default).
    void startFocuser(const QString& hostPort, bool sweep, int range, int step, int frames);
    /// Drive the mount with one of SlopCap's own drivers (src/mounts/open_mount.hpp), connecting now; empty: INDI's.
    void openMount(const QString& spec);
    /// Open the filter wheel (devices/wheel.hpp: efw, efw:N, sim:N); the Filter box then turns it.
    void openWheel(const QString& spec);
    void setNamedControl(const QString& name, double value);   ///< as if set in the UI (here, or on the server)

    // Unattended use: what --set, the control port (app/control_port.hpp) and a script's run of the program need.
    /// One thing by name, as if done in the window: a camera control (Gain=60), or one of Record (1 / 0), RecordFrames
    /// (a recording of that many frames), Limit (seconds; 0: none), FrameGate (recordings write only their sharpest
    /// frames: KEEP%/SECONDS as 25/5, or off; analysis/frame_gate.hpp), Filter (a slot's name or number: turns the wheel),
    /// Roi (WxH, WxH+X+Y or full), Bits, Focus (a position; +N / -N: from here), Target, Slots (the wheel's slot names,
    /// comma-separated), Out (the recording folder) and Site (a saved site's name, or coordinates). Returns why not;
    /// empty: done, or started (a wheel or a focuser takes a while to arrive).
    QString setNamed(const QString& name, const QString& value);
    /// Start a recording that ends by itself after `frames` frames (0: no count) or `seconds` (0: the Capture tab's
    /// limit, which a count alone sets aside). Why not, or empty: recordingEnded() follows.
    QString record(uint64_t frames, double seconds = 0);
    /// A focus sweep of +-range steps around where the focuser is (0s: the defaults), as --sweep runs it.
    QString sweep(int range, int step, int frames);
    QJsonObject status() const;                  ///< the camera, the recording and the devices, for a script
    /// What takes a while and runs by itself (the exposure for a level, centring, a sequence): the window's own
    /// buttons and the control port both ask this one, and the strip under the header says what it is doing.
    Automation& automation() { return *automation_; }
    const Settings& settings() const { return settings_; }   ///< (the site, for what is above the horizon)
    const Seeing& seeing() const { return *seeing_; }        ///< how steady the air is, from the live sharpness
    /// A frame's levels and the target's disc (analysis/disc.hpp), and the part of the sensor the frame was.
    struct Measured {
        analysis::FrameMeasure m;
        Roi roi;
    };
    /// Measure the next `frames` frames the live view takes from `afterMs` on (frames exposed before a change just made
    /// are let go by, and the two that were already on their way when this was asked). Fewer than asked, or none: no more came within 10 s after that.
    void measureFrames(int frames, int afterMs, std::function<void(const std::vector<Measured>&)> done);
    std::optional<ControlInfo> controlInfo(const QString& name) const;   ///< a camera control's range
    std::optional<double> controlValue(const QString& name) const;       ///< ... and what it is set to
    /// How long ago the picture was last changed (a camera control set, the filter wheel turned): frames can come late.
    double msSincePictureChange() const { return pictureChange_.isValid() ? static_cast<double>(pictureChange_.elapsed()) : 1e9; }
    bool deviceReady(const QString& device) const;   ///< camera, second (the second camera), wheel, focuser or mount
    /// No boxes that wait for an answer: what they would say goes to the footer and the log, and counts in failures().
    void setUnattended(bool on) { unattended_ = on; }
    bool unattended() const { return unattended_; }
    /// What the next recordings are part of (a mosaic's tile): `tag` goes into their file names after the target
    /// ("...-Moon-tile03.ser"), `notes` into their .txt as KEY=VALUE lines. Empty: nothing.
    void setRecordingTag(const QString& tag, const QList<QPair<QString, QString>>& notes = {});
    int failures() const { return failures_; }   ///< things asked for that could not be done (the program's exit code)
    void noteFailure(const QString& what);       ///< ... one more, logged
    /// Quit without leaving anything half done: the recording saved, a running sweep stopped and the focuser back where
    /// focus was (a sweep cut short leaves it a backlash away otherwise) before the window closes.
    void quitSafely();
    FocusController& focusControl() { return *focus_; }
    devices::FilterWheel& filterWheel() { return *wheel_; }
    PlateSolvePane& plateSolvePane() { return *plateSolvePane_; }   ///< (the control port: solve)
    Guider& guider() { return *guider_; }                          ///< (the control port: guide)
    devices::Mount& mountDevice() { return *mount_; }

signals:
    /// A recording ended (stopped, its count or limit reached, or failed): file (its final name), path, frames,
    /// seconds, fps, droppedCamera, droppedDisk and, if it failed, error.
    void recordingEnded(const QJsonObject& what);

public:

    // remote viewing (src/net): share this camera, or watch and steer another SlopCap's
    void startSharing(const QString& address = {});   ///< empty: every interface
    void stopSharing();
    void connectRemote(const QString& host, quint16 port = 0);
    void connectFirstRemote();                          ///< the first server discovery finds
    void disconnectRemote();
    /// The preview over a whole screen with a reduced control bar (nullptr: the window's current screen).
    void setFullView(bool on, QScreen* screen = nullptr);

protected:
    void closeEvent(QCloseEvent* e) override;
    bool eventFilter(QObject* o, QEvent* e) override;

private:
    friend struct MainWindowProbe;   // tests/test_app*.cpp: reach the widgets and steps a user would

    QWidget* buildHeader();
    QWidget* buildFooter();
    QWidget* buildCaptureLeft();
    QWidget* buildCaptureRight();
    QWidget* buildFocusLeft();                   ///< the camera small, the focuser, then the sweep settings
    QWidget* withFocuser(QWidget* column);       ///< a side column with the focuser controls under it
    void updateCurveInset();                     ///< the sweep's curves over the preview: when, and where
    QWidget* buildPreviewPage();
    void buildCamerasPage();                     ///< the rail's Cameras page: an area for each of the two cameras
    void updateCameraFacts();                    ///< what each camera is and is doing, into its area's grid
    void sampleTemperatures();                   ///< each camera's sensor temperature (and cooler) into its area's graph
    void buildRail();                            ///< the rail and its panes
    void refreshCameraList();                    ///< look for cameras again: what the page's two boxes list
    void updateCameraPane();
    void updateRail();                           ///< the rail's dots: what is connected
    void updateColumns();                        ///< which of the rail, a pane and the side columns show
    void changeSettings(const Settings& s);      ///< a pane's field was changed: apply and save, if it differs
    void populateCameraUi();
    void populateControls();
    void disconnectCamera();
    void restoreCameraSettings();
    void saveSettings() const;
    void startSession(bool record);
    void stopSession();
    void applyFormat(std::optional<QSize> size = std::nullopt, std::optional<int> bits = std::nullopt, std::optional<int> readout = std::nullopt);
    void setControl(const std::string& name, double value);
    void syncControlWidgets(const std::string& name, double value);
    void centreRoiOn(QPointF imagePixel);
    void updateStats();
    void updateStrip();                          ///< the histogram strip, from the last shown frame's histogram
    void updateRoiInfo();
    void applyRoiBoxes();            ///< the ROI's size and place as typed into its boxes
    int limit() const;               ///< the Capture tab's limit: seconds (> 0), frames (< 0: minus the count), 0 none
    void setLimit(int value);        ///< ... chosen: its line in the list, or a line of its own
    QWidget* buildAutomationBar();
    void showAutomation();           ///< the strip: what runs by itself, or nothing
    void showHold();                 ///< the Target panel's Hold button and its line
    void showGate();                 ///< "Record when steady": waiting or not, and whether it can be pressed
    void showBodies();               ///< the mount panel's list: the bodies, and how high each stands now
    void goToBody(const QString& body);   ///< the mount to a body by its name, asking first where it is the Sun
    /// The mount told that it points at `name` now: a body by its name, else (a star) the place given, asking first.
    void syncOn(const QString& name, std::optional<std::pair<double, double>> raDec = std::nullopt);
    /// What else to say about a body in a night's row: Jupiter's moons and Red Spot, what is on the Moon's terminator.
    QStringList tonightExtra(const analysis::BodyPlan& body, const analysis::NightPlan& night) const;
    void updatePlanning();           ///< the site, the optics and the mount, to the pages that plan with them
    /// Gain, exposure and the camera's other settings kept for each target and filter, and the frame's size for each
    /// target (where "Keep settings per target and filter" is ticked): what was in force is put away under the target
    /// and filter it was used with, and what was last used with the ones now chosen is put back. Not during a
    /// recording, nor while a name is still being typed.
    void followProfile();
    void storeProfile(QSettings& st) const;   ///< ... what is in force, under the target and filter it is for
    void updateTargetInfo();
    void logDevices();                           ///< INDI, focuser, mount and sweep events into the session log
    bool isAutoTarget() const;
    QString targetName() const;                  ///< what files and sidecars are named after (Auto: what was identified)
    void runAutoTarget(const LatestFrame::Frame& f);
    void updateAutoTarget();
    void updateFocusMode();
    void updateAdcContext();                     ///< the image scale and the target's altitude, for the ADC tool
    void followWheel();                          ///< the Filter box: the wheel's slot names, and the slot in place
    void writeSidecar(const QString& serPath, const CaptureStats& s, const QDateTime& mid) const;
    QString fileStem(const QDateTime& utc) const;
    QString cameraKey() const;
    void message(const QString& text);
    void warn(const QString& text);              ///< something failed: a box to click away, unless unattended
    void applySettings(const Settings& s);
    void showSettings();                         ///< settings_ into the panes' fields
    // remote
    void showRemoteMenu();
    void ensureDiscovery();
    void connectToFirstFound();               ///< connectFirstRemote(): the first compatible server discovery knows
    void onRemoteState();
    QJsonObject remoteCameraState() const;   ///< server: the camera as viewers see it, with the UI's current values
    QJsonObject remoteStatus() const;
    void updateRemoteUi();
    void updateClientStats();
    bool isRemote() const { return remote_ != nullptr; }
    // full view
    void showFullViewMenu();
    void syncFullBar();

    // state
    std::unique_ptr<ICamera> cam_;
    QString camSpec_;
    std::unique_ptr<CaptureSession> session_;
    LatestFrame tap_;
    LatestFrame solveTap_;               ///< frames for plate solving (copied only when a solve asks)
    bool recording_ = false;
    uint64_t recFrames_ = 0;         ///< the recording being started ends after this many frames (record())
    double recSeconds_ = 0;          ///< ... or after this long
    std::optional<analysis::FrameGateOptions> frameGate_;   ///< recordings write only their sharpest frames (FrameGate)
    bool unattended_ = false;
    int failures_ = 0;
    bool quitting_ = false;          ///< quitSafely() is waiting for the focuser
    struct MeasureRequest {
        int id = 0, frames = 0, afterMs = 0;
        int letGo = 2;   ///< frames still to pass over: the one waiting to be shown and the one on its way were exposed before
        QElapsedTimer clock;
        std::vector<Measured> got;
        std::function<void(const std::vector<Measured>&)> done;
    };
    std::vector<MeasureRequest> measures_;   ///< measureFrames() still waiting for their frames
    int measureIds_ = 0;
    QElapsedTimer pictureChange_;            ///< msSincePictureChange()
    void takeMeasures(const LatestFrame::Frame& f);
    QString recordingPath_, outDir_;
    QString recTag_;                         ///< setRecordingTag()
    QList<QPair<QString, QString>> recNotes_;
    QDateTime recStartUtc_;
    std::map<std::string, double> recControls_;
    std::optional<QPoint> roiCentre_;
    Settings settings_;
    FocusController* focus_ = nullptr;
    devices::Mount* mount_ = nullptr;
    MountSection* mountSection_ = nullptr;
    devices::FilterWheel* wheel_ = nullptr;
    RawHistogramSection* rawHist_ = nullptr;
    // Updates that follow the frames run on shown ones (one window composite per frame), at most this often:
    // the readout histogram 10 a second; the live focus score off the Focus tab and outside sweeps (the readouts, the
    // target box) 15; the Focus tab's camera inset at the display rate; the histogram strip 10, its last frame's
    // numbers after a timer once frames stop. Shown frames come at whole poll ticks: a little slack keeps 15 a second
    // from falling to 10 at a 30 fps display.
    static constexpr int kFrameSlackMs = 10;
    QElapsedTimer rawHistClock_, focusClock_, insetClock_, stripClock_;
    bool targetInfoDirty_ = false;   ///< a sweep scored frames between shown ones: refresh the readouts with the next
    double liveFps_ = 0;             ///< the live view's frame rate, once it has run a second (sizes a recording's buffer)
    bool diskBehindWarned_ = false;  ///< this recording's "disk is falling behind" message was given
    std::size_t testRingBytes_ = 0;          ///< tests: a recording buffer of this size instead
    std::function<void()> testBeforeWrite_;  ///< tests: a slow disk (CaptureOptions::beforeWrite)
    QTimer stripTimer_;
    std::array<uint32_t, 256> stripHist_{};   ///< the last shown frame's, for the strip
    preview::Levels stripLevels_;
    uint64_t recoveriesSeen_ = 0;   // of this session's: each is said once
    int statsLogTick_ = 0;   // stats lines go to the session log every 40 ticks
    CpuMeter statsCpu_;      // the program's CPU use in each stats line (a session's own is in its stats)
    // the automatic target (Target: Auto)
    QElapsedTimer identifyClock_;
    QString autoName_, pendingAutoName_, autoDetail_, autoNotes_;
    bool pendingSweep_ = false;
    int pendingRange_ = 0, pendingStep_ = 0, pendingFrames_ = 0;
    std::optional<Mode> sweepReturn_;   ///< a script's sweep runs: the tab to go back to after it, unless one was chosen since
    bool sweepFromCapture_ = false;   ///< the running sweep was started from the Capture tab: the window stays there
    Mode mode_ = Capture;

    // remote viewing
    LatestFrame remoteTap_;                 ///< frames for the stream (server)
    net::RemoteServer* server_ = nullptr;   ///< sharing this camera
    quint16 sharedPort_ = 0;                    ///< the port it last shared on (0: not yet), tried first the next time
    net::RemoteClient* remote_ = nullptr;   ///< watching another SlopCap's camera (cam_ is then a RemoteCamera)
    net::Discovery* discovery_ = nullptr;
    QJsonObject cameraState_;               ///< server: the camera at its last populateCameraUi
    int controlOrigin_ = 0;                 ///< server: the viewer whose request is being applied (not told again)
    bool roiCentreDirty_ = false;           ///< client: send the ROI centre with the next format request
    bool connectFirst_ = false;
    std::size_t lastViewers_ = 0;
    int statusTick_ = 0;

    // full view
    bool fullView_ = false, wasMaximized_ = false;
    QByteArray normalGeometry_;
    FullViewBar* fullBar_ = nullptr;
    QTimer fullIdle_;
    QShortcut* escape_ = nullptr;

    // header
    QWidget* header_ = nullptr;
    QButtonGroup* modes_ = nullptr;
    QComboBox* target_ = nullptr;
    QComboBox* filter_ = nullptr;
    QPushButton* cameraPill_ = nullptr;
    QLabel* cameraDot_ = nullptr;
    QPushButton* remotePill_ = nullptr;
    QLabel* headerInfo_ = nullptr;

    // the rail and its panes
    DeviceRail* rail_ = nullptr;
    FocuserPane* focuserPane_ = nullptr;
    MountPane* mountPane_ = nullptr;
    FilterWheelPane* wheelPane_ = nullptr;
    OptionsPane* optionsPane_ = nullptr;
    CamerasPage* camerasPage_ = nullptr;
    TonightPage* tonightPage_ = nullptr;
    SkyPage* skyPage_ = nullptr;
    FramingPage* framingPage_ = nullptr;
    GuidingPane* guidingPane_ = nullptr;
    PlateSolvePane* plateSolvePane_ = nullptr;
    Guider* guider_ = nullptr;             ///< guiding with the second camera (the Guiding pane's other part)
    SessionPage* sessionPage_ = nullptr;
    std::vector<std::string> camLines_;     ///< the cameras plugged in, as last looked for (camera/open_camera.hpp)
    QString camError_;                      ///< why the camera last asked for didn't open; empty: it did
    std::vector<ControlInfo> camControls_;  ///< the camera's controls, asked once on connecting
    std::shared_ptr<CameraReadings> camReadings_;   ///< what it reports now and then, read on its capture thread
    QTimer camTimer_;                       ///< the page's live facts, while it shows
    QTimer tempTimer_;                      ///< the cameras' temperatures into their graphs, the page open or not

    // columns
    QStackedWidget* left_ = nullptr;
    QStackedWidget* centre_ = nullptr;
    QStackedWidget* right_ = nullptr;
    preview::PreviewWidget* preview_ = nullptr;
    SweepPanel* sweepPanel_ = nullptr;
    FocusChartPanel* chartPanel_ = nullptr;
    FocusResultsPanel* resultsPanel_ = nullptr;
    CollimationPanel* collim_ = nullptr;
    AdcPanel* adc_ = nullptr;
    BinocularPanel* bino_ = nullptr;
    SequencePanel* sequence_ = nullptr;
    AlignPanel* align_ = nullptr;
    MosaicPanel* mosaic_ = nullptr;
    TipsWindow* tips_ = nullptr;                ///< made when first shown
    LiveInset* liveInset_ = nullptr;            ///< Focus tab: the camera, while the chart has the middle
    FocusCurveInset* curveInset_ = nullptr;     ///< the other tabs: the sweep's curves over a corner of the preview
    bool curveDismissed_ = false;               ///< closed: hidden until the next sweep starts

    // capture left
    QWidget* cameraBox_ = nullptr;
    QLabel* noCamera_ = nullptr;
    QLabel* gainValue_ = nullptr;
    QSlider* gain_ = nullptr;
    QWidget* gainPresets_ = nullptr;
    QLabel* expValue_ = nullptr;
    QSlider* exposure_ = nullptr;
    QLabel *expMaxFps_ = nullptr, *expRange_ = nullptr;
    double expMin_ = 32, expMax_ = 1e6;
    QLabel* roiSize_ = nullptr;
    QLabel* roiOffset_ = nullptr;
    QComboBox* roiPreset_ = nullptr;
    QSpinBox* roiW_ = nullptr;       ///< the ROI as numbers: any size and place, besides the list's
    QSpinBox* roiH_ = nullptr;
    QSpinBox* roiX_ = nullptr;
    QSpinBox* roiY_ = nullptr;
    QPushButton* autoExpose_ = nullptr;     ///< the exposure for the usual level, found by itself
    QPushButton* centreTarget_ = nullptr;   ///< the target to the middle of the frame
    QPushButton* holdTarget_ = nullptr;     ///< ... and kept there from then on
    QLabel* tHold_ = nullptr;               ///< how the hold is doing
    Seeing* seeing_ = nullptr;
    QElapsedTimer seeingClock_;
    SeeingGraph* seeingGraph_ = nullptr;
    QLabel* tSeeing_ = nullptr;             ///< where the air stands now
    QPushButton* gate_ = nullptr;           ///< record when it is steady
    QSpinBox* gateLevel_ = nullptr;
    QPushButton* roiCentreBtn_ = nullptr;
    QPushButton* roiMax_ = nullptr;
    QWidget* bitsBox_ = nullptr;
    QButtonGroup* bits_ = nullptr;
    QCheckBox* highSpeed_ = nullptr;
    QCheckBox* profiles_ = nullptr;         ///< keep settings per target and filter
    QString profileTarget_, profileFilter_; ///< the target and filter the camera's settings are for now
    bool profileKnown_ = false;             ///< ... once a camera is there and they were looked at
    QComboBox* readout_ = nullptr;
    std::map<std::string, QDoubleSpinBox*> controlBoxes_;   ///< every control's box (on the Cameras page)
    QComboBox* limit_ = nullptr;
    QWidget* limitOther_ = nullptr;  ///< a length or a count the list hasn't: shown for its "Other…" line
    QSpinBox* limitValue_ = nullptr;
    QComboBox* limitUnit_ = nullptr;
    Automation* automation_ = nullptr;
    QFrame* autoBar_ = nullptr;      ///< under the header while something runs by itself: what, and Stop
    QLabel* autoText_ = nullptr;
    QPushButton* folder_ = nullptr;
    QLabel* nextFile_ = nullptr;
    QPushButton* record_ = nullptr;

    // capture right
    QLabel *tCentre_ = nullptr, *tMargin_ = nullptr, *tDisc_ = nullptr, *tDisp_ = nullptr;
    QLabel* tAuto_ = nullptr;

    // preview page
    QWidget *toolbar_ = nullptr, *strip_ = nullptr, *previewHolder_ = nullptr;
    QVBoxLayout* binoHolder_ = nullptr;   ///< the margins around Binocular mode's picture
    QButtonGroup* zoom_ = nullptr;
    QButtonGroup* stretch_ = nullptr;
    QComboBox* displayRate_ = nullptr;
    QCheckBox* targetBox_ = nullptr;
    QString targetBoxText_;   // the label over the box, as last drawn
    QLabel* recBadge_ = nullptr;
    QLabel* remoteBadge_ = nullptr;
    preview::HistogramWidget* histogram_ = nullptr;
    QLabel* histInfo_ = nullptr;
    QLabel *sSharp_ = nullptr, *sDisp_ = nullptr, *sFrame_ = nullptr;

    // footer
    QWidget* footer_ = nullptr;
    QLabel* fRemote_ = nullptr;
    QLabel *fState_ = nullptr, *fFps_ = nullptr, *fDropped_ = nullptr, *fRing_ = nullptr, *fDisk_ = nullptr, *fFrames_ = nullptr;
    QLabel* fMessage_ = nullptr;
    QLabel* fDisplay_ = nullptr;
    QTimer statsTimer_, messageTimer_;
};

}  // namespace slopcap::app
