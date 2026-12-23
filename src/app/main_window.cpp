#include "app/main_window.hpp"

#include "app/automation.hpp"
#include "app/sky.hpp"
#include "analysis/sidecar.hpp"

#include "analysis/identify.hpp"
#include "app/adc_panel.hpp"
#include "app/align_panel.hpp"
#include "app/mosaic_panel.hpp"
#include "app/binocular_panel.hpp"
#include "app/cameras_page.hpp"
#include "app/collimation_panel.hpp"
#include "app/device_panes.hpp"
#include "app/device_rail.hpp"
#include "app/filter_wheel_pane.hpp"
#include "app/focus_controller.hpp"
#include "app/focus_views.hpp"
#include "app/full_view_bar.hpp"
#include "app/live_inset.hpp"
#include "app/mount_pane.hpp"
#include "app/mount_section.hpp"
#include "app/raw_histogram.hpp"
#include "app/seeing.hpp"
#include "app/sequence_panel.hpp"
#include "app/session_page.hpp"
#include "app/sky_page.hpp"
#include "app/framing_page.hpp"
#include "app/sky_view.hpp"
#include "app/guiding_pane.hpp"
#include "app/plate_solve_pane.hpp"
#include "app/guider.hpp"
#include "app/guider_panel.hpp"
#include "analysis/events.hpp"
#include "app/temperature_graph.hpp"
#include "app/theme.hpp"
#include "app/tips_window.hpp"
#include "app/tonight_page.hpp"
#include "camera/open_camera.hpp"
#include "devices/filter_wheel.hpp"
#include "net/discovery.hpp"
#include "net/frame_codec.hpp"
#include "net/remote_client.hpp"
#include "net/remote_server.hpp"
#include "preview/histogram_widget.hpp"
#include "preview/preview_widget.hpp"
#include "util/memory_info.hpp"

#include <QButtonGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QCursor>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTextStream>
#include <QVBoxLayout>

#include <cmath>
#include <limits>
#include <cstdio>
#include <format>
#include <utility>

namespace slopcap::app {

namespace {

const char* landmarkShort(GainLandmark::Kind k) {
    switch (k) {
        case GainLandmark::Kind::Unity: return "Unity";
        case GainLandmark::Kind::LowestReadNoise: return "Low noise";
        case GainLandmark::Kind::HighestDynamicRange: return "Max DR";
        case GainLandmark::Kind::HcgSwitch: return "HCG";
        case GainLandmark::Kind::Preset: return "Preset";
        case GainLandmark::Kind::VendorDefault: return "Default";
    }
    return "";
}

QString sanitize(const QString& s) {
    QString out;
    for (QChar c : s) out += (c.isLetterOrNumber() || c == '-') ? c : QChar('_');
    return out;
}

/// WinJUPOS time stamp: YYYY-MM-DD-HHMM_T, T = tenths of a minute.
QString winjupos(const QDateTime& utc) { return utc.toString("yyyy-MM-dd-HHmm") + "_" + QString::number(utc.time().second() / 6); }

constexpr int kLimitOther = std::numeric_limits<int>::min();   ///< the limit list's "Other…" line

QString thousands(double v) { return QLocale(QLocale::English).toString(static_cast<qlonglong>(std::lround(v))); }

QString formatExposure(double us) {
    if (us < 1000) return QString("%1 ms").arg(us / 1000.0, 0, 'f', 3);
    if (us < 1e6) return QString("%1 ms").arg(us / 1000.0, 0, 'f', us < 1e4 ? 3 : 1);
    return QString("%1 s").arg(us / 1e6, 0, 'f', 2);
}

/// The exposure sliders' 0..1000 position <-> microseconds, log scale between the camera's limits.
double sliderToExposure(int pos, double lo, double hi) { return std::round(lo * std::pow(hi / lo, pos / 1000.0)); }
int exposureToSlider(double us, double lo, double hi) { return static_cast<int>(std::lround(1000 * std::log(std::max(us, lo) / lo) / std::log(hi / lo))); }

QString badgeStyle(const QColor& border, const QColor& text) {
    return QString("background: rgba(13,15,18,210); border: 1px solid %1; border-radius: 4px; color: %2; padding: 3px 8px; "
                   "font-family: '%3'; font-size: 12px; font-weight: 600;")
        .arg(border.name(), text.name(), theme::monoFont().family());
}

/// `path`, or with -2, -3, ... before the extension when that file exists already: two recordings started within the
/// same tenth of a minute, of the same target, would otherwise get the same name. `mine` is the caller's own file.
QString unusedPath(const QString& path, const QString& mine = {}) {
    const QFileInfo fi(path);
    QString p = path;
    for (int n = 2; p != mine && QFileInfo::exists(p); ++n) p = fi.path() + "/" + fi.completeBaseName() + QString("-%1.").arg(n) + fi.suffix();
    return p;
}

QString mmss(double seconds) {
    const int s = static_cast<int>(seconds);
    return QString("%1:%2").arg(s / 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0'));
}

QWidget* scrolled(QWidget* w) {
    auto* sa = new QScrollArea;
    sa->setWidget(w);
    sa->setWidgetResizable(true);
    sa->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sa->setFrameShape(QFrame::NoFrame);
    return sa;
}

/// One of the rail's pages: panel-coloured, with the window to the right of the rail. Scrolled, unless its content
/// scrolls its own parts.
QWidget* page(QWidget* content, bool scroll = true) {
    auto* f = new QFrame;
    f->setProperty("role", "panel");
    auto* l = new QVBoxLayout(f);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(scroll ? scrolled(content) : content);
    return f;
}

/// A side-column page: panel-coloured, fixed width range as in the design. Scrolled, unless the content scrolls
/// its own part (a button that must stay in view).
QWidget* sideColumn(QWidget* content, int minW, int maxW, bool scroll = true) {
    auto* f = new QFrame;
    f->setProperty("role", "panel");
    auto* l = new QVBoxLayout(f);
    l->setContentsMargins(0, 0, 0, 0);
    l->addWidget(scroll ? scrolled(content) : content);
    f->setMinimumWidth(minW);
    f->setMaximumWidth(maxW);
    return f;
}

QPixmap logo(double dpr) {
    QPixmap pm(static_cast<int>(22 * dpr), static_cast<int>(22 * dpr));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(theme::kAccent, 1.8));
    p.translate(11, 11);
    p.scale(22.0 / 24, 22.0 / 24);
    p.drawEllipse(QPointF(0, 0), 5, 5);
    p.rotate(-20);
    p.drawEllipse(QPointF(0, 0), 10.5, 3.2);
    return pm;
}

/// A camera control kept from one run to the next. Not the cooler's: it is turned on, and to a temperature, only by
/// whoever is at the camera now. (Kept like the rest, a cooled camera was sent to whatever its target box first showed,
/// its lowest, every time it was connected.)
bool rememberedControl(const std::string& name) { return name != "TargetTemp" && name != "CoolerOn"; }

const QStringList kFilters = {"", "L", "R", "G", "B", "IR", "CH4", "UV"};   ///< the Filter box without a wheel

/// The disk a recording folder is on, before the folder is made (it is, at the first recording): the nearest of its
/// parents that is there. (Not the home folder's disk: that may be another, and nearly full.)
QStorageInfo diskOf(const QString& folder) {
    if (folder.isEmpty()) return QStorageInfo(QDir::homePath());
    QString at = QFileInfo(folder).absoluteFilePath();
    while (!QFileInfo::exists(at)) {
        const QString up = QFileInfo(at).absolutePath();
        if (up == at) return QStorageInfo(QDir::homePath());
        at = up;
    }
    return QStorageInfo(at);
}

}  // namespace

// ================================================================ construction

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle("SlopCap");
    focus_ = new FocusController(this);
    mount_ = new devices::Mount(focus_->indi(), this);   // same INDI server as the focuser
    wheel_ = new devices::FilterWheel(this);
    automation_ = new Automation(*this, this);   // (asked nothing until the window is built)
    seeing_ = new Seeing(this);
    seeingClock_.start();
    logDevices();
    preview_ = new preview::PreviewWidget;
    collim_ = new CollimationPanel(preview_, this);
    adc_ = new AdcPanel(preview_, this);
    bino_ = new BinocularPanel(this);
    connect(bino_, &BinocularPanel::message, this, &MainWindow::message);
    connect(collim_, &CollimationPanel::howRequested, this, [this] { showTips("collimate"); });
    connect(adc_, &AdcPanel::howRequested, this, [this] { showTips("adc"); });
    connect(bino_, &BinocularPanel::howRequested, this, [this] { showTips("binocular"); });
    buildRail();   // (before the columns: the Capture tab's mount panel sends to the Mount pane)

    auto* root = new QWidget;
    root->setObjectName("ground");
    auto* v = new QVBoxLayout(root);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    header_ = buildHeader();
    // the pages that follow the Target box (made with the rail, before the header was there)
    connect(target_, &QComboBox::currentTextChanged, skyPage_, [this](const QString& t) { skyPage_->setTarget(t); });
    connect(target_, &QComboBox::currentTextChanged, framingPage_, [this](const QString& t) { framingPage_->chooseTarget(t.trimmed()); });
    v->addWidget(header_);
    v->addWidget(buildAutomationBar());

    // the rail, then three columns, separated by 1 px lines (the body's background shows through the spacing)
    auto* body = new QFrame;
    body->setStyleSheet(QString("QFrame#body { background: %1; }").arg(theme::kLine.name()));
    body->setObjectName("body");
    auto* h = new QHBoxLayout(body);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(1);
    left_ = new QStackedWidget;
    centre_ = new QStackedWidget;
    right_ = new QStackedWidget;
    sweepPanel_ = new SweepPanel(*focus_);
    chartPanel_ = new FocusChartPanel(*focus_);
    resultsPanel_ = new FocusResultsPanel(*focus_);
    left_->addWidget(sideColumn(buildCaptureLeft(), 280, 320));   // Capture
    left_->addWidget(sideColumn(buildFocusLeft(), 260, 300, false));   // Focus (Run sweep stays in view)
    left_->addWidget(sideColumn(collim_->left(), 260, 300));      // Collimate
    left_->addWidget(sideColumn(adc_->left(), 260, 300));         // ADC
    left_->addWidget(sideColumn(bino_->left(), 260, 300));        // Binocular
    sequence_ = new SequencePanel(*this, this);                   // (it asks the window's status: after the Capture column is there)
    align_ = new AlignPanel(*this, this);
    mosaic_ = new MosaicPanel(*this, this);
    left_->addWidget(sideColumn(align_->left(), 280, 320));       // Align
    left_->addWidget(sideColumn(sequence_->left(), 300, 340));    // Sequence
    left_->addWidget(sideColumn(mosaic_->left(), 280, 320));      // Mosaic
    centre_->addWidget(buildPreviewPage());
    centre_->addWidget(chartPanel_);
    {   // Binocular: the stacked picture where the live preview is, with the same margins
        auto* page = new QWidget;
        page->setObjectName("ground");
        page->setAttribute(Qt::WA_StyledBackground);
        binoHolder_ = new QVBoxLayout(page);
        binoHolder_->setContentsMargins(20, 20, 20, 20);
        binoHolder_->addWidget(bino_->view());
        connect(bino_->view(), &StackedView::fullViewRequested, this, [this] { setFullView(!fullView_); });
        centre_->addWidget(page);
    }
    // the focuser on every tab (Capture has it in its own column, Focus on the left): one focuser, the same controls
    right_->addWidget(sideColumn(buildCaptureRight(), 280, 320));
    right_->addWidget(sideColumn(resultsPanel_, 280, 330));
    right_->addWidget(sideColumn(withFocuser(collim_->right()), 280, 320));
    right_->addWidget(sideColumn(withFocuser(adc_->right()), 280, 320));
    right_->addWidget(sideColumn(bino_->right(), 280, 320));
    right_->addWidget(sideColumn(align_->right(), 280, 320));     // Align
    right_->addWidget(sideColumn(withFocuser(sequence_->right()), 280, 320));
    right_->addWidget(sideColumn(mosaic_->right(), 280, 320));
    for (auto* s : {left_, right_}) s->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    h->addWidget(rail_);
    h->addWidget(rail_->panes(), 1);
    h->addWidget(left_);
    h->addWidget(centre_, 1);
    h->addWidget(right_);
    v->addWidget(body, 1);
    footer_ = buildFooter();
    v->addWidget(footer_);
    setCentralWidget(root);
    connect(automation_, &Automation::changed, this, &MainWindow::showAutomation);
    connect(automation_, &Automation::changed, this, &MainWindow::showGate);
    connect(automation_, &Automation::holdChanged, this, &MainWindow::showHold);
    connect(automation_, &Automation::followChanged, this, [this] { mountSection_->setFollowing(automation_->following()); });

    // full view: the preview over a whole screen, with a reduced control bar that hides while the mouse rests
    fullBar_ = new FullViewBar(preview_);
    connect(fullBar_->gain, &QSlider::valueChanged, this, [this](int g) { setControl("Gain", g); });
    connect(fullBar_->exposure, &QSlider::valueChanged, this, [this](int pos) { setControl("Exposure", sliderToExposure(pos, expMin_, expMax_)); });
    connect(fullBar_->stretch, &QButtonGroup::idClicked, this, [this](int id) { stretch_->button(id)->click(); });
    connect(fullBar_->record, &QPushButton::clicked, this, &MainWindow::toggleRecording);
    connect(fullBar_->exit, &QPushButton::clicked, this, [this] { setFullView(false); });
    fullIdle_.setSingleShot(true);
    connect(&fullIdle_, &QTimer::timeout, this, [this] {
        if (!fullView_) return;
        if (fullBar_->underMouse()) {
            fullIdle_.start(3000);
            return;
        }
        fullBar_->hide();
        preview_->setCursor(Qt::BlankCursor);
    });
    escape_ = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    escape_->setEnabled(false);
    connect(escape_, &QShortcut::activated, this, [this] { setFullView(false); });
    auto* f11 = new QShortcut(QKeySequence(Qt::Key_F11), this);
    connect(f11, &QShortcut::activated, this, [this] { setFullView(!fullView_); });
#ifdef Q_OS_MACOS
    // F11 is Show Desktop on a Mac; the platform's full-screen key is Ctrl+Cmd+F.
    auto* macFull = new QShortcut(QKeySequence::FullScreen, this);
    connect(macFull, &QShortcut::activated, this, [this] { setFullView(!fullView_); });
#endif
    preview_->installEventFilter(this);
    // the focus sweep over a corner of the preview (made after the preview's own layers, so it's on top of them)
    curveInset_ = new FocusCurveInset(*focus_, preview_);
    curveInset_->hide();
    connect(curveInset_, &FocusCurveInset::openFocusMode, this, [this] { setMode(Focus); });
    connect(curveInset_, &FocusCurveInset::dismissed, this, [this] {
        curveDismissed_ = true;
        updateCurveInset();
    });

    // The side panels change with the frames, but only together with a shown frame: Qt composites the whole window
    // (raster widgets copied into a texture, the GPU view, a present) once for everything that changed in one pass of
    // the event loop, and a screen-capturing session or remote viewer pays again for every composite. So everything
    // below is done in the pass that schedules a frame's paint.
    //
    // The histogram strip, 10 times a second. The last frame's numbers wait for a timer that only runs out once frames
    // stop, so none stay stale.
    stripTimer_.setSingleShot(true);
    connect(&stripTimer_, &QTimer::timeout, this, &MainWindow::updateStrip);
    connect(preview_, &preview::PreviewWidget::frameShown, this, [this](const std::array<uint32_t, 256>& hist, const preview::Levels& lv, const FrameInfo&) {
        stripHist_ = hist;
        stripLevels_ = lv;
        if (!stripClock_.isValid() || stripClock_.elapsed() >= 100 - kFrameSlackMs) updateStrip();
        else stripTimer_.start(250);
    });
    connect(preview_, &preview::PreviewWidget::rawFrame, this, [this](const LatestFrame::Frame& f) {
        if (!cam_) return;
        if (!measures_.empty()) takeMeasures(f);
        const bool shown = preview_->rawFrameShown();
        auto due = [shown](QElapsedTimer& clock, int ms) {   // on a shown frame, `ms` after the last time
            if (!shown || (clock.isValid() && clock.elapsed() < ms - kFrameSlackMs)) return false;
            clock.start();
            return true;
        };
        // The live focus score for every frame where it's watched (the Focus tab, a sweep), else 15 a second for the
        // readouts and the target box: on a planet it takes ~1.6 ms per 1024x768 frame on a small PC, at up to 125
        // frames a second.
        if (mode_ == Focus || focus_->sweeping() || due(focusClock_, 1000 / 15)) focus_->onFrame(f, cam_->info().bayer);
        if (shown && targetInfoDirty_) updateTargetInfo();
        // the Focus tab's camera inset, at the display rate (the preview is hidden there, so its frames aren't shown)
        const int insetFps = preview_->displayLimit() > 0 ? preview_->displayLimit() : 60;
        if (mode_ == Focus && (!insetClock_.isValid() || insetClock_.elapsed() >= 1000 / insetFps - kFrameSlackMs)) {
            insetClock_.start();
            liveInset_->showFrame(f, cam_->info().bayer, preview_->levels(), focus_->live().last);
        }
        if (mode_ == Collimate && shown) collim_->onFrame(f, cam_->info().bayer);
        if (mode_ == Adc && shown) adc_->onFrame(f, cam_->info().bayer);
        // the readout histogram: 10 times a second, while the Capture sidebar shows it
        if (mode_ == Capture && due(rawHistClock_, 100))
            rawHist_->setData(preview::rawHistogram(f.pixels, f.info.roi.width, f.info.roi.height, f.info.bitDepth,
                                                    cam_->info().bayer, cam_->info().adcBits));
        // the automatic target: once a second, and not while recording (the file keeps the name it started with)
        if (isAutoTarget() && !recording_ && due(identifyClock_, 1000)) runAutoTarget(f);
    });
    connect(preview_, &preview::PreviewWidget::centreRequested, this, &MainWindow::centreRoiOn);
    // during a sweep the score comes with every frame: its readouts and target box wait for the next shown one
    connect(focus_, &FocusController::liveUpdated, this, [this] {
        if (!session_ || preview_->rawFrameShown()) updateTargetInfo();
        else targetInfoDirty_ = true;
    });
    connect(focus_, &FocusController::sweepUpdated, this, &MainWindow::updateFocusMode);
    connect(focus_, &FocusController::sweepStateChanged, this, [this](bool running) {
        if (running) curveDismissed_ = false;   // a new sweep: its curves show over the preview again
        updateFocusMode();
        // to the Focus tab, unless it was run from the Capture tab: there it stays, the curves over the preview
        if (running && !sweepFromCapture_) setMode(Focus);
        if (!running) sweepFromCapture_ = false;
        if (!running && sweepReturn_) setMode(*sweepReturn_);
    });
    connect(focus_, &FocusController::focuserChanged, this, [this] {
        updateFocusMode();
        if (pendingSweep_ && focus_->focuser().ready()) {
            pendingSweep_ = false;
            const int at = focus_->focuser().position(), range = pendingRange_ ? pendingRange_ : 350;
            SweepSettings s;
            s.from = std::max(0, at - range), s.to = at + range, s.step = pendingStep_ ? pendingStep_ : 50;
            s.frames = pendingFrames_ ? pendingFrames_ : cam_ && cam_->info().stills ? 1 : 60;
            QTimer::singleShot(500, this, [this, s] { focus_->startSweep(s); });
        }
    });
    connect(sweepPanel_, &SweepPanel::displayChanged, this, &MainWindow::updateFocusMode);
    connect(resultsPanel_, &FocusResultsPanel::targetChanged, this, &MainWindow::updateFocusMode);
    connect(resultsPanel_, &FocusResultsPanel::metricPicked, this, [this](analysis::Metric m) {
        focus_->setLiveMetric(m);
        updateFocusMode();
    });
    connect(&statsTimer_, &QTimer::timeout, this, [this] {
        updateStats();
        syncFullBar();
        if (server_ && ++statusTick_ % 2 == 0) server_->sendStatus(remoteStatus());   // twice a second
    });
    statsTimer_.start(250);
    messageTimer_.setSingleShot(true);
    connect(&messageTimer_, &QTimer::timeout, this, [this] { fMessage_->clear(); });
    auto* rec = new QShortcut(QKeySequence("Ctrl+R"), this);
    connect(rec, &QShortcut::activated, this, &MainWindow::toggleRecording);

    // settings
    QSettings st;
    resize(1440, 900);
    if (st.contains("window/geometry")) restoreGeometry(st.value("window/geometry").toByteArray());
    outDir_ = st.value("record/dir", QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + "/SlopCap").toString();
    target_->setCurrentText(st.value("record/target", "Auto").toString());
    filter_->setCurrentText(st.value("record/filter", "").toString());
    setLimit(st.value("record/limit", 0).toInt());
    if (const int i = displayRate_->findData(st.value("preview/displayFps", preview::PreviewWidget::kDefaultDisplayLimit).toInt()); i >= 0) {
        const QSignalBlocker block(displayRate_);
        displayRate_->setCurrentIndex(i);
    }
    preview_->setDisplayLimit(displayRate_->currentData().toInt());
    mountSection_->setPulseMs(st.value("mount/pulseMs", 300).toInt());
    camSpec_ = st.value("camera/last").toString();
    // in the Cameras page's boxes: the cameras of last time, a Connect away
    camerasPage_->first()->choose(camSpec_);
    camerasPage_->second()->choose(st.value("binocular/second").toString());
    Settings s;
    s.focuserSpec = st.value("focuser/spec", s.focuserSpec).toString();
    s.indiServer = st.value("focuser/server", s.indiServer).toString();
    s.focuserAutoConnect = st.value("focuser/autoConnect", false).toBool();
    s.backlash = st.value("focuser/backlash", s.backlash).toInt();
    s.approachOutward = st.value("focuser/outward", true).toBool();
    s.focalRatio = st.value("optics/focalRatio", 0.0).toDouble();
    s.micronsPerStep = st.value("optics/micronsPerStep", 0.0).toDouble();
    s.focalLengthMm = st.value("optics/focalLengthMm", 0.0).toDouble();
    if (st.contains("site/latitude") && st.contains("site/longitude"))
        s.latitude = st.value("site/latitude").toDouble(), s.longitude = st.value("site/longitude").toDouble();
    const int saved = st.beginReadArray("sites");
    for (int i = 0; i < saved; ++i) {
        st.setArrayIndex(i);
        s.sites.append({st.value("name").toString(), st.value("latitude").toDouble(), st.value("longitude").toDouble()});
    }
    st.endArray();
    s.mountSpec = st.value("mount/spec").toString();
    s.mountAutoConnect = st.value("mount/autoConnect", false).toBool();
    applySettings(s);
    connect(wheel_, &devices::FilterWheel::readyChanged, this, &MainWindow::followWheel);
    connect(wheel_, &devices::FilterWheel::namesChanged, this, &MainWindow::followWheel);
    connect(wheel_, &devices::FilterWheel::positionChanged, this, &MainWindow::followWheel);
    if (st.value("wheel/autoConnect", false).toBool()) {
        const QString spec = st.value("wheel/spec", "efw").toString();
        QTimer::singleShot(0, this, [this, spec] { wheel_->open(spec); });
    }
    focus_->setOutputDir(outDir_);
    sessionPage_->setFolder(outDir_);
    if (s.focuserAutoConnect) focus_->connectChosen();
    populateCameraUi();
    updateAutoTarget();
    setMode(Capture);
}

MainWindow::~MainWindow() {
    stopSession();
    cam_.reset();
    delete server_;   // before remoteTap_ goes: its encoder thread reads it
    server_ = nullptr;
    delete remote_;
    remote_ = nullptr;
}

void MainWindow::applySettings(const Settings& s) {
    // Connect at start connects when it is asked for, and again when the mount it means changes: not with every other
    // setting, now that each counts as it is made (a mount disconnected by hand stays so while the backlash is set)
    const bool connectMount = s.mountAutoConnect && (!settings_.mountAutoConnect || s.mountSpec != settings_.mountSpec ||
                                                  s.latitude != settings_.latitude || s.longitude != settings_.longitude);
    settings_ = s;
    if (mountSection_) showBodies();   // (how high each stands is the site's to say)
    updatePlanning();
    qInfo().noquote() << "settings: INDI" << s.indiServer << (s.focuserAutoConnect ? "(connect at start)" : "") << "· backlash" << s.backlash
                      << (s.approachOutward ? "outward" : "inward") << "· f/" << s.focalRatio << "·" << s.micronsPerStep << "um/step ·"
                      << s.focalLengthMm << "mm · site" << (s.latitude ? QString("%1, %2").arg(*s.latitude).arg(*s.longitude) : QString("unset"))
                      << "· mount" << (s.mountSpec.isEmpty() ? QString("INDI") : s.mountSpec) << (s.mountAutoConnect ? "(connect at start)" : "")
                      << "· folder" << outDir_;
    std::optional<mounts::Site> site;
    if (s.latitude && s.longitude) site = mounts::Site{*s.latitude, *s.longitude};
    // (closes a built-in mount whose spec or site changed: one that was connected is connected again, with the new
    // site, so that switching between saved sites doesn't leave the mount let go of)
    const bool wasOpen = mount_->builtIn() && s.mountSpec == settings_.mountSpec;
    mount_->setSpec(s.mountSpec, site);
    if (connectMount || (wasOpen && !mount_->builtIn())) mount_->openBuiltIn();
    focus_->focuser().setBacklash(s.backlash);
    focus_->focuser().setApproachOutward(s.approachOutward);
    focus_->setOptics(s.focalRatio, s.micronsPerStep);
    // which focuser (not changed under one that is connected), and the INDI server: another one named is connected to
    // at once if the last one was (the focuser's, or the mount's)
    const bool another = s.indiServer != focus_->server();
    focus_->setServer(s.indiServer);
    if (!focus_->linked()) focus_->setSpec(s.focuserSpec);
    if (another && focus_->indi().isConnected()) {
        focus_->indi().disconnectFromServer();
        focus_->connectServer();
    }
    emit focus_->focuserChanged();
    updateFocusMode();
    showSettings();
}

void MainWindow::showSettings() {
    focuserPane_->setFrom(settings_);
    mountPane_->setFrom(settings_);
    optionsPane_->setFrom(settings_);
}

void MainWindow::changeSettings(const Settings& s) {
    if (s == settings_) return;
    applySettings(s);
    saveSettings();
}

// ================================================================ the rail and its panes

void MainWindow::buildRail() {
    rail_ = new DeviceRail;
    focuserPane_ = new FocuserPane(*focus_);
    mountPane_ = new MountPane(*mount_, *focus_);
    wheelPane_ = new FilterWheelPane(*wheel_);
    optionsPane_ = new OptionsPane;
    buildCamerasPage();
    // The one menu, in the order of a night. A pane is a page with the window to the right of the rail to itself (the
    // tab's columns give way to it); a tab is one of the window's own screens, the live picture between two columns.
    modes_ = new QButtonGroup(this);
    auto tab = [this](Mode m, const QString& title, const QString& tip) {
        auto* b = rail_->addTab(title);
        b->setToolTip(tip);
        modes_->addButton(b, m);
        return b;
    };
    tonightPage_ = new TonightPage;
    rail_->addGroup("Plan");
    rail_->addPane("tonight", "Tonight", page(tonightPage_), false);
    rail_->entry("tonight")->setToolTip("What is up tonight from your site, when each target is best, and how long a recording may be");
    skyPage_ = new SkyPage;
    rail_->addPane("sky", "Sky", page(skyPage_, false), false);   // (the chart has the page)
    rail_->entry("sky")->setToolTip("The whole sky over your site: find a target, see where the mount points, send it somewhere");
    framingPage_ = new FramingPage;
    rail_->addPane("framing", "Framing", page(framingPage_, false), false);
    rail_->entry("framing")->setToolTip("A real picture of the target with the camera's frame on it: place the target, then send the mount there");
    rail_->addGroup("Equipment");
    rail_->addPane("cameras", "Cameras", page(camerasPage_, false));   // (it scrolls by itself)
    rail_->addPane("wheel", "Filter wheel", page(wheelPane_));
    rail_->addPane("focuser", "Focuser", page(focuserPane_));
    rail_->addPane("mount", "Mount", page(mountPane_, false));   // (its settings and its log scroll, each in its column)
    guidingPane_ = new GuidingPane;
    rail_->addPane("guiding", "Guiding", page(guidingPane_));
    rail_->entry("guiding")->setToolTip("PHD2, the guiding program: watched and steered from here (in PHD2: Tools > Enable Server)");
    plateSolvePane_ = new PlateSolvePane(
        *mount_,
        {[this]() -> LatestFrame* { return session_ ? &solveTap_ : nullptr; },
         [this]() -> const CameraInfo* { return cam_ ? &cam_->info() : nullptr; }, [this] { return settings_.focalLengthMm; }},
        {[this]() -> LatestFrame* { return bino_->secondSolveTap(); }, [this]() -> const CameraInfo* { return bino_->secondInfo(); },
         [] { return 0.0; }});
    rail_->addPane("platesolve", "Plate solve", page(plateSolvePane_), false);
    rail_->entry("platesolve")->setToolTip("Where a camera points, from the stars in its picture; and the mount synced there");
    connect(plateSolvePane_, &PlateSolvePane::message, this, &MainWindow::message);
    guider_ = new Guider(*mount_,
                         {[this]() -> LatestFrame* { return bino_->secondGuideTap(); },
                          [this]() -> const CameraInfo* { return bino_->secondInfo(); },
                          [this] { return solvedScale(PlateSolvePane::Second, bino_->secondInfo()); }},
                         this);
    guidingPane_->setOwnGuider(new GuiderPanel(*guider_), [this] { return guider_->state() != Guider::State::Idle; });
    connect(guider_, &Guider::message, this, &MainWindow::message);
    connect(guider_, &Guider::changed, this, &MainWindow::updateRail);
    rail_->entry("guiding")->setToolTip("Guiding: by PHD2 (watched and steered from here; in PHD2, Tools > Enable Server), or by SlopCap "
                                        "with the second camera");
    rail_->addGroup("Set up");
    tab(Collimate, "Collimate", "Line up the telescope's mirrors on a defocused star");
    tab(Adc, "ADC", "Atmospheric dispersion corrector: line up the planet's red and blue images");
    tab(Focus, "Focus", "A focus sweep, colour by colour, and the best focus from its curves");
    tab(Align, "Align", "Drift alignment: how far the mount's polar axis is off, from how the target drifts");
    rail_->addGroup("Image");
    tab(Capture, "Capture", "The live picture, the camera's settings and recording");
    tab(Binocular, "Live stack", "A live stack of the camera's frames, and one picture from two cameras on two telescopes side by side");
    tab(Sequence, "Sequence", "A recording per filter, and the whole list round after round: timed colour sets, a time-lapse");
    tab(Mosaic, "Mosaic", "The Moon or the Sun in tiles: the mount to each, a recording of each, for stitching together");
    sessionPage_ = new SessionPage;
    rail_->addGroup("Review");
    rail_->addPane("session", "Session", page(sessionPage_, false), false);   // (its list scrolls by itself)
    rail_->entry("session")->setToolTip("What has been recorded: each recording's frames, rate, dropped frames and notes");
    connect(this, &MainWindow::recordingEnded, sessionPage_, &SessionPage::refresh);
    rail_->addStretch();
    rail_->addPane("options", "Options", page(optionsPane_), false);
    rail_->entry("cameras")->setToolTip("The camera the Capture tab runs, and the second one the Live stack tab can add (the dot: the first)");
    rail_->entry("options")->setToolTip("The optics and the site");
    // (a tab picked while one of the rail's pages shows: back to the tabs, at that one)
    connect(modes_, &QButtonGroup::idClicked, this, [this](int id) {
        // the rail shows the choice at once (the clicked tab is lit already, a page's entry goes out), before the tab's
        // columns are laid out and drawn
        for (const QString& key : rail_->keys()) rail_->entry(key)->setChecked(false);
        rail_->repaint();
        showPane({});
        setMode(static_cast<Mode>(id));
    });
    // a page about to open: no tab lit beside its entry, painted at once with it
    connect(rail_, &DeviceRail::aboutToOpen, this, [this](const QString& key) {
        if (key.isEmpty()) return;
        modes_->setExclusive(false);
        for (auto* b : modes_->buttons()) b->setChecked(false);
        modes_->setExclusive(true);
    });

    connect(rail_, &DeviceRail::openChanged, this, [this](const QString& key) {
        updateColumns();
        // One thing shows at a time, so one thing is lit: the rail's entry while its page has the window, the tab
        // otherwise. (The group is exclusive, which won't let its last button go out: lifted for the moment.)
        modes_->setExclusive(false);
        for (auto* b : modes_->buttons()) b->setChecked(key.isEmpty() && modes_->id(b) == mode_);
        modes_->setExclusive(true);
        if (key == "cameras") {
            refreshCameraList();   // what is plugged in now
            camTimer_.start(1000);
        } else {
            camTimer_.stop();      // (its live facts are read while the page shows)
        }
        if (key == "mount") mountPane_->opened();   // its settings, as the mount has them now
        if (key == "focuser") focuserPane_->refreshList();   // what is plugged in now
        if (key == "wheel") wheelPane_->refreshList();
    });
    connect(&camTimer_, &QTimer::timeout, this, [this] {
        if (camerasPage_->isVisible()) updateCameraFacts();
    });
    // The temperatures' past: every few seconds while a camera is connected, the page open or not.
    connect(&tempTimer_, &QTimer::timeout, this, &MainWindow::sampleTemperatures);
    tempTimer_.start(5000);
    // A pane has no OK: what is changed in one counts at once, and is kept as the settings dialog's OK kept it
    connect(focuserPane_, &FocuserPane::edited, this, [this] {
        Settings s = settings_;
        focuserPane_->writeTo(s);
        changeSettings(s);
    });
    connect(mountPane_, &MountPane::edited, this, [this] {
        Settings s = settings_;
        mountPane_->writeTo(s);
        changeSettings(s);
    });
    connect(optionsPane_, &OptionsPane::edited, this, [this] {
        Settings s = settings_;
        optionsPane_->writeTo(s);
        changeSettings(s);
    });
    connect(wheelPane_, &FilterWheelPane::message, this, &MainWindow::message);
    // the planning page: a body made the target, the mount sent to one, and the way to where the site is set
    connect(tonightPage_, &TonightPage::siteRequested, this, [this] { showPane("options"); });
    connect(tonightPage_, &TonightPage::targetRequested, this, [this](const QString& body) {
        target_->setCurrentText(body);
        message(QString("The target is %1").arg(body));
    });
    connect(tonightPage_, &TonightPage::goToRequested, this, &MainWindow::goToBody);
    tonightPage_->setExtra([this](const analysis::BodyPlan& b, const analysis::NightPlan& n) { return tonightExtra(b, n); });
    // the Sky page: the same, and a star by its place
    connect(skyPage_, &SkyPage::siteRequested, this, [this] { showPane("options"); });
    connect(skyPage_, &SkyPage::targetRequested, this, [this](const QString& body) {
        target_->setCurrentText(body);
        message(QString("The target is %1").arg(body));
    });
    connect(skyPage_, &SkyPage::goToRequested, this, [this](const QString& name, double ra, double dec) {
        if (analysis::bodyFromName(name.toStdString())) return goToBody(name);   // (a body keeps its tracking rate, and is followed)
        automation_->goTo({{"ra", ra}, {"dec", dec}}, [this, name](const QJsonObject& r) {
            message(r["ok"].toBool() ? QString("The mount is at %1").arg(name) : "Go to: " + r["error"].toString());
        });
    });
    connect(skyPage_, &SkyPage::syncRequested, this, [this](const QString& name, double ra, double dec) {
        syncOn(name, analysis::bodyFromName(name.toStdString()) ? std::nullopt : std::optional<std::pair<double, double>>({ra, dec}));
    });
    connect(mount_, &devices::Mount::coordsChanged, skyPage_, [this](double ra, double dec) { skyPage_->setMountPointing(ra, dec); });
    // the Framing page: what it asks of the window, and its Go to
    {
        FramingPage::Context c;
        c.site = [this]() -> std::optional<std::pair<double, double>> {
            if (settings_.latitude && settings_.longitude) return std::make_pair(*settings_.latitude, *settings_.longitude);
            return std::nullopt;
        };
        c.field = [this](bool whole) -> std::optional<std::pair<double, double>> {
            if (!cam_ || settings_.focalLengthMm <= 0 || cam_->info().pixelUm <= 0) return std::nullopt;
            const Roi r = cam_->roi();
            const double scale = 206.265 * cam_->info().pixelUm * std::max(1, r.bin) / settings_.focalLengthMm;
            const double w = whole ? cam_->info().sensorWidth / std::max(1, r.bin) : r.width, h = whole ? cam_->info().sensorHeight / std::max(1, r.bin) : r.height;
            return std::make_pair(w * scale, h * scale);
        };
        c.cameraAngle = [this] { return automation_->cameraAngle(); };
        c.mountReady = [this] { return mount_->ready(); };
        c.mountPointing = [this]() -> std::optional<std::pair<double, double>> {
            if (!mount_->hasCoords()) return std::nullopt;
            return std::make_pair(mount_->ra(), mount_->dec());
        };
        c.mosaicPlan = [this](const QString& body, bool turned) {
            return automation_->mosaicPlan({{"body", body}, {"turned", turned ? "yes" : "no"}, {"overlap", QSettings().value("mosaic/overlap", 20).toInt() / 100.0}});
        };
        c.target = [this] { return target_->currentText(); };
        framingPage_->setContext(c);
    }
    connect(framingPage_, &FramingPage::siteRequested, this, [this] { showPane("options"); });
    connect(framingPage_, &FramingPage::goToRequested, this, [this](const QString& what, double ra, double dec, const QString& body) {
        if (body == "Sun" && (unattended_ || QMessageBox::question(this, "SlopCap", "Go to the Sun?\n\nOnly with a solar filter over the whole aperture, and the "
                                                                                       "finder covered or filtered too.") != QMessageBox::Yes))
            return;
        automation_->goTo({{"ra", ra}, {"dec", dec}}, [this, what, body](const QJsonObject& r) {
            if (!r["ok"].toBool()) return message("Go to: " + r["error"].toString());
            message(QString("The mount is at %1").arg(what));
            // a goto by place tracks at the sidereal rate: the Moon's and the Sun's own where the mount has them
            if (body == "Moon" || body == "Sun") automation_->track({{"arg", body == "Moon" ? "lunar" : "solar"}}, [](const QJsonObject&) {});
        });
    });
    connect(skyPage_->view(), &SkyView::objectPicked, framingPage_, [this](const QString& name, SkyView::Kind, double ra, double dec) {
        framingPage_->setSkyPick(name, ra, dec);
    });
    // the Guiding page: its dot, and what PHD2 says to the footer
    connect(guidingPane_, &GuidingPane::connectedChanged, this, &MainWindow::updateRail);
    connect(guidingPane_, &GuidingPane::message, this, &MainWindow::message);
    connect(mount_, &devices::Mount::readyChanged, this, &MainWindow::updatePlanning);
    connect(focus_, &FocusController::focuserChanged, this, &MainWindow::updateRail);
    connect(mount_, &devices::Mount::readyChanged, this, &MainWindow::updateRail);
    connect(wheel_, &devices::FilterWheel::readyChanged, this, &MainWindow::updateRail);
}

void MainWindow::buildCamerasPage() {
    // Two areas laid out alike (app/cameras_page.hpp). The first camera is this window's; the second is the
    // BinocularPanel's to open and stack, and is asked there.
    camerasPage_ = new CamerasPage;
    camReadings_ = std::make_shared<CameraReadings>();
    auto* one = camerasPage_->first();
    auto* two = camerasPage_->second();
    connect(one, &CameraArea::lookAgainClicked, this, &MainWindow::refreshCameraList);
    connect(two, &CameraArea::lookAgainClicked, this, &MainWindow::refreshCameraList);
    connect(one, &CameraArea::connectClicked, this, [this] {
        if (cam_ || remote_) {
            disconnectCamera();
            return;
        }
        const QString spec = camerasPage_->first()->chosen();
        if (spec.isEmpty()) {
            camError_ = "Pick a camera from the list first.";
            updateCameraPane();
        } else {
            connectCamera(spec);
        }
    });
    connect(one, &CameraArea::replayChosen, this, [this] {
        const auto f = QFileDialog::getOpenFileName(this, "Replay a SER recording as a camera", outDir_, "SER video (*.ser)");
        if (!f.isEmpty()) connectCamera("sim:" + f);
    });
    connect(two, &CameraArea::replayChosen, this, [this] {   // (over and over: a stack wants frames that keep coming)
        const auto f = QFileDialog::getOpenFileName(this, "Replay a SER recording as the second camera", outDir_, "SER video (*.ser)");
        if (!f.isEmpty()) bino_->connectSecond("sim-loop:" + f);
    });
    connect(two, &CameraArea::connectClicked, this, [this] {
        if (bino_->hasSecond()) {
            bino_->connectSecond({});
            return;
        }
        const QString spec = camerasPage_->second()->chosen();
        if (spec.isEmpty()) {
            camerasPage_->second()->setMessage("Pick a camera from the list first.");
        } else if (cam_ && !remote_ && sameCamera(spec, camSpec_)) {
            camerasPage_->second()->setMessage(QString("%1 is camera 1. The second camera is another one.").arg(spec));
        } else {
            bino_->connectSecond(spec);
        }
    });
    connect(bino_, &BinocularPanel::secondChanged, this, [this] {
        camerasPage_->second()->graph()->clear();   // (another camera, or none: not its temperatures)
        // its controls, once for each camera connected: not rebuilt under a box that is being typed into
        camerasPage_->second()->controls()->set(bino_->secondControls(), [this](const std::string& name) { return bino_->secondValue(name); });
        updateCameraPane();
    });
    // every control a camera has; the first camera's gain and exposure are also the Capture tab's sliders
    connect(one->controls(), &ControlsGrid::changed, this, [this](const std::string& name, double value) {
        setControl(name, value);
        syncControlWidgets(name, value);
    });
    connect(two->controls(), &ControlsGrid::changed, bino_, &BinocularPanel::setSecondControl);
}

void MainWindow::refreshCameraList() {
    camLines_ = slopcap::listCameras();
    updateCameraPane();
}

void MainWindow::updateCameraPane() {
    auto* one = camerasPage_->first();
    auto* two = camerasPage_->second();
    const bool have = static_cast<bool>(cam_);
    // Both boxes list every camera that is plugged in; the one the other area has can't be picked again.
    auto choices = [this](const QString& other, int otherNumber) {
        std::vector<CameraArea::Choice> out;
        for (const auto& line : camLines_) {
            const auto q = QString::fromStdString(line);
            const auto spec = q.section(' ', 0, 0, QString::SectionSkipEmpty);
            if (spec.startsWith("(")) out.push_back({QString(), q.simplified(), false});   // a maker with its SDK missing, say
            else if (sameCamera(spec, other)) out.push_back({spec, q.simplified() + QString(" · in use as camera %1").arg(otherNumber), false});
            else out.push_back({spec, q.simplified(), true});
        }
        return out;
    };
    one->setChoices(choices(bino_->secondSpec(), 2));
    two->setChoices(choices(have && !remote_ ? camSpec_ : QString(), 1));
    if (have && !remote_) one->choose(camSpec_);
    one->setConnected(have || remote_, remote_ ? QString("Disconnect from %1").arg(remote_->serverName()) : QString());
    one->setMessage(camError_);
    if (!have) {
        one->controls()->clear();
        controlBoxes_.clear();
        camControls_.clear();
        one->graph()->clear();
        const std::lock_guard lock(camReadings_->mutex);
        camReadings_->values.clear();
    }
    one->setSettingsNote(have ? "Every control this camera has: white balance, USB traffic, offset and the rest. Kept for this camera."
                              : "The camera's controls are here once it is connected.");
    if (bino_->hasSecond()) two->choose(bino_->secondSpec());
    two->setConnected(bino_->hasSecond());
    two->setMessage(bino_->secondError());
    two->setSettingsNote(bino_->hasSecond() ? "Its controls, kept for this camera. It is stacked with camera 1 on the Live stack tab, and never recorded."
                                            : "Optional: the camera on a binocular's other telescope, for the Live stack tab. Its controls are here once it is connected.");
    updateCameraFacts();
    updateRail();
}

void MainWindow::updateCameraFacts() {
    CameraNow now;
    if (!cam_) {
        now.state = remote_ ? QString("%1 has no camera connected").arg(remote_->serverName()) : QString("Not connected");
    } else {
        const bool recording = remote_ ? remote_->status()["recording"].toBool() : recording_;
        now.state = (remote_ ? "On " + remote_->serverName() + " · " : QString()) +
                    (recording ? "Recording" : session_ ? "Previewing" : "Connected · stopped");
        now.roi = cam_->roi();
        now.bitDepth = cam_->bitDepth();
        if (session_) {
            const auto s = session_->stats();
            if (s.seconds >= 1) now.fps = s.captureFps;
            const uint64_t dropped = s.cameraDropped + s.ringDropped;
            now.dropped = dropped ? QString("%1 (camera %2, disk %3)").arg(dropped).arg(s.cameraDropped).arg(s.ringDropped) : QString("0");
        }
        for (const auto& [name, box] : controlBoxes_) now.values[name] = box->value();
        // what it only reports (temperature, cooler): asked for now, shown at the next look
        readCamera(*cam_, session_.get(), camControls_, camReadings_);
        const std::lock_guard lock(camReadings_->mutex);
        for (const auto& [name, v] : camReadings_->values) now.values[name] = v;
    }
    camerasPage_->first()->setFacts(cameraFacts(cam_ ? &cam_->info() : nullptr, camControls_, now));
    camerasPage_->second()->setFacts(cameraFacts(bino_->secondInfo(), bino_->secondControls(), bino_->secondNow()));
}

void MainWindow::sampleTemperatures() {
    // What each camera said when it was last asked goes into its graph, and it is asked again: on its capture thread
    // (readCamera), which is the one that may talk to it while it streams. A camera that isn't streaming isn't asked.
    if (cam_ && session_) {
        std::map<std::string, double> values;
        {
            const std::lock_guard lock(camReadings_->mutex);
            values = camReadings_->values;
        }
        if (const auto t = cameraTemperature(cam_->info(), values)) camerasPage_->first()->graph()->add(*t, coolerPercent(camControls_, values));
        readCamera(*cam_, session_.get(), camControls_, camReadings_);
    }
    if (bino_->hasSecond()) {
        const auto now = bino_->secondNow();   // (asks it again, the same way)
        if (const auto t = cameraTemperature(*bino_->secondInfo(), now.values))
            camerasPage_->second()->graph()->add(*t, coolerPercent(bino_->secondControls(), now.values));
    }
}

void MainWindow::updateRail() {
    rail_->setConnected("cameras", static_cast<bool>(cam_));   // (the first camera: the second is an extra)
    rail_->setConnected("wheel", wheel_->ready());
    rail_->setConnected("focuser", focus_->focuser().ready());
    rail_->setConnected("mount", mount_->ready());
    if (guidingPane_) rail_->setConnected("guiding", guidingPane_->connected());
}

void MainWindow::updateColumns() {
    // An open pane is a page of its own: it has everything to the right of the rail, and the tab's three columns are
    // back when it closes. In full view the picture has everything.
    // What goes is hidden before what comes is shown: showing lays the window out at once, and with a pane and the
    // columns both in it for that moment the window would be made wide enough for both, and stay so.
    const bool pane = !rail_->open().isEmpty(), tab = !fullView_ && !pane;
    const std::pair<QWidget*, bool> shown[] = {
        {rail_, !fullView_}, {rail_->panes(), !fullView_ && pane}, {left_, tab}, {centre_, fullView_ || !pane}, {right_, tab}};
    for (const auto& [w, on] : shown)
        if (!on) w->hide();
    for (const auto& [w, on] : shown)
        if (on) w->show();
}

void MainWindow::showPane(const QString& name) {
    // (the Mount pane was in parts once, and the cameras two panes: their names still open the page that has them)
    QString pane = name.section(':', 0, 0).trimmed();
    if (pane.compare("camera", Qt::CaseInsensitive) == 0 || pane.compare("camera2", Qt::CaseInsensitive) == 0) pane = "cameras";
    rail_->setOpen(pane);
}

// ================================================================ header / footer

QWidget* MainWindow::buildHeader() {
    auto* f = new QFrame;
    f->setProperty("role", "header");
    auto* h = new QHBoxLayout(f);
    h->setContentsMargins(16, 10, 16, 10);
    h->setSpacing(16);
    auto* brand = new QHBoxLayout;
    brand->setSpacing(10);
    auto* icon = new QLabel;
    icon->setPixmap(logo(devicePixelRatioF()));
    brand->addWidget(icon);
    brand->addWidget(theme::label("SlopCap", "brand"));
    h->addLayout(brand);

    // (the tabs were here once: they are in the rail now, with everything else there is to go to)
    headerInfo_ = theme::label("", "muted");
    h->addWidget(headerInfo_, 1);

    auto combo = [&](const QString& caption, QComboBox*& c, const QStringList& items) {
        auto* row = new QHBoxLayout;
        row->setSpacing(6);
        row->addWidget(theme::label(caption, "muted"));
        c = new QComboBox;
        c->setEditable(true);
        c->addItems(items);
        // a name typed in counts once it is finished (Enter, or the box let go of): followProfile() waits for that
        connect(c->lineEdit(), &QLineEdit::editingFinished, c->lineEdit(), [l = c->lineEdit()] { l->setModified(false); });
        c->setMinimumWidth(caption == "Filter" ? 70 : 110);
        row->addWidget(c);
        h->addLayout(row);
    };
    combo("Target", target_, {"Auto", "Saturn", "Jupiter", "Mars", "Moon", "Sun", "Venus", "Mercury", "Uranus", "Neptune", "Star"});
    combo("Filter", filter_, kFilters);
    target_->setToolTip("Used in file names (WinJUPOS style) and sidecars. Auto: the Moon, Mars or an outer planet, "
                        "identified from the image and the clock (the focal length and the site, in Options, help)");
    connect(target_, &QComboBox::currentTextChanged, this, [this] {
        autoName_.clear();
        pendingAutoName_.clear();
        identifyClock_.invalidate();
        updateAutoTarget();
    });
    filter_->setToolTip("Optional: goes into the file name, e.g. 2026-10-17-0315_4-L-Saturn.ser. With a filter wheel "
                        "connected: its slots, and picking one turns the wheel");
    connect(filter_, &QComboBox::activated, this, [this] {
        if (const int slot = wheel_->slotNamed(filter_->currentText()); wheel_->ready() && slot >= 0) wheel_->goTo(slot);
    });
    for (auto* c : {target_, filter_}) connect(c, &QComboBox::currentTextChanged, this, &MainWindow::updateStats);

    const QString pillStyle = QString("QPushButton { border: 1px solid %1; border-radius: 13px; padding: 4px 12px 4px %5px; color: %2; font-family: '%3'; "
                                      "font-size: 12px; background: transparent; } QPushButton:hover { border-color: %4; }")
                                  .arg(theme::kLine.name(), theme::kMuted.name(), theme::monoFont().family(), theme::kDim.name());
    remotePill_ = new QPushButton("⇄ Remote");
    remotePill_->setCursor(Qt::PointingHandCursor);
    remotePill_->setStyleSheet(pillStyle.arg(12));
    remotePill_->setToolTip("Share this camera with other SlopCaps on the network, or watch one that shares");
    connect(remotePill_, &QPushButton::clicked, this, &MainWindow::showRemoteMenu);
    h->addWidget(remotePill_);

    cameraPill_ = new QPushButton;
    cameraPill_->setCursor(Qt::PointingHandCursor);
    cameraPill_->setStyleSheet(pillStyle.arg(24));
    cameraDot_ = new QLabel(cameraPill_);
    cameraDot_->setFixedSize(7, 7);
    cameraDot_->move(11, 10);
    theme::setDot(cameraDot_, theme::kGrey);
    // which camera is connected, at a glance; connecting and the rest are the rail's Cameras page, which a click opens
    connect(cameraPill_, &QPushButton::clicked, this, [this] { showPane("cameras"); });
    h->addWidget(cameraPill_);
    return f;
}

QWidget* MainWindow::buildFooter() {
    auto* f = new QFrame;
    f->setProperty("role", "footer");
    auto* h = new QHBoxLayout(f);
    h->setContentsMargins(16, 7, 16, 7);
    h->setSpacing(20);
    auto mk = [&](QLabel*& l) {
        l = theme::label("", "monoMuted");
        h->addWidget(l);
    };
    mk(fState_);
    mk(fFps_);
    mk(fDropped_);
    mk(fRing_);
    mk(fDisk_);
    mk(fFrames_);
    mk(fRemote_);
    fMessage_ = theme::label("", "muted");
    h->addWidget(fMessage_, 1);
    mk(fDisplay_);
    // the readouts that change every tick while previewing (the recording ones are reserved while recording)
    theme::reserveWidth(fState_, "○ Previewing");
    theme::reserveWidth(fFps_, "999.9 fps");
    theme::reserveWidth(fDropped_, "9999 dropped");
    theme::reserveWidth(fDisplay_, "preview 999 fps · GPU debayer");
    return f;
}

void MainWindow::warn(const QString& text) {
    if (unattended_) noteFailure(text);
    else QMessageBox::warning(this, "SlopCap", text);
}

void MainWindow::noteFailure(const QString& what) {
    ++failures_;
    qWarning().noquote() << "failed:" << what;
    message(what);
}

void MainWindow::message(const QString& text) {
    if (text != fMessage_->text()) qInfo().noquote() << "ui:" << text;   // (errors are re-shown every stats tick)
    fMessage_->setText(text);
    messageTimer_.start(12000);
}

// ================================================================ capture: left column

QWidget* MainWindow::buildCaptureLeft() {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 16, 16, 16);
    v->setSpacing(18);

    auto* cam = new QVBoxLayout;
    cam->setSpacing(12);
    cam->addWidget(theme::section("Camera"));
    noCamera_ = theme::label("No camera connected. Cameras, in the rail on the left, has the ones plugged in.", "muted");
    noCamera_->setWordWrap(true);
    cam->addWidget(noCamera_);
    cameraBox_ = new QWidget;
    auto* cb = new QVBoxLayout(cameraBox_);
    cb->setContentsMargins(0, 0, 0, 0);
    cb->setSpacing(12);

    auto sliderRow = [&](const QString& name, QLabel*& value, QSlider*& slider) {
        auto* box = new QVBoxLayout;
        box->setSpacing(6);
        auto* top = new QHBoxLayout;
        top->addWidget(new QLabel(name));
        top->addStretch(1);
        value = theme::label("—", "mono");
        top->addWidget(value);
        box->addLayout(top);
        slider = new QSlider(Qt::Horizontal);
        box->addWidget(slider);
        cb->addLayout(box);
        return box;
    };
    sliderRow("Gain", gainValue_, gain_);
    gainPresets_ = new QWidget;
    new theme::FlowLayout(gainPresets_);
    cb->addWidget(gainPresets_);
    connect(gain_, &QSlider::valueChanged, this, [this](int g) {
        gainValue_->setText(QString::number(g));
        setControl("Gain", g);
    });

    auto* expBox = sliderRow("Exposure", expValue_, exposure_);
    autoExpose_ = theme::button("Auto");
    autoExpose_->setToolTip("Set the exposure so that the brightest part of the target is at 80 % of full scale "
                            "(a few frames are measured, the exposure changed, and again until it is)");
    if (auto* top = dynamic_cast<QHBoxLayout*>(expBox->itemAt(0)->layout())) top->insertWidget(1, autoExpose_);
    connect(autoExpose_, &QPushButton::clicked, this, [this] {
        automation_->expose({}, [this](const QJsonObject& r) {
            message(r["ok"].toBool() ? QString("Exposure set: the brightest part is at %1 % of full scale").arg(std::lround(r["peak"].toDouble() * 100))
                                     : "Auto exposure: " + r["error"].toString());
        });
    });
    exposure_->setRange(0, 1000);   // log scale between the camera's limits (capped at 60 s)
    auto* hint = new QHBoxLayout;
    expMaxFps_ = theme::label("", "monoDim");
    expMaxFps_->setToolTip("The most frames a second this exposure leaves room for. The camera may deliver fewer: its own limit "
                           "at this frame size is the frame rate at the foot of the window");
    expRange_ = theme::label("", "monoDim");
    hint->addWidget(expMaxFps_);
    hint->addStretch(1);
    hint->addWidget(expRange_);
    expBox->addLayout(hint);
    connect(exposure_, &QSlider::valueChanged, this, [this](int pos) {
        const double us = sliderToExposure(pos, expMin_, expMax_);
        expValue_->setText(formatExposure(us));
        expMaxFps_->setText(QString("max %1 fps").arg(1e6 / us, 0, 'f', us < 1e5 ? 0 : 2));
        setControl("Exposure", us);
    });

    auto* roiCard = theme::card();
    auto* rc = new QVBoxLayout(roiCard);
    rc->setContentsMargins(10, 10, 10, 10);
    rc->setSpacing(8);
    auto* rtop = new QHBoxLayout;
    rtop->addWidget(new QLabel("ROI"));
    rtop->addStretch(1);
    roiSize_ = theme::label("—", "mono");
    rtop->addWidget(roiSize_);
    rc->addLayout(rtop);
    roiOffset_ = theme::label("", "monoDim");
    rc->addWidget(roiOffset_);
    auto* rbtn = new QHBoxLayout;
    rbtn->setSpacing(6);
    roiPreset_ = new QComboBox;
    roiCentreBtn_ = theme::button("Centre");
    roiMax_ = theme::button("Max");
    roiCentreBtn_->setToolTip("Centre the ROI on the sensor (right-click the preview to centre it on a point)");
    rbtn->addWidget(roiPreset_, 1);
    rbtn->addWidget(roiCentreBtn_);
    rbtn->addWidget(roiMax_);
    rc->addLayout(rbtn);
    // any size and place on the sensor, besides the list's: taken when a number is finished (Enter, or leaving it)
    auto* rnum = new QHBoxLayout;
    rnum->setSpacing(4);
    auto roiBox = [this](const QString& name, const QString& tip) {
        auto* b = new QSpinBox;
        b->setButtonSymbols(QAbstractSpinBox::NoButtons);
        b->setKeyboardTracking(false);
        b->setAccessibleName(name);
        b->setToolTip(tip);
        b->setProperty("role", "mono");
        b->setMinimumWidth(44);
        connect(b, &QSpinBox::editingFinished, this, &MainWindow::applyRoiBoxes);
        return b;
    };
    roiW_ = roiBox("ROI width", "The frame's width in pixels (a multiple of 8)");
    roiH_ = roiBox("ROI height", "The frame's height in pixels (even)");
    roiX_ = roiBox("ROI left", "The frame's left edge on the sensor");
    roiY_ = roiBox("ROI top", "The frame's top edge on the sensor");
    rnum->addWidget(roiW_, 1);
    rnum->addWidget(theme::label("×", "dim"));
    rnum->addWidget(roiH_, 1);
    rnum->addWidget(theme::label("at", "dim"));
    rnum->addWidget(roiX_, 1);
    rnum->addWidget(theme::label(",", "dim"));
    rnum->addWidget(roiY_, 1);
    rc->addLayout(rnum);
    cb->addWidget(roiCard);
    connect(roiPreset_, &QComboBox::activated, this, [this] { applyFormat(roiPreset_->currentData().toSize()); });
    connect(roiCentreBtn_, &QPushButton::clicked, this, [this] {
        roiCentre_.reset();
        roiCentreDirty_ = true;
        applyFormat(roiPreset_->currentData().toSize());
    });
    connect(roiMax_, &QPushButton::clicked, this, [this] {
        if (!cam_) return;
        roiCentre_.reset();
        roiCentreDirty_ = true;
        applyFormat(QSize(cam_->info().sensorWidth, cam_->info().sensorHeight));
    });

    bitsBox_ = new QWidget;
    auto* bl = new QHBoxLayout(bitsBox_);
    bl->setContentsMargins(0, 0, 0, 0);
    bl->setSpacing(6);
    bits_ = new QButtonGroup(this);
    for (int b : {8, 16}) {
        auto* btn = theme::button(QString("%1-bit").arg(b));
        btn->setCheckable(true);
        bits_->addButton(btn, b);
        bl->addWidget(btn);
    }
    cb->addWidget(bitsBox_);
    connect(bits_, &QButtonGroup::idClicked, this, [this](int b) { applyFormat(std::nullopt, b); });

    highSpeed_ = new QCheckBox("High-speed readout");
    readout_ = new QComboBox;
    cb->addWidget(highSpeed_);
    cb->addWidget(readout_);
    connect(highSpeed_, &QCheckBox::toggled, this, [this](bool on) { applyFormat(std::nullopt, std::nullopt, on ? 1 : 0); });
    connect(readout_, &QComboBox::activated, this, [this] { applyFormat(std::nullopt, std::nullopt, readout_->currentData().toInt()); });

    // (white balance, USB traffic, offset and the camera's other controls: the rail's Cameras page)
    profiles_ = new QCheckBox("Keep settings per target and filter");
    profiles_->setToolTip("Gain, exposure and the camera's other settings are remembered for each target with each filter, and the "
                          "frame's size for each target: picking Jupiter with the red filter puts back what Jupiter in red was last "
                          "recorded with. Off: the settings stay as they are when the target or the filter changes.");
    profiles_->setChecked(QSettings().value("profiles/on", false).toBool());
    connect(profiles_, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("profiles/on", on);
        profileKnown_ = false;   // (from now on: what is set now is the present target and filter's)
        followProfile();
    });
    cb->addWidget(profiles_);
    cam->addWidget(cameraBox_);
    v->addLayout(cam);
    v->addStretch(1);

    auto* capture = new QVBoxLayout;
    capture->setSpacing(12);
    capture->addWidget(theme::section("Capture"));
    auto* grid = new QGridLayout;
    grid->setSpacing(8);
    limit_ = new QComboBox;
    for (auto [label, seconds] : std::initializer_list<std::pair<const char*, int>>{
             {"None", 0}, {"30 s", 30}, {"1 min", 60}, {"2 min", 120}, {"3 min", 180}, {"4 min", 240}, {"5 min", 300}, {"10 min", 600}})
        limit_->addItem(label, seconds);
    // ... or by its number of frames (kept as minus the count); and any other length or count, typed
    limit_->insertSeparator(limit_->count());
    for (const int frames : {1000, 2000, 5000, 10000, 20000}) limit_->addItem(QString("%1 frames").arg(thousands(frames)), -frames);
    limit_->insertSeparator(limit_->count());
    limit_->addItem("Other…", kLimitOther);
    limit_->setToolTip("A recording ends by itself after this long, or after this many frames");
    folder_ = theme::button("Folder…");
    auto lab = [](const QString& t, QWidget* field) {
        auto* b = new QWidget;
        auto* l = new QVBoxLayout(b);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(4);
        l->addWidget(theme::label(t, "muted"));
        l->addWidget(field);
        return b;
    };
    grid->addWidget(lab("Limit", limit_), 0, 0);
    grid->addWidget(lab("Folder", folder_), 0, 1);
    capture->addLayout(grid);
    limitOther_ = new QWidget;
    auto* lo = new QHBoxLayout(limitOther_);
    lo->setContentsMargins(0, 0, 0, 0);
    lo->setSpacing(6);
    limitValue_ = new QSpinBox;
    limitValue_->setRange(1, 100'000'000);
    limitValue_->setGroupSeparatorShown(true);
    limitValue_->setValue(90);
    limitValue_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    limitValue_->setProperty("role", "mono");
    limitValue_->setAccessibleName("Other limit");
    limitUnit_ = new QComboBox;
    limitUnit_->addItem("seconds", 1);
    limitUnit_->addItem("frames", -1);
    limitUnit_->setAccessibleName("Other limit's unit");
    auto* limitSet = theme::button("Set");
    lo->addWidget(limitValue_, 1);
    lo->addWidget(limitUnit_);
    lo->addWidget(limitSet);
    limitOther_->setVisible(false);
    capture->addWidget(limitOther_);
    connect(limit_, &QComboBox::activated, this, [this] {
        limitOther_->setVisible(limit_->currentData().toInt() == kLimitOther);
        if (limitOther_->isVisible()) limitValue_->setFocus();
    });
    auto otherLimit = [this] { setLimit(limitValue_->value() * limitUnit_->currentData().toInt()); };
    connect(limitSet, &QPushButton::clicked, this, otherLimit);
    if (auto* edit = limitValue_->findChild<QLineEdit*>()) connect(edit, &QLineEdit::returnPressed, this, otherLimit);
    connect(folder_, &QPushButton::clicked, this, [this] {
        const auto d = QFileDialog::getExistingDirectory(this, "Recording folder", outDir_);
        if (!d.isEmpty()) setOutputDir(d);
    });
    connect(limit_, &QComboBox::currentIndexChanged, this, &MainWindow::updateStats);
    auto* pathCard = theme::card();
    auto* pl = new QVBoxLayout(pathCard);
    pl->setContentsMargins(10, 8, 10, 8);
    nextFile_ = theme::label("", "monoMuted");
    nextFile_->setWordWrap(true);
    pl->addWidget(nextFile_);
    capture->addWidget(pathCard);
    record_ = theme::button("●  Record", "record");
    record_->setMinimumHeight(44);
    record_->setToolTip("Ctrl+R");
    connect(record_, &QPushButton::clicked, this, &MainWindow::toggleRecording);
    capture->addWidget(record_);
    v->addLayout(capture);
    return w;
}

// ================================================================ capture: right column

QWidget* MainWindow::buildCaptureRight() {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(16, 16, 16, 16);
    v->setSpacing(18);
    v->addWidget(theme::section("Target"));
    auto* grid = new QGridLayout;
    grid->setSpacing(8);
    grid->addWidget(theme::stat("Centre (frame)", tCentre_), 0, 0);
    grid->addWidget(theme::stat("Edge margin", tMargin_), 0, 1);
    grid->addWidget(theme::stat("Size", tDisc_), 1, 0);
    grid->addWidget(theme::stat("Dispersion R−B", tDisp_), 1, 1);
    v->addLayout(grid);
    tAuto_ = theme::label("", "muted");   // the automatic target's answer and why
    tAuto_->setWordWrap(true);
    v->addWidget(tAuto_);
    centreTarget_ = theme::button("Centre the target");
    centreTarget_->setToolTip("Bring the target to the middle of the frame. The frame moves on the sensor where it can; under a "
                              "frame that is the whole sensor, the mount moves with guide pulses (it learns which way first)");
    holdTarget_ = theme::button("Hold");
    holdTarget_->setCheckable(true);
    holdTarget_->setToolTip("Keep the target in the middle from now on: it is looked at every two seconds and brought back when it "
                            "has drifted off. Between recordings the frame follows it on the sensor; during a recording, and "
                            "under a frame that is the whole sensor, the mount is nudged with guide pulses");
    auto* centring = new QHBoxLayout;
    centring->setSpacing(6);
    centring->addWidget(centreTarget_, 1);
    centring->addWidget(holdTarget_);
    v->addLayout(centring);
    tHold_ = theme::label("", "muted");
    tHold_->setWordWrap(true);
    tHold_->setVisible(false);
    v->addWidget(tHold_);
    connect(holdTarget_, &QPushButton::clicked, this, [this](bool on) {
        automation_->hold({{"arg", on ? "on" : "off"}}, [this](const QJsonObject& r) {
            if (!r["ok"].toBool()) message("Hold: " + r["error"].toString());
            showHold();
        });
    });
    connect(centreTarget_, &QPushButton::clicked, this, [this] {
        automation_->centre({{"by", "auto"}}, [this](const QJsonObject& r) {
            message(r["ok"].toBool() ? QString("Target centred: %1, %2 px from the middle").arg(r["dx"].toDouble()).arg(r["dy"].toDouble())
                                     : "Centre: " + r["error"].toString());
        });
    });
    // how steady the air is: the live sharpness over the last minutes, and a recording started when it is sharp
    v->addWidget(theme::section("Seeing"));
    seeingGraph_ = new SeeingGraph(*seeing_);
    seeingGraph_->setToolTip("The target's sharpness over the last three minutes, as a share of the best in that time: with the focus left "
                             "alone, what moves it is the air");
    v->addWidget(seeingGraph_);
    tSeeing_ = theme::label("", "muted");
    tSeeing_->setWordWrap(true);
    tSeeing_->setAccessibleName("Seeing now");
    v->addWidget(tSeeing_);
    auto* gateRow = new QHBoxLayout;
    gateRow->setSpacing(6);
    gate_ = theme::button("Record when steady");
    gate_->setToolTip("Start a recording as soon as the sharpness is up to this share of the last minutes' best (for the Capture "
                      "tab's limit); pressed again while it waits, it stops waiting");
    gateLevel_ = new QSpinBox;
    gateLevel_->setRange(50, 99);
    gateLevel_->setValue(QSettings().value("seeing/level", 85).toInt());
    gateLevel_->setSuffix(" %");
    gateLevel_->setProperty("role", "mono");
    gateLevel_->setAccessibleName("Steady level");
    gateLevel_->setKeyboardTracking(false);
    gateRow->addWidget(gate_, 1);
    gateRow->addWidget(gateLevel_);
    v->addLayout(gateRow);
    connect(gateLevel_, &QSpinBox::valueChanged, this, [this](int level) {
        QSettings().setValue("seeing/level", level);
        if (automation_->progress().value("running").toString() != "gate") seeingGraph_->setLevel(level / 100.0);
    });
    seeingGraph_->setLevel(gateLevel_->value() / 100.0);
    connect(gate_, &QPushButton::clicked, this, [this] {
        if (automation_->progress().value("running").toString() == "gate") return automation_->stop();
        automation_->gate({{"level", gateLevel_->value() / 100.0}}, [this](const QJsonObject& r) {
            if (r["ok"].toBool()) return;   // (the recording's own "Saved ..." line says it)
            message(r["error"].toString() == "stopped" ? QString("Stopped waiting for steady air") : "Record when steady: " + r["error"].toString());
        });
    });
    connect(seeing_, &Seeing::changed, this, [this] {
        if (!tSeeing_->isVisible()) return;
        const auto now = seeing_->now();
        tSeeing_->setText(now ? QString("Now %1 % of the best in the last minutes").arg(std::lround(*now * 100))
                              : cam_ ? QString("Watching the target's sharpness: a few seconds more") : QString("No camera"));
    });
    // a new frame or another focus is another sharpness: the air is watched afresh
    connect(&focus_->focuser(), &devices::Focuser::arrived, seeing_, &Seeing::clear);
    connect(focus_, &FocusController::liveUpdated, this, [this] {
        const auto& last = focus_->live().last;
        if (last.channels > 0) seeing_->add(last.ch[last.channels == 3 ? 1 : 0].sharpness, seeingClock_.elapsed());
    });

    auto* focuser = new FocuserSection(*focus_);
    connect(focuser, &FocuserSection::openFocusMode, this, [this] { setMode(Focus); });
    // its sweep is the Focus tab's (one set of settings): the presets kept in step both ways, Run runs that panel's
    focuser->showPreset(sweepPanel_->presetId());
    connect(focuser, &FocuserSection::presetClicked, sweepPanel_, &SweepPanel::choosePreset);
    connect(sweepPanel_, &SweepPanel::presetChosen, focuser, &FocuserSection::showPreset);
    connect(focuser, &FocuserSection::runClicked, this, [this] {
        sweepFromCapture_ = !focus_->sweeping();
        sweepPanel_->runOrStop();
    });
    v->addWidget(focuser);
    mountSection_ = new MountSection(*mount_, *focus_);
    connect(mountSection_, &MountSection::message, this, &MainWindow::message);
    // what went wrong is told in the Mount pane's log; once that has been in view, the panel's red line goes
    connect(mountSection_, &MountSection::logRequested, this, [this] {
        mountPane_->showLog();
        showPane("mount");
    });
    connect(mountPane_, &MountPane::logShown, mountSection_, &MountSection::clearError);
    v->addWidget(mountSection_);
    // where to: the window knows the sky (app/sky.hpp) and asks before what can't be taken back
    connect(mountSection_, &MountSection::goToRequested, this, &MainWindow::goToBody);
    connect(mountSection_, &MountSection::syncRequested, this, [this](const QString& body) { syncOn(body); });
    connect(mountSection_, &MountSection::followRequested, this, [this](const QString& body) {
        QJsonObject request{{"arg", "target"}};
        if (!body.isEmpty()) request["body"] = body;
        automation_->track(request, [this](const QJsonObject& r) {
            message(r["ok"].toBool() ? QString("The mount follows %1 as it moves against the stars").arg(r["following"].toString())
                                     : "Tracking: " + r["error"].toString());
            mountSection_->setFollowing(automation_->following());
        });
    });
    connect(mountSection_, &MountSection::rateRequested, this, [this](const QString& rate) {
        automation_->track({{"arg", rate}}, [this](const QJsonObject& r) {
            if (!r["ok"].toBool()) message("Tracking: " + r["error"].toString());
        });
    });
    auto* skyTimer = new QTimer(this);
    connect(skyTimer, &QTimer::timeout, this, &MainWindow::showBodies);
    skyTimer->start(30000);
    showBodies();
    rawHist_ = new RawHistogramSection;
    v->addWidget(rawHist_);
    v->addStretch(1);
    return w;
}

// ================================================================ focus: left column

QWidget* MainWindow::buildFocusLeft() {
    // The chart has the middle of the window here, so the camera comes along small: the planet stays in view while
    // the focuser moves
    auto* top = new QWidget;
    auto* tv = new QVBoxLayout(top);
    tv->setContentsMargins(0, 0, 0, 6);
    tv->setSpacing(10);
    auto* hdr = new QHBoxLayout;
    hdr->addWidget(theme::section("Camera"));
    hdr->addStretch(1);
    QButtonGroup* views = nullptr;
    hdr->addWidget(theme::segmented({"Target", "Frame"}, views, true));
    views->button(0)->setChecked(true);
    views->button(0)->setToolTip("Close up on the target");
    views->button(1)->setToolTip("The whole frame; the box is the part focus is scored on");
    tv->addLayout(hdr);
    liveInset_ = new LiveInset;
    liveInset_->setToolTip("Double-click for the full preview (Capture)");
    connect(views, &QButtonGroup::idClicked, this, [this](int id) { liveInset_->setView(id == 0 ? LiveInset::View::Target : LiveInset::View::Frame); });
    connect(liveInset_, &LiveInset::activated, this, [this] { setMode(Capture); });
    tv->addWidget(liveInset_);
    tv->addSpacing(6);
    tv->addWidget(new FocuserControls(*focus_));
    sweepPanel_->setHeader(top);
    return sweepPanel_;
}

QWidget* MainWindow::withFocuser(QWidget* column) {
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    v->addWidget(column, 1);
    auto* box = new QWidget;
    auto* bv = new QVBoxLayout(box);
    bv->setContentsMargins(16, 8, 16, 16);
    bv->addWidget(new FocuserControls(*focus_));
    v->addWidget(box);
    return w;
}

void MainWindow::updateCurveInset() {
    if (!curveInset_) return;
    const bool show = mode_ != Focus && !fullView_ && !curveDismissed_ && (focus_->sweeping() || curveInset_->hasData());
    if (show) {
        const int w = std::clamp(preview_->width() * 3 / 10, 220, 340), h = w * 3 / 5;
        curveInset_->setGeometry(preview_->width() - w - 12, preview_->height() - h - 12, w, h);
        curveInset_->raise();
    }
    curveInset_->setVisible(show);
}

// ================================================================ centre: preview

QWidget* MainWindow::buildPreviewPage() {
    auto* page = new QWidget;
    page->setObjectName("ground");
    page->setAttribute(Qt::WA_StyledBackground);
    auto* v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    auto* bar = new QFrame;
    toolbar_ = bar;
    bar->setProperty("role", "toolbar");
    auto* bh = new QHBoxLayout(bar);
    bh->setContentsMargins(12, 8, 12, 8);
    bh->setSpacing(8);
    bh->addWidget(theme::segmented({"Fit", "100%", "200%"}, zoom_, true));
    zoom_->button(0)->setChecked(true);
    connect(zoom_, &QButtonGroup::idClicked, this, [this](int id) {
        if (id == 0) preview_->fitToWindow();
        else preview_->zoomTo(id == 1 ? 1.0 : 2.0);
        zoom_->button(id)->setChecked(true);
    });
    connect(preview_, &preview::PreviewWidget::zoomChanged, this, [this] {
        if (preview_->fitted()) zoom_->button(0)->setChecked(true);
    });
    bh->addWidget(theme::segmented({"Linear", "Auto stretch"}, stretch_, true));
    stretch_->button(1)->setChecked(true);
    connect(stretch_, &QButtonGroup::idClicked, this, [this](int id) {
        if (id == 1) {
            preview_->setAutoStretch(true);
        } else {
            preview_->setLevels({});
        }
    });
    displayRate_ = new QComboBox;
    for (const auto& [text, fps] : {std::pair{"15 fps", 15}, {"30 fps", 30}, {"60 fps", 60}, {"Screen rate", 0}}) displayRate_->addItem(text, fps);
    displayRate_->setCurrentIndex(displayRate_->findData(preview::PreviewWidget::kDefaultDisplayLimit));
    displayRate_->setToolTip("How many frames a second the preview shows. Each costs CPU, here and in a remote desktop viewer; "
                             "recordings still get every frame.");
    connect(displayRate_, &QComboBox::currentIndexChanged, this, [this] {
        preview_->setDisplayLimit(displayRate_->currentData().toInt());
        QSettings().setValue("preview/displayFps", displayRate_->currentData().toInt());
    });
    bh->addWidget(displayRate_);
    auto check = [&](const QString& t, bool on) {
        auto* c = new QCheckBox(t);
        c->setChecked(on);
        bh->addWidget(c);
        return c;
    };
    auto* debayer = check("Debayer", true);
    auto* wb = check("Auto WB", true);
    targetBox_ = check("Target box", true);
    auto* reticle = check("Reticle", false);
    wb->setToolTip("Display-only white balance; recordings stay raw");
    connect(debayer, &QCheckBox::toggled, this, [this](bool on) { preview_->setDebayer(on); });
    connect(wb, &QCheckBox::toggled, this, [this](bool on) { preview_->setAutoWhiteBalance(on); });
    connect(targetBox_, &QCheckBox::toggled, this, [this](bool on) {
        if (!on) preview_->setOverlay("target", {});
    });
    connect(reticle, &QCheckBox::toggled, this, [this](bool on) { preview_->setCrosshair(on); });
    bh->addStretch(1);
    auto* full = theme::button("Full screen");
    full->setToolTip("The preview over a whole screen, e.g. a projector, with gain, exposure and record in a bar that hides "
                     "itself (F11; Esc to leave)");
    connect(full, &QPushButton::clicked, this, &MainWindow::showFullViewMenu);
    bh->addWidget(full);
    v->addWidget(bar);

    auto* holder = new QWidget;
    previewHolder_ = holder;
    auto* hl = new QVBoxLayout(holder);
    hl->setContentsMargins(20, 20, 20, 20);
    hl->addWidget(preview_);
    v->addWidget(holder, 1);
    recBadge_ = new QLabel(preview_);
    recBadge_->setStyleSheet(badgeStyle(theme::kRec, theme::kRecText));
    recBadge_->move(12, 12);
    recBadge_->hide();
    remoteBadge_ = new QLabel(preview_);   // top right: a remote link is active (placed in eventFilter)
    remoteBadge_->hide();

    auto* strip = new QFrame;
    strip_ = strip;
    strip->setProperty("role", "strip");
    auto* sh = new QHBoxLayout(strip);
    sh->setContentsMargins(16, 10, 16, 14);
    sh->setSpacing(16);
    auto* hist = new QVBoxLayout;
    hist->setSpacing(6);
    auto* hh = new QHBoxLayout;
    hh->addWidget(theme::label("Histogram", "muted"));
    hh->addStretch(1);
    histInfo_ = theme::label("", "monoMuted");
    histInfo_->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);   // in its reserved width: the words stay put
    theme::reserveWidth(histInfo_, "peak 100% · clipped 100.00%");
    hh->addWidget(histInfo_);
    hist->addLayout(hh);
    histogram_ = new preview::HistogramWidget;
    hist->addWidget(histogram_);
    sh->addLayout(hist, 1);
    auto* stats = new QGridLayout;
    stats->setHorizontalSpacing(20);
    stats->setVerticalSpacing(2);
    // Each value keeps the width of its widest text: these change every frame, and the histogram takes what's left
    auto statCol = [&](int col, const QString& cap, QLabel*& val, const QString& widest) {
        stats->addWidget(theme::label(cap, "dim"), 0, col);
        val = theme::label("—", "mono");
        theme::reserveWidth(val, widest);
        stats->addWidget(val, 1, col);
    };
    statCol(0, "Sharpness (G)", sSharp_, "0.00");
    statCol(1, "Dispersion", sDisp_, "-99.9, -99.9 px");
    statCol(2, "Frame", sFrame_, "3840×2160 · 16-bit");
    sh->addLayout(stats);
    v->addWidget(strip);
    return page;
}

// ================================================================ modes

void MainWindow::setMode(Mode m) {
    sweepReturn_.reset();
    mode_ = m;
    if (!rail_ || rail_->open().isEmpty()) modes_->button(m)->setChecked(true);   // (a rail page showing: its entry is the one lit)
    left_->setCurrentIndex(m);
    right_->setCurrentIndex(m);
    // a stacked widget is as wide as its widest page: size the side columns to the page that's showing
    for (auto* stack : {left_, right_}) {
        stack->setMinimumWidth(stack->currentWidget()->minimumWidth());
        stack->setMaximumWidth(stack->currentWidget()->maximumWidth());
    }
    centre_->setCurrentIndex(m == Focus ? 1 : m == Binocular ? 2 : 0);
    if (m != Collimate) collim_->setAnalysing(false);
    adc_->setActive(m == Adc);
    bino_->setActive(m == Binocular);
    sequence_->setActive(m == Sequence);
    align_->setActive(m == Align);
    mosaic_->setActive(m == Mosaic);
    updateFocusMode();
    updateStats();
}

void MainWindow::showTab(const QString& name) {
    showPane({});   // (as picking the tab does)
    if (name.compare("focus", Qt::CaseInsensitive) == 0) setMode(Focus);
    else if (name.compare("collimate", Qt::CaseInsensitive) == 0) {
        setMode(Collimate);
        collim_->setAnalysing(true);
    } else if (name.compare("adc", Qt::CaseInsensitive) == 0) setMode(Adc);
    else if (QStringList{"binocular", "livestack", "stack"}.contains(QString(name).remove(' ').remove('-').toLower())) setMode(Binocular);
    else if (name.compare("sequence", Qt::CaseInsensitive) == 0) setMode(Sequence);
    else if (name.compare("align", Qt::CaseInsensitive) == 0) setMode(Align);
    else if (name.compare("mosaic", Qt::CaseInsensitive) == 0) setMode(Mosaic);
    else setMode(Capture);
}

void MainWindow::connectSecondCamera(const QString& spec) { bino_->connectSecond(spec); }

void MainWindow::showTips(const QString& screen) {
    if (!tips_) tips_ = new TipsWindow(this);
    const char* showing = mode_ == Collimate ? "collimate" : mode_ == Adc ? "adc" : mode_ == Binocular ? "binocular" : "";
    tips_->showFor(screen.isEmpty() ? QString::fromLatin1(showing) : screen);
}

void MainWindow::showTipsAtStart() {
    if (TipsWindow::shownAtStart()) showTips();
}

void MainWindow::startFocuser(const QString& hostPort, bool sweep, int range, int step, int frames) {
    pendingSweep_ = sweep;
    pendingRange_ = range, pendingStep_ = step, pendingFrames_ = frames;
    focus_->connectFocuser(hostPort);   // (an INDI server's HOST:PORT, or a focuser's name: indi, eaf, sim)
    settings_.focuserSpec = focus_->spec();   // (kept, as --mount keeps its mount)
    settings_.indiServer = focus_->server();
    showSettings();
}

void MainWindow::openMount(const QString& spec) {
    std::optional<mounts::Site> site;
    if (settings_.latitude && settings_.longitude) site = mounts::Site{*settings_.latitude, *settings_.longitude};
    settings_.mountSpec = spec;   // (kept, as --focuser keeps its server)
    mount_->setSpec(spec, site);
    showSettings();
    mount_->openBuiltIn();
}

void MainWindow::updateAdcContext() {
    // the image scale, for arcseconds
    std::optional<double> scale;
    if (cam_ && settings_.focalLengthMm > 0 && cam_->info().pixelUm > 0)
        scale = 206.265 * cam_->info().pixelUm * std::max(1, cam_->roi().bin) / settings_.focalLengthMm;
    // the target's altitude, for what the air does: the planet named (or identified) from the ephemeris, else where
    // the mount points
    std::optional<AdcPanel::Altitude> altitude;
    if (settings_.latitude && settings_.longitude) {
        const double jd = analysis::julianDate(std::chrono::system_clock::now());
        // (from the site, and as the air lifts it: that is where the dispersion comes from)
        if (const auto b = analysis::bodyFromName(targetName().toStdString())) {
            const auto s = analysis::bodyState(*b, jd, analysis::Site{*settings_.latitude, *settings_.longitude});
            if (s.sky) altitude = AdcPanel::Altitude{s.sky->apparentAltitudeDeg, analysis::bodyName(*b)};
        }
        if (!altitude && mount_->hasCoords())
            altitude = AdcPanel::Altitude{analysis::altitudeDeg(mount_->ra(), mount_->dec(), jd, *settings_.latitude, *settings_.longitude),
                                          "The telescope"};
    }
    adc_->setContext(scale, altitude);
}

void MainWindow::updateFocusMode() {
    const auto m = focus_->liveMetric();
    const auto chosen = resultsPanel_->chosen(m);
    chartPanel_->update(m, sweepPanel_->channelsShown(), chosen);
    resultsPanel_->update(m);
    curveInset_->update(m, sweepPanel_->channelsShown(), chosen);
    updateCurveInset();
}

// ================================================================ camera

void MainWindow::connectCamera(const QString& spec) {
    if (cam_) disconnectCamera();
    if (cam_) return;   // (a recording is running and stays)
    camError_.clear();
    try {
        if (sameCamera(spec, bino_->secondSpec())) throw CameraError("it is camera 2 (disconnect it there first)");
        cam_ = openCamera(spec.trimmed().toStdString());
    } catch (const std::exception& e) {
        qWarning().noquote() << "camera: could not open" << spec << "-" << e.what();
        // Said where the camera was asked for: beside its box on the Cameras page, where it stays until the next try;
        // asked for from elsewhere (--camera), in a box of its own.
        camError_ = cameraOpenError(spec, e.what());
        updateCameraPane();
        if (unattended_) noteFailure(QString("Could not open %1: %2").arg(spec, e.what()));
        else if (rail_->open() != "cameras" || !isVisible()) QMessageBox::warning(this, "SlopCap", QString("Could not open %1:\n%2").arg(spec, e.what()));
        return;
    }
    {
        const auto& i = cam_->info();
        qInfo().noquote() << "camera: opened" << spec << "·" << QString::fromStdString(i.vendor + " " + i.model) << "serial"
                          << QString::fromStdString(i.serial) << "·" << i.sensorWidth << "x" << i.sensorHeight << "·" << i.pixelUm << "um ·"
                          << (i.adcBits ? QString("ADC %1 bits").arg(*i.adcBits) : QString("ADC bits not reported")) << "·" << bayerName(i.bayer);
    }
    camSpec_ = spec;
    camerasPage_->first()->graph()->clear();   // (another camera: not its temperatures)
    roiCentre_.reset();
    restoreCameraSettings();
    populateCameraUi();
    startSession(false);
}

void MainWindow::disconnectCamera() {
    if (remote_) {
        disconnectRemote();
        return;
    }
    if (recording_ && QMessageBox::question(this, "SlopCap", "A recording is running. Stop it and disconnect?") != QMessageBox::Yes) return;
    stopSession();
    saveSettings();
    cam_.reset();
    profileKnown_ = false;
    rawHist_->clear();
    liveInset_->clear();
    adc_->reset();
    bino_->setFirstCamera(nullptr);
    autoName_.clear();
    autoDetail_.clear();
    updateAutoTarget();
    populateCameraUi();
}

void MainWindow::populateCameraUi() {
    if (seeing_) seeing_->clear();   // (another camera or another frame: another sharpness)
    if (gate_) showGate();
    const bool have = static_cast<bool>(cam_);
    noCamera_->setVisible(!have);
    cameraBox_->setVisible(have);
    const bool stills = have && cam_->info().stills;
    record_->setEnabled(have && !stills);   // a stills camera's pictures are for focusing, not a recording
    sweepPanel_->setStills(stills);
    focus_->setSmoothing(stills ? 1 : 9);   // the live score: each picture on its own, not the median of the last 9
    folder_->setEnabled(!remote_);
    limit_->setEnabled(!remote_);
    theme::setDot(cameraDot_, have ? theme::kGood : theme::kGrey);
    updateCameraPane();
    // what viewers of this camera are told (read here: the camera isn't streaming while the UI is rebuilt)
    cameraState_ = have && !remote_ ? net::cameraStateToJson(net::snapshot(*cam_)) : QJsonObject();
    if (server_) server_->setCameraName(have && !remote_ ? QString::fromStdString(cam_->info().model) : QString());
    noCamera_->setText(remote_ ? QString("%1 has no camera connected.").arg(remote_->serverName())
                               : "No camera connected. Cameras, in the rail on the left, has the ones plugged in.");
    if (!have) {
        cameraPill_->setText(remote_ ? QString("%1 · no camera").arg(remote_->serverName()) : "No camera · connect…");
        cameraPill_->setToolTip("The rail's Cameras pane: the cameras plugged in");
        if (server_) server_->setState(remoteCameraState());
        return;
    }
    const auto& info = cam_->info();
    QString pill = (remote_ ? remote_->serverName() + " · " : QString()) + QString::fromStdString(info.model);
    if (auto t = cam_->control("Temperature")) pill += QString(" · %1 °C").arg(info.vendor == "ZWO" ? *t / 10 : *t, 0, 'f', 1);
    cameraPill_->setText(pill.size() > 34 ? pill.left(32) + "…" : pill);
    cameraPill_->setToolTip(QString::fromStdString(std::format("{} {} · {}×{} · {:.2f} µm · {}", info.vendor, info.model, info.sensorWidth,
                                                               info.sensorHeight, info.pixelUm, bayerName(info.bayer))));
    {
        const QSignalBlocker b1(roiPreset_), b2(highSpeed_), b3(readout_);
        roiPreset_->clear();
        roiPreset_->addItem(QString("Full %1 × %2").arg(info.sensorWidth).arg(info.sensorHeight), QSize(info.sensorWidth, info.sensorHeight));
        for (QSize s : {QSize(1920, 1080), QSize(1280, 960), QSize(1040, 560), QSize(1024, 768), QSize(800, 600), QSize(640, 480), QSize(320, 240)})
            if (s.width() < info.sensorWidth && s.height() < info.sensorHeight) roiPreset_->addItem(QString("%1 × %2").arg(s.width()).arg(s.height()), s);
        const Roi cur = cam_->roi();
        bool listed = false;
        for (int i = 0; i < roiPreset_->count(); ++i)
            if (roiPreset_->itemData(i).toSize() == QSize(cur.width, cur.height)) roiPreset_->setCurrentIndex(i), listed = true;
        if (!listed) {
            roiPreset_->addItem(QString("%1 × %2").arg(cur.width).arg(cur.height), QSize(cur.width, cur.height));
            roiPreset_->setCurrentIndex(roiPreset_->count() - 1);
        }
        for (int b : {8, 16}) bits_->button(b)->setVisible(std::find(info.bitDepths.begin(), info.bitDepths.end(), b) != info.bitDepths.end());
        if (auto* b = bits_->button(cam_->bitDepth())) b->setChecked(true);
        const auto modes = cam_->readoutModes();
        highSpeed_->setVisible(modes.size() == 2);
        readout_->setVisible(modes.size() > 2);
        if (modes.size() == 2) {
            highSpeed_->setText(QString::fromStdString(modes[1].name));
            highSpeed_->setChecked(cam_->readoutMode() == 1);
        }
        readout_->clear();
        for (const auto& m : modes) readout_->addItem(QString::fromStdString(m.name), m.index);
        readout_->setCurrentIndex(std::max(0, readout_->findData(cam_->readoutMode())));
    }
    populateControls();
    updateRoiInfo();
    if (server_) server_->setState(remoteCameraState());   // after populateControls: the values come from its boxes
}

void MainWindow::populateControls() {
    camControls_ = cam_->controls();
    std::optional<ControlInfo> gainInfo, expInfo;
    for (const auto& c : camControls_) {
        if (c.writable && c.name == "Gain") gainInfo = c;
        if (c.writable && c.name == "Exposure") expInfo = c;
    }
    // (the boxes are the Cameras page's: every control the camera has)
    camerasPage_->first()->controls()->set(camControls_, [this](const std::string& name) { return cam_->control(name); });
    controlBoxes_ = camerasPage_->first()->controls()->boxes();
    gain_->setEnabled(gainInfo.has_value());
    fullBar_->gain->setEnabled(gainInfo.has_value());
    fullBar_->exposure->setEnabled(expInfo.has_value());
    if (gainInfo) {
        const QSignalBlocker b(gain_), b2(fullBar_->gain);
        gain_->setRange(static_cast<int>(gainInfo->min), static_cast<int>(gainInfo->max));
        fullBar_->gain->setRange(gain_->minimum(), gain_->maximum());
        const int g = static_cast<int>(cam_->control("Gain").value_or(gainInfo->min));
        gain_->setValue(g);
        gainValue_->setText(QString::number(g));
        fullBar_->gain->setValue(g);
        fullBar_->gainValue->setText(QString::number(g));
    }
    exposure_->setEnabled(expInfo.has_value());
    if (expInfo) {
        expMin_ = std::max(1.0, expInfo->min);
        expMax_ = std::clamp(expInfo->max, expMin_ * 2, 60e6);
        expRange_->setText(QString("%1 – %2").arg(formatExposure(expMin_), formatExposure(expMax_)));
        syncControlWidgets("Exposure", cam_->control("Exposure").value_or(10000));
    }
    // gain landmarks as one-click presets under the gain slider
    auto* gl = gainPresets_->layout();
    while (auto* item = gl->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    std::vector<std::pair<double, std::optional<double>>> seen;   // drivers repeat values under different names
    for (const auto& m : cam_->gainLandmarks()) {
        if (!m.gain) continue;
        if (std::find(seen.begin(), seen.end(), std::pair{*m.gain, m.offset}) != seen.end()) continue;
        seen.emplace_back(*m.gain, m.offset);
        auto* b = theme::button(QString("%1 %2").arg(landmarkShort(m.kind)).arg(*m.gain));
        b->setStyleSheet(QString("QPushButton { background: transparent; border: 1px solid %1; border-radius: 10px; padding: 2px 8px; color: %2; "
                                 "font-size: 11px; min-height: 0; }")
                             .arg(theme::kControlLine.name(), theme::kMuted.name()));
        b->setToolTip(QString::fromStdString(m.label) + (m.offset ? QString(" · offset %1").arg(*m.offset) : QString()));
        connect(b, &QPushButton::clicked, this, [this, g = *m.gain, o = m.offset] {
            gain_->setValue(static_cast<int>(g));
            if (o)
                if (auto it = controlBoxes_.find("Offset"); it != controlBoxes_.end()) it->second->setValue(*o);
        });
        gl->addWidget(b);
    }
}

/// Keep the slider, its label and the "All controls" box showing the same value.
void MainWindow::syncControlWidgets(const std::string& name, double value) {
    if (name == "Gain") {
        const QSignalBlocker b(gain_), b2(fullBar_->gain);
        gain_->setValue(static_cast<int>(value));
        gainValue_->setText(QString::number(static_cast<int>(value)));
        fullBar_->gain->setValue(static_cast<int>(value));
        fullBar_->gainValue->setText(gainValue_->text());
    } else if (name == "Exposure") {
        const QSignalBlocker b(exposure_), b2(fullBar_->exposure);
        exposure_->setValue(exposureToSlider(value, expMin_, expMax_));
        fullBar_->exposure->setValue(exposure_->value());
        expValue_->setText(formatExposure(value));
        fullBar_->expValue->setText(expValue_->text());
        expMaxFps_->setText(QString("max %1 fps").arg(1e6 / value, 0, 'f', value < 1e5 ? 0 : 2));
    }
    if (auto it = controlBoxes_.find(name); it != controlBoxes_.end() && it->second->value() != value) {
        const QSignalBlocker b(it->second);
        it->second->setValue(value);
    }
}

void MainWindow::setControl(const std::string& name, double value) {
    if (!cam_) return;
    qInfo().noquote() << "control:" << QString::fromStdString(name) << "=" << value << (controlOrigin_ ? "(from a viewer)" : "");
    if (name == "Exposure" || name == "Gain" || name == "Offset") pictureChange_.start();
    syncControlWidgets(name, value);
    if (server_ && !remote_) server_->broadcastControl(QString::fromStdString(name), value, controlOrigin_);
    if (session_) {
        session_->post([name, value](ICamera& c) { c.setControl(name, value); });
        return;
    }
    try {
        cam_->setControl(name, value);
    } catch (const std::exception& e) {
        message(QString("%1: %2").arg(QString::fromStdString(name), e.what()));
    }
}

void MainWindow::applyFormat(std::optional<QSize> size, std::optional<int> bits, std::optional<int> readout) {
    if (!cam_ || recording_) return;
    if (remote_) {   // the server applies it and sends the new State
        QJsonObject req;
        if (size) req["width"] = size->width(), req["height"] = size->height();
        if (bits) req["bits"] = *bits;
        if (readout) req["readout"] = *readout;
        if (roiCentreDirty_) req["centre"] = roiCentre_ ? QJsonValue(QJsonArray{roiCentre_->x(), roiCentre_->y()}) : QJsonValue(QJsonValue::Null);
        roiCentreDirty_ = false;
        qInfo().noquote() << "format: asking" << remote_->serverName() << "for" << QJsonDocument(req).toJson(QJsonDocument::Compact);
        remote_->sendFormat(req);
        return;
    }
    qInfo().noquote() << "format:" << (size ? QString("%1x%2").arg(size->width()).arg(size->height()) : QString("size same")) << "·"
                      << (bits ? QString("%1-bit").arg(*bits) : QString("bits same")) << "·"
                      << (readout ? QString("readout %1").arg(*readout) : QString("readout same"));
    stopSession();
    try {
        if (readout && *readout != cam_->readoutMode()) cam_->setReadoutMode(*readout);
        if (bits) cam_->setBitDepth(*bits);
        const auto& info = cam_->info();
        const Roi cur = cam_->roi();
        const QSize s = size.value_or(QSize(cur.width, cur.height));
        // centred (on the chosen point, else the sensor), on offsets every driver accepts (multiple of 8 across, even
        // down; keeps the Bayer phase)
        const QPoint c = roiCentre_.value_or(QPoint(info.sensorWidth / 2, info.sensorHeight / 2));
        const int x = std::clamp(c.x() - s.width() / 2, 0, info.sensorWidth - s.width()) / 8 * 8;
        const int y = std::clamp(c.y() - s.height() / 2, 0, info.sensorHeight - s.height()) / 2 * 2;
        cam_->setRoi({x, y, s.width(), s.height(), 1});
    } catch (const std::exception& e) {
        message(e.what());
    }
    populateCameraUi();
    startSession(false);
}

void MainWindow::centreRoiOn(QPointF img) {
    if (!cam_ || recording_) return;
    const Roi cur = cam_->roi();
    roiCentre_ = QPoint(cur.x + static_cast<int>(img.x()), cur.y + static_cast<int>(img.y()));
    roiCentreDirty_ = true;
    const auto& info = cam_->info();
    QSize size(cur.width, cur.height);
    if (cur.width >= info.sensorWidth && cur.height >= info.sensorHeight)   // full frame can't move: a crop that can
        size = QSize(std::min(1040, info.sensorWidth / 2 / 8 * 8), std::min(560, info.sensorHeight / 2 / 2 * 2));
    applyFormat(size);
}

void MainWindow::applyRoiBoxes() {
    if (!cam_ || recording_) return;
    const Roi r = cam_->roi();
    const bool sized = roiW_->value() != r.width || roiH_->value() != r.height, placed = roiX_->value() != r.x || roiY_->value() != r.y;
    if (!sized && !placed) return;   // (a box left as it was)
    // a new size alone stays centred where the frame was; a place given is where it goes
    QString roi = QString("%1x%2").arg(roiW_->value()).arg(roiH_->value());
    if (placed) roi += QString("+%1+%2").arg(roiX_->value()).arg(roiY_->value());
    if (const QString why = setNamed("Roi", roi); !why.isEmpty()) message("ROI: " + why);
    updateRoiInfo();   // (what the camera has now: it rounds, and stops at the sensor's edge)
}

int MainWindow::limit() const {
    const int v = limit_->currentData().toInt();
    return v == kLimitOther ? 0 : v;
}

void MainWindow::setLimit(int value) {
    int at = limit_->findData(value);
    if (at < 0) {   // none of the list's: a line of its own, above "Other…" and its rule
        at = limit_->findData(kLimitOther) - 1;
        limit_->insertItem(at, value > 0 ? QString("%1 s").arg(value) : QString("%1 frames").arg(thousands(-value)), value);
    }
    limit_->setCurrentIndex(at);
    limitOther_->setVisible(false);
}

QWidget* MainWindow::buildAutomationBar() {
    // What runs by itself, whoever started it (a button here, or a script through the control port): in view on every
    // tab and page while it runs, with the one button that ends it.
    autoBar_ = new QFrame;
    autoBar_->setObjectName("autoBar");
    autoBar_->setStyleSheet(QString("QFrame#autoBar { background: %1; border-bottom: 1px solid %2; }").arg(theme::kAccentBg.name(), theme::kAccentLine.name()));
    auto* h = new QHBoxLayout(autoBar_);
    h->setContentsMargins(16, 6, 16, 6);
    h->setSpacing(12);
    autoText_ = new QLabel;
    autoText_->setStyleSheet(QString("color: %1;").arg(theme::kAccent.name()));
    auto* stop = theme::button("Stop", "stop");
    stop->setToolTip("End what is running: a sweep puts the focuser back, a recording is saved");
    h->addWidget(autoText_, 1);
    h->addWidget(stop);
    connect(stop, &QPushButton::clicked, this, [this] { automation_->stop(); });
    autoBar_->setVisible(false);
    return autoBar_;
}

void MainWindow::showGate() {
    const bool waiting = automation_->progress().value("running").toString() == "gate";
    gate_->setText(waiting ? "Stop waiting" : "Record when steady");
    gate_->setEnabled(waiting || (cam_ && !recording_ && !automation_->busy()));
}

void MainWindow::showAutomation() {
    const bool busy = automation_->busy();
    autoText_->setText(automation_->describe());
    autoBar_->setVisible(busy);
    // (one thing at a time: what runs would be undone by another that measures and moves)
    autoExpose_->setEnabled(!busy);
    centreTarget_->setEnabled(!busy);
    if (busy) qInfo().noquote() << "automation:" << automation_->describe();
}

void MainWindow::goToBody(const QString& body) {
    QJsonObject request{{"arg", body}};
    if (body == "Sun") {
        if (unattended_ || QMessageBox::question(this, "SlopCap", "Go to the Sun?\n\nOnly with a solar filter over the whole aperture, and the finder "
                                                                   "covered or filtered too.") != QMessageBox::Yes)
            return;
        request["sun"] = "yes";
    }
    automation_->goTo(request, [this](const QJsonObject& r) {
        message(r["ok"].toBool() ? QString("The mount is at %1").arg(r["to"].toString()) : "Go to: " + r["error"].toString());
    });
}

namespace {
QString profileName(const QString& text) { return text.trimmed().isEmpty() ? QString("none") : sanitize(text.trimmed()); }
}  // namespace

void MainWindow::storeProfile(QSettings& st) const {
    if (!profileKnown_ || !cam_ || remote_) return;
    st.beginGroup("cameras/" + cameraKey() + "/profiles/" + profileName(profileTarget_));
    const Roi r = cam_->roi();
    st.setValue("roi", QSize(r.width, r.height));
    st.beginGroup(profileName(profileFilter_));
    for (const auto& [name, box] : controlBoxes_)
        if (rememberedControl(name)) st.setValue("controls/" + QString::fromStdString(name), box->value());
    st.endGroup();
    st.endGroup();
}

void MainWindow::followProfile() {
    if (!profiles_ || !profiles_->isChecked() || !cam_ || remote_ || recording_) return;
    // a name being typed is no name yet; one picked from the list is, though the box keeps the keyboard
    for (auto* box : {target_, filter_})
        if (box->lineEdit() && box->lineEdit()->hasFocus() && box->lineEdit()->isModified()) return;
    const QString target = target_->currentText().trimmed(), filter = filter_->currentText().trimmed();
    if (profileKnown_ && target == profileTarget_ && filter == profileFilter_) return;
    QSettings st;
    storeProfile(st);
    const bool first = !profileKnown_, anotherTarget = profileKnown_ && target != profileTarget_;
    profileTarget_ = target, profileFilter_ = filter, profileKnown_ = true;
    if (first) return;   // (the camera has its settings of last time: they are this target and filter's)
    st.beginGroup("cameras/" + cameraKey() + "/profiles/" + profileName(target));
    // the frame's size goes with the target; its place is found again by whoever centres it
    if (anotherTarget) {
        const QSize size = st.value("roi").toSize();
        const Roi r = cam_->roi();
        if (size.isValid() && !size.isEmpty() && (size.width() != r.width || size.height() != r.height)) applyFormat(size);
    }
    st.beginGroup(profileName(filter) + "/controls");
    const QStringList kept = st.childKeys();
    int put = 0;
    for (const QString& key : kept)
        if (controlBoxes_.contains(key.toStdString()) && rememberedControl(key.toStdString())) {
            setControl(key.toStdString(), st.value(key).toDouble());
            ++put;
        }
    if (put) message(QString("%1%2: the settings it was last used with").arg(target.isEmpty() ? QString("No target") : target, filter.isEmpty() ? QString() : " · " + filter));
}

void MainWindow::syncOn(const QString& name, std::optional<std::pair<double, double>> raDec) {
    if (!unattended_ && QMessageBox::question(this, "SlopCap",
                                              QString("Tell the mount that it points at %1 now?\n\nWith %1 centred in the camera: the mount's gotos "
                                                      "land on what it is told here.")
                                                  .arg(name)) != QMessageBox::Yes)
        return;
    QJsonObject request{{"arg", name}};
    if (raDec) request["ra"] = raDec->first, request["dec"] = raDec->second;
    automation_->sync(request, [this](const QJsonObject& r) {
        message(r["ok"].toBool() ? QString("The mount was told that it points at %1").arg(r["body"].toString()) : "Sync: " + r["error"].toString());
    });
}

QStringList MainWindow::tonightExtra(const analysis::BodyPlan& b, const analysis::NightPlan& night) const {
    QStringList out;
    if (b.body == analysis::Body::Jupiter) {
        // what happens while it stands at least 15 degrees up
        double from = 0, to = 0;
        for (const auto& pt : b.curve)
            if (pt.altitudeDeg >= 15) {
                if (from == 0) from = pt.jdUtc;
                to = pt.jdUtc;
            }
        if (from == 0 || to <= from) return out;
        analysis::JupiterEventOptions o;
        o.eclipses = o.occultations = false;   // (the ones to plan a recording round: on the disc)
        o.redSpotWindowDeg = 0;
        QStringList said;
        for (const auto& e : analysis::jupiterEvents(from, to, o)) {
            QString text = QString::fromStdString(e.text);
            if (e.kind == analysis::SkyEventKind::RedSpotTransit) text = "the Red Spot crosses the middle";
            else text[0] = text[0].toLower();
            said << QString("%1 %2").arg(tonightPage_->timeText(e.jdUtc), text);
        }
        if (!said.isEmpty()) {
            const analysis::RedSpot spot;
            out << QString("While it is up: %1.").arg(said.join(", "));
            out << QString("(The Red Spot taken at %1° in System II on %2: check a current value before relying on its times.)")
                       .arg(std::lround(spot.longitudeAt(b.highestJd)))
                       .arg(QDateTime::fromMSecsSinceEpoch(std::llround((spot.epochJd - 2440587.5) * 86400000.0), QTimeZone::UTC).toString("d MMM yyyy"));
        }
    }
    if (b.body == analysis::Body::Moon && b.atHighest.colongitudeDeg) {
        analysis::TerminatorOptions o;
        o.limit = 6;
        o.librationLongitudeDeg = b.atHighest.librationLongitudeDeg;
        o.librationLatitudeDeg = b.atHighest.librationLatitudeDeg;
        const auto features = analysis::featuresNearTerminator(*b.atHighest.colongitudeDeg, o);
        QStringList names;
        for (const auto& f : features) names << QString::fromUtf8(f.feature->name);
        if (!names.isEmpty())
            out << QString("On the %1 terminator: %2.").arg(features.front().terminator == analysis::Terminator::Morning ? "morning" : "evening", names.join(", "));
    }
    (void)night;
    return out;
}

void MainWindow::updatePlanning() {
    if (!tonightPage_) return;
    std::optional<analysis::Site> site;
    QString name;
    if (settings_.latitude && settings_.longitude) {
        site = analysis::Site{*settings_.latitude, *settings_.longitude};
        if (const int at = siteAt(settings_.sites, *settings_.latitude, *settings_.longitude); at >= 0) name = settings_.sites[at].name;
    }
    tonightPage_->setSite(site, name);
    skyPage_->setSite(settings_.latitude, settings_.longitude);
    skyPage_->setMountReady(mount_->ready());
    TonightPage::Optics optics{settings_.focalLengthMm, settings_.focalRatio, 0, 1};
    if (cam_) optics.pixelUm = cam_->info().pixelUm, optics.binning = std::max(1, cam_->roi().bin);
    tonightPage_->setOptics(optics);
    tonightPage_->setMountReady(mount_->ready());
}

void MainWindow::showBodies() {
    const double jd = analysis::julianDate(std::chrono::system_clock::now());
    QList<MountSection::Body> lines;
    for (const QString& name : sky::bodies()) {
        const auto p = sky::place(name, jd, settings_.latitude, settings_.longitude);
        if (!p) continue;
        MountSection::Body b{name, name, true};
        if (p->altitude) {
            b.up = *p->altitude > 0;
            b.text = b.up ? QString("%1 · %2° up").arg(name).arg(std::lround(*p->altitude)) : QString("%1 · below the horizon").arg(name);
        }
        if (name == "Sun" && b.up) b.text += " · solar filter!";
        lines << b;
    }
    mountSection_->setBodies(lines);
}

void MainWindow::showHold() {
    const bool on = automation_->holding();
    {
        const QSignalBlocker block(holdTarget_);
        holdTarget_->setChecked(on);
    }
    tHold_->setVisible(on);
    tHold_->setText(on ? "Hold: " + automation_->describeHold() : QString());
}

void MainWindow::updateRoiInfo() {
    if (!cam_) return;
    const Roi r = cam_->roi();
    const auto& info = cam_->info();
    roiSize_->setText(QString("%1 × %2").arg(r.width).arg(r.height));
    const auto put = [](QSpinBox* box, int low, int high, int step, int value) {
        const QSignalBlocker block(box);
        box->setRange(low, std::max(low, high));
        box->setSingleStep(step);
        box->setValue(value);
    };
    put(roiW_, 16, info.sensorWidth, 8, r.width);
    put(roiH_, 16, info.sensorHeight, 2, r.height);
    put(roiX_, 0, info.sensorWidth - r.width, 8, r.x);
    put(roiY_, 0, info.sensorHeight - r.height, 2, r.y);
    roiOffset_->setText(QString("offset %1, %2 · sensor %3 × %4").arg(r.x).arg(r.y).arg(info.sensorWidth).arg(info.sensorHeight));
    sFrame_->setText(QString("%1×%2 · %3-bit").arg(r.width).arg(r.height).arg(cam_->bitDepth()));
}

// ================================================================ session log: devices

void MainWindow::logDevices() {
    auto& indi = focus_->indi();
    auto text = [&indi](const QString& dev, const QString& name) {
        QStringList parts;
        if (const auto* p = indi.property(dev, name))
            for (const auto& e : p->order) parts << e + "=" + p->elements.at(e).text;
        return parts.join(' ');
    };
    connect(&indi, &devices::IndiClient::serverConnected, this, [this] { qInfo().noquote() << "indi: connected to" << focus_->server(); });
    connect(&indi, &devices::IndiClient::serverDisconnected, this, [] { qWarning().noquote() << "indi: disconnected"; });
    connect(&indi, &devices::IndiClient::errorOccurred, this, [](const QString& e) { qWarning().noquote() << "indi: error:" << e; });
    // Driver messages carry the reasons things fail ("Failed to connect to port /dev/ttyUSB0", "Error reading ...").
    connect(&indi, &devices::IndiClient::message, this, [](const QString& dev, const QString& m) { qInfo().noquote() << "indi:" << dev << "says:" << m; });
    connect(&indi, &devices::IndiClient::propertyDefined, this, [text](const QString& dev, const QString& name) {
        if (name == "DRIVER_INFO" || name == "DEVICE_PORT" || name == "CONNECTION")
            qInfo().noquote() << "indi:" << dev << name << text(dev, name);
    });
    connect(&indi, &devices::IndiClient::propertyUpdated, this, [&indi, text](const QString& dev, const QString& name) {
        const auto* p = indi.property(dev, name);
        if (!p) return;
        if (p->state == "Alert") qWarning().noquote() << "indi:" << dev << name << "Alert" << text(dev, name);
        else if (name == "DEVICE_PORT" || name == "CONNECTION") qInfo().noquote() << "indi:" << dev << name << p->state << text(dev, name);
    });

    auto& f = focus_->focuser();
    connect(&f, &devices::Focuser::readyChanged, this, [this](bool ok) {
        const auto& fo = focus_->focuser();
        qInfo().noquote() << "focuser:" << (ok ? "ready" : "not ready") << fo.device() << "at" << fo.position() << "of" << fo.maxPosition()
                          << "· backlash" << fo.backlash() << (fo.approachOutward() ? "outward" : "inward");
    });
    connect(&f, &devices::Focuser::arrived, this, [](int pos) { qInfo().noquote() << "focuser: arrived at" << pos; });
    connect(&f, &devices::Focuser::failed, this, [](const QString& why) { qWarning().noquote() << "focuser: failed:" << why; });
    connect(focus_, &FocusController::sweepProgress, this, [](const QString& t) {
        if (!t.contains(" · frame ")) qInfo().noquote() << "sweep:" << t;   // (not a line a frame: the moves and how it ended)
    });
    connect(focus_, &FocusController::sweepStateChanged, this, [this](bool running) {
        const auto& s = focus_->sweepSettings();
        qInfo().noquote() << "sweep:" << (running ? "started" : "ended") << "· from" << s.from << "to" << s.to << "step" << s.step << "·" << s.frames
                          << "frames, settle" << s.settleMs << "ms · start position" << focus_->sweepStart();
    });

    connect(mount_, &devices::Mount::readyChanged, this, [this](bool ok) {
        qInfo().noquote() << "mount:" << (ok ? "ready" : "not ready") << mount_->device() << "· RA" << mount_->ra() << "Dec" << mount_->dec()
                          << "· pulses" << (mount_->canPulse() ? "yes" : "no");
    });
    connect(mount_, &devices::Mount::failed, this, [](const QString& why) { qWarning().noquote() << "mount: failed:" << why; });

    connect(wheel_, &devices::FilterWheel::readyChanged, this, [this](bool ok) {
        qInfo().noquote() << "wheel:" << (ok ? "ready" : "closed") << wheel_->spec() << wheel_->model() << "· slots" << wheel_->names().join(',');
    });
    connect(wheel_, &devices::FilterWheel::arrived, this, [this](int slot) {
        qInfo().noquote() << "wheel: at slot" << slot + 1 << wheel_->name(slot);
        pictureChange_.start();
    });
    connect(wheel_, &devices::FilterWheel::failed, this, [](const QString& why) { qWarning().noquote() << "wheel: failed:" << why; });
}

void MainWindow::openWheel(const QString& spec) {
    QSettings().setValue("wheel/spec", spec);
    wheel_->open(spec);
}

void MainWindow::followWheel() {
    const QString text = filter_->currentText();
    const QStringList items = wheel_->ready() ? QStringList{""} + wheel_->names() : kFilters;
    const int at = wheel_->ready() ? wheel_->position() : -1;
    {
        const QSignalBlocker block(filter_);
        QStringList now;
        for (int i = 0; i < filter_->count(); ++i) now << filter_->itemText(i);
        if (now != items) {
            filter_->clear();
            filter_->addItems(items);
        }
        filter_->setCurrentText(at >= 0 ? wheel_->name(at) : text);
    }
    updateStats();
}

// ================================================================ automatic target

bool MainWindow::isAutoTarget() const { return target_->currentText().trimmed().compare("Auto", Qt::CaseInsensitive) == 0; }

QString MainWindow::targetName() const {
    if (!isAutoTarget()) return target_->currentText().trimmed();
    return autoName_.isEmpty() ? "Target" : autoName_;
}

void MainWindow::runAutoTarget(const LatestFrame::Frame& f) {
    analysis::IdentifyInput in;
    in.image = analysis::measureTarget(f.pixels, f.info.roi.width, f.info.roi.height, f.info.bitDepth, cam_->info().bayer);
    in.jdUtc = analysis::julianDate(f.info.timestamp);
    if (settings_.focalLengthMm > 0 && cam_->info().pixelUm > 0)
        in.arcsecPerPixel = 206.265 * cam_->info().pixelUm * std::max(1, f.info.roi.bin) / settings_.focalLengthMm;
    // Not the mount: it may not be connected, and an unaligned mount's coordinates mislead.
    if (settings_.latitude && settings_.longitude) in.site = analysis::Site{*settings_.latitude, *settings_.longitude};
    const auto id = analysis::identifyTarget(in);

    // The name: the body when it's decided, "Target" when it isn't, nothing without a target.
    const QString name = id.body ? QString(analysis::bodyName(*id.body)) : id.candidates.empty() || !in.image.found ? QString() : "Target";
    QString detail = id.body ? QString::fromStdString(id.summary) : QString::fromStdString(analysis::candidatesText(id.candidates));
    if (!id.body && in.image.found) {
        QStringList need;
        if (!in.arcsecPerPixel) need << "the focal length";
        if (!in.site) need << "the site";
        if (!need.isEmpty()) need.back() += " (Options)";
        if (!need.isEmpty()) detail += " — " + need.join(" or ") + " would help";
    }
    QStringList notes;
    for (const auto& n : id.notes) notes << QString::fromStdString(n);
    autoNotes_ = notes.join("\n");

    // A new answer must hold for two runs in a row before it replaces the old one (seeing, a passing cloud).
    const QString before = autoName_;
    if (name == autoName_ || autoName_.isEmpty()) {
        autoName_ = name;
        autoDetail_ = detail;
        pendingAutoName_.clear();
    } else if (name == pendingAutoName_) {
        autoName_ = name;
        autoDetail_ = detail;
        pendingAutoName_.clear();
    } else {
        pendingAutoName_ = name;
    }
    if (autoName_ != before)
        qInfo().noquote() << "target: auto" << (autoName_.isEmpty() ? "(none)" : autoName_) << "·" << autoDetail_ << "· features: diameter"
                          << in.image.diameterPx << "px, elongation" << in.image.elongation << ", symmetry" << in.image.symmetry << ", limb"
                          << in.image.limbRatio << ", clipped" << in.image.clipped << ", ln R/B"
                          << (analysis::colourIndex(in.image) ? QString::number(*analysis::colourIndex(in.image), 'f', 2) : "-") << "· steps:"
                          << notes.join(" | ");
    updateAutoTarget();
}

void MainWindow::updateAutoTarget() {
    if (!tAuto_) return;
    tAuto_->setVisible(isAutoTarget());
    if (!isAutoTarget()) return;
    if (!cam_) tAuto_->setText("Auto: connect a camera");
    else if (autoName_.isEmpty()) tAuto_->setText("Auto: no target yet");
    else if (autoName_ == "Target") tAuto_->setText("Auto: undecided · " + autoDetail_.toHtmlEscaped());
    else tAuto_->setText(QString("Auto: <b>%1</b>%2").arg(autoName_, autoDetail_.isEmpty() ? "" : " · " + autoDetail_.toHtmlEscaped()));
    tAuto_->setToolTip(autoNotes_);
    updateStats();
}

void MainWindow::updateTargetInfo() {
    targetInfoDirty_ = false;
    const auto& l = focus_->live();
    const auto& s = l.last;
    if (s.channels == 0) {
        for (auto* lab : {tCentre_, tMargin_, tDisc_, tDisp_}) lab->setText("—");
        sSharp_->setText("—");
        sDisp_->setText("—");
        preview_->setOverlay("target", {});
        return;
    }
    const int c = s.channels == 3 ? 1 : 0;
    const double cx = s.ch[static_cast<std::size_t>(c)].cx, cy = s.ch[static_cast<std::size_t>(c)].cy;
    tCentre_->setText(QString("%1, %2").arg(cx, 0, 'f', 0).arg(cy, 0, 'f', 0));
    const int margin = std::min({s.targetX0, s.targetY0, l.frameWidth - s.targetX1, l.frameHeight - s.targetY1});
    const double frac = static_cast<double>(margin) / std::max(1, std::min(l.frameWidth, l.frameHeight));
    tMargin_->setText(QString("%1 px").arg(std::max(0, margin)));
    theme::setStyleIfChanged(tMargin_, QString("color: %1").arg((frac > 0.1 ? theme::kGood : frac > 0.03 ? theme::kAccent : theme::kRecText).name()));
    tDisc_->setText(QString("%1 × %2 px").arg(s.targetX1 - s.targetX0).arg(s.targetY1 - s.targetY0));
    const QString disp = s.channels == 3 ? QString("%1, %2 px").arg(s.ch[0].cx - s.ch[2].cx, 0, 'f', 1).arg(s.ch[0].cy - s.ch[2].cy, 0, 'f', 1) : "—";
    tDisp_->setText(disp);
    sDisp_->setText(disp);
    sSharp_->setText(QString("%1").arg(l.fraction[static_cast<std::size_t>(c)], 0, 'f', 2));
    if (mode_ == Collimate || mode_ == Adc || !targetBox_->isChecked()) {
        preview_->setOverlay("target", {});
    } else {
        const QRectF box(s.targetX0, s.targetY0, s.targetX1 - s.targetX0, s.targetY1 - s.targetY0);
        const QString filter = filter_->currentText().trimmed();
        const QString text = QString("%1 · %2, %3 · %4 × %5 px")
                                 .arg(filter.isEmpty() ? targetName() : targetName() + " · " + filter)
                                 .arg(cx, 0, 'f', 0)
                                 .arg(cy, 0, 'f', 0)
                                 .arg(s.targetX1 - s.targetX0)
                                 .arg(s.targetY1 - s.targetY0);
        targetBoxText_ = text;
        preview_->setOverlay("target", [box, text](QPainter& p, double k) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(theme::kAccent, 1 / k, Qt::DashLine));
            p.drawRoundedRect(box, 4 / k, 4 / k);
            // label above the box, constant size on screen
            p.save();
            const QPointF at = p.transform().map(box.topLeft());
            p.resetTransform();
            QFont f = theme::monoFont();
            f.setPixelSize(11);
            p.setFont(f);
            const QFontMetricsF fm(f);
            const QRectF tag(at.x(), at.y() - 22, fm.horizontalAdvance(text) + 12, 18);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(13, 15, 18, 210));
            p.drawRoundedRect(tag, 3, 3);
            p.setPen(theme::kAccent);
            p.drawText(tag, Qt::AlignCenter, text);
            p.restore();
        });
    }
}

// ================================================================ settings

QString MainWindow::cameraKey() const {
    return cameraSettingsKey(cam_->info());
}

void MainWindow::saveSettings() const {
    QSettings st;
    st.setValue("window/geometry", saveGeometry());
    st.setValue("record/dir", outDir_);
    st.setValue("record/target", target_->currentText());
    st.setValue("record/filter", filter_->currentText());
    st.setValue("record/limit", limit());
    if (!camSpec_.isEmpty()) st.setValue("camera/last", camSpec_);
    st.setValue("focuser/spec", settings_.focuserSpec);
    st.setValue("focuser/server", settings_.indiServer);
    st.setValue("focuser/autoConnect", settings_.focuserAutoConnect);
    st.setValue("focuser/backlash", settings_.backlash);
    st.setValue("focuser/outward", settings_.approachOutward);
    st.setValue("mount/pulseMs", mountSection_->pulseMs());
    st.setValue("mount/spec", settings_.mountSpec);
    st.setValue("mount/autoConnect", settings_.mountAutoConnect);
    st.setValue("optics/focalRatio", settings_.focalRatio);
    st.setValue("optics/micronsPerStep", settings_.micronsPerStep);
    st.setValue("optics/focalLengthMm", settings_.focalLengthMm);
    if (settings_.latitude && settings_.longitude) {
        st.setValue("site/latitude", *settings_.latitude);
        st.setValue("site/longitude", *settings_.longitude);
    } else {
        st.remove("site");
    }
    st.remove("sites");
    st.beginWriteArray("sites", static_cast<int>(settings_.sites.size()));
    for (int i = 0; i < settings_.sites.size(); ++i) {
        st.setArrayIndex(i);
        st.setValue("name", settings_.sites[i].name);
        st.setValue("latitude", settings_.sites[i].latitude);
        st.setValue("longitude", settings_.sites[i].longitude);
    }
    st.endArray();
    st.setValue("focus/metric", analysis::metricName(focus_->liveMetric()));
    if (!cam_ || remote_) return;
    if (profiles_ && profiles_->isChecked()) storeProfile(st);
    st.beginGroup("cameras/" + cameraKey());
    const Roi r = cam_->roi();
    st.setValue("roi", QRect(r.x, r.y, r.width, r.height));
    st.setValue("bits", cam_->bitDepth());
    st.setValue("readout", cam_->readoutMode());
    for (const auto& [name, box] : controlBoxes_) {
        if (rememberedControl(name)) st.setValue("controls/" + QString::fromStdString(name), box->value());
        else st.remove("controls/" + QString::fromStdString(name));   // (what an earlier version kept)
    }
    st.endGroup();
}

void MainWindow::restoreCameraSettings() {
    QSettings st;
    st.beginGroup("cameras/" + cameraKey());
    try {
        if (st.contains("readout")) cam_->setReadoutMode(st.value("readout").toInt());
        if (st.contains("bits")) cam_->setBitDepth(st.value("bits").toInt());
        if (st.contains("roi")) {
            const QRect r = st.value("roi").toRect();
            cam_->setRoi({r.x(), r.y(), r.width(), r.height(), 1});
            const auto& info = cam_->info();
            // (the middle as applyFormat places a frame from it: QRect's own is a pixel short, and each start then
            // put the frame 8 pixels further left)
            if (r.width() < info.sensorWidth || r.height() < info.sensorHeight) roiCentre_ = QPoint(r.x() + r.width() / 2, r.y() + r.height() / 2);
        }
    } catch (const std::exception& e) {
        message(QString("Saved format not accepted: %1").arg(e.what()));
    }
    st.beginGroup("controls");
    for (const auto& key : st.childKeys()) {
        if (!rememberedControl(key.toStdString())) continue;
        try {
            cam_->setControl(key.toStdString(), st.value(key).toDouble());
        } catch (const std::exception&) {
            // controls differ between drivers / SDK versions: skip what this one doesn't take
        }
    }
}

void MainWindow::setOutputDir(const QString& dir) {
    outDir_ = dir;
    focus_->setOutputDir(dir);
    sessionPage_->setFolder(dir);
    updateStats();
}

// ================================================================ recording

QString MainWindow::fileStem(const QDateTime& utc) const {
    QString stem = winjupos(utc);
    if (!filter_->currentText().trimmed().isEmpty()) stem += "-" + sanitize(filter_->currentText().trimmed());
    stem += "-" + sanitize(targetName().isEmpty() ? "capture" : targetName());
    return recTag_.isEmpty() ? stem : stem + "-" + sanitize(recTag_);
}

void MainWindow::setRecordingTag(const QString& tag, const QList<QPair<QString, QString>>& notes) {
    recTag_ = tag;
    recNotes_ = notes;
    updateStats();   // (the next file's name)
}

void MainWindow::startSession(bool record) {
    if (!cam_) return;
    if (remote_) record = false;   // raw files stay on the server
    CaptureOptions opt;
    opt.preview = &tap_;
    opt.stack = bino_->tap();   // copies only while Binocular mode asks
    opt.solve = &solveTap_;     // copies only when a plate solve asks
    if (!remote_) opt.remote = &remoteTap_;   // copies only when a viewer's encoder asks
    if (server_) server_->setBayer(remote_ ? Bayer::None : cam_->info().bayer);
    if (record) {
        QDir dir(outDir_);
        if (!dir.mkpath(".")) {
            warn("Can't create " + outDir_);
            record = false;
        } else {
            recStartUtc_ = QDateTime::currentDateTimeUtc();
            recordingPath_ = unusedPath(dir.filePath(fileStem(recStartUtc_) + ".ser"));
            recControls_.clear();
            for (const auto& [name, box] : controlBoxes_) recControls_[name] = box->value();
            opt.output = recordingPath_.toStdString();
            opt.directIO = true;
            opt.ringBytes = testRingBytes_ ? testRingBytes_ : recordingRingBytes(cam_->frameBytes(), liveFps_, totalRam(), availableRam());
            opt.beforeWrite = testBeforeWrite_;
            opt.frameGate = frameGate_;
            diskBehindWarned_ = false;
            // a recording asked for by its count or length (record()) ends by that; any other by the Capture tab's limit
            if (recFrames_) opt.frameLimit = recFrames_;
            const int lim = limit();
            if (recSeconds_ > 0) opt.duration = std::chrono::milliseconds(static_cast<qint64>(recSeconds_ * 1000));
            else if (lim > 0 && !recFrames_) opt.duration = std::chrono::seconds(lim);
            else if (lim < 0 && !recFrames_) opt.frameLimit = static_cast<uint64_t>(-lim);
        }
    }
    session_ = std::make_unique<CaptureSession>(*cam_, opt);
    try {
        session_->start();
    } catch (const std::exception& e) {
        session_.reset();
        warn(QString("Could not start: %1").arg(e.what()));
        record = false;
    }
    recording_ = record && session_;
    if (session_) {
        const Roi r = cam_->roi();
        QStringList controls;
        for (const auto& [name, box] : controlBoxes_) controls << QString("%1=%2").arg(QString::fromStdString(name)).arg(box->value());
        qInfo().noquote() << (recording_ ? "record: start" : "preview: start") << (recording_ ? recordingPath_ : QString()) << "· ROI"
                          << r.width << "x" << r.height << "+" << r.x << "," << r.y << "bin" << r.bin << "·" << cam_->bitDepth() << "-bit ·"
                          << "target" << targetName() << "· filter" << filter_->currentText() << "·" << controls.join(' ')
                          << (recording_ ? QString("· buffer %1 MB (%2)")
                                                   .arg(opt.ringBytes >> 20)
                                                   .arg(liveFps_ > 0 ? QString("%1 s at %2 fps").arg(static_cast<double>(opt.ringBytes) / static_cast<double>(cam_->frameBytes()) / liveFps_, 0, 'f', 1).arg(liveFps_, 0, 'f', 1)
                                                                     : QString("frame rate not known yet: the most allowed"))
                                         : QString());
        statsLogTick_ = 0;
        recoveriesSeen_ = 0;
        statsCpu_.start();
        preview_->setSource(&tap_, cam_->info().bayer);
        bino_->setFirstCamera(cam_.get());
    }
    for (auto* w : std::initializer_list<QWidget*>{roiPreset_, roiCentreBtn_, roiMax_, roiW_, roiH_, roiX_, roiY_, bitsBox_, highSpeed_, readout_})
        w->setEnabled(!recording_);
    record_->setProperty("variant", recording_ ? "stop" : "record");
    record_->setText(recording_ ? "■  Stop · 00:00" : "●  Record");
    theme::restyle(record_);
    updateRoiInfo();
    updateStats();
    updateCameraFacts();   // (the Cameras page: previewing, or recording, from now)
}

void MainWindow::stopSession() {
    preview_->setSource(nullptr, Bayer::None);
    if (!session_) return;
    session_->stop();
    const auto s = session_->stats();
    // seconds, fps and cpu cover the capture; the writer may need a while longer for what's still buffered (the drain)
    qInfo().noquote() << (recording_ ? "record: stop" : "preview: stop") << QString::fromStdString(std::format(
                             "· {} delivered, {} written, {:.1f} s, {:.1f} fps, dropped camera {} disk {}, ring peak {}/{}, {:.0f} MB/s, "
                             "write p50 {} us p99 {} us max {} us, cpu {:.2f} cores{}{}",
                             s.delivered, s.written, s.seconds, s.captureFps, s.cameraDropped, s.ringDropped, s.ringHighWater,
                             s.ringCapacity, s.writeMBps, s.writeP50Us, s.writeP99Us, s.writeMaxUs, s.cpuCores,
                             s.drainSeconds >= 0.05 ? std::format(", drain {:.1f} s", s.drainSeconds) : "",
                             s.error.empty() ? "" : " · error: " + s.error));
    if (recording_ && s.written > 0) {
        // WinJUPOS wants the mid-capture time in the name: rename now that the length is known.
        const QDateTime mid = recStartUtc_.addMSecs(static_cast<qint64>(s.seconds * 500));
        const QString named = unusedPath(QFileInfo(recordingPath_).path() + "/" + fileStem(mid) + ".ser", recordingPath_);
        if (named != recordingPath_ && QFile::rename(recordingPath_, named)) recordingPath_ = named;
        writeSidecar(recordingPath_, s, mid);
        // (the name it keeps: the one logged at the start was the start's)
        qInfo().noquote() << "record: saved" << QDir::toNativeSeparators(recordingPath_) << "·" << s.written << "frames";
        message(QString::fromStdString(std::format("Saved {} frames ({:.1f} s), dropped {} / {}{} → ", s.written, s.seconds, s.cameraDropped,
                                                   s.ringDropped, s.error.empty() ? "" : " — " + s.error)) +
                QFileInfo(recordingPath_).fileName());
    }
    session_.reset();
    const bool wasRecording = recording_;
    recording_ = false;
    record_->setProperty("variant", "record");
    record_->setText("●  Record");
    theme::restyle(record_);
    recBadge_->hide();
    if (wasRecording) {
        if (!s.error.empty()) noteFailure("Recording: " + QString::fromStdString(s.error));
        QJsonObject what{{"file", s.written > 0 ? QFileInfo(recordingPath_).fileName() : QString()},
                         {"path", s.written > 0 ? QDir::toNativeSeparators(recordingPath_) : QString()},
                         {"frames", static_cast<qint64>(s.written)},
                         {"seconds", s.seconds},
                         {"fps", s.captureFps},
                         {"droppedCamera", static_cast<qint64>(s.cameraDropped)},
                         {"droppedDisk", static_cast<qint64>(s.ringDropped)}};
        if (!s.error.empty()) what["error"] = QString::fromStdString(s.error);
        emit recordingEnded(what);
    }
}

void MainWindow::toggleRecording() {
    if (!cam_ || (!remote_ && cam_->info().stills)) return;   // (Ctrl+R: the button is off for a stills camera)
    if (remote_) {
        const bool on = !remote_->status()["recording"].toBool();
        qInfo().noquote() << "record: asking" << remote_->serverName() << "to" << (on ? "start" : "stop");
        remote_->sendRecord(on);
        return;
    }
    const bool start = !recording_;
    stopSession();
    startSession(start);
}

void MainWindow::writeSidecar(const QString& serPath, const CaptureStats& s, const QDateTime& mid) const {
    QFile f(QFileInfo(serPath).path() + "/" + QFileInfo(serPath).completeBaseName() + ".txt");
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return;
    QTextStream o(&f);
    const auto& info = cam_->info();
    const Roi r = cam_->roi();
    const QDateTime end = recStartUtc_.addMSecs(static_cast<qint64>(s.seconds * 1000));
    o << "SlopCap capture\n";
    o << "File=" << QFileInfo(serPath).fileName() << "\n";
    o << "Target=" << targetName() << "\n";
    if (isAutoTarget()) o << "TargetAuto=" << autoDetail_ << "\n";
    if (!filter_->currentText().isEmpty()) o << "Filter=" << filter_->currentText() << "\n";
    o << "Camera=" << QString::fromStdString(info.vendor + " " + info.model) << "\n";
    o << "Serial=" << QString::fromStdString(info.serial) << "\n";
    o << "Start(UT)=" << recStartUtc_.toString(Qt::ISODateWithMs) << "\n";
    o << "Mid(UT)=" << mid.toString(Qt::ISODateWithMs) << "\n";
    o << "End(UT)=" << end.toString(Qt::ISODateWithMs) << "\n";
    o << "Duration=" << QString::number(s.seconds, 'f', 3) << " s\n";
    o << "Frames=" << s.written << "\n";
    o << "FPS=" << QString::number(s.captureFps, 'f', 2) << "\n";
    o << "Dropped(camera)=" << s.cameraDropped << "\n";
    o << "Dropped(disk)=" << s.ringDropped << "\n";
    if (s.recoveries) o << "Camera reopened=" << s.recoveries << " (it froze: a gap in the timestamps each time)\n";
    if (frameGate_) {   // only the sharpest were written: Frames= is what is on disk, out of Delivered=
        o << "FrameGate=" << QString::fromStdString(frameGate_->describe()) << " (2x2-binned Laplacian, rolling)\n";
        o << "Delivered=" << s.delivered << "\n";
        o << "Gated=" << s.gated << "\n";
    }
    o << "ROI=" << r.width << "x" << r.height << "\n";
    o << "ROI(Offset)=" << r.x << "x" << r.y << "\n";
    o << "BitDepth=" << cam_->bitDepth() << "\n";
    // 16-bit samples are MSB-aligned (the SER header says 16): what the sensor's ADC really delivers
    if (cam_->bitDepth() > 8 && info.adcBits) o << "ADCBits=" << *info.adcBits << "\n";
    o << "Bayer=" << bayerName(info.bayer) << "\n";
    const auto modes = cam_->readoutModes();
    if (!modes.empty()) o << "Readout=" << QString::fromStdString(modes[static_cast<std::size_t>(std::clamp(cam_->readoutMode(), 0, static_cast<int>(modes.size()) - 1))].name) << "\n";
    for (const auto& [name, val] : recControls_) o << QString::fromStdString(name) << "=" << val << "\n";
    if (focus_->focuser().ready()) o << "Focuser position=" << focus_->focuser().position() << "\n";
    if (mount_->hasCoords())
        o << "Mount RA(JNow)=" << QString::number(mount_->ra(), 'f', 5) << " h\nMount Dec(JNow)=" << QString::number(mount_->dec(), 'f', 4) << " deg\n";
    if (automation_ && automation_->holding()) o << "Hold=" << automation_->holdState()["by"].toString() << "\n";
    for (const auto& [key, value] : recNotes_) o << key << "=" << value << "\n";
    // the target at the middle of the recording: where it stood, how big, which longitude faced the camera, the scale
    std::optional<analysis::Site> site;
    if (settings_.latitude && settings_.longitude) site = analysis::Site{*settings_.latitude, *settings_.longitude};
    const std::optional<double> focal = settings_.focalLengthMm > 0 ? std::optional<double>(settings_.focalLengthMm) : std::nullopt;
    for (const auto& [key, value] : analysis::targetSidecarLines(targetName().toStdString(), analysis::julianDate(std::chrono::system_clock::time_point(
                                                                                                    std::chrono::milliseconds(mid.toMSecsSinceEpoch()))),
                                                                 site, focal, info.pixelUm, std::max(1, r.bin)))
        o << QString::fromStdString(key) << "=" << QString::fromStdString(value) << "\n";
    if (!s.error.empty()) o << "Error=" << QString::fromStdString(s.error) << "\n";
}

// ================================================================ status

void MainWindow::updateStats() {
    if (!fState_) return;
    followProfile();
    if (gate_) showGate();   // (the target or the filter may be another: by the user, the wheel or a script)
    // next file name, as it will be at the start (renamed to mid-capture when it ends)
    if (nextFile_ && !recording_) {
        // ~ for home, and a break opportunity after each separator so a long path wraps inside the column
        QString path = QDir::toNativeSeparators(QDir(outDir_).filePath(fileStem(QDateTime::currentDateTimeUtc()) + ".ser"));
        const QString home = QDir::toNativeSeparators(QDir::homePath());
        if (path.startsWith(home)) path = "~" + path.mid(home.size());
        nextFile_->setText(path.replace(QDir::separator(), QString(QDir::separator()) + QChar(0x200B)));
    }
    if (folder_) folder_->setText(QFileInfo(outDir_).fileName().isEmpty() ? "Folder…" : QFileInfo(outDir_).fileName());
    headerInfo_->setText(rail_ && !rail_->open().isEmpty() ? QString()
                         : mode_ == Focus ? (focus_->sweeping() ? "Sweep running · scored per colour channel" : "Focus sweep · scored per colour channel")
                         : mode_ == Collimate ? "Defocused-star collimation"
                         : mode_ == Adc       ? "Atmospheric dispersion: line up red and blue"
                         : mode_ == Binocular ? "Live stack · two cameras, one picture"
                         : mode_ == Sequence  ? "Sequence · a recording per filter, round after round"
                         : mode_ == Align     ? "Drift alignment · the polar axis from the target's drift"
                         : mode_ == Mosaic    ? "Mosaic · the disc in tiles, for stitching"
                                              : "");
    if (mode_ == Adc) updateAdcContext();
    updateRemoteUi();
    if (remote_) {
        updateClientStats();
        return;
    }
    const QStorageInfo disk = diskOf(outDir_);
    const double freeTB = static_cast<double>(disk.bytesAvailable()) / 1e12;
    const QString freeText = freeTB >= 1 ? QString("%1 TB free").arg(freeTB, 0, 'f', 1) : QString("%1 GB free").arg(freeTB * 1000, 0, 'f', 0);
    if (!session_) {
        fState_->setText(cam_ ? "○ Stopped" : "○ No camera");
        theme::setStyleIfChanged(fState_, "");
        for (auto* l : {fFps_, fDropped_, fRing_, fFrames_, fDisplay_}) l->clear();
        fDisk_->setText(freeText);
        return;
    }
    const auto s = session_->stats();
    if (!s.running && recording_) {   // hit the length limit, or failed: back to live view
        stopSession();
        startSession(false);
        return;
    }
    if (!recording_) liveFps_ = s.seconds >= 1 ? s.captureFps : 0;   // this format's rate, for the next recording's buffer
    if (s.recoveries > recoveriesSeen_) {
        recoveriesSeen_ = s.recoveries;
        message(QString("The camera froze and was opened again%1").arg(recording_ ? ": the recording goes on, with a gap" : ""));
    }
    if (!s.error.empty()) message("Error: " + QString::fromStdString(s.error));
    else if (!s.notice.empty() && fMessage_->text().isEmpty()) message(QString::fromStdString(s.notice));
    fState_->setText(recording_ ? "● Recording" : "○ Previewing");
    theme::setStyleIfChanged(fState_, recording_ ? QString("color: %1; font-weight: 600;").arg(theme::kRecText.name()) : "");
    fFps_->setText(QString("<span style='color:%1'>%2</span> fps").arg(theme::kText.name()).arg(s.captureFps, 0, 'f', 1));
    const uint64_t dropped = s.cameraDropped + s.ringDropped;
    fDropped_->setText(dropped ? QString("%1 dropped (%2 camera, %3 disk)").arg(dropped).arg(s.cameraDropped).arg(s.ringDropped) : "0 dropped");
    theme::setStyleIfChanged(fDropped_, QString("color: %1").arg((dropped ? theme::kRecText : theme::kGood).name()));
    if (++statsLogTick_ % 40 == 0) {   // every 10 s (stats run every 250 ms): the night's timeline
        const auto& l = focus_->live();
        qInfo().noquote() << QString::fromStdString(std::format(
                                 "stats: {} {:.0f} s · {:.1f} fps · display {:.0f} fps · {} written · dropped camera {} disk {} · ring {}/{} "
                                 "(peak {}) · {:.0f} MB/s · write p99 {} us · cpu {:.2f} cores",
                                 recording_ ? "recording" : "preview", s.seconds, s.captureFps, preview_->displayFps(), s.written,
                                 s.cameraDropped, s.ringDropped, s.ringQueued, s.ringCapacity, s.ringHighWater, s.writeMBps, s.writeP99Us,
                                 statsCpu_.cores()))
                          << "·" << freeText << "· focuser" << (focus_->focuser().ready() ? QString::number(focus_->focuser().position()) : "-")
                          << "· sharpness R/G/B" << QString("%1/%2/%3").arg(l.median[0], 0, 'g', 4).arg(l.median[1], 0, 'g', 4).arg(l.median[2], 0, 'g', 4)
                          << "· target" << targetName();
        statsCpu_.start();
    }
    theme::reserveWidth(fRing_, recording_ ? "buffer 100% · 99,999 / 99,999" : "");
    theme::reserveWidth(fDisk_, recording_ ? "disk 9999 MB/s · 9.9 TB free · 9999 min" : "");
    theme::reserveWidth(fFrames_, recording_ ? "9,999,999 frames" : "");
    if (recording_) {
        const double minutes = s.writeMBps > 1 ? static_cast<double>(disk.bytesAvailable()) / 1e6 / s.writeMBps / 60 : 0;
        const std::size_t fill = s.ringCapacity ? 100 * s.ringQueued / s.ringCapacity : 0;
        fRing_->setText(QString("buffer %1% · %2 / %3")
                            .arg(fill)
                            .arg(thousands(static_cast<double>(s.ringQueued)), thousands(static_cast<double>(s.ringCapacity))));
        // The buffer filling means the disk is falling behind, and once it's full frames are lost: say so before that
        // (a nearly full SSD can't keep up with full frame at all, 2026-10-30).
        theme::setStyleIfChanged(fRing_, fill >= 50 ? QString("color: %1").arg((fill >= 80 ? theme::kRecText : theme::kAccent).name()) : "");
        if (fill >= 50 && !diskBehindWarned_) {
            diskBehindWarned_ = true;
            message(QString("The disk is falling behind: the buffer is %1% full, and frames are lost once it fills").arg(fill));
            qInfo().noquote() << "record: the disk is falling behind, buffer" << fill << "% full ·" << freeText;
        }
        fDisk_->setText(QString("disk %1 MB/s · %2 · %3 min").arg(s.writeMBps, 0, 'f', 0).arg(freeText).arg(minutes, 0, 'f', 0));
        fFrames_->setText(QString("%1 frames").arg(thousands(static_cast<double>(s.written))));
        const int lim = limit();
        const QString t = mmss(s.seconds) + (lim > 0   ? " / " + mmss(lim)
                                             : lim < 0 ? QString(" · %1 / %2").arg(thousands(static_cast<double>(s.written)), thousands(-lim))
                                                       : QString());
        record_->setText("■  Stop · " + mmss(s.seconds));
        recBadge_->setText("● REC " + t);
        recBadge_->adjustSize();
        recBadge_->show();
        recBadge_->raise();
    } else {
        fRing_->clear();
        theme::setStyleIfChanged(fRing_, "");
        fDisk_->setText(freeText);
        fFrames_->clear();
    }
    // (what the picture shown is made by: the graphics card debayers a colour camera's frames while Debayer is ticked)
    const bool debayered = cam_ && cam_->info().bayer != Bayer::None && preview_->debayer();
    fDisplay_->setText(QString("preview %1 fps%2").arg(preview_->displayFps(), 0, 'f', 0).arg(debayered ? " · GPU debayer" : ""));
}

void MainWindow::updateStrip() {
    stripClock_.start();
    stripTimer_.stop();
    histogram_->setData(stripHist_, stripLevels_);
    uint64_t total = 0;
    int top = 0;
    for (int b = 0; b < 256; ++b)
        if (stripHist_[static_cast<std::size_t>(b)]) total += stripHist_[static_cast<std::size_t>(b)], top = b;
    const double clipped = total ? 100.0 * stripHist_[255] / static_cast<double>(total) : 0;
    histInfo_->setText(QString("peak %1% · clipped %2%").arg(top * 100 / 255).arg(clipped, 0, 'f', 2));
    theme::setStyleIfChanged(histInfo_, clipped > 0.1 ? QString("color: %1").arg(theme::kRecText.name()) : "");
}

void MainWindow::printSummary() const {
    QString controls;
    for (const char* n : {"Gain", "Exposure"})
        if (auto it = controlBoxes_.find(n); it != controlBoxes_.end()) controls += QString(" · %1=%2").arg(n).arg(it->second->value());
    std::string line = (fState_->text() + " · " + fFps_->text() + " · " + fDropped_->text() + " · " + fDisk_->text() + controls +
                        (fRemote_->text().isEmpty() ? QString() : " · " + fRemote_->text()) +
                        (remoteBadge_->isVisible() ? " · badge: " + remoteBadge_->text() : QString()) + " · " + fMessage_->text())
                           .toStdString();
    if (mode_ == Binocular) line += "\n" + bino_->summary().toStdString();
    if (!rail_->open().isEmpty()) line += "\npane: " + rail_->open().toStdString();
    std::fputs((line + "\n").c_str(), stdout);
    std::fflush(stdout);
}

// ================================================================ remote viewing

void MainWindow::setNamedControl(const QString& name, double value) {
    if (const QString why = setNamed(name, QString::number(value, 'g', 15)); !why.isEmpty()) qWarning().noquote() << "control:" << name << "-" << why;
}

// ================================================================ unattended use

QString MainWindow::setNamed(const QString& name, const QString& value) {
    const QString v = value.trimmed();
    bool ok = false;
    if (name == "Record") {   // 1 starts recording, 0 stops it (on the server, if remote)
        if (!cam_) return "no camera";
        const bool want = v.compare("start", Qt::CaseInsensitive) == 0 || (v.toDouble(&ok) != 0 && ok);
        const bool on = remote_ ? remote_->status()["recording"].toBool() : recording_;
        if (want != on) toggleRecording();
        return {};
    }
    if (name == "RecordFrames") {
        const qulonglong n = v.toULongLong(&ok);
        if (!ok || n == 0) return "RecordFrames wants a number of frames";
        return record(n);
    }
    if (name == "FrameGate") {   // recordings write only their sharpest frames: KEEP%/SECONDS (25/5), KEEP%, or off
        if (recording_) return "not while recording";
        try {
            frameGate_ = analysis::parseFrameGate(v.toStdString());
        } catch (const std::invalid_argument& e) {
            return QString::fromStdString(e.what());
        }
        qInfo().noquote() << "frame gate:" << (frameGate_ ? QString::fromStdString(frameGate_->describe()) : QString("off"));
        return {};
    }
    if (name == "Limit") {
        static const QRegularExpression byFrames("^(\\d+)\\s*(f|frames)$", QRegularExpression::CaseInsensitiveOption);
        if (const auto m = byFrames.match(v.trimmed()); m.hasMatch()) {
            const int frames = m.captured(1).toInt(&ok);
            if (!ok || frames <= 0) return "Limit wants seconds (0: none), or a count as 5000f";
            setLimit(-frames);
            return {};
        }
        const int seconds = v.toInt(&ok);
        if (!ok || seconds < 0) return "Limit wants seconds (0: none), or a count as 5000f";
        setLimit(seconds);
        return {};
    }
    if (name == "Filter") {
        if (!wheel_->ready()) {   // no wheel: only what the files are named after
            filter_->setCurrentText(v);
            return {};
        }
        int slot = wheel_->slotNamed(v);
        if (const int n = v.toInt(&ok); slot < 0 && ok && n >= 1 && n <= wheel_->slotCount()) slot = n - 1;
        if (slot < 0) return QString("the wheel has no filter '%1' (it has %2)").arg(v, wheel_->names().join(", "));
        wheel_->goTo(slot);
        return {};
    }
    if (name == "Slots") {
        if (!wheel_->ready()) return "no filter wheel (slot names are kept per wheel)";
        wheel_->setNames(v.split(','));
        return {};
    }
    if (name == "Roi" || name == "Bits") {
        if (!cam_) return "no camera";
        if (recording_) return "not while recording";
        const auto& info = cam_->info();
        if (name == "Bits") {
            const int bits = v.toInt();
            if (std::find(info.bitDepths.begin(), info.bitDepths.end(), bits) == info.bitDepths.end()) return QString("this camera has no %1-bit mode").arg(v);
            applyFormat(std::nullopt, bits);
            return {};
        }
        QSize size(info.sensorWidth, info.sensorHeight);
        if (v.compare("full", Qt::CaseInsensitive) == 0 || v.compare("max", Qt::CaseInsensitive) == 0) {
            roiCentre_.reset();
        } else {
            static const QRegularExpression form("^(\\d+)\\s*x\\s*(\\d+)(?:\\+(\\d+)\\+(\\d+))?$");
            const auto m = form.match(v.toLower());
            if (!m.hasMatch()) return "Roi wants WIDTHxHEIGHT, WIDTHxHEIGHT+X+Y or full";
            // (sizes every driver accepts, as the offsets are: a multiple of 8 across, even down)
            size = QSize(m.captured(1).toInt() / 8 * 8, m.captured(2).toInt() / 2 * 2);
            if (size.width() < 16 || size.height() < 16 || size.width() > info.sensorWidth || size.height() > info.sensorHeight)
                return QString("Roi %1 does not fit the sensor (%2 x %3)").arg(v).arg(info.sensorWidth).arg(info.sensorHeight);
            if (!m.captured(3).isEmpty()) roiCentre_ = QPoint(m.captured(3).toInt() + size.width() / 2, m.captured(4).toInt() + size.height() / 2);
        }
        roiCentreDirty_ = true;
        applyFormat(size);
        if (remote_) return {};   // (the server's answer comes with its next state)
        const Roi r = cam_->roi();
        if (r.width != size.width() || r.height != size.height()) return QString("the camera set %1 x %2 instead").arg(r.width).arg(r.height);
        return {};
    }
    if (name == "Focus") {
        auto& f = focus_->focuser();
        if (!f.ready()) return "no focuser";
        if (focus_->sweeping()) return "a sweep is running";
        const int n = v.toInt(&ok);
        if (!ok) return "Focus wants a position, or +N / -N steps from here";
        if (v.startsWith('+') || v.startsWith('-')) {
            f.moveBy(n);
            return {};
        }
        if (f.maxPosition() > 0 && n > f.maxPosition()) return QString("the focuser ends at %1").arg(f.maxPosition());
        f.goTo(n);
        return {};
    }
    if (name == "Target") {
        target_->setCurrentText(v);
        return {};
    }
    if (name == "Out") {
        if (v.isEmpty()) return "Out wants a folder";
        if (recording_) return "not while recording";
        setOutputDir(v);
        return {};
    }
    if (name == "Site") {   // one of the saved sites by its name, or coordinates as Options takes them
        Settings s = settings_;
        if (const int at = siteNamed(s.sites, v); at >= 0) {
            s.latitude = s.sites[at].latitude, s.longitude = s.sites[at].longitude;
        } else if (const auto c = coordinatesIn(v)) {
            s.latitude = c->latitude, s.longitude = c->longitude;
        } else {
            QStringList names;
            for (const auto& site : s.sites) names << site.name;
            return QString("Site wants a saved site's name (%1) or coordinates (40.7128,-74.0060)")
                .arg(names.isEmpty() ? QString("none are saved") : names.join(", "));
        }
        changeSettings(s);
        return {};
    }
    const double number = v.toDouble(&ok);
    if (!ok) return QString("%1 wants a number").arg(name);
    if (!cam_) return "no camera";
    if (!controlBoxes_.contains(name.toStdString())) {
        QStringList has;
        for (const auto& [n, box] : controlBoxes_) has << QString::fromStdString(n);
        return QString("this camera has no control '%1' (it has %2)").arg(name, has.join(", "));
    }
    setControl(name.toStdString(), number);
    return {};
}

QString MainWindow::record(uint64_t frames, double seconds) {
    if (!cam_) return "no camera";
    if (remote_) return "a recording by count is started on the SlopCap that has the camera";
    if (recording_) return "already recording";
    recFrames_ = frames, recSeconds_ = seconds;
    stopSession();
    startSession(true);
    recFrames_ = 0, recSeconds_ = 0;
    return recording_ ? QString() : "the recording did not start";
}

QString MainWindow::sweep(int range, int step, int frames) {
    if (!focus_->focuser().ready()) return "no focuser";
    if (!session_) return "no camera";
    if (recording_) return "not while recording";
    if (focus_->sweeping()) return "a sweep is already running";
    const int at = focus_->focuser().position();
    SweepSettings s;
    if (range <= 0) range = 350;
    s.from = std::max(0, at - range), s.to = at + range, s.step = step > 0 ? step : 50, s.frames = frames > 0 ? frames : 60;
    const Mode before = mode_;
    focus_->startSweep(s);
    // (left on the Focus tab, the live picture was gone: it looked like a freeze to who was watching, 2026-12-22)
    if (focus_->sweeping() && before != mode_) sweepReturn_ = before;
    return focus_->sweeping() ? QString() : "the range is too small for a sweep (it needs 3 or more positions)";
}

void MainWindow::measureFrames(int frames, int afterMs, std::function<void(const std::vector<Measured>&)> done) {
    MeasureRequest r;
    r.id = ++measureIds_, r.frames = std::max(1, frames), r.afterMs = std::max(0, afterMs), r.done = std::move(done);
    r.clock.start();
    const int id = r.id;
    measures_.push_back(std::move(r));
    // no frames (no camera, a stalled one): answered all the same, but not before a frozen camera could be opened again
    QTimer::singleShot(afterMs + (cam_ ? 25000 : 10000), this, [this, id] {
        const auto it = std::find_if(measures_.begin(), measures_.end(), [id](const MeasureRequest& m) { return m.id == id; });
        if (it == measures_.end()) return;
        const MeasureRequest late = std::move(*it);
        measures_.erase(it);
        late.done(late.got);
    });
}

void MainWindow::takeMeasures(const LatestFrame::Frame& f) {
    std::optional<Measured> now;   // (measured once, for every request that is due)
    std::vector<MeasureRequest> complete;
    for (auto it = measures_.begin(); it != measures_.end();) {
        if (it->clock.elapsed() < it->afterMs || it->letGo-- > 0) {
            ++it;
            continue;
        }
        if (!now) now = Measured{analysis::measureFrame(f.pixels, f.info.roi.width, f.info.roi.height, f.info.bitDepth, cam_->info().bayer), f.info.roi};
        // (frames of one format only: the first after a change of ROI can be the last of the one before)
        if (!it->got.empty() && (it->got.back().roi.x != now->roi.x || it->got.back().roi.y != now->roi.y || it->got.back().m.width != now->m.width ||
                                 it->got.back().m.height != now->m.height))
            it->got.clear();
        it->got.push_back(*now);
        if (static_cast<int>(it->got.size()) < it->frames) {
            ++it;
            continue;
        }
        complete.push_back(std::move(*it));
        it = measures_.erase(it);
    }
    for (const auto& r : complete) r.done(r.got);   // (after the loop: an answer may ask for more)
}

std::optional<ControlInfo> MainWindow::controlInfo(const QString& name) const {
    for (const auto& c : camControls_)
        if (c.name == name.toStdString()) return c;
    return std::nullopt;
}

std::optional<double> MainWindow::controlValue(const QString& name) const {
    if (const auto it = controlBoxes_.find(name.toStdString()); it != controlBoxes_.end()) return it->second->value();
    return std::nullopt;
}

bool MainWindow::deviceReady(const QString& device) const {
    if (device == "camera") return cam_ != nullptr;
    if (device == "second") return bino_->hasSecond();
    if (device == "wheel") return wheel_->ready();
    if (device == "focuser") return focus_->focuser().ready();
    if (device == "mount") return mount_->ready();
    return false;
}

QJsonObject MainWindow::status() const {
    QJsonObject o{{"version", QCoreApplication::applicationVersion()},
                  {"state", !cam_ ? "no camera" : recording_ ? "recording" : session_ ? "previewing" : "stopped"},
                  {"target", targetName()},
                  {"filter", filter_->currentText()},
                  {"out", QDir::toNativeSeparators(outDir_)},
                  {"limit", std::max(0, limit())},
                  {"failures", failures_}};
    if (limit() < 0) o["limitFrames"] = -limit();
    o["frameGate"] = frameGate_ ? QJsonValue(QJsonObject{{"keep", frameGate_->keep}, {"window", frameGate_->windowSeconds}}) : QJsonValue(false);
    if (automation_ && automation_->holding()) o["hold"] = automation_->holdState();
    const QStorageInfo disk = diskOf(outDir_);
    o["freeGB"] = std::round(static_cast<double>(disk.bytesAvailable()) / 1e8) / 10;
    if (cam_) {
        const auto& info = cam_->info();
        const Roi r = cam_->roi();
        QJsonObject controls;
        for (const auto& [name, box] : controlBoxes_) controls[QString::fromStdString(name)] = box->value();
        o["camera"] = QJsonObject{{"spec", camSpec_},
                                  {"model", QString::fromStdString(info.vendor + " " + info.model)},
                                  {"pixelUm", info.pixelUm},
                                  {"bin", std::max(1, r.bin)},
                                  {"sensor", QString("%1x%2").arg(info.sensorWidth).arg(info.sensorHeight)},
                                  {"roi", QString("%1x%2+%3+%4").arg(r.width).arg(r.height).arg(r.x).arg(r.y)},
                                  {"bits", cam_->bitDepth()},
                                  {"frameBytes", static_cast<qint64>(cam_->frameBytes())},
                                  {"remote", remote_ != nullptr},
                                  {"controls", controls}};
    }
    if (session_) {
        const auto s = session_->stats();
        o["fps"] = std::round(s.captureFps * 10) / 10;
        o["droppedCamera"] = static_cast<qint64>(s.cameraDropped);
        o["droppedDisk"] = static_cast<qint64>(s.ringDropped);
        if (recording_)
            o["recording"] = QJsonObject{{"file", QFileInfo(recordingPath_).fileName()}, {"frames", static_cast<qint64>(s.written)}, {"seconds", s.seconds}, {"gated", static_cast<qint64>(s.gated)}};
    }
    QJsonObject wheel{{"ready", wheel_->ready()}};
    if (wheel_->ready()) {
        wheel["model"] = wheel_->model();
        wheel["slot"] = wheel_->position() + 1;   // 0 while it turns
        wheel["moving"] = wheel_->moving();
        wheel["names"] = QJsonArray::fromStringList(wheel_->names());
        if (const auto u = wheel_->unidirectional()) wheel["oneWay"] = *u;
        wheel["calibrating"] = wheel_->calibrating();
    }
    o["wheel"] = wheel;
    const auto& f = focus_->focuser();
    QJsonObject focuser{{"ready", f.ready()}};
    if (f.ready()) {
        focuser["device"] = f.device();
        focuser["position"] = f.position();
        focuser["max"] = f.maxPosition();
        focuser["moving"] = f.moving();
        focuser["sweeping"] = focus_->sweeping();
    }
    o["focuser"] = focuser;
    QJsonObject mount{{"ready", mount_->ready()}};
    if (mount_->ready()) mount["device"] = mount_->device();
    if (mount_->hasCoords()) mount["ra"] = mount_->ra(), mount["dec"] = mount_->dec();
    if (mount_->ready()) {
        if (const auto tracking = mount_->tracking()) mount["tracking"] = *tracking;
        mount["slewing"] = mount_->slewing();
        mount["rate"] = mounts::trackRateName(mount_->trackRate());
        if (automation_ && !automation_->following().isEmpty()) mount["following"] = automation_->following();
    }
    o["mount"] = mount;
    if (settings_.latitude && settings_.longitude) {
        QJsonObject site{{"latitude", *settings_.latitude}, {"longitude", *settings_.longitude}};
        if (const int at = siteAt(settings_.sites, *settings_.latitude, *settings_.longitude); at >= 0) site["name"] = settings_.sites[at].name;
        o["site"] = site;
    }
    return o;
}

void MainWindow::quitSafely() {
    if (quitting_) return;
    quitting_ = true;
    automation_->hold({{"arg", "off"}}, [](const QJsonObject&) {});   // (no more pulses to a mount that is being left)
    stopSession();                                 // (a recording is saved; nothing is asked)
    if (focus_->sweeping()) focus_->stopSweep();   // the focuser goes back to where focus was
    // ... and is waited for: quitting in the middle of that move leaves it at the backlash overshoot
    auto* wait = new QTimer(this);
    auto since = std::make_shared<QElapsedTimer>();
    since->start();
    connect(wait, &QTimer::timeout, this, [this, wait, since] {
        if (focus_->focuser().ready() && focus_->focuser().moving() && since->elapsed() < 30000) return;
        if (since->elapsed() >= 30000) qWarning().noquote() << "quit: the focuser was still moving after 30 s";
        wait->stop();
        close();
    });
    wait->start(100);
}

void MainWindow::ensureDiscovery() {
    if (discovery_) return;
    discovery_ = new net::Discovery(this);
    connect(discovery_, &net::Discovery::serversChanged, this, &MainWindow::connectToFirstFound);
    discovery_->start();
}

void MainWindow::connectToFirstFound() {
    if (!connectFirst_) return;
    for (const auto& s : discovery_->servers()) {
        if (server_ && s.local && s.port == server_->port()) continue;   // ourselves
        if (s.protocol != net::kProtocol) continue;
        connectFirst_ = false;
        connectRemote(s.address.toString(), s.port);
        break;
    }
}

void MainWindow::startSharing(const QString& address) {
    if (server_) return;
    if (remote_) disconnectRemote();
    server_ = new net::RemoteServer(remoteTap_, this);
    // Sharing again after stopping: on the port it had, where the viewers that lost it are trying to come back. (From
    // the usual first port it could land on another: one a second SlopCap on this computer held then and has left since.)
    if (!server_->start(address.isEmpty() ? QHostAddress(QHostAddress::Any) : QHostAddress(address), sharedPort_)) {
        const QString why = server_->error();
        delete server_;
        server_ = nullptr;
        qWarning().noquote() << "remote: can't share:" << why;
        QMessageBox::warning(this, "SlopCap", "Can't share this camera:\n" + why);
        return;
    }
    sharedPort_ = server_->port();
    connect(server_, &net::RemoteServer::controlRequested, this, [this](int id, const QString& name, double value) {
        if (!cam_) return;
        controlOrigin_ = id;
        setControl(name.toStdString(), value);
        controlOrigin_ = 0;
    });
    connect(server_, &net::RemoteServer::formatRequested, this, [this](int id, const QJsonObject& o) {
        if (!cam_) return;
        if (recording_) {
            server_->sendNotice(id, "it's recording: the ROI and format can't change until the recording stops");
            return;
        }
        if (o.contains("centre")) {
            const auto c = o["centre"].toArray();
            if (c.size() == 2) roiCentre_ = QPoint(c[0].toInt(), c[1].toInt());
            else roiCentre_.reset();
        }
        std::optional<QSize> size;
        std::optional<int> bits, readout;
        if (o.contains("width")) size = QSize(o["width"].toInt(), o["height"].toInt());
        if (o.contains("bits")) bits = o["bits"].toInt();
        if (o.contains("readout")) readout = o["readout"].toInt();
        qInfo().noquote() << "format: asked by a viewer";
        applyFormat(size, bits, readout);
    });
    connect(server_, &net::RemoteServer::recordRequested, this, [this](int, bool on) {
        qInfo().noquote() << "record:" << (on ? "start" : "stop") << "asked by a viewer";
        if (cam_ && on != recording_) toggleRecording();
    });
    connect(server_, &net::RemoteServer::viewersChanged, this, [this] {
        const auto v = server_->viewers();
        if (v.size() != lastViewers_) {
            QStringList names;
            for (const auto& x : v) names << (x.host.isEmpty() ? x.address : x.host);
            message(v.empty() ? "No one is watching now" : QString("Watching: %1").arg(names.join(", ")));
            lastViewers_ = v.size();
        }
        updateRemoteUi();
    });
    if (cam_) {
        server_->setCameraName(QString::fromStdString(cam_->info().model));
        server_->setBayer(cam_->info().bayer);
    }
    server_->setState(remoteCameraState());
    message(QString("Sharing on port %1: SlopCaps on this network can watch").arg(server_->port()));
    updateRemoteUi();
}

void MainWindow::stopSharing() {
    if (!server_) return;
    delete server_;
    server_ = nullptr;
    lastViewers_ = 0;
    message("Stopped sharing");
    updateRemoteUi();
}

void MainWindow::connectRemote(const QString& host, quint16 port) {
    if (server_ && !server_->viewers().empty() &&
        QMessageBox::question(this, "SlopCap", "Others are watching this camera. Stop sharing it and watch another?") != QMessageBox::Yes)
        return;
    stopSharing();
    if (remote_) disconnectRemote();
    if (cam_) {
        disconnectCamera();
        if (cam_) return;   // a recording is running and stays
    }
    remote_ = new net::RemoteClient(host, port, this);
    connect(remote_, &net::RemoteClient::stateChanged, this, &MainWindow::onRemoteState);
    connect(remote_, &net::RemoteClient::controlChanged, this, [this](const QString& name, double value) {
        qInfo().noquote() << "control:" << name << "=" << value << "(set on" << remote_->serverName() + ")";
        syncControlWidgets(name.toStdString(), value);
    });
    connect(remote_, &net::RemoteClient::statusChanged, this, &MainWindow::updateRemoteUi);
    connect(remote_, &net::RemoteClient::linkChanged, this, [this] {
        if (remote_->link() == net::RemoteClient::Link::Reconnecting) message(QString("Lost %1: reconnecting…").arg(remote_->serverName()));
        else if (remote_->link() == net::RemoteClient::Link::Connected) message(QString("Watching %1").arg(remote_->serverName()));
        populateCameraUi();
        updateStats();
    });
    connect(remote_, &net::RemoteClient::notice, this, [this](const QString& text) { message(remote_->serverName() + ": " + text); });
    remote_->start();
    QSettings().setValue("remote/last", port && port != net::kStreamPort ? QString("%1:%2").arg(host).arg(port) : host);
    populateCameraUi();
    updateStats();
}

void MainWindow::connectFirstRemote() {
    connectFirst_ = true;
    ensureDiscovery();
    connectToFirstFound();   // one it already knows (else the next one that answers)
}

void MainWindow::disconnectRemote() {
    if (!remote_) return;
    qInfo().noquote() << "remote: disconnected from" << remote_->serverName();
    stopSession();
    cam_.reset();
    remote_->disconnect(this);
    remote_->deleteLater();
    remote_ = nullptr;
    rawHist_->clear();
    adc_->reset();
    autoName_.clear();
    autoDetail_.clear();
    recBadge_->hide();
    updateAutoTarget();
    populateCameraUi();
    updateStats();
}

void MainWindow::onRemoteState() {
    stopSession();
    cam_.reset();
    if (remote_->hasCamera()) {
        cam_ = std::make_unique<net::RemoteCamera>(*remote_);
        const auto& i = cam_->info();
        const Roi r = cam_->roi();
        qInfo().noquote() << "camera: remote" << QString::fromStdString(i.vendor + " " + i.model) << "on" << remote_->serverName() << "·" << r.width << "x"
                          << r.height << "·" << cam_->bitDepth() << "-bit ·" << bayerName(i.bayer);
    } else {
        qInfo().noquote() << "camera: none on" << remote_->serverName();
    }
    roiCentre_.reset();
    roiCentreDirty_ = false;
    populateCameraUi();
    if (cam_) startSession(false);
    updateAutoTarget();
}

QJsonObject MainWindow::remoteCameraState() const {
    if (cameraState_.isEmpty()) return {{"camera", QJsonValue(QJsonValue::Null)}};
    QJsonObject cam = cameraState_;
    auto values = cam["values"].toObject();
    for (const auto& [name, box] : controlBoxes_) values[QString::fromStdString(name)] = box->value();
    cam["values"] = values;
    return {{"camera", cam}};
}

QJsonObject MainWindow::remoteStatus() const {
    QJsonObject s{{"recording", recording_}, {"limit", std::max(0, limit())}, {"target", targetName()}};
    if (session_) {
        const auto st = session_->stats();
        s["fps"] = st.captureFps;
        s["dropped"] = static_cast<double>(st.cameraDropped + st.ringDropped);
        if (recording_) s["seconds"] = st.seconds, s["frames"] = static_cast<double>(st.written);
    }
    s["file"] = recording_ ? QFileInfo(recordingPath_).fileName() : fileStem(QDateTime::currentDateTimeUtc()) + ".ser";
    const QStorageInfo disk = diskOf(outDir_);
    const double freeTB = static_cast<double>(disk.bytesAvailable()) / 1e12;
    s["disk"] = freeTB >= 1 ? QString("%1 TB free").arg(freeTB, 0, 'f', 1) : QString("%1 GB free").arg(freeTB * 1000, 0, 'f', 0);
    return s;
}

void MainWindow::showRemoteMenu() {
    ensureDiscovery();
    if (discovery_->servers().empty()) {   // the first look: give the answers a moment
        discovery_->probeNow();
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < 400) QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    }
    QMenu menu(this);
    if (remote_) {
        menu.addAction(QString("Disconnect from %1").arg(remote_->serverName()), this, &MainWindow::disconnectRemote);
    } else if (server_) {
        menu.addAction("Stop sharing this camera", this, &MainWindow::stopSharing);
        const auto v = server_->viewers();
        if (v.empty()) menu.addAction(QString("No one is watching yet (port %1)").arg(server_->port()))->setEnabled(false);
        for (const auto& x : v)
            menu.addAction(QString("%1 (%2) · %3 Mbps · %4 fps · %5%6")
                               .arg(x.host, x.address)
                               .arg(x.mbps, 0, 'f', 1)
                               .arg(x.fps, 0, 'f', 0)
                               .arg(net::qualityName(x.quality))
                               .arg(x.scale > 1 ? QString(" · 1/%1 size").arg(x.scale) : QString()))
                ->setEnabled(false);
    } else {
        menu.addAction("Share this camera on the network", this, [this] { startSharing(); });
    }
    menu.addSeparator();
    menu.addAction("Watch a SlopCap on this network:")->setEnabled(false);
    int listed = 0;
    for (const auto& srv : discovery_->servers()) {
        if (server_ && srv.local && srv.port == server_->port()) continue;   // ourselves
        const QString addr = srv.address.toString() + (srv.port != net::kStreamPort ? QString(":%1").arg(srv.port) : QString());
        QString text = QString("    %1 · %2 (%3)").arg(srv.name, srv.camera.isEmpty() ? "no camera" : srv.camera, addr);
        if (srv.viewers) text += QString(" · %1 watching").arg(srv.viewers);
        const bool compatible = srv.protocol == net::kProtocol;
        if (!compatible) text += QString(" · a different SlopCap version (protocol %1, this one %2): update one").arg(srv.protocol).arg(net::kProtocol);
        auto* a = menu.addAction(text);
        a->setEnabled(compatible && !(remote_ && remote_->host() == srv.address.toString() && remote_->port() == srv.port));
        connect(a, &QAction::triggered, this, [this, host = srv.address.toString(), port = srv.port] { connectRemote(host, port); });
        ++listed;
    }
    if (!listed) menu.addAction(QString("    none found (same subnet; UDP %1 must be open on the server)").arg(net::kDiscoveryPort))->setEnabled(false);
    menu.addAction("    Watch an address…", this, [this] {
        bool ok = false;
        const QString text = QInputDialog::getText(this, "SlopCap", "Watch the SlopCap at (host or host:port):", QLineEdit::Normal,
                                                   QSettings().value("remote/last").toString(), &ok)
                                 .trimmed();
        if (!ok || text.isEmpty()) return;
        // host, host:port, or [v6]:port
        QString host = text;
        quint16 port = 0;
        const int colon = text.lastIndexOf(':');
        if (colon > 0 && text.count(':') == 1) host = text.left(colon), port = static_cast<quint16>(text.mid(colon + 1).toUInt());
        else if (text.startsWith('[') && text.contains("]:")) host = text.mid(1, text.indexOf(']') - 1), port = static_cast<quint16>(text.mid(text.indexOf("]:") + 2).toUInt());
        connectRemote(host, port);
    });
    menu.exec(remotePill_->mapToGlobal(QPoint(0, remotePill_->height() + 4)));
}

void MainWindow::updateRemoteUi() {
    if (!remotePill_) return;
    QString pill = "⇄ Remote", badge, foot;
    QColor colour = theme::kGood;
    if (remote_) {
        const QString name = remote_->serverName();
        switch (remote_->link()) {
            case net::RemoteClient::Link::Connected:
                pill = "⇄ " + name;
                badge = "⇄ LIVE FROM " + name.toUpper();
                foot = QString("⇄ %1 Mbps · %2 fps · %3%4")
                           .arg(remote_->mbps(), 0, 'f', 1)
                           .arg(remote_->fps(), 0, 'f', 0)
                           .arg(net::qualityName(remote_->quality()))
                           .arg(remote_->scale() > 1 ? QString(" · 1/%1 size").arg(remote_->scale()) : QString());
                break;
            case net::RemoteClient::Link::Connecting:
                pill = "⇄ " + name + " · connecting…";
                badge = "⇄ CONNECTING TO " + name.toUpper() + "…";
                colour = theme::kAccent;
                break;
            case net::RemoteClient::Link::Reconnecting:
                pill = "⇄ " + name + " · reconnecting…";
                badge = "⇄ LINK LOST · RECONNECTING TO " + name.toUpper() + "…";
                foot = "⇄ reconnecting";
                colour = theme::kRecText;
                break;
        }
    } else if (server_) {
        const auto v = server_->viewers();
        if (v.empty()) {
            pill = "⇄ Sharing";
            badge = "⇄ SHARING · NO VIEWERS";
            colour = theme::kMuted;
            foot = QString("⇄ sharing on port %1").arg(server_->port());
        } else {
            QStringList names;
            for (const auto& x : v) names << (x.host.isEmpty() ? x.address : x.host);
            pill = QString("⇄ Sharing · %1 watching").arg(v.size());
            badge = "⇄ SHARED WITH " + names.join(", ").toUpper();
            foot = QString("⇄ %1 Mbps to %2").arg(server_->mbps(), 0, 'f', 1).arg(v.size() == 1 ? names[0] : QString("%1 viewers").arg(v.size()));
            if (v.size() == 1)
                foot += QString(" · %1 fps · %2%3").arg(v[0].fps, 0, 'f', 0).arg(net::qualityName(v[0].quality)).arg(v[0].scale > 1 ? QString(" · 1/%1 size").arg(v[0].scale) : QString());
        }
    }
    remotePill_->setText(pill);
    fRemote_->setText(foot);
    fRemote_->setVisible(!foot.isEmpty());
    remoteBadge_->setVisible(!badge.isEmpty());
    if (badge.isEmpty()) return;
    if (remoteBadge_->property("colour").toString() != colour.name()) {
        remoteBadge_->setStyleSheet(badgeStyle(colour, colour));
        remoteBadge_->setProperty("colour", colour.name());
    }
    remoteBadge_->setText(badge);
    remoteBadge_->adjustSize();
    remoteBadge_->move(preview_->width() - remoteBadge_->width() - 12, 12);
    remoteBadge_->raise();
}

/// The footer, record button and REC badge of a remote camera: the server's recording, the link.
void MainWindow::updateClientStats() {
    const auto& st = remote_->status();
    const QString name = remote_->serverName();
    const bool up = remote_->link() == net::RemoteClient::Link::Connected && cam_;
    const bool rec = up && st["recording"].toBool();
    fState_->setText(rec ? "● Recording on " + name : up ? "⇄ Watching " + name : "⇄ " + name + "…");
    theme::setStyleIfChanged(fState_, rec ? QString("color: %1; font-weight: 600;").arg(theme::kRecText.name()) : "");
    const double secs = st["seconds"].toDouble();
    const int lim = st["limit"].toInt();
    record_->setText(rec ? "■  Stop · " + mmss(secs) : "●  Record on " + name);
    const char* variant = rec ? "stop" : "record";
    if (record_->property("variant").toString() != variant) {
        record_->setProperty("variant", variant);
        theme::restyle(record_);
    }
    if (!up) {
        for (auto* l : {fFps_, fDropped_, fRing_, fFrames_, fDisplay_, fDisk_}) l->clear();
        recBadge_->hide();
        return;
    }
    fFps_->setText(QString("<span style='color:%1'>%2</span> fps at the camera").arg(theme::kText.name()).arg(st["fps"].toDouble(), 0, 'f', 1));
    const auto dropped = static_cast<qint64>(st["dropped"].toDouble());
    fDropped_->setText(QString("%1 dropped").arg(dropped));
    theme::setStyleIfChanged(fDropped_, QString("color: %1").arg((dropped ? theme::kRecText : theme::kGood).name()));
    fRing_->clear();
    fDisk_->setText(QString("%1: %2").arg(name, st["disk"].toString()));
    fFrames_->setText(rec ? QString("%1 frames").arg(thousands(st["frames"].toDouble())) : QString());
    fDisplay_->setText(QString("preview %1 fps").arg(preview_->displayFps(), 0, 'f', 0));
    nextFile_->setText(QString("Recordings stay on %1: %2").arg(name, st["file"].toString()));
    if (rec) {
        recBadge_->setText(QString("● REC on %1 · %2").arg(name, mmss(secs) + (lim > 0 ? " / " + mmss(lim) : QString())));
        recBadge_->adjustSize();
        recBadge_->show();
        recBadge_->raise();
    } else {
        recBadge_->hide();
    }
}

// ================================================================ full view

void MainWindow::showFullViewMenu() {
    if (fullView_) {
        setFullView(false);
        return;
    }
    const auto screens = QGuiApplication::screens();
    if (screens.size() < 2) {
        setFullView(true);
        return;
    }
    QMenu menu(this);
    for (QScreen* sc : screens) {
        QString label = (sc->manufacturer() + " " + sc->model()).trimmed();
        if (label.isEmpty()) label = sc->name();
        menu.addAction(QString("Full screen on %1 · %2 × %3%4")
                           .arg(label)
                           .arg(sc->geometry().width())
                           .arg(sc->geometry().height())
                           .arg(sc == screen() ? "  (this window's screen)" : ""),
                       this, [this, sc] { setFullView(true, sc); });
    }
    menu.exec(QCursor::pos());
}

void MainWindow::setFullView(bool on, QScreen* target) {
    if (on == fullView_) return;
    if (on && mode_ == Focus) setMode(Capture);   // the full view is the live preview
    fullView_ = on;
    for (QWidget* w : {header_, footer_, toolbar_, strip_}) w->setVisible(!on);
    updateColumns();
    previewHolder_->layout()->setContentsMargins(on ? QMargins() : QMargins(20, 20, 20, 20));
    binoHolder_->setContentsMargins(on ? QMargins() : QMargins(20, 20, 20, 20));
    updateCurveInset();   // not on the projector
    escape_->setEnabled(on);
    preview_->setMouseTracking(on);   // moves without a button wake the control bar
    if (on) {
        normalGeometry_ = saveGeometry();
        wasMaximized_ = isMaximized();
        if (target && target != screen()) {
            if (isMaximized() || isFullScreen()) showNormal();
            setGeometry(target->availableGeometry().adjusted(40, 40, -40, -40));
        }
        showFullScreen();
        fullBar_->show();
        syncFullBar();
        fullBar_->place();
        fullIdle_.start(3000);
        qApp->installEventFilter(this);
        qInfo().noquote() << "view: full screen on" << screen()->name();
    } else {
        qApp->removeEventFilter(this);
        fullIdle_.stop();
        fullBar_->hide();
        preview_->unsetCursor();
        showNormal();
        restoreGeometry(normalGeometry_);
        if (wasMaximized_) showMaximized();
        qInfo().noquote() << "view: windowed";
    }
}

void MainWindow::syncFullBar() {
    if (!fullView_) return;
    auto* r = fullBar_->record;
    r->setText(record_->text());
    r->setEnabled(record_->isEnabled());
    if (r->property("variant") != record_->property("variant")) {
        r->setProperty("variant", record_->property("variant"));
        theme::restyle(r);
    }
    fullBar_->link->setText(fRemote_->text());
    fullBar_->link->setVisible(!fRemote_->text().isEmpty());
    if (auto* b = fullBar_->stretch->button(stretch_->checkedId())) b->setChecked(true);
    if (fullBar_->isVisible()) fullBar_->place();
}

bool MainWindow::eventFilter(QObject* o, QEvent* e) {
    if (o == preview_ && e->type() == QEvent::Resize) {
        if (remoteBadge_->isVisible()) remoteBadge_->move(preview_->width() - remoteBadge_->width() - 12, 12);
        if (fullBar_->isVisible()) fullBar_->place();
        if (curveInset_->isVisible()) updateCurveInset();
    }
    if (fullView_ && e->type() == QEvent::MouseMove) {
        if (!fullBar_->isVisible()) {
            fullBar_->show();
            syncFullBar();
            fullBar_->place();
            preview_->unsetCursor();
        }
        fullIdle_.start(3000);
    }
    return QMainWindow::eventFilter(o, e);
}

void MainWindow::closeEvent(QCloseEvent* e) {
    if (recording_ && QMessageBox::question(this, "SlopCap", "A recording is running. Stop it and quit?") != QMessageBox::Yes) {
        e->ignore();
        return;
    }
    if (!quitting_ && focus_->sweeping()) {   // not in the middle of a sweep's move: the focuser back first
        e->ignore();
        message("Stopping the sweep and putting the focuser back before quitting");
        quitSafely();
        return;
    }
    saveSettings();
    stopSession();
    e->accept();
}

}  // namespace slopcap::app
