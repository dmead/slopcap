// A Nikon DSLR in the window (tests/fakes/fake_nikon.*): its live view as a video camera (frames arrive, it can be
// recorded, a sweep keeps its frames a step), its test pictures as a stills camera (no recording, one picture a
// step), and both in the camera list only when a Nikon was found.
#include "app/focus_views.hpp"
#include "app_harness.hpp"
#include "camera/nikon_camera.hpp"
#include "camera/open_camera.hpp"
#include "fakes/fake_nikon.hpp"

#include <QDir>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTest>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;

namespace {

struct Nikons {
    fake::NikonCam cam;
    fake::NikonSource source;
    Nikons() {
        source.cams = {&cam};
        setNikonDeviceSource(&source);
    }
    ~Nikons() {
        setNikonDeviceSource(nullptr);
        CHECK(cam.destructive.load() == 0);   // nothing sent that could change the camera's card
        CHECK(cam.cardWrites.load() == 0);
    }
    Nikons(const Nikons&) = delete;
    Nikons& operator=(const Nikons&) = delete;
};

bool listed(const std::vector<std::string>& lines, const std::string& line) { return std::ranges::find(lines, line) != lines.end(); }

std::string unexpectedModals() { return Modals::get().takeUnexpected().join("; ").toStdString(); }

}  // namespace

TEST_CASE("nikon: in the camera list only when one is found, as each of its two cameras", "[app][nikon]") {
    {
        fake::NikonSource none;
        setNikonDeviceSource(&none);
        const auto lines = listCameras();
        CHECK(std::ranges::none_of(lines, [](const std::string& l) { return l.starts_with("nikon"); }));
        setNikonDeviceSource(nullptr);
    }
    Nikons n;
    auto lines = listCameras();
    CHECK(listed(lines, "nikon:0  D5100  live view"));
    CHECK(listed(lines, "nikon-stills:0  D5100  test pictures"));
    n.source.problem = "no permission";   // listed all the same, with why it may not open
    lines = listCameras();
    CHECK(listed(lines, "nikon:0  D5100  live view  (no permission)"));
    CHECK(listed(lines, "nikon-stills:0  D5100  test pictures  (no permission)"));
    CHECK(n.cam.ops().empty());   // listing asks the camera nothing
}

TEST_CASE("nikon: live view in the window is a video camera", "[app][nikon]") {
    Modals::get().clear();
    clearSettings();
    Nikons n;
    TempDir dir;
    MainWindow w;
    MainWindowProbe p(w);
    w.setOutputDir(dir.file("out"));
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    auto spins = p.sweepPanel->findChildren<QSpinBox*>();
    REQUIRE(spins.size() == 5);   // from, to, step, frames, settle
    spins[3]->setValue(40);
    w.connectCamera("nikon");
    REQUIRE(p.cam);
    CHECK_FALSE(p.cam->info().stills);
    CHECK(p.cam->info().model == "D5100 live view");
    CHECK(p.cam->info().sensorWidth == n.cam.liveWidth);
    REQUIRE(p.waitForFrames(5));
    CHECK(n.cam.liveView.load());
    CHECK(spins[3]->value() == 40);   // several frames a step, as with any video camera
    CHECK(p.controlBoxes.contains("Zoom"));
    CHECK(p.controlBoxes.contains("Exposure"));
    CHECK(p.controlBoxes.contains("ISO"));
    CHECK(p.controlBoxes.contains("Compensation"));
    CHECK_FALSE(p.controlBoxes.contains("Interval"));
    CHECK(p.exposure->isEnabled());
    p.controlBoxes["Zoom"]->setValue(2);   // the camera takes it between two frames
    CHECK(waitFor([&] { return n.cam.prop(fake::nikon::kLiveViewZoom) == 2; }, 10000));
    // recorded like any other camera
    REQUIRE(p.record->isEnabled());
    p.record->click();
    REQUIRE(p.recording);
    pump(600);
    p.record->click();
    CHECK_FALSE(p.recording);
    CHECK_FALSE(QDir(dir.file("out")).entryList({"*.ser"}, QDir::Files).isEmpty());
    p.disconnectCamera();
    CHECK_FALSE(n.cam.liveView.load());   // live view ended with the connection
    CHECK(n.cam.shots.load() == 0);       // and no picture was ever taken
    CHECK(unexpectedModals() == "");
}

TEST_CASE("nikon: test pictures in the window are a stills camera", "[app][nikon]") {
    Modals::get().clear();
    clearSettings();
    Nikons n;
    MainWindow w;
    MainWindowProbe p(w);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    auto spins = p.sweepPanel->findChildren<QSpinBox*>();
    REQUIRE(spins.size() == 5);
    spins[3]->setValue(40);
    w.connectCamera("nikon-stills");
    REQUIRE(p.cam);
    CHECK(p.cam->info().stills);
    CHECK(p.cam->info().model == "D5100");
    REQUIRE(p.waitForFrames(2));
    CHECK(spins[3]->value() == 1);   // one picture a position
    CHECK_FALSE(p.record->isEnabled());
    QTest::keyClick(&w, Qt::Key_R, Qt::ControlModifier);   // nor by its shortcut
    pump(200);
    CHECK_FALSE(p.recording);
    CHECK(p.controlBoxes.contains("Exposure"));
    CHECK(p.controlBoxes.contains("ISO"));
    CHECK(p.controlBoxes.contains("Interval"));
    CHECK_FALSE(p.controlBoxes.contains("Zoom"));
    p.controlBoxes["Exposure"]->setValue(1e6 / 60);   // the camera takes it between two pictures
    CHECK(waitFor([&] { return p.cam->control("Exposure").value_or(0) > 16000; }, 10000));
    CHECK(n.cam.shots.load() >= 2);
    CHECK_FALSE(n.cam.liveView.load());
    p.disconnectCamera();
    CHECK(spins[3]->value() == 40);   // the video setting back
    CHECK(unexpectedModals() == "");
}
