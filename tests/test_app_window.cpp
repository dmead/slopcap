// The main window driven as a user would: the rail's panes, dialogs and menus, a replayed recording and the fake ZWO /
// QHY cameras as cameras, the preview, recording, saved settings, full view.
#include "app/focus_controller.hpp"
#include "app/focus_views.hpp"
#include "app/full_view_bar.hpp"
#include "app/mount_section.hpp"
#include "app_harness.hpp"
#include "preview/histogram_widget.hpp"
#include "preview/preview_widget.hpp"
#if defined(SLOPCAP_FAKE_ASI) || defined(SLOPCAP_FAKE_QHY)
#include "fakes/fake_sdk.hpp"
#endif

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QOpenGLWidget>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTest>
#include <QWheelEvent>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <functional>
#include <thread>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;

namespace {

QPushButton* byTip(QWidget* root, const QString& tip) {
    for (auto* b : root->findChildren<QPushButton*>())
        if (b->toolTip().startsWith(tip)) return b;
    return nullptr;
}

QString readAll(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}

QStringList files(const QString& dir, const QString& pattern) { return QDir(dir).entryList({pattern}, QDir::Files, QDir::Time); }

std::string unexpectedModals() { return Modals::get().takeUnexpected().join("; ").toStdString(); }

/// A key for the window's shortcuts, which need it to be the active window. A test process on a Mac isn't always let
/// to the front; then the shortcut's action is called directly instead.
void press(QWidget& w, Qt::Key key, Qt::KeyboardModifiers mods, const std::function<void()>& instead) {
    w.raise();
    w.activateWindow();
    if (QTest::qWaitForWindowActive(&w, 3000)) {
        QTest::keyClick(&w, key, mods);
    } else {
        WARN("the window isn't active: calling the shortcut's action instead");
        instead();
    }
}

}  // namespace

TEST_CASE("window: settings, modes and dialogs without a camera", "[app]") {
    clearSettings();
    auto& m = Modals::get();
    m.clear();
    TempDir dir;
    {
        QSettings st;
        st.setValue("record/target", "Jupiter");
        st.setValue("record/filter", "R");
        st.setValue("record/limit", 60);
        st.setValue("mount/pulseMs", 1000);
        st.setValue("focuser/server", "localhost:1");   // nothing listens there: connecting fails
        st.setValue("focuser/autoConnect", true);
        st.setValue("optics/focalRatio", 10.0);
        st.setValue("optics/micronsPerStep", 2.0);
        st.setValue("optics/focalLengthMm", 2500.0);
        st.setValue("site/latitude", 51.5);
        st.setValue("site/longitude", -0.1);
    }
    MainWindow w;
    MainWindowProbe p(w);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    CHECK(p.target->currentText() == "Jupiter");
    CHECK(p.filter->currentText() == "R");
    CHECK(p.limit->currentData().toInt() == 60);
    CHECK(p.mountSection->pulseMs() == 1000);
    CHECK(p.settings.latitude == 51.5);
    CHECK(p.settings.focalLengthMm == 2500);
    CHECK(p.noCamera->isVisible());
    CHECK_FALSE(p.record->isEnabled());
    CHECK_FALSE(p.tAuto->isVisible());
    CHECK(waitFor([&] { return p.fState->text() == "○ No camera"; }, 2000));

    w.showTab("focus");
    CHECK(p.mode == MainWindow::Focus);
    CHECK(p.headerInfo->text().contains("Focus sweep"));
    w.showTab("collimate");
    CHECK(p.mode == MainWindow::Collimate);
    p.updateStats();
    CHECK(p.headerInfo->text() == "Defocused-star collimation");
    p.modes->button(MainWindow::Capture)->click();
    CHECK(p.mode == MainWindow::Capture);
    w.setMode(MainWindow::Align);
    CHECK(p.mode == MainWindow::Align);
    w.setMode(MainWindow::Capture);
    w.showTab("capture");

    // nothing to record or set without a camera
    w.toggleRecording();
    CHECK_FALSE(p.recording);
    w.setNamedControl("Gain", 5);
    w.setNamedControl("Record", 1);
    CHECK_FALSE(p.recording);

    // the camera pill opens the rail's Cameras page, whose first area lists what there is
    auto* camPane = p.rail->pane("cameras");
    auto* one = p.camerasPage->first();
    p.cameraPill->click();
    CHECK(p.rail->open() == "cameras");
    CHECK(camPane->isVisible());
    CHECK(one->fact("State") == "Not connected");
    CHECK(one->fact("Name") == "—");
    CHECK(one->box()->isVisible());
    CHECK(one->box()->isEnabled());
    CHECK(one->box()->findText("Replay a recording", Qt::MatchStartsWith) >= 0);
    CHECK(one->againButton()->isVisible());
#ifdef SLOPCAP_FAKE_ASI
    CHECK(one->box()->findText("asi:0", Qt::MatchStartsWith) >= 0);
#endif
    CHECK(one->connectButton()->text() == "Connect");
    CHECK(p.controlBoxes.empty());
    CHECK_FALSE(p.rail->connected("cameras"));
    p.cameraPill->click();   // the pill opens it; it's the rail's entry that closes it
    CHECK(p.rail->open() == "cameras");
    w.showPane("");
    // replay a recording: cancelled, then one
    const QString ser = makeSer(dir.file("replay.ser"));
    m.chooseFile("");
    REQUIRE(p.cameraPane("Replay"));
    REQUIRE(m.done());
    CHECK_FALSE(p.cam);
    m.chooseFile(ser);
    REQUIRE(p.cameraPane("Replay"));
    REQUIRE(m.done());
    REQUIRE(p.cam);
    CHECK(p.cam->info().vendor == "Simulated");
    CHECK(p.cameraPill->text().startsWith("SER replay"));
    CHECK(p.record->isEnabled());
    CHECK(p.rail->connected("cameras"));
    // connected: the area says which, and has Disconnect and every control
    w.showPane("cameras");
    CHECK(one->fact("Name").contains("SER replay"));
    CHECK(one->fact("State") == "Previewing");
    CHECK(one->connectButton()->isVisible());
    CHECK(one->connectButton()->text() == "Disconnect");
    CHECK(p.controlBoxes.at("Gain")->isVisible());
    CHECK_FALSE(one->box()->isEnabled());   // (another camera: after Disconnect)
    CHECK(one->chosen() == "sim:" + ser);
    CHECK_FALSE(p.cameraPane("Replay"));
    REQUIRE(p.cameraPane("Disconnect"));
    CHECK_FALSE(p.cam);
    CHECK(p.noCamera->isVisible());
    CHECK_FALSE(p.rail->connected("cameras"));

    // cameras that can't be opened
    m.answer(QMessageBox::Ok);
    w.connectCamera("sim:" + dir.file("missing.ser"));
    REQUIRE(m.done());
    CHECK(m.lastSeen().contains("Could not open"));
    m.answer(QMessageBox::Ok);
    w.connectCamera("bogus:1");
    REQUIRE(m.done());
    CHECK(m.lastSeen().contains("unknown camera spec"));
    CHECK_FALSE(p.cam);

    // the recording folder
    m.chooseFile(dir.q());
    p.folder->click();
    REQUIRE(m.done());
    CHECK(QDir(p.outDir) == QDir(dir.q()));
    CHECK(p.folder->text() == QFileInfo(dir.q()).fileName());
    m.chooseFile("");
    p.folder->click();
    REQUIRE(m.done());
    CHECK(QDir(p.outDir) == QDir(dir.q()));

    // the settings, in the rail's panes instead of the header's and the focuser's dialog: everything changed, each
    // as it is made
    CHECK_FALSE(byTip(&w, "Settings"));
    CHECK_FALSE(byTip(&w, "Focuser settings"));
    CHECK_FALSE(button(&w, "⚙"));
    w.showPane("focuser");
    CHECK(p.focuserPane->isVisible());
    auto* serverBox = named<QLineEdit>(p.focuserPane, "INDI server");
    REQUIRE(serverBox);
    CHECK(serverBox->text() == "localhost:1");   // the panes show what is in force
    CHECK(named<QSpinBox>(p.focuserPane, "Backlash")->value() == 600);
    serverBox->setText("localhos");   // a name half typed isn't taken
    CHECK(p.settings.indiServer == "localhost:1");
    type(serverBox, " localhost:2 ");
    CHECK(p.settings.indiServer == "localhost:2");
    CHECK(p.focus->server() == "localhost:2");
    CHECK(QSettings().value("focuser/server").toString() == "localhost:2");
    checkBox(p.focuserPane, "Connect at start")->setChecked(false);
    CHECK_FALSE(p.settings.focuserAutoConnect);
    CHECK_FALSE(QSettings().value("focuser/autoConnect").toBool());
    named<QSpinBox>(p.focuserPane, "Backlash")->setValue(100);
    CHECK(p.settings.backlash == 100);
    CHECK(p.focus->focuser().backlash() == 100);
    CHECK(QSettings().value("focuser/backlash").toInt() == 100);
    named<QComboBox>(p.focuserPane, "Final approach")->setCurrentIndex(1);
    CHECK_FALSE(p.settings.approachOutward);
    CHECK_FALSE(p.focus->focuser().approachOutward());
    named<QDoubleSpinBox>(p.focuserPane, "Focuser step")->setValue(1.5);   // µm per step
    CHECK(p.settings.micronsPerStep == 1.5);
    CHECK(QSettings().value("optics/micronsPerStep").toDouble() == 1.5);
    w.showPane("options");
    CHECK(p.optionsPane->isVisible());
    CHECK_FALSE(p.focuserPane->isVisible());
    CHECK(named<QDoubleSpinBox>(p.optionsPane, "Focal ratio")->value() == 10);
    CHECK(named<QDoubleSpinBox>(p.optionsPane, "Latitude")->value() == 51.5);
    named<QDoubleSpinBox>(p.optionsPane, "Focal ratio")->setValue(8);   // f/8
    CHECK(p.settings.focalRatio == 8);
    CHECK(p.focus->focalRatio() == 8);
    named<QDoubleSpinBox>(p.optionsPane, "Focal length")->setValue(4000);
    CHECK(p.settings.focalLengthMm == 4000);
    CHECK(QSettings().value("optics/focalLengthMm").toDouble() == 4000);
    named<QDoubleSpinBox>(p.optionsPane, "Latitude")->setValue(-91);   // latitude unknown: no site
    CHECK_FALSE(p.settings.latitude);
    CHECK_FALSE(QSettings().contains("site/latitude"));
    // and with a site again: it counts once both are given, and the one given first stays in its box meanwhile
    named<QDoubleSpinBox>(p.optionsPane, "Longitude")->setValue(-181);
    named<QDoubleSpinBox>(p.optionsPane, "Latitude")->setValue(51.5);
    CHECK_FALSE(p.settings.latitude);
    CHECK(named<QDoubleSpinBox>(p.optionsPane, "Latitude")->value() == 51.5);
    named<QDoubleSpinBox>(p.optionsPane, "Longitude")->setValue(-0.1);
    CHECK(p.settings.latitude == 51.5);
    CHECK(p.settings.longitude == -0.1);
    CHECK(QSettings().value("site/longitude").toDouble() == -0.1);
    CHECK(p.settings.backlash == 100);   // (the other panes' settings as they were)
    w.showPane("");

    // the focuser's and the mount's Connect try the (absent) server
    for (auto* b : w.findChildren<QPushButton*>())
        if (b->text() == "Connect" && b->isVisible()) b->click();
    pump(300);

    // the next file's name follows the target and filter
    p.target->setCurrentText("Saturn");
    p.filter->setCurrentText("IR");
    p.updateStats();
    CHECK(p.nextFile->text().contains("IR-Saturn.ser"));
    p.filter->setCurrentText("");
    p.limit->setCurrentIndex(2);

    w.close();
    CHECK(QSettings().value("record/target").toString() == "Saturn");
    CHECK(QSettings().value("record/limit").toInt() == 60);
    CHECK(unexpectedModals() == "");
}

TEST_CASE("window: a replayed recording as the camera: preview, controls, recording", "[app]") {
    clearSettings();
    auto& m = Modals::get();
    m.clear();
    TempDir dir;
    const QString ser = makeSer(dir.file("saturn.ser"), 320, 240, 40);
    const QString out = dir.file("out");
    MainWindow w;
    MainWindowProbe p(w);
    w.setOutputDir(out);
    w.resize(1300, 850);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    w.connectCamera("sim-loop:" + ser);
    REQUIRE(p.cam);
    REQUIRE(p.session);
    REQUIRE(p.waitForFrames(5));
    CHECK(p.histInfo->text().contains("peak"));
    CHECK(p.sFrame->text() == "320×240 · 8-bit");
    CHECK(p.roiSize->text() == "320 × 240");
    CHECK(waitFor([&] { return p.tCentre->text() != "—"; }, 5000));   // the live focus analysis found the disc
    // Target: Auto looks at the image once a second
    CHECK(p.target->currentText() == "Auto");
    CHECK(waitFor([&] { return p.tAuto->text() != "Auto: no target yet"; }, 5000));
    CHECK(p.tAuto->text().startsWith("Auto:"));

    // the toolbar
    for (int id : {1, 2, 0}) p.zoom->button(id)->click();
    CHECK(p.preview->fitted());
    p.stretch->button(0)->click();
    CHECK_FALSE(p.preview->autoStretch());
    p.stretch->button(1)->click();
    CHECK(p.preview->autoStretch());
    for (const char* name : {"Debayer", "Auto WB", "Target box", "Reticle"}) {
        auto* c = checkBox(&w, name);
        REQUIRE(c);
        c->toggle();
        REQUIRE(p.waitForFrames(2));
        c->toggle();
    }

    // the preview: wheel, drag, keys, double-click, the right-click menu
    auto* pv = p.preview;
    const QPointF at(pv->width() / 2.0, pv->height() / 2.0);
    QWheelEvent wheel(at, pv->mapToGlobal(at), QPoint(), QPoint(0, 240), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(pv, &wheel);
    CHECK_FALSE(pv->fitted());
    QTest::mousePress(pv, Qt::LeftButton, {}, at.toPoint());
    QTest::mouseMove(pv, at.toPoint() + QPoint(30, 20));
    QTest::mouseRelease(pv, Qt::LeftButton, {}, at.toPoint() + QPoint(30, 20));
    QTest::mousePress(pv, Qt::MiddleButton, {}, at.toPoint());   // only the left button pans
    QTest::mouseRelease(pv, Qt::MiddleButton, {}, at.toPoint());
    QTest::keyClick(pv, Qt::Key_1);
    QTest::keyClick(pv, Qt::Key_C);
    QTest::keyClick(pv, Qt::Key_C);
    QTest::keyClick(pv, Qt::Key_X);
    QTest::keyClick(pv, Qt::Key_F);
    CHECK(pv->fitted());
    QTest::mouseDClick(pv, Qt::LeftButton, {}, at.toPoint());
    for (const char* item : {"1:1", "Crosshair", "Crosshair", "Fit"}) {
        QContextMenuEvent ctx(QContextMenuEvent::Mouse, at.toPoint(), pv->mapToGlobal(at.toPoint()));
        m.pickMenu(item);
        QApplication::sendEvent(pv, &ctx);
        REQUIRE(m.done());
    }
    CHECK(m.lastSeen().contains("Centre ROI here"));
    // centre the ROI on a point: a full frame becomes a crop around it
    {
        QContextMenuEvent ctx(QContextMenuEvent::Mouse, at.toPoint(), pv->mapToGlobal(at.toPoint()));
        m.pickMenu("Centre ROI here");
        QApplication::sendEvent(pv, &ctx);
        REQUIRE(m.done());
    }
    CHECK(p.cam->roi().width == 160);
    CHECK(p.cam->roi().height == 120);
    REQUIRE(p.waitForFrames(3));
    // and again on a crop: it moves, same size
    {
        QContextMenuEvent ctx(QContextMenuEvent::Mouse, QPoint(10, 10), pv->mapToGlobal(QPoint(10, 10)));
        m.pickMenu("Centre ROI here");
        QApplication::sendEvent(pv, &ctx);
        REQUIRE(m.done());
    }
    CHECK(p.cam->roi().width == 160);
    p.roiMax->click();
    CHECK(p.cam->roi().width == 320);
    p.roiCentre->click();
    emit p.roiPreset->activated(0);
    REQUIRE(p.bits->button(16)->isVisibleTo(&w));
    p.bits->button(16)->click();
    CHECK(p.cam->bitDepth() == 16);
    REQUIRE(p.waitForFrames(3));
    p.bits->button(8)->click();

    // gain and exposure: slider, label, the All controls box and the camera agree
    p.gain->setValue(300);
    CHECK(p.gainValue->text() == "300");
    CHECK(waitFor([&] { return p.cam->control("Gain") == 300; }, 2000));
    p.exposure->setValue(500);
    CHECK(waitFor([&] { return p.cam->control("Exposure") != 10000; }, 2000));
    w.showPane("cameras");   // every control the camera has: the rail's Cameras pane
    CHECK(p.controlBoxes.at("Gain")->isVisible());
    CHECK(p.controlBoxes.at("Exposure")->isVisible());
    p.controlBoxes.at("Gain")->setValue(123);
    CHECK(p.gain->value() == 123);
    CHECK(waitFor([&] { return p.cam->control("Gain") == 123; }, 2000));
    p.controlBoxes.at("Exposure")->setValue(20000);
    CHECK(p.expValue->text() == "20.0 ms");
    w.showPane("");

    // a recording: start, the badge, stop (Ctrl+R) → the file, renamed to mid-capture, and its sidecar
    p.target->setCurrentText("Saturn");
    p.filter->setCurrentText("R");
    p.record->click();
    REQUIRE(p.recording);
    pump(1300);
    p.updateStats();
    CHECK(p.recBadge->isVisible());
    CHECK(p.recBadge->text().startsWith("● REC 00:0"));
    CHECK(p.fState->text() == "● Recording");
    CHECK(p.record->text().startsWith("■  Stop"));
    p.roiMax->click();   // no format changes while recording
    press(w, Qt::Key_R, Qt::ControlModifier, [&] { w.toggleRecording(); });
    CHECK_FALSE(p.recording);
    CHECK(p.fMessage->text().startsWith("Saved"));
    auto sers = files(out, "*.ser");
    REQUIRE(sers.size() == 1);
    CHECK(sers[0].endsWith("-R-Saturn.ser"));
    const QString side = readAll(out + "/" + QFileInfo(sers[0]).completeBaseName() + ".txt");
    CHECK(side.contains("Target=Saturn"));
    CHECK(side.contains("Filter=R"));
    CHECK(side.contains("Camera=Simulated SER replay"));
    CHECK(side.contains("Gain=123"));

    // Auto as the target: the sidecar says why
    p.target->setCurrentText("Auto");
    p.filter->setCurrentText("");
    w.setNamedControl("Record", 1);
    REQUIRE(p.recording);
    pump(700);
    w.setNamedControl("Record", 1);   // already recording: nothing changes
    w.setNamedControl("Record", 0);
    CHECK_FALSE(p.recording);
    sers = files(out, "*.txt");
    REQUIRE(sers.size() == 2);
    CHECK(readAll(out + "/" + sers[0]).contains("TargetAuto="));

    // a replay that runs out ends the recording by itself, back to the live view; started within seconds of the last
    // one, with the same target, its name gets a -2
    w.connectCamera("sim:" + ser);
    p.record->click();
    REQUIRE(p.recording);
    CHECK(waitFor([&] { return !p.recording; }, 8000));
    CHECK(files(out, "*.ser").size() == 3);
    CHECK(files(out, "*.txt").size() == 3);

    // a folder that can't be made
    {
        QFile blocker(dir.file("file"));
        REQUIRE(blocker.open(QIODevice::WriteOnly));
    }
    w.connectCamera("sim-loop:" + ser);
    w.setOutputDir(dir.file("file") + "/sub");
    m.answer(QMessageBox::Ok);
    p.record->click();
    REQUIRE(m.done());
    CHECK(m.lastSeen().contains("Can't create"));
    CHECK_FALSE(p.recording);
    w.setOutputDir(out);

    // disconnecting or closing while recording asks first
    p.record->click();
    REQUIRE(p.recording);
    m.answer(QMessageBox::No);
    REQUIRE(p.cameraPane("Disconnect"));
    REQUIRE(m.done());
    CHECK(p.cam);
    CHECK(p.recording);
    m.answer(QMessageBox::No);
    w.close();
    REQUIRE(m.done());
    CHECK(w.isVisible());
    m.answer(QMessageBox::Yes);
    REQUIRE(p.cameraPane("Disconnect"));
    REQUIRE(m.done());
    CHECK_FALSE(p.cam);
    w.connectCamera("sim-loop:" + ser);
    p.record->click();
    REQUIRE(p.recording);
    w.printSummary();
    m.answer(QMessageBox::Yes);
    w.close();
    REQUIRE(m.done());
    CHECK_FALSE(w.isVisible());
    CHECK(unexpectedModals() == "");
}

// Regression (2026-10-29): SlopCap's window thread kept a whole core busy on a Windows machine with Intel graphics, at
// any frame size. That driver busy-waits for each vertical blank, so on Windows SlopCap draws without vsync; the
// preview then has to pace itself, and every switch of GL context is costly there too.
TEST_CASE("window: OpenGL without vsync on Windows, with it elsewhere; SLOPCAP_SWAP_INTERVAL overrides", "[app]") {
    qunsetenv("SLOPCAP_SWAP_INTERVAL");
    const auto f = preview::surfaceFormat();
    CHECK(f.version() == qMakePair(3, 3));
    CHECK(f.profile() == QSurfaceFormat::CoreProfile);
#ifdef _WIN32
    CHECK(f.swapInterval() == 0);
#else
    CHECK(f.swapInterval() == 1);
#endif
    qputenv("SLOPCAP_SWAP_INTERVAL", "2");
    CHECK(preview::surfaceFormat().swapInterval() == 2);
    qunsetenv("SLOPCAP_SWAP_INTERVAL");
}

namespace {

class PaintCounter : public QObject {
public:
    int paints = 0;
    bool eventFilter(QObject*, QEvent* e) override {
        if (e->type() == QEvent::Paint) ++paints;
        return false;
    }
};

}  // namespace

// Each shown frame costs CPU in SlopCap and in whatever copies the screen: with a remote viewer (here, the Claude
// session driving the test PC) SlopCap at 60 fps cost the machine ~1 core more than at rest (2026-10-29). The preview
// shows 30 a second unless asked otherwise; the side panel and the live focus score don't need even that.
TEST_CASE("window: the preview shows its display rate at most (30 fps unless chosen), the strip and focus score less", "[app]") {
    clearSettings();
    Modals::get().clear();
    TempDir dir;
    const QString ser = makeSer(dir.file("fast.ser"), 160, 120, 100, 25'000);   // 400 fps: faster than any screen
    MainWindow w;
    MainWindowProbe p(w);
    w.resize(1000, 700);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    w.connectCamera("sim-loop:" + ser);
    REQUIRE(p.waitForFrames(30));
    if (p.preview->software()) SKIP("no OpenGL 3.3 here: the software preview draws instead (its own test case)");
    CHECK(p.preview->imageSize() == QSize(160, 120));   // frames reach the GPU
    const double hz = w.screen() && w.screen()->refreshRate() > 1 ? w.screen()->refreshRate() : 60;
    PaintCounter strip;
    p.histogram->installEventFilter(&strip);
    // every composite of the window (Qt's flush of raster widgets plus the GPU view) ends in the GPU view's frameSwapped
    auto* gl = p.preview->findChild<QOpenGLWidget*>();
    REQUIRE(gl);
    struct Counts {
        int raw = 0, shown = 0, scored = 0, stripPaints = 0, composites = 0;
    };
    auto measure = [&](int ms) {
        Counts c;
        const int paints0 = strip.paints;
        const auto c1 = QObject::connect(p.preview, &preview::PreviewWidget::rawFrame, p.preview, [&c] { ++c.raw; });
        const auto c2 = QObject::connect(p.preview, &preview::PreviewWidget::frameShown, p.preview, [&c] { ++c.shown; });
        const auto c3 = QObject::connect(p.focus, &FocusController::liveUpdated, p.preview, [&c] { ++c.scored; });
        const auto c4 = QObject::connect(gl, &QOpenGLWidget::frameSwapped, p.preview, [&c] { ++c.composites; });
        QTest::qWait(ms);   // displayFps is counted over a second
        for (const auto& conn : {c1, c2, c3, c4}) QObject::disconnect(conn);
        c.stripPaints = strip.paints - paints0;
        return c;
    };

    REQUIRE(p.displayRate->currentData().toInt() == 30);
    auto c = measure(2500);
    double limit = std::min(30.0, hz);
    INFO("screen " << hz << " Hz, preview " << p.preview->displayFps() << " fps; in 2.5 s " << c.raw << " frames analysed, " << c.shown
                   << " shown, " << c.scored << " focus-scored, " << c.stripPaints << " strip repaints, " << c.composites
                   << " window composites");
    // One composite per shown frame: the strip, the readout histogram, the readouts and the overlays change with the
    // frame's paint (each composite costs SlopCap a texture upload and a present, and a screen-capturing session or
    // remote viewer a frame). The status bar's 4 updates a second are their own.
    if (c.composites == 0) WARN("no frameSwapped from the GPU view here: composites not counted");
    else CHECK(c.composites <= c.shown + 2.5 * 6 + 6);
    CHECK(p.preview->displayFps() > 0);
    CHECK(p.preview->displayFps() <= limit * 1.15 + 2);
    CHECK(c.shown <= 2.5 * (limit * 1.15 + 2));        // and the display work (histogram, stretch, balance) with it
    // collimation, ADC, ... get every frame the preview takes (more than it shows when polls outpace the display; a
    // slow build, software OpenGL under a sanitizer, may poll no faster than it paints)
    CHECK(c.raw >= c.shown);
    CHECK(c.scored <= 2.5 * 15 * 1.2 + 3);             // off the Focus tab: 15 a second
    CHECK(c.stripPaints <= 2.5 * 10 * 1.2 + 4);        // 10 a second
    CHECK(c.stripPaints > 0);
    CHECK(p.preview->ownContextSwitches() == 0);       // no makeCurrent of its own per frame

    p.displayRate->setCurrentIndex(p.displayRate->findData(15));
    CHECK(QSettings().value("preview/displayFps").toInt() == 15);
    measure(1200);   // the fps counter catches up
    c = measure(1500);
    INFO("15 fps chosen: preview " << p.preview->displayFps() << " fps, " << c.shown << " shown in 1.5 s");
    CHECK(p.preview->displayFps() > 0);
    CHECK(p.preview->displayFps() <= 15 * 1.15 + 2);
    CHECK(c.shown <= 1.5 * (15 * 1.15 + 2));

    p.displayRate->setCurrentIndex(p.displayRate->findData(0));   // the screen's rate
    measure(1200);
    c = measure(1500);
    INFO("screen rate chosen: preview " << p.preview->displayFps() << " fps");
    CHECK(p.preview->displayFps() <= hz * 1.15 + 2);   // unpaced it would be a paint per 8 ms poll, 125 a second

    // On the Focus tab the live score takes every frame the preview takes
    p.modes->button(MainWindow::Focus)->click();
    c = measure(1500);
    INFO("Focus tab: " << c.raw << " frames taken, " << c.scored << " scored in 1.5 s");
    CHECK(c.scored >= c.raw - 2);
    CHECK(c.scored > 0);
    p.histogram->removeEventFilter(&strip);
    CHECK(unexpectedModals() == "");
}

// Over Remote Desktop (Windows' own OpenGL 1.1) there can be no GPU view: the software preview draws the frames with
// QPainter instead. SLOPCAP_SOFTWARE_PREVIEW (slopcap --software-preview) chooses it whatever OpenGL there is.
TEST_CASE("window: the software preview (no OpenGL 3.3) shows the frames, zooms, pans and re-stretches", "[app]") {
    clearSettings();
    Modals::get().clear();
    TempDir dir;
    const QString ser = makeSer(dir.file("soft.ser"), 320, 240, 40);
    qputenv("SLOPCAP_SOFTWARE_PREVIEW", "1");
    MainWindow w;
    qunsetenv("SLOPCAP_SOFTWARE_PREVIEW");
    MainWindowProbe p(w);
    w.resize(1000, 700);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    auto* pv = p.preview;
    CHECK(pv->software());
    CHECK(pv->softwareReason().startsWith("forced"));
    CHECK(pv->findChild<QOpenGLWidget*>() == nullptr);   // no GPU view in the window at all
    w.connectCamera("sim-loop:" + ser);
    REQUIRE(p.waitForFrames(10));
    CHECK(waitFor([&] { return pv->imageSize() == QSize(320, 240); }, 3000));   // the frames are drawn
    CHECK(waitFor([&] { return pv->displayFps() > 5; }, 4000));
    CHECK(pv->ownContextSwitches() == 0);

    // the picture: the disc bright in the middle, the sky dark; it moves (the recording's disc sways)
    auto shot = [pv] { return pv->grab().toImage(); };
    const QPoint disc(pv->width() / 2 + 10, pv->height() / 2 + 7), sky(pv->width() / 2, 12);
    QImage img = shot();
    INFO("preview " << pv->width() << " x " << pv->height());
    CHECK(qGray(img.pixel(disc)) > 100);
    CHECK(qGray(img.pixel(sky)) < 40);
    CHECK(waitFor([&] { return shot() != img; }, 3000));

    // zoom, pan, fit: still the picture
    pv->zoomTo(4.0);
    CHECK_FALSE(pv->fitted());
    CHECK(qGray(shot().pixel(pv->width() / 2 + 6, pv->height() / 2 + 4)) > 100);
    const QPoint at(pv->width() / 2, pv->height() / 2);
    QTest::mousePress(pv, Qt::LeftButton, {}, at);
    QTest::mouseMove(pv, at + QPoint(30, 20));
    QTest::mouseRelease(pv, Qt::LeftButton, {}, at + QPoint(30, 20));
    pv->fitToWindow();
    CHECK(pv->fitted());
    CHECK(qGray(shot().pixel(disc)) > 100);

    // new levels re-stretch it: black above the disc leaves it dark
    pv->setLevels({0.9, 1.0, 1.0, {1.0, 1.0, 1.0}});
    CHECK(waitFor([&] { return qGray(shot().pixel(disc)) < 30; }, 3000));
    w.stopCapture();
    pv->setLevels({0.0, 1.0, 1.0, {1.0, 1.0, 1.0}});   // stopped: the last frame is re-stretched
    CHECK(waitFor([&] { return qGray(shot().pixel(disc)) > 100; }, 3000));

    // forceSoftware() does what the environment variable does, for previews made after it
    preview::PreviewWidget::forceSoftware(true);
    {
        preview::PreviewWidget forced;
        CHECK(forced.software());
    }
    preview::PreviewWidget::forceSoftware(false);
    CHECK(unexpectedModals() == "");
}

// On a nearly full SSD the disk can't keep up with full frame (v4, 2026-10-30): the buffer fills, then frames are lost.
TEST_CASE("window: a disk falling behind is reported while the buffer fills, before frames are lost", "[app]") {
    clearSettings();
    Modals::get().clear();
    TempDir dir;
    const QString ser = makeSer(dir.file("fast.ser"), 160, 120, 100, 25'000);   // 400 fps
    MainWindow w;
    MainWindowProbe p(w);
    w.resize(1000, 700);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    w.setOutputDir(dir.file("out"));
    w.connectCamera("sim-loop:" + ser);
    REQUIRE(p.waitForFrames(5));
    p.testRingBytes = 64 * 20480;                                                              // 64 slots
    p.testBeforeWrite = [] { std::this_thread::sleep_for(std::chrono::milliseconds(20)); };   // 50 frames a second
    p.record->click();
    REQUIRE(p.recording);
    CHECK(waitFor([&] { return p.fMessage->text().contains("falling behind"); }, 5000));
    CHECK(p.fRing->styleSheet().contains("color"));
    p.record->click();
    CHECK_FALSE(p.recording);
    // a disk that keeps up: no warning colour
    p.testBeforeWrite = {};
    p.record->click();
    REQUIRE(p.recording);
    pump(800);
    p.updateStats();
    CHECK_FALSE(p.fRing->styleSheet().contains("color"));
    p.record->click();
    CHECK_FALSE(p.recording);
    CHECK(unexpectedModals() == "");
}

TEST_CASE("window: the display rate is remembered", "[app]") {
    clearSettings();
    {
        MainWindow w;
        MainWindowProbe p(w);
        CHECK(p.preview->displayLimit() == preview::PreviewWidget::kDefaultDisplayLimit);
        p.displayRate->setCurrentIndex(p.displayRate->findData(60));
        CHECK(p.preview->displayLimit() == 60);
    }
    MainWindow w;
    MainWindowProbe p(w);
    CHECK(p.displayRate->currentData().toInt() == 60);
    CHECK(p.preview->displayLimit() == 60);
}

TEST_CASE("window: numbers that change every frame don't move the layout", "[app]") {
    // The target, sharpness and histogram readouts change on every frame. When their text widths drove the side
    // columns' widths (280-320 px, from their content) and the stats beside the histogram, the preview, the histogram
    // and both columns jumped about with every frame (2026-10-22, the user on the rig).
    clearSettings();
    MainWindow w;
    MainWindowProbe p(w);
    w.resize(1600, 900);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    p.statsTimer.stop();   // it would clear the footer readouts set below (no camera)
    auto layout = [&] {
        waitFor([] { return false; }, 100);   // let the layouts settle
        std::vector<std::pair<const char*, QRect>> out;
        for (auto [name, wid] : std::initializer_list<std::pair<const char*, QWidget*>>{
                 {"left column", p.left}, {"right column", p.right}, {"preview", p.preview}, {"histogram", p.histogram},
                 {"centre", p.tCentre}, {"margin", p.tMargin}, {"size", p.tDisc}, {"dispersion", p.tDisp},
                 {"sharpness", p.sSharp}, {"strip dispersion", p.sDisp}, {"frame", p.sFrame}, {"peak and clipped", p.histInfo},
                 {"footer fps", p.fFps}, {"footer message", p.fMessage}})
            out.emplace_back(name, QRect(wid->mapTo(&w, QPoint()), wid->size()));
        return out;
    };
    auto show = [&](const QString& centre, const QString& margin, const QString& size, const QString& disp, const QString& sharp,
                    const QString& hist, const QString& fps) {
        p.tCentre->setText(centre);
        p.tMargin->setText(margin);
        p.tDisc->setText(size);
        p.tDisp->setText(disp);
        p.sDisp->setText(disp);
        p.sSharp->setText(sharp);
        p.histInfo->setText(hist);
        p.fState->setText("○ Previewing");
        p.fFps->setText(fps);
        return layout();
    };
    const auto small = show("8, 6", "0 px", "9 × 9 px", "0.0, 0.0 px", "0.50", "peak 5% · clipped 0.00%", "0.0 fps");
    const auto large = show("3839, 2159", "1079 px", "3840 × 2160 px", "-12.3, -45.6 px", "1.00", "peak 100% · clipped 100.00%", "154.1 fps");
    for (std::size_t i = 0; i < small.size(); ++i) {
        const auto r = [](QRect q) { return QString("%1,%2 %3x%4").arg(q.x()).arg(q.y()).arg(q.width()).arg(q.height()).toStdString(); };
        INFO(small[i].first << ": " << r(small[i].second) << " then " << r(large[i].second));
        CHECK(small[i].second == large[i].second);
    }
}

TEST_CASE("window: full view", "[app]") {
    clearSettings();
    auto& m = Modals::get();
    m.clear();
    TempDir dir;
    const QString ser = makeSer(dir.file("moon.ser"));
    MainWindow w;
    MainWindowProbe p(w);
    w.setOutputDir(dir.file("out"));
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    w.connectCamera("sim-loop:" + ser);
    REQUIRE(p.waitForFrames(2));

    w.setMode(MainWindow::Focus);
    // one screen: straight to full view (back to Capture: it's the live view); several: a menu asks which
    if (QGuiApplication::screens().size() > 1) m.pickMenu("(this window's screen)");
    button(&w, "Full screen")->click();
    REQUIRE(p.fullView);
    CHECK(p.mode == MainWindow::Capture);
    CHECK_FALSE(p.cameraPill->isVisible());
    CHECK_FALSE(p.rail->isVisible());
    CHECK(p.fullBar->isVisible());
    // the bar's controls work like the sidebar's
    p.fullBar->gain->setValue(250);
    CHECK(p.gain->value() == 250);
    CHECK(waitFor([&] { return p.cam->control("Gain") == 250; }, 2000));
    p.fullBar->exposure->setValue(400);
    emit p.fullBar->stretch->idClicked(0);
    CHECK_FALSE(p.preview->autoStretch());
    emit p.fullBar->stretch->idClicked(1);
    p.fullBar->record->click();
    CHECK(p.recording);
    pump(600);
    p.fullBar->record->click();
    CHECK_FALSE(p.recording);
    // the bar hides while the mouse rests, and comes back when it moves
    p.fullIdle.start(1);
    CHECK(waitFor([&] { return !p.fullBar->isVisible(); }, 2000));
    QTest::mouseMove(p.preview, QPoint(50, 50));
    QMouseEvent move(QEvent::MouseMove, QPointF(60, 60), p.preview->mapToGlobal(QPointF(60, 60)), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(p.preview, &move);
    CHECK(waitFor([&] { return p.fullBar->isVisible(); }, 2000));
    w.resize(w.width() - 10, w.height());
    pump(100);
    p.fullBar->exit->click();
    CHECK_FALSE(p.fullView);
    CHECK(p.cameraPill->isVisible());
    CHECK(p.rail->isVisible());
    // the keys: F11 toggles, Esc leaves; the toolbar button leaves too
    press(w, Qt::Key_F11, Qt::NoModifier, [&] { w.setFullView(true); });
    CHECK(p.fullView);
    press(w, Qt::Key_Escape, Qt::NoModifier, [&] { w.setFullView(false); });
    CHECK_FALSE(p.fullView);
    w.setFullView(true);
    w.setFullView(true);   // already
    CHECK(p.fullView);
    QMetaObject::invokeMethod(&w, [&] { button(&w, "Full screen")->click(); });   // hidden in full view: the menu path
    pump(100);
    w.setFullView(false);
    CHECK_FALSE(p.fullView);
    w.showMaximized();
    w.setFullView(true);
    w.setFullView(false);
#ifndef Q_OS_MACOS   // (macOS animates in and out of full screen: the window state settles later)
    CHECK(waitFor([&] { return w.isMaximized(); }, 2000));
#endif
    // stopped, the frame on screen is re-stretched in place
    w.stopCapture();
    p.stretch->button(0)->click();
    p.stretch->button(1)->click();
    CHECK(unexpectedModals() == "");
}

#ifdef SLOPCAP_FAKE_ASI
TEST_CASE("window: a ZWO camera (fake SDK): gain presets, controls, formats, saved settings", "[app]") {
    REQUIRE(useFakeAsi());
    auto& f = fake::asi();
    clearSettings();
    auto& m = Modals::get();
    m.clear();
    MainWindow w;
    MainWindowProbe p(w);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    w.connectCamera("asi");
    REQUIRE(p.cam);
    REQUIRE(p.waitForFrames(3));
    CHECK(p.cameraPill->text().contains("ZWO ASI585MC · 21.5 °C"));

    // the SDK's gain landmarks as buttons (repeats left out)
    const auto presets = p.gainPresets->findChildren<QPushButton*>();
    CHECK(presets.size() == 5);
    button(p.gainPresets, "Low noise 252")->click();
    CHECK(p.gain->value() == 252);
    CHECK(p.controlBoxes.at("Offset")->value() == 50);
    CHECK(waitFor([&] { return f.control("Gain")->value == 252 && f.control("Offset")->value == 50; }, 3000));
    button(p.gainPresets, "Preset 400")->click();
    CHECK(p.gain->value() == 400);

    p.exposure->setValue(700);
    CHECK(waitFor([&] { return f.control("Exposure")->value != 10000; }, 3000));
    CHECK(p.controlBoxes.size() == 5);   // the writable ones
    p.controlBoxes.at("WB_R")->setValue(60);
    CHECK(waitFor([&] { return f.control("WB_R")->value == 60; }, 3000));

    // two readout modes: the high-speed switch
    REQUIRE(p.highSpeed->isVisibleTo(&w));
    CHECK_FALSE(p.readout->isVisibleTo(&w));
    p.highSpeed->setChecked(true);
    CHECK(f.control("HighSpeedMode")->value == 1);
    REQUIRE(p.waitForFrames(2));
    p.bits->button(16)->click();
    CHECK(p.cam->bitDepth() == 16);
    REQUIRE(p.waitForFrames(2));
    const int i = p.roiPreset->findData(QSize(320, 240));
    REQUIRE(i >= 0);
    p.roiPreset->setCurrentIndex(i);
    emit p.roiPreset->activated(i);
    CHECK(f.width == 320);
    CHECK(f.startX == 160);
    CHECK(f.startY == 120);
    REQUIRE(p.waitForFrames(2));

    // disconnecting keeps the camera's format and controls; connecting again restores them
    REQUIRE(p.cameraPane("Disconnect"));
    const QString key = "cameras/ZWO-ZWO_ASI585MC-a0a1a2a3a4a5a6a7/";
    CHECK(QSettings().value(key + "bits").toInt() == 16);
    CHECK(QSettings().value(key + "readout").toInt() == 1);
    CHECK(QSettings().value(key + "controls/WB_R").toInt() == 60);
    f.control("WB_R")->value = 52;
    REQUIRE(p.cameraPane("asi:0"));
    REQUIRE(p.cam);
    CHECK(p.cam->bitDepth() == 16);
    CHECK(p.cam->roi().width == 320);
    CHECK(p.highSpeed->isChecked());
    CHECK(f.control("WB_R")->value == 60);
    p.roiMax->click();
    CHECK(f.width == 640);

    // a saved format the camera refuses, and a control it doesn't have
    REQUIRE(p.cameraPane("Disconnect"));
    QSettings().setValue(key + "roi", QRect(0, 0, 100, 100));
    QSettings().setValue(key + "controls/Bogus", 1);
    w.connectCamera("asi");
    CHECK(p.fMessage->text().contains("Saved format not accepted"));

    // the camera won't start: no session, so controls go to it directly (and its errors show)
    REQUIRE(p.cameraPane("Disconnect"));
    f.fail["ASIStartVideoCapture"] = 1;
    m.answer(QMessageBox::Ok);
    w.connectCamera("asi");
    REQUIRE(m.done());
    CHECK(m.lastSeen().contains("Could not start"));
    CHECK_FALSE(p.session);
    p.gain->setValue(5);
    CHECK(f.control("Gain")->value == 5);
    w.setNamedControl("Gain", 100000);
    CHECK(p.fMessage->text().contains("out of range"));
    f.fail.clear();
    REQUIRE(p.cameraPane("Disconnect"));

    // the camera won't open
    f.fail["ASIOpenCamera"] = 2;
    m.answer(QMessageBox::Ok);
    w.connectCamera("asi");
    REQUIRE(m.done());
    CHECK(m.lastSeen().contains("Could not open asi"));
    f.fail.clear();
    // a camera with neither gain nor exposure: those sliders are off
    std::erase_if(f.cam().controls, [](const fake::AsiControl& c) { return c.name == "Gain" || c.name == "Exposure"; });
    w.connectCamera("asi");
    CHECK_FALSE(p.gain->isEnabled());
    CHECK_FALSE(p.exposure->isEnabled());
    w.printSummary();
    w.stopCapture();
    REQUIRE(p.cameraPane("Disconnect"));

#ifdef SLOPCAP_FAKE_QHY
    // a QHY camera with three read modes: a list instead of the switch
    auto& q = fake::qhy();
    q.reset();
    q.frameMs = 10;
    q.cam().width = 640, q.cam().height = 480;
    q.cam().modes[2].width = 640, q.cam().modes[2].height = 400;
    w.connectCamera("qhy");
    REQUIRE(p.cam);
    CHECK(p.readout->isVisibleTo(&w));
    CHECK_FALSE(p.highSpeed->isVisibleTo(&w));
    REQUIRE(p.readout->count() == 3);
    REQUIRE(p.waitForFrames(2));
    p.readout->setCurrentIndex(2);
    emit p.readout->activated(2);
    CHECK(p.cam->readoutMode() == 2);
    CHECK(p.roiPreset->itemText(0) == "Full 640 × 400");
    REQUIRE(p.waitForFrames(2));
    CHECK(button(p.gainPresets, "HCG"));
    w.close();
#endif
    CHECK(unexpectedModals() == "");
}
#endif
