// Settings kept per target and filter (MainWindow::followProfile): off unless ticked; gain and exposure for each
// target with each filter, the frame's size for each target; put back when the target or the filter is chosen again,
// by the user, the wheel or a script; not during a recording; kept for the next start.
#include "app_harness.hpp"
#include "devices/filter_wheel.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QSettings>
#include <QSlider>
#include <QTest>

#include <catch2/catch_test_macros.hpp>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;

TEST_CASE("profiles: gain and exposure per target and filter, the frame's size per target", "[app][profiles]") {
    clearSettings();
    QSettings().remove("wheel");
    auto& m = Modals::get();
    m.clear();
    TempDir dir;
    const QString ser = makeSer(dir.file("planet.ser"));
    MainWindow w;
    MainWindowProbe p(w);
    w.setOutputDir(dir.file("out"));
    w.resize(1500, 950);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    w.connectCamera("sim-loop:" + ser);
    REQUIRE(p.cam);
    REQUIRE(p.waitForFrames());
    auto gain = [&] { return *w.controlValue("Gain"); };
    auto exposure = [&] { return *w.controlValue("Exposure"); };
    auto roi = [&] { return w.status()["camera"].toObject()["roi"].toString().section('+', 0, 0); };
    auto choose = [&](const QString& target, const QString& filter) {
        p.target->setCurrentText(target);
        p.filter->setCurrentText(filter);
        p.updateStats();
    };

    // off unless asked for: the settings stay as they are whatever is chosen
    REQUIRE(p.profiles);
    CHECK(p.profiles->isVisible());
    CHECK_FALSE(p.profiles->isChecked());
    choose("Jupiter", "R");
    w.setNamedControl("Gain", 111);
    choose("Jupiter", "G");
    w.setNamedControl("Gain", 222);
    choose("Jupiter", "R");
    CHECK(gain() == 222);

    // ticked: what is set now is the present target and filter's, and from here each has its own
    p.profiles->setChecked(true);
    CHECK(QSettings().value("profiles/on").toBool());
    CHECK(gain() == 222);
    w.setNamedControl("Gain", 111);
    w.setNamedControl("Exposure", 8000);
    choose("Jupiter", "G");
    CHECK(gain() == 111);   // (green was never used: what is set stays, and becomes green's)
    w.setNamedControl("Gain", 222);
    w.setNamedControl("Exposure", 12000);
    choose("Jupiter", "R");
    CHECK(gain() == 111);
    CHECK(exposure() == 8000);
    CHECK(p.gain->value() == 111);   // (the sliders follow)
    CHECK(p.fMessage->text() == "Jupiter · R: the settings it was last used with");
    choose("Jupiter", "G");
    CHECK(gain() == 222);
    CHECK(exposure() == 12000);
    choose("Jupiter", "");
    CHECK(gain() == 222);   // (no filter: its own, new)
    w.setNamedControl("Gain", 50);
    choose("Jupiter", "G");
    CHECK(gain() == 222);
    choose("Jupiter", "");
    CHECK(gain() == 50);
    CHECK(p.fMessage->text() == "Jupiter: the settings it was last used with");

    // another target: its own settings, and its own frame size (the filter's go with the target)
    choose("Jupiter", "R");
    REQUIRE(w.setNamed("Roi", "160x120").isEmpty());
    CHECK(roi() == "160x120");
    choose("Saturn", "R");
    CHECK(gain() == 111);       // new: as it was
    CHECK(roi() == "160x120");
    REQUIRE(w.setNamed("Roi", "full").isEmpty());
    w.setNamedControl("Gain", 333);
    choose("Jupiter", "R");
    CHECK(gain() == 111);
    CHECK(waitFor([&] { return roi() == "160x120"; }, 3000));
    choose("Saturn", "R");
    CHECK(gain() == 333);
    CHECK(waitFor([&] { return roi() == "320x240"; }, 3000));
    REQUIRE(p.waitForFrames());

    // the wheel turning is the filter chosen: its settings follow
    choose("Jupiter", "R");
    w.openWheel("sim:5");
    REQUIRE(waitFor([&] { return p.wheel->ready(); }, 10000));
    REQUIRE(w.setNamed("Slots", "L,R,G,B,IR").isEmpty());
    REQUIRE(w.setNamed("Filter", "G").isEmpty());
    REQUIRE(waitFor([&] { return p.filter->currentText() == "G" && !p.wheel->moving(); }, 10000));
    p.updateStats();
    CHECK(gain() == 222);
    REQUIRE(w.setNamed("Filter", "R").isEmpty());
    REQUIRE(waitFor([&] { return p.filter->currentText() == "R" && !p.wheel->moving(); }, 10000));
    p.updateStats();
    CHECK(gain() == 111);
    p.wheel->close();
    REQUIRE(waitFor([&] { return !p.wheel->ready(); }, 5000));
    choose("Jupiter", "R");

    // a recording keeps what it began with: the change waits until it has ended
    REQUIRE(w.setNamed("Record", "1").isEmpty());
    REQUIRE(waitFor([&] { return p.recording; }, 5000));
    choose("Jupiter", "G");
    CHECK(gain() == 111);
    REQUIRE(w.setNamed("Record", "0").isEmpty());
    REQUIRE(waitFor([&] { return !p.recording; }, 5000));
    p.updateStats();
    CHECK(gain() == 222);

    // unticked again: nothing follows
    p.profiles->setChecked(false);
    choose("Jupiter", "R");
    CHECK(gain() == 222);
    p.profiles->setChecked(true);   // (what is set now, 222, is now red's)
    w.close();

    // the next start has them
    MainWindow next;
    MainWindowProbe p2(next);
    next.show();
    CHECK(p2.profiles->isChecked());
    next.connectCamera("sim-loop:" + ser);
    REQUIRE(p2.cam);
    REQUIRE(p2.waitForFrames());
    auto gain2 = [&] { return *next.controlValue("Gain"); };
    CHECK(p2.target->currentText() == "Jupiter");
    CHECK(gain2() == 222);
    p2.target->setCurrentText("Saturn");
    p2.updateStats();
    CHECK(gain2() == 333);
    p2.target->setCurrentText("Jupiter");
    p2.filter->setCurrentText("G");
    p2.updateStats();
    CHECK(gain2() == 222);
    p2.filter->setCurrentText("");
    p2.updateStats();
    CHECK(gain2() == 50);
    CHECK(m.takeUnexpected().isEmpty());
    p2.disconnectCamera();
    clearSettings();
    QSettings().remove("wheel");
}
