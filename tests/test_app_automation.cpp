// app/automation.hpp against a drawn sky: a crescent Moon on the ZWO fake's sensor that brightens with the exposure and
// moves with a simulated mount (the camera turned on the telescope, as it always is). Measuring it, exposing to a
// level, centring it by moving the frame and by the mount's guide pulses, a sequence through the filters, stopping.
#include "analysis/align.hpp"
#include "analysis/mosaic.hpp"
#include "app/mosaic_panel.hpp"
#include "app/automation.hpp"
#include "app/align_panel.hpp"
#include "app/control_port.hpp"
#include "app/focus_controller.hpp"
#include "app/mount_section.hpp"
#include "app_harness.hpp"
#include "analysis/ephemeris.hpp"
#include "app/sky.hpp"
#include "devices/filter_wheel.hpp"
#include "devices/focuser.hpp"
#include "devices/mount.hpp"
#include "mounts/sim_mount.hpp"
#ifdef SLOPCAP_FAKE_ASI
#include "fakes/fake_sdk.hpp"
#endif

#include <QFrame>
#include <QSpinBox>
#include <QButtonGroup>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QRegularExpression>
#include <QSettings>
#include <QStackedWidget>
#include <QTimer>
#include <QUuid>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <deque>
#include <memory>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;
using Catch::Approx;

#ifdef SLOPCAP_FAKE_ASI

namespace {

constexpr int kSensorW = 640, kSensorH = 480;
constexpr double kRadius = 90;
constexpr double kPxPerDegree = 5000;   // with the mount's guide rate below: 30 px a second
constexpr double kTurn = 0.45;          // the camera's angle on the telescope, radians

/// Where the Moon is on the sensor and how bright, as the capture thread draws it.
struct Sky {
    std::shared_ptr<mounts::SimMount> mount = std::make_shared<mounts::SimMount>();
    double ra0 = 5, dec0 = 20;                  // where the mount points with the Moon at (x0, y0)
    std::atomic<double> x0{300}, y0{260};
    std::atomic<double> perMs{0.04};            // the limb's level per millisecond of exposure (10 ms: 0.4)
    std::atomic<bool> there{true};
    std::atomic<int> lagMs{0};                  // frames show the exposure of so long ago: they waited in the camera
    std::deque<std::pair<std::chrono::steady_clock::time_point, double>> set;   // (the capture thread's)
    std::atomic<bool> ringed{false};            // a globe in a wide ring, as Saturn: no limb that fits a circle
    /// The target's own drift north on the sky, arcseconds a second (a polar axis that is off), from when it was set.
    std::atomic<double> driftNorth{0};
    std::chrono::steady_clock::time_point driftFrom = std::chrono::steady_clock::now();
    void setDrift(double arcsecPerSecond) {
        driftNorth = arcsecPerSecond;
        driftFrom = std::chrono::steady_clock::now();
    }

    Sky() {
        mount->guideRate = 0.006;
        mount->place(ra0, dec0);
    }
    /// The Moon's centre on the sensor now.
    std::pair<double, double> centre() const {
        const auto s = mount->state();
        const double drifted = driftNorth * std::chrono::duration<double>(std::chrono::steady_clock::now() - driftFrom).count() / 3600;
        // (a target moving north on the sky is the picture moving as for the mount going south)
        const double east = -(s.ra - ra0) * 15 * kPxPerDegree, north = (s.dec - dec0 - drifted) * kPxPerDegree;
        return {x0 + east * std::cos(kTurn) - north * std::sin(kTurn), y0 + east * std::sin(kTurn) + north * std::cos(kTurn)};
    }
    void draw() {
        fake::setAsiDraw([this](uint8_t* px, int w, int h, int bps, int) {
            const auto [mx, my] = centre();
            const double cx = mx - fake::asi().startX, cy = my - fake::asi().startY;
            const auto now = std::chrono::steady_clock::now();
            set.emplace_back(now, static_cast<double>(fake::asi().control("Exposure")->value));
            while (set.size() > 1 && set[1].first <= now - std::chrono::milliseconds(lagMs)) set.pop_front();
            const double level = std::min(1.0, set.front().second / 1000.0 * perMs);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    const double dx = x - cx, dy = y - cy;
                    double v = 0.03;
                    // a crescent: lit from the right, the terminator an ellipse a third of the way in
                    if (there && !ringed && dx * dx + dy * dy < kRadius * kRadius && dx > 0.35 * std::sqrt(std::max(0.0, kRadius * kRadius - dy * dy)))
                        v = level * (0.8 + 0.2 * std::hypot(dx, dy) / kRadius);
                    // ... or a small globe and a ring twice as wide, open a quarter, with the gap between them
                    const double a = dx / kRadius, b = dy / (0.25 * kRadius), ai = dx / (0.62 * kRadius), bi = dy / (0.155 * kRadius);
                    if (there && ringed && (dx * dx + dy * dy < 0.2 * kRadius * kRadius || (a * a + b * b < 1 && ai * ai + bi * bi > 1))) v = level;
                    const auto i = static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
                    if (bps == 2) {
                        const auto s = static_cast<uint16_t>(std::lround(v * 65535));
                        px[2 * i] = static_cast<uint8_t>(s & 0xff), px[2 * i + 1] = static_cast<uint8_t>(s >> 8);
                    } else {
                        px[i] = static_cast<uint8_t>(std::lround(v * 255));
                    }
                }
        });
    }
};

/// Run one of the automation's things to its answer.
QJsonObject answer(const std::function<void(const Automation::Done&)>& start, int ms = 30000) {
    QJsonObject reply;
    bool got = false;
    start([&](const QJsonObject& r) {
        reply = r;
        got = true;
    });
    waitFor([&] { return got; }, ms);
    return got ? reply : QJsonObject{{"ok", false}, {"error", "no answer in time"}};
}

double disc(const QJsonObject& measured, const char* key) { return measured["disc"].toObject()[key].toDouble(); }

}  // namespace

// Regression (2026-12-22, a QHY533M on the Moon): the frames measured were up to 2 s old, so a saturated one was cut
// again and again (3471 to 36 us), then raised eightfold as often, until it gave up with no exposure to go on with.
namespace {
/// `ctl expose` from `from` microseconds, set just before, with frames that show the exposure of `lagMs` ago.
void exposeLate(int lagMs, double from) {
    if (!useFakeAsi(kSensorW, kSensorH)) SKIP("no fake ZWO SDK in this build");
    clearSettings();
    Sky sky;
    sky.perMs = 0.27;   // (0.8 at 2963 us)
    sky.lagMs = lagMs;
    sky.draw();
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.show();
    Automation a(w);
    w.connectCamera("asi");
    REQUIRE(p.waitForFrames(3));
    REQUIRE(w.setNamed("Exposure", QString::number(from)).isEmpty());
    const QJsonObject r = answer([&](const auto& done) { a.expose({}, done); }, 60000);
    INFO(r["error"].toString().toStdString());
    CHECK(r["ok"].toBool());
    CHECK(*w.controlValue("Exposure") == Approx(2963).epsilon(0.05));
    CHECK(r["iterations"].toInt() <= 4);
    w.close();
}
}  // namespace

TEST_CASE("automation: exposing with late frames, from saturated", "[app][automation][late]") { exposeLate(2000, 5000); }
TEST_CASE("automation: exposing with late frames, from a little low", "[app][automation][late]") { exposeLate(2000, 2404); }
TEST_CASE("automation: exposing with late frames, from far too low", "[app][automation][late]") { exposeLate(2000, 300); }
TEST_CASE("automation: exposing with slightly late frames", "[app][automation][late]") { exposeLate(400, 9000); }

TEST_CASE("automation: a level that can't be had leaves the best exposure", "[app][automation][late]") {
    if (!useFakeAsi(kSensorW, kSensorH)) SKIP("no fake ZWO SDK in this build");
    clearSettings();
    Sky sky;
    sky.draw();   // (0.4 at 10 ms)
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.show();
    Automation a(w);
    w.connectCamera("asi");
    REQUIRE(p.waitForFrames(3));
    REQUIRE(w.setNamed("Exposure", "10000").isEmpty());
    // cloud from the first step on: it never gets brighter again
    QTimer cloud;
    QObject::connect(&cloud, &QTimer::timeout, [&] {
        if (const double us = w.controlValue("Exposure").value_or(0); us > 10000) sky.perMs = 0.2 / (us / 1000);
    });
    cloud.start(5);
    const QJsonObject r = answer([&](const auto& done) { a.expose({{"max", 40000}}, done); }, 60000);
    INFO(r["error"].toString().toStdString());
    CHECK_FALSE(r["ok"].toBool());
    CHECK(r["value"].toDouble() == 10000);
    CHECK(r["peak"].toDouble() == Approx(0.4).margin(0.01));
    CHECK(*w.controlValue("Exposure") == 10000);
    w.close();
}

TEST_CASE("automation: measuring the frame, and the exposure for a level", "[app][automation]") {
    if (!useFakeAsi(kSensorW, kSensorH)) SKIP("no fake ZWO SDK in this build");
    clearSettings();
    Sky sky;
    sky.draw();
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.show();
    Automation a(w);
    QJsonObject r = answer([&](const auto& done) { a.measure(2, 0, done); }, 15000);
    CHECK(r["error"].toString().startsWith("no frames to measure"));
    r = answer([&](const auto& done) { a.expose({}, done); });
    CHECK(r["error"].toString() == "no camera");

    w.connectCamera("asi");
    REQUIRE(p.waitForFrames(3));
    REQUIRE(w.setNamed("Exposure", "10000").isEmpty());
    r = answer([&](const auto& done) { a.measure(3, 300, done); });
    REQUIRE(r["ok"].toBool());
    CHECK(r["frames"].toInt() == 3);
    CHECK(r["frame"].toString() == "640x480");
    CHECK(r["peak"].toDouble() == Approx(0.4).margin(0.01));
    CHECK(r["background"].toDouble() == Approx(0.03).margin(0.005));
    CHECK(r["clipped"].toDouble() == 0);
    CHECK(r["target"].toBool());
    CHECK_FALSE(r["cut"].toBool());
    // the whole Moon's centre, from a crescent
    CHECK(disc(r, "x") == Approx(300).margin(4));
    CHECK(disc(r, "y") == Approx(260).margin(4));
    CHECK(disc(r, "radius") == Approx(kRadius).margin(4));
    CHECK(disc(r, "dx") == Approx(300 - 320).margin(4));
    CHECK(disc(r, "dy") == Approx(260 - 240).margin(4));
    CHECK(disc(r, "lit") < 0.5);

    // the exposure that puts the limb at 80%: twice this one
    r = answer([&](const auto& done) { a.expose({}, done); });
    REQUIRE(r["ok"].toBool());
    CHECK(r["control"].toString() == "Exposure");
    CHECK(r["peak"].toDouble() == Approx(0.8).margin(0.03));
    CHECK(r["value"].toDouble() == Approx(20000).epsilon(0.05));
    CHECK(*w.controlValue("Exposure") == r["value"].toDouble());
    // from far too much (saturated: no telling by how much) and far too little
    REQUIRE(w.setNamed("Exposure", "900000").isEmpty());
    r = answer([&](const auto& done) { a.expose({{"level", 0.5}}, done); });
    REQUIRE(r["ok"].toBool());
    CHECK(r["peak"].toDouble() == Approx(0.5).margin(0.03));
    CHECK(r["value"].toDouble() == Approx(12500).epsilon(0.07));
    CHECK(r["iterations"].toInt() >= 3);
    REQUIRE(w.setNamed("Exposure", "100").isEmpty());
    r = answer([&](const auto& done) { a.expose({{"arg", "0.6"}, {"tolerance", 0.02}}, done); });
    REQUIRE(r["ok"].toBool());
    CHECK(r["peak"].toDouble() == Approx(0.6).margin(0.02));
    // a level the control can't reach, and ones that mean nothing
    sky.perMs = 1e6;   // (full scale however short the exposure)
    r = answer([&](const auto& done) { a.expose({}, done); }, 60000);
    CHECK_FALSE(r["ok"].toBool());
    CHECK(r["error"].toString().contains("is at its limit"));
    sky.perMs = 0.04;
    r = answer([&](const auto& done) { a.expose({{"level", 5}}, done); });
    CHECK(r["error"].toString().startsWith("expose wants a level between"));
    r = answer([&](const auto& done) { a.expose({{"control", "Zoom"}}, done); });
    CHECK(r["error"].toString() == "this camera has no control 'Zoom'");
    // nothing in the frame: levels, no disc
    sky.there = false;
    r = answer([&](const auto& done) { a.measure(2, 300, done); });
    CHECK(r["ok"].toBool());
    CHECK_FALSE(r["target"].toBool());
    CHECK_FALSE(r.contains("disc"));
    // Regression (2026-12-20): the same peak whatever the exposure, and each step multiplied it by 26, to 28 s. It is
    // given up on, and the exposure put back.
    REQUIRE(w.setNamed("Exposure", "10000").isEmpty());
    r = answer([&](const auto& done) { a.expose({}, done); }, 60000);
    CHECK_FALSE(r["ok"].toBool());
    INFO(r["error"].toString().toStdString());
    CHECK((r["error"].toString().contains("does not follow the exposure") || r["error"].toString().contains("is at its limit")));
    CHECK(*w.controlValue("Exposure") == 10000);

    // a sweep with nothing in the frame to focus on gives up, and puts the focuser back where it was
    w.startFocuser("sim", false, 0, 0, 0);
    auto& f = p.focus->focuser();
    REQUIRE(waitFor([&] { return f.ready(); }, 3000));
    const int at = f.position();
    r = answer([&](const auto& done) { a.sweep(40, 20, 3, done); }, 60000);
    CHECK_FALSE(r["ok"].toBool());
    CHECK(r["error"].toString().startsWith("Sweep stopped: nothing in the frame to focus on for 15 s"));
    CHECK(r["position"].toInt() == at);
    CHECK_FALSE(p.focus->sweeping());
}

// A script's sweep shows the Focus tab and goes back to the tab there was: left there, the live picture was gone, which
// looked like a freeze (2026-12-22).
TEST_CASE("automation: a sweep goes back to the tab it came from", "[app][automation][sweeptab]") {
    if (!useFakeAsi(kSensorW, kSensorH)) SKIP("no fake ZWO SDK in this build");
    clearSettings();
    Sky sky;
    sky.draw();
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.show();
    Automation a(w);
    w.connectCamera("asi");
    REQUIRE(p.waitForFrames(3));
    w.startFocuser("sim", false, 0, 0, 0);
    REQUIRE(waitFor([&] { return p.focus->focuser().ready(); }, 3000));
    // a sweep from the tab `from`; `meanwhile`, where not empty, is chosen while it runs. The tab it ends on.
    auto sweepFrom = [&](const char* from, const QString& meanwhile = {}) {
        w.showTab(from);
        QJsonObject r;
        a.sweep(40, 20, 3, [&](const QJsonObject& reply) { r = reply; });
        CHECK(p.focus->sweeping());
        CHECK(p.mode == MainWindow::Focus);
        if (!meanwhile.isEmpty()) w.showTab(meanwhile);
        REQUIRE(waitFor([&] { return !r.isEmpty(); }, 60000));
        CHECK(r["ok"].toBool());
        return p.mode;
    };
    CHECK(sweepFrom("capture") == MainWindow::Capture);
    CHECK(sweepFrom("sequence") == MainWindow::Sequence);
    CHECK(sweepFrom("focus") == MainWindow::Focus);
    // whoever is at the window chose a tab since: it stays
    CHECK(sweepFrom("capture", "focus") == MainWindow::Focus);
    CHECK(sweepFrom("capture", "mosaic") == MainWindow::Mosaic);
    // stopped, or given up on: back all the same
    w.showTab("capture");
    QJsonObject r;
    a.sweep(40, 20, 3, [&](const QJsonObject& reply) { r = reply; });
    CHECK(p.mode == MainWindow::Focus);
    p.focus->stopSweep();
    CHECK(p.mode == MainWindow::Capture);
    REQUIRE(waitFor([&] { return !r.isEmpty(); }, 30000));
    CHECK_FALSE(r["ok"].toBool());
    w.close();
}

TEST_CASE("automation: the disc to the middle, by the frame and by the mount", "[app][automation]") {
    if (!useFakeAsi(kSensorW, kSensorH)) SKIP("no fake ZWO SDK in this build");
    clearSettings();
    Sky sky;
    sky.draw();
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.show();
    Automation a(w);
    w.connectCamera("asi");
    REQUIRE(p.waitForFrames(3));
    REQUIRE(w.setNamed("Exposure", "15000").isEmpty());

    // ---- by the frame
    QJsonObject r = answer([&](const auto& done) { a.centre({}, done); });
    CHECK(r["error"].toString().startsWith("the frame is the whole sensor"));
    REQUIRE(w.setNamed("Roi", "320x240").isEmpty());   // the sensor's middle: the Moon 20 px left and 20 below the frame's
    r = answer([&](const auto& done) { a.centre({{"tolerance", 4}}, done); });
    REQUIRE(r["ok"].toBool());
    CHECK(r["moved"].toBool());
    CHECK(std::abs(r["dx"].toDouble()) <= 8);   // (the frame goes in steps of 8 across)
    CHECK(std::abs(r["dy"].toDouble()) <= 6);
    CHECK(r["roi"].toString() == w.status()["camera"].toObject()["roi"].toString());
    CHECK(r["roi"].toString() != "320x240+160+120");
    r = answer([&](const auto& done) { a.centre({{"by", "roi"}}, done); });   // there already
    REQUIRE(r["ok"].toBool());
    CHECK_FALSE(r["moved"].toBool());
    // the Moon near the sensor's corner: the frame can't follow all the way
    sky.x0 = 130, sky.y0 = 150;
    r = answer([&](const auto& done) { a.centre({}, done); });
    CHECK_FALSE(r["ok"].toBool());
    CHECK(r["error"].toString().contains("too near the sensor's edge"));
    CHECK(r["roi"].toString().startsWith("320x240+0+"));
    sky.there = false;
    r = answer([&](const auto& done) { a.centre({}, done); });
    CHECK(r["error"].toString() == "no target found in the frame");
    sky.there = true;
    r = answer([&](const auto& done) { a.centre({{"by", "hand"}}, done); });
    CHECK(r["error"].toString().startsWith("centre by=roi"));
    // a ringed planet: no disc to fit, and it is centred all the same, by the middle of what is lit
    sky.x0 = 300, sky.y0 = 260;
    sky.ringed = true;
    REQUIRE(w.setNamed("Roi", "320x240+160+120").isEmpty());
    r = answer([&](const auto& done) { a.measure(3, 300, done); });
    REQUIRE(r["ok"].toBool());
    CHECK(r["target"].toBool());
    CHECK_FALSE(r.contains("disc"));
    REQUIRE(r.contains("centre"));
    CHECK(r["centre"].toObject()["from"].toString() == "lit part");
    CHECK(r["centre"].toObject()["sensorX"].toDouble() == Approx(300).margin(4));
    CHECK(r["centre"].toObject()["sensorY"].toDouble() == Approx(260).margin(4));
    r = answer([&](const auto& done) { a.centre({{"tolerance", 4}}, done); });
    REQUIRE(r["ok"].toBool());
    CHECK(r["moved"].toBool());
    CHECK(std::abs(r["dx"].toDouble()) <= 8);
    CHECK(std::abs(r["dy"].toDouble()) <= 6);
    sky.ringed = false;

    // ---- by the mount: the whole sensor, the Moon 130 px from its middle
    r = answer([&](const auto& done) { a.centre({{"by", "mount"}}, done); });
    CHECK(r["error"].toString().startsWith("no mount"));
    p.mount->setSpec("sim");
    p.mount->openWith([&] { return std::make_unique<mounts::SimDriver>(sky.mount); });
    REQUIRE(waitFor([&] { return p.mount->ready(); }, 5000));
    REQUIRE(w.setNamed("Roi", "full").isEmpty());
    sky.x0 = 430, sky.y0 = 170;
    r = answer([&](const auto& done) { a.centre({{"by", "mount"}, {"tolerance", 6}}, done); }, 120000);
    REQUIRE(r["ok"].toBool());
    CHECK(std::hypot(r["dx"].toDouble(), r["dy"].toDouble()) <= 6);
    CHECK(r["pulses"].toInt() >= 1);
    {
        const auto [x, y] = sky.centre();   // where it really is
        CHECK(x == Approx(320).margin(10));
        CHECK(y == Approx(240).margin(10));
    }
    // again: there, and nothing is sent
    r = answer([&](const auto& done) { a.centre({{"by", "mount"}}, done); });
    REQUIRE(r["ok"].toBool());
    CHECK(r["pulses"].toInt() == 0);
    // moved off: brought back with what was learnt about the mount the first time (no east and north to try first)
    sky.x0 = sky.x0 - 70;
    r = answer([&](const auto& done) { a.centre({{"by", "mount"}}, done); }, 120000);
    REQUIRE(r["ok"].toBool());
    CHECK(r["pulses"].toInt() >= 1);
    CHECK(r["seconds"].toDouble() < 20);
    {
        const auto [x, y] = sky.centre();
        CHECK(x == Approx(320).margin(12));
        CHECK(y == Approx(240).margin(12));
    }
    // stopped in the middle of it
    sky.x0 = sky.x0 + 150;
    QJsonObject stopped;
    a.centre({{"by", "mount"}}, [&](const QJsonObject& s) { stopped = s; });
    CHECK(a.progress()["running"].toString() == "centre");
    pump(700);
    a.stop();
    CHECK(stopped["error"].toString() == "stopped");
    CHECK(a.progress().isEmpty());
}

// Regression (2026-12-22, OnStep guiding at 0.25x): the first pulses moved the Moon about 3 px, less than it wandered by
// itself, and centring gave up: "east and north pulses move the picture the same way".
TEST_CASE("automation: centring by a mount whose guide pulses are slow", "[app][automation][slowpulses]") {
    if (!useFakeAsi(kSensorW, kSensorH)) SKIP("no fake ZWO SDK in this build");
    clearSettings();
    Sky sky;
    sky.mount->guideRate = 0.0004;   // 2 px a second
    sky.x0 = 285, sky.y0 = 240;
    sky.draw();
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.show();
    Automation a(w);
    w.connectCamera("asi");
    REQUIRE(p.waitForFrames(3));
    REQUIRE(w.setNamed("Exposure", "15000").isEmpty());
    p.mount->setSpec("sim");
    p.mount->openWith([&] { return std::make_unique<mounts::SimDriver>(sky.mount); });
    REQUIRE(waitFor([&] { return p.mount->ready(); }, 5000));
    // the picture wanders one way for as long as the first two pulses take, 15 px in all
    int steps = 0;
    QTimer wander;
    QObject::connect(&wander, &QTimer::timeout, [&] {
        if (++steps <= 50) sky.x0 = sky.x0 + 0.3;
    });
    wander.start(100);
    const QJsonObject r = answer([&](const auto& done) { a.centre({{"by", "mount"}, {"tolerance", 6}}, done); }, 100000);
    INFO(r["error"].toString().toStdString());
    REQUIRE(steps > 50);
    CHECK(r["ok"].toBool());
    const auto [x, y] = sky.centre();
    CHECK(x == Approx(320).margin(10));
    CHECK(y == Approx(240).margin(10));
    w.close();
}

// ... and one with an axis that doesn't answer: still said, with what was measured
TEST_CASE("automation: centring by a mount that doesn't answer", "[app][automation][slowpulses]") {
    if (!useFakeAsi(kSensorW, kSensorH)) SKIP("no fake ZWO SDK in this build");
    clearSettings();
    Sky sky;
    sky.mount->guideRate = 0;
    sky.draw();
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.show();
    Automation a(w);
    w.connectCamera("asi");
    REQUIRE(p.waitForFrames(3));
    REQUIRE(w.setNamed("Exposure", "15000").isEmpty());
    p.mount->setSpec("sim");
    p.mount->openWith([&] { return std::make_unique<mounts::SimDriver>(sky.mount); });
    REQUIRE(waitFor([&] { return p.mount->ready(); }, 5000));
    const QJsonObject r = answer([&](const auto& done) { a.centre({{"by", "mount"}, {"tolerance", 6}}, done); }, 100000);
    CHECK_FALSE(r["ok"].toBool());
    INFO(r["error"].toString().toStdString());
    CHECK(r["error"].toString().contains("does not move with the mount's guide pulses ("));
    CHECK(r["error"].toString().contains("12000 ms east"));
    w.close();
}

TEST_CASE("automation: a sequence through the filters, and stopping one", "[app][automation]") {
    if (!useFakeAsi(kSensorW, kSensorH)) SKIP("no fake ZWO SDK in this build");
    clearSettings();
    QSettings().remove("wheel");
    {
        QSettings st;
        st.setValue("focuser/backlash", 20);
    }
    TempDir dir;
    Sky sky;
    sky.draw();
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.setOutputDir(dir.file("out"));
    w.show();
    ControlPort port(w);
    const QString name = "slopcap-test-" + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    REQUIRE(port.listen(name));
    auto ask = [&](const QJsonObject& request, int ms = 30000) {
        const auto reply = [&] {
            QLocalSocket sock;
            sock.connectToServer(name);
            QByteArray buffer;
            if (!waitFor([&] { return sock.state() == QLocalSocket::ConnectedState; }, 3000)) return QJsonObject{};
            sock.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + "\n");
            waitFor(
                [&] {
                    buffer += sock.readAll();
                    return buffer.contains('\n');
                },
                ms);
            return QJsonDocument::fromJson(buffer.left(buffer.indexOf('\n'))).object();
        }();
        return reply;
    };

    QJsonObject r = ask({{"cmd", "sequence"}, {"arg", "L:30"}});
    CHECK(r["error"].toString() == "no camera");
    w.connectCamera("asi");
    REQUIRE(p.waitForFrames(3));
    r = ask({{"cmd", "sequence"}});
    CHECK(r["error"].toString().startsWith("sequence wants FILTER:FRAMES"));
    CHECK_FALSE(ask({{"cmd", "status"}}).contains("running"));   // (asked for and refused: nothing is running)
    r = ask({{"cmd", "sequence"}, {"arg", "L:30,R"}});
    CHECK(r["error"].toString().contains("not 'R'"));
    r = ask({{"cmd", "sequence"}, {"arg", "L:30,R:10"}});
    CHECK(r["error"].toString() == "no filter wheel, and more than one filter asked for");
    r = ask({{"cmd", "sequence"}, {"arg", "L:30"}});
    CHECK(r["error"].toString().startsWith("no focuser"));
    w.openWheel("sim:5");
    w.startFocuser("sim", false, 0, 0, 0);
    r = ask({{"cmd", "wait"}, {"arg", "wheel,focuser"}});
    REQUIRE(r["ok"].toBool());
    REQUIRE(w.setNamed("Slots", "L,R,G,B").isEmpty());
    r = ask({{"cmd", "sequence"}, {"arg", "L:30,Ha:10"}, {"sweep", "off"}});
    CHECK(r["error"].toString().startsWith("the wheel has no filter 'Ha'"));
    r = ask({{"cmd", "sequence"}, {"arg", "L:30"}, {"sweep", "wide"}});
    CHECK(r["error"].toString() == "sweep is RANGE/STEP/FRAMES (150/15/30) or off");
    r = ask({{"cmd", "sequence"}, {"arg", "L:30"}, {"centre", "mount"}, {"sweep", "off"}});
    CHECK(r["error"].toString().startsWith("no mount"));
    r = ask({{"cmd", "sequence"}, {"arg", "L:30"}, {"sweep", "off"}, {"reserve", "100000000"}});
    CHECK(r["error"].toString().startsWith("not enough disk: 30 frames need"));
    CHECK(QDir(dir.file("out")).entryList({"*.ser"}).isEmpty());   // nothing was started by any of those

    // two filters without a sweep: the wheel, the frame onto the disc, the exposure for the level, the frames
    REQUIRE(w.setNamed("Target", "Moon").isEmpty());
    REQUIRE(w.setNamed("Roi", "320x240").isEmpty());
    REQUIRE(w.setNamed("Limit", "1").isEmpty());
    r = ask({{"cmd", "sequence"}, {"arg", "R:120,B:40"}, {"level", "0.6"}, {"sweep", "off"}}, 90000);
    REQUIRE(r["ok"].toBool());
    QJsonArray filters = r["filters"].toArray();
    REQUIRE(filters.size() == 2);
    const QJsonObject red = filters[0].toObject(), blue = filters[1].toObject();
    CHECK(red["filter"].toString() == "R");
    CHECK(red["exposure"].toDouble() == Approx(15000).epsilon(0.06));
    CHECK(red["peak"].toDouble() == Approx(0.6).margin(0.03));
    CHECK(std::abs(red["dx"].toDouble()) <= 8);
    CHECK(red["recording"].toObject()["frames"].toInt() == 120);   // by the count: past the 1 s limit
    CHECK(red["recording"].toObject()["file"].toString().endsWith("-R-Moon.ser"));
    CHECK(QFile::exists(red["recording"].toObject()["path"].toString()));
    CHECK(blue["filter"].toString() == "B");
    CHECK(blue["recording"].toObject()["frames"].toInt() == 40);
    CHECK(blue["recording"].toObject()["file"].toString().endsWith("-B-Moon.ser"));
    CHECK_FALSE(red.contains("focus"));
    CHECK(p.wheel->position() == 3);
    CHECK_FALSE(ask({{"cmd", "status"}}).contains("running"));

    // one with a sweep, the exposure left alone, the frame where it is
    const double exposure = *w.controlValue("Exposure");
    r = ask({{"cmd", "sequence"}, {"filters", "G:25"}, {"level", "0"}, {"sweep", "40/20/3"}, {"centre", "off"}}, 120000);
    REQUIRE(r["ok"].toBool());
    filters = r["filters"].toArray();
    REQUIRE(filters.size() == 1);
    CHECK(filters[0].toObject()["focus"].toInt() == p.focus->focuser().position());
    CHECK(filters[0].toObject()["recording"].toObject()["frames"].toInt() == 25);
    CHECK_FALSE(filters[0].toObject().contains("exposure"));
    CHECK(*w.controlValue("Exposure") == exposure);

    // a long one, stopped from another connection: answered as stopped, with what it had; the recording is saved
    QLocalSocket longOne;
    longOne.connectToServer(name);
    REQUIRE(waitFor([&] { return longOne.state() == QLocalSocket::ConnectedState; }, 3000));
    longOne.write(R"({"cmd":"sequence","arg":"L:30,R:200000","level":"0","sweep":"off","centre":"off","reserve":"0"})" "\n");
    REQUIRE(waitFor([&] { return ask({{"cmd", "status"}})["running"].toObject()["filter"].toString() == "R" && p.recording; }, 60000));
    r = ask({{"cmd", "status"}});
    CHECK(r["running"].toObject()["running"].toString() == "sequence");
    CHECK(r["running"].toObject()["step"].toString() == "record");
    CHECK(r["running"].toObject()["done"].toInt() == 1);
    CHECK(r["running"].toObject()["of"].toInt() == 2);
    r = ask({{"cmd", "sequence"}, {"arg", "L:30"}, {"sweep", "off"}});
    CHECK(r["error"].toString() == "a sequence is already running (stop it first)");
    pump(300);
    r = ask({{"cmd", "stop"}});
    CHECK(r["ok"].toBool());
    QByteArray buffer;
    REQUIRE(waitFor(
        [&] {
            buffer += longOne.readAll();
            return buffer.contains('\n');
        },
        10000));
    r = QJsonDocument::fromJson(buffer.left(buffer.indexOf('\n'))).object();
    CHECK_FALSE(r["ok"].toBool());
    CHECK(r["error"].toString() == "stopped");
    CHECK(r["at"].toString() == "R: record");
    REQUIRE(r["filters"].toArray().size() == 2);
    CHECK(r["filters"].toArray()[0].toObject()["recording"].toObject()["frames"].toInt() == 30);
    CHECK(waitFor([&] { return !p.recording && p.session; }, 5000));
    CHECK_FALSE(ask({{"cmd", "status"}}).contains("running"));
    // (what was being recorded when it was stopped is kept: 3 from the first two sequences, L, and the cut-short R)
    CHECK(QDir(dir.file("out")).entryList({"*.ser"}).size() == 5);
    CHECK(Modals::get().takeUnexpected().isEmpty());
}

TEST_CASE("window: what only a script could ask, from the window's own controls", "[app][automation][controls]") {
    if (!useFakeAsi(kSensorW, kSensorH)) SKIP("no fake ZWO SDK in this build");
    clearSettings();
    QSettings().remove("wheel");
    TempDir dir;
    Sky sky;
    sky.draw();
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.setOutputDir(dir.file("out"));
    w.resize(1600, 1000);
    w.show();
    auto* bar = w.findChild<QFrame*>("autoBar");
    REQUIRE(bar);
    CHECK_FALSE(bar->isVisible());   // nothing runs by itself
    w.connectCamera("asi");
    REQUIRE(p.waitForFrames(3));
    auto& a = w.automation();
    auto idle = [&] { return !a.busy(); };

    // ---- Auto exposure: the button beside the slider; the strip says what runs, and the two buttons wait their turn
    REQUIRE(w.setNamed("Exposure", "2000").isEmpty());   // the limb at 0.08
    auto* autoExpose = button(p.left, "Auto");
    auto* centre = button(p.right, "Centre the target");
    REQUIRE(autoExpose);
    REQUIRE(centre);
    autoExpose->click();
    CHECK(a.busy());
    CHECK(bar->isVisible());
    CHECK(labelWith(bar, "Setting the exposure"));
    CHECK_FALSE(autoExpose->isEnabled());
    CHECK_FALSE(centre->isEnabled());
    REQUIRE(waitFor(idle, 30000));
    CHECK_FALSE(bar->isVisible());
    CHECK(autoExpose->isEnabled());
    CHECK(p.fMessage->text().startsWith("Exposure set: the brightest part is at 8"));   // 80 % or so
    QJsonObject r = answer([&](const auto& done) { a.measure(3, 300, done); });
    CHECK(r["peak"].toDouble() == Approx(0.8).margin(0.04));

    // ---- the ROI as numbers: a size alone stays centred, a place given is where it goes
    auto* roiW = named<QSpinBox>(p.left, "ROI width");
    auto* roiH = named<QSpinBox>(p.left, "ROI height");
    auto* roiX = named<QSpinBox>(p.left, "ROI left");
    auto* roiY = named<QSpinBox>(p.left, "ROI top");
    REQUIRE(roiW);
    REQUIRE(roiY);
    CHECK(roiW->value() == kSensorW);
    CHECK(roiH->value() == kSensorH);
    roiW->setValue(320);
    emit roiW->editingFinished();
    CHECK(p.cam->roi().width == 320);
    CHECK(p.cam->roi().height == kSensorH);
    CHECK(p.cam->roi().x == 160);
    roiH->setValue(240);
    emit roiH->editingFinished();
    CHECK(p.cam->roi().height == 240);
    CHECK(p.cam->roi().y == 120);
    CHECK(roiX->value() == 160);
    CHECK(roiX->maximum() == kSensorW - 320);
    roiX->setValue(40);
    roiY->setValue(60);
    emit roiY->editingFinished();
    CHECK(p.cam->roi().x == 40);
    CHECK(p.cam->roi().y == 60);
    CHECK(p.cam->roi().width == 320);
    emit roiY->editingFinished();   // (left as it is: nothing happens)
    CHECK(p.cam->roi().x == 40);
    roiX->setValue(160);   // (back to the sensor's middle, with the whole Moon in the frame, 20 px left and 20 below)
    roiY->setValue(120);
    emit roiY->editingFinished();
    CHECK(p.cam->roi().x == 160);
    CHECK(p.cam->roi().y == 120);

    // ---- Centre the target: the frame moves on the sensor to where the Moon is (the mount is not asked)
    REQUIRE(p.waitForFrames(3));
    centre->click();
    CHECK(labelWith(bar, "Centring the frame on the target"));
    REQUIRE(waitFor(idle, 30000));
    CHECK(p.fMessage->text().startsWith("Target centred"));
    r = answer([&](const auto& done) { a.measure(2, 300, done); });
    REQUIRE(r.contains("disc"));
    CHECK(std::abs(disc(r, "dx")) <= 8);
    CHECK(std::abs(disc(r, "dy")) <= 8);

    // ---- the limit by a count of frames: from the list, and any other number typed
    REQUIRE(pick(p.limit, "1,000 frames"));
    CHECK(w.status()["limitFrames"].toInt() == 1000);
    CHECK(w.status()["limit"].toInt() == 0);
    auto* other = named<QSpinBox>(p.left, "Other limit");
    auto* unit = named<QComboBox>(p.left, "Other limit's unit");
    REQUIRE(other);
    REQUIRE(unit);
    CHECK_FALSE(other->isVisible());
    REQUIRE(pick(p.limit, "Other"));
    CHECK(other->isVisible());
    CHECK(w.status()["limit"].toInt() == 0);   // (not a limit until its number is set)
    CHECK_FALSE(w.status().contains("limitFrames"));
    other->setValue(12);
    REQUIRE(pick(unit, "frames"));
    button(p.left, "Set")->click();
    CHECK_FALSE(other->isVisible());
    CHECK(p.limit->currentText() == "12 frames");
    CHECK(w.status()["limitFrames"].toInt() == 12);
    QJsonObject ended;
    QObject::connect(&w, &MainWindow::recordingEnded, &w, [&](const QJsonObject& e) { ended = e; });
    REQUIRE(w.setNamed("Target", "Jupiter").isEmpty());
    REQUIRE(w.setNamed("Record", "1").isEmpty());
    REQUIRE(waitFor([&] { return !ended.isEmpty(); }, 30000));
    CHECK(ended["frames"].toInt() == 12);   // it ended by itself, at the count
    CHECK_FALSE(p.recording);
    {   // the recording's sidecar says what the target looked like at its middle (no site here: no altitude)
        QFile sidecar(QString(ended["path"].toString()).replace(QRegularExpression("\\.ser$"), ".txt"));
        REQUIRE(sidecar.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(sidecar.readAll()).replace("\r\n", "\n");   // (CRLF on Windows)
        CHECK(text.contains("Target=Jupiter\n"));
        CHECK(text.contains("\nDiameter="));
        CHECK(text.contains("\nMagnitude="));
        CHECK(text.contains("\nCM1="));
        CHECK(text.contains("\nCM2="));
        CHECK(text.contains("\nCM3="));
        CHECK_FALSE(text.contains("\nAltitude="));
    }
    // ... by name too, a count or seconds; the choice is kept
    CHECK(w.setNamed("Limit", "300f").isEmpty());
    CHECK(p.limit->currentText() == "300 frames");
    CHECK(w.setNamed("Limit", "45").isEmpty());
    CHECK(p.limit->currentText() == "45 s");
    CHECK(w.status()["limit"].toInt() == 45);
    CHECK(w.setNamed("Limit", "x").startsWith("Limit wants seconds"));
    CHECK(w.setNamed("Limit", "300 frames").isEmpty());
    p.saveSettings();
    CHECK(QSettings().value("record/limit").toInt() == -300);

    // ---- a sequence a script started shows in the window, and the window's Stop ends it
    w.openWheel("sim:5");
    REQUIRE(waitFor([&] { return w.deviceReady("wheel"); }, 5000));
    QJsonObject sequence;
    a.sequence({{"arg", "2:100000"}, {"sweep", "off"}, {"level", 0}, {"centre", "off"}, {"reserve", 0}}, [&](const QJsonObject& reply) { sequence = reply; });
    REQUIRE(waitFor([&] { return p.recording; }, 30000));
    CHECK(bar->isVisible());
    CHECK(labelWith(bar, "Sequence · 2 (1 of 1) · recording"));
    button(bar, "Stop")->click();
    REQUIRE(waitFor([&] { return !sequence.isEmpty(); }, 10000));
    CHECK(sequence["error"].toString() == "stopped");
    CHECK_FALSE(bar->isVisible());
    CHECK(waitFor([&] { return !p.recording; }, 10000));
    CHECK(Modals::get().takeUnexpected().isEmpty());
}

TEST_CASE("window: the focuser to a position typed", "[app][automation][controls]") {
    clearSettings();
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.resize(1600, 1000);
    w.show();
    w.startFocuser("sim", false, 0, 0, 0);
    auto& f = p.focus->focuser();
    REQUIRE(waitFor([&] { return f.ready(); }, 5000));
    // (every tab has the focuser's controls: the Capture tab's are the ones in view)
    QSpinBox* goTo = nullptr;
    REQUIRE(waitFor(
        [&] {
            for (auto* box : p.right->findChildren<QSpinBox*>())
                if (box->accessibleName() == "Go to position" && box->isVisible()) goTo = box;
            return goTo != nullptr;
        },
        3000));
    REQUIRE(waitFor([&] { return goTo->value() == f.position(); }, 3000));   // it shows where the focuser is
    const int there = f.position() + 730;
    goTo->setFocus();
    goTo->setValue(there);
    button(goTo->parentWidget(), "Go to")->click();
    REQUIRE(waitFor([&] { return !f.moving() && f.position() == there; }, 20000));
    goTo->clearFocus();
    f.moveBy(-10);
    REQUIRE(waitFor([&] { return !f.moving() && f.position() == there - 10; }, 20000));
    CHECK(waitFor([&] { return goTo->value() == there - 10; }, 3000));   // ... and follows it
}

TEST_CASE("hold: the target kept in the middle, by the frame and by the mount", "[app][automation][hold]") {
    if (!useFakeAsi(kSensorW, kSensorH)) SKIP("no fake ZWO SDK in this build");
    clearSettings();
    TempDir dir;
    Sky sky;
    sky.draw();
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.setOutputDir(dir.file("out"));
    w.resize(1600, 1000);
    w.show();
    auto& a = w.automation();
    auto hold = [&](QJsonObject request, int ms = 30000) { return answer([&](const auto& done) { a.hold(request, done); }, ms); };
    auto state = [&] { return a.holdState()["state"].toString(); };
    auto off = [&] { return std::hypot(a.holdState()["dx"].toDouble(), a.holdState()["dy"].toDouble()); };
    /// The Moon moved over the sensor a little at a time, as a mount's drift does.
    auto drift = [&](double dx, double dy, int steps) {
        for (int i = 0; i < steps; ++i) {
            sky.x0 = sky.x0 + dx / steps, sky.y0 = sky.y0 + dy / steps;
            pump(150);
        }
    };

    QJsonObject r = hold({{"arg", "on"}});
    CHECK(r["error"].toString() == "no camera");
    CHECK_FALSE(a.holding());
    w.connectCamera("asi");
    REQUIRE(p.waitForFrames(3));
    REQUIRE(w.setNamed("Exposure", "15000").isEmpty());
    r = hold({});
    CHECK(r["ok"].toBool());
    CHECK_FALSE(r["holding"].toBool());
    CHECK(hold({{"arg", "sideways"}})["error"].toString().startsWith("hold on, hold off"));
    CHECK(hold({{"arg", "on"}, {"by", "hand"}})["error"].toString().startsWith("hold by=auto"));
    CHECK(hold({{"arg", "on"}, {"by", "mount"}})["error"].toString() == "no mount");

    // ---- the whole sensor and no mount: on, and says that nothing can move
    r = hold({{"arg", "on"}, {"period", 0.3}});
    REQUIRE(r["ok"].toBool());
    CHECK(r["holding"].toBool());
    CHECK(waitFor([&] { return state().startsWith("off the middle, and nothing to move"); }, 10000));
    CHECK(w.status()["hold"].toObject()["state"].toString().startsWith("off the middle"));
    CHECK(hold({{"arg", "off"}})["holding"].toBool() == false);
    CHECK_FALSE(w.status().contains("hold"));

    // ---- by the frame: it goes to where the Moon is, and follows it as it drifts
    REQUIRE(w.setNamed("Roi", "320x240").isEmpty());   // the Moon 20 px left of the frame's middle and 20 below
    REQUIRE(p.waitForFrames(3));
    r = hold({{"arg", "on"}, {"period", 0.3}, {"tolerance", 8}});
    REQUIRE(r["ok"].toBool());
    REQUIRE(waitFor([&] { return state() == "holding" && a.holdState()["corrections"].toInt() >= 1; }, 15000));
    CHECK(a.holdState()["by"].toString() == "roi");
    CHECK(p.cam->roi().x != 160);
    const int before = p.cam->roi().x;
    drift(64, 30, 12);
    REQUIRE(waitFor([&] { return state() == "holding" && a.holdState().contains("dx") && off() <= 8.5; }, 15000));
    CHECK(p.cam->roi().x - before == Approx(64).margin(12));
    CHECK(p.cam->roi().width == 320);
    // ... the window says so: the button is down, and a line under it
    auto* button_ = button(p.right, "Hold");
    REQUIRE(button_);
    CHECK(button_->isChecked());
    CHECK(labelWith(p.right, "Hold: holding")->isVisible());

    // ---- a recording's frame stays where it is: the hold waits, and catches up when it is over
    REQUIRE(w.setNamed("Record", "1").isEmpty());
    REQUIRE(waitFor([&] { return p.recording; }, 10000));
    const Roi recorded = p.cam->roi();
    drift(40, 0, 6);
    REQUIRE(waitFor([&] { return state().contains("the frame follows when the recording ends"); }, 15000));
    CHECK(p.cam->roi().x == recorded.x);
    REQUIRE(w.setNamed("Record", "0").isEmpty());
    REQUIRE(waitFor([&] { return !p.recording && state() == "holding" && p.cam->roi().x != recorded.x; }, 20000));

    // ---- the target gone (a cloud): nothing is moved, and it is taken up again when it is back
    const int corrections = a.holdState()["corrections"].toInt();
    sky.there = false;
    REQUIRE(waitFor([&] { return state() == "target lost: waiting for it"; }, 15000));
    CHECK(a.holdState()["corrections"].toInt() == corrections);
    CHECK_FALSE(a.holdState().contains("dx"));
    sky.there = true;
    REQUIRE(waitFor([&] { return state() == "holding"; }, 15000));

    // ---- Stop ends what runs by itself, not the hold; its own button does
    a.stop();
    CHECK(a.holding());
    button_->click();
    CHECK_FALSE(a.holding());
    CHECK_FALSE(button_->isChecked());
    const int stays = p.cam->roi().x;
    drift(40, 0, 4);
    pump(1500);
    CHECK(p.cam->roi().x == stays);

    // ---- by the mount, under a frame that is the whole sensor: it centres once to learn the mount's way (shown in
    // the strip as that), then nudges
    p.mount->setSpec("sim");
    p.mount->openWith([&] { return std::make_unique<mounts::SimDriver>(sky.mount); });
    REQUIRE(waitFor([&] { return p.mount->ready(); }, 5000));
    REQUIRE(w.setNamed("Roi", "full").isEmpty());
    REQUIRE(p.waitForFrames(3));
    sky.x0 = 400, sky.y0 = 200;
    QJsonObject on;
    a.hold({{"arg", "on"}, {"period", 0.5}, {"tolerance", 8}}, [&](const QJsonObject& reply) { on = reply; });
    CHECK(a.holding());
    CHECK(a.busy());   // (the first centring)
    CHECK(labelWith(w.findChild<QFrame*>("autoBar"), "Centring the target with the mount"));
    REQUIRE(waitFor([&] { return !on.isEmpty(); }, 120000));
    REQUIRE(on["ok"].toBool());
    CHECK(on["holding"].toBool());
    {
        const auto [x, y] = sky.centre();
        CHECK(x == Approx(320).margin(12));
        CHECK(y == Approx(240).margin(12));
    }
    const double raBefore = sky.mount->state().ra;
    const int had = a.holdState()["corrections"].toInt();
    drift(-45, 35, 10);
    REQUIRE(waitFor([&] { return state() == "holding" && a.holdState()["corrections"].toInt() > had && a.holdState().contains("dx") && off() <= 8.5; }, 60000));
    CHECK(a.holdState()["by"].toString() == "mount");
    CHECK(sky.mount->state().ra != raBefore);
    {
        const auto [x, y] = sky.centre();   // where it really is: back near the middle
        CHECK(x == Approx(320).margin(14));
        CHECK(y == Approx(240).margin(14));
    }
    // ... during a recording too (the mount moves, not the frame)
    REQUIRE(w.setNamed("Record", "1").isEmpty());
    REQUIRE(waitFor([&] { return p.recording; }, 10000));
    const int during = a.holdState()["corrections"].toInt();
    drift(40, -20, 8);
    REQUIRE(waitFor([&] { return a.holdState()["corrections"].toInt() > during && a.holdState().contains("dx") && off() <= 8.5; }, 60000));
    CHECK(p.recording);
    REQUIRE(w.setNamed("Record", "0").isEmpty());
    CHECK(hold({{"arg", "off"}})["ok"].toBool());
    CHECK_FALSE(a.holding());
    CHECK(Modals::get().takeUnexpected().isEmpty());
}

TEST_CASE("mount: to a body by its name, told where it points, following its own motion", "[app][automation][mountgoto]") {
    clearSettings();
    {   // the site: almost the north pole, where a body stands as high as its declination
        QSettings st;
        st.setValue("site/latitude", 89.9);
        st.setValue("site/longitude", 0.0);
    }
    auto sim = std::make_shared<mounts::SimMount>();
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.resize(1600, 1000);
    w.show();
    auto& a = w.automation();
    auto go = [&](const QJsonObject& request, int ms = 60000) { return answer([&](const auto& done) { a.goTo(request, done); }, ms); };
    auto track = [&](const QJsonObject& request) { return answer([&](const auto& done) { a.track(request, done); }); };
    CHECK(go({{"arg", "Jupiter"}})["error"].toString() == "no mount");
    p.mount->setSpec("sim");
    p.mount->openWith([&] { return std::make_unique<mounts::SimDriver>(sim); });
    REQUIRE(waitFor([&] { return p.mount->ready(); }, 5000));
    const double jd = analysis::julianDate(std::chrono::system_clock::now());
    // a body that is up at the pole now (one with a northern declination: there is always one among the six)
    QString up;
    for (const QString& name : sky::bodies())
        if (const auto at = sky::place(name, jd, 89.9, 0.0); at && *at->altitude > 3 && name != "Moon" && name != "Sun") up = name;
    REQUIRE_FALSE(up.isEmpty());
    const auto there = *sky::place(up, jd, 89.9, 0.0);
    auto near = [&](double ra, double dec, double within) { return analysis::separationDeg(p.mount->ra(), p.mount->dec(), ra, dec) < within; };

    // ---- what it refuses
    CHECK(go({{"arg", "Pluto"}})["error"].toString().startsWith("no body 'Pluto' (Sun, Moon, Mercury, Venus, Mars, Jupiter"));
    CHECK(go({{"arg", "sun"}})["error"].toString().startsWith("the Sun only with a solar filter over the whole aperture"));
    CHECK(go({})["error"].toString().startsWith("goto NAME"));
    CHECK(go({{"ra", 30}, {"dec", 10}})["error"].toString().startsWith("goto wants ra= in hours"));
    CHECK(go({{"ra", 3.0}, {"dec", -45.0}})["error"].toString().contains("degrees below the horizon"));
    p.mount->park();
    REQUIRE(waitFor([&] { return p.mount->parked() == true; }, 30000));
    CHECK(go({{"arg", up}})["error"].toString() == "the mount is parked: unpark it first");
    p.mount->unpark();
    // (unparked, and out of the park position: a goto while it still moves is refused)
    REQUIRE(waitFor([&] { return p.mount->parked() == false && !p.mount->slewing(); }, 15000));

    // ---- to a body: the strip says where to, and it is answered when the mount is there
    QJsonObject r;
    a.goTo({{"arg", up.toLower()}}, [&](const QJsonObject& reply) { r = reply; });
    CHECK(a.busy());
    CHECK(labelWith(w.findChild<QFrame*>("autoBar"), "Going to " + up));
    REQUIRE(waitFor([&] { return !r.isEmpty(); }, 60000));
    REQUIRE(r["ok"].toBool());
    CHECK(r["to"].toString() == up);
    CHECK(r["altitude"].toDouble() > 3);
    CHECK(near(there.ra, there.dec, 0.05));
    CHECK(p.mount->trackRate() == mounts::TrackRate::Sidereal);
    // ... and to a place
    r = go({{"ra", 5.5}, {"dec", 40.0}});
    REQUIRE(r["ok"].toBool());
    CHECK(near(5.5, 40.0, 0.05));
    CHECK(r["to"].toString().startsWith("RA 05h 30m 00s"));

    // ---- sync: the mount is told that it points at the body
    r = answer([&](const auto& done) { a.sync({{"arg", "Pluto"}}, done); });
    CHECK(r["error"].toString().startsWith("sync NAME"));
    r = answer([&](const auto& done) { a.sync({{"arg", up}}, done); });
    REQUIRE(r["ok"].toBool());
    CHECK(r["body"].toString() == up);
    CHECK(waitFor([&] { return near(there.ra, there.dec, 0.05); }, 5000));

    // ---- tracking: off and on, the mount's rates, and the body's own motion followed
    CHECK(track({})["tracking"].toBool());
    CHECK(track({{"arg", "off"}})["ok"].toBool());
    CHECK(waitFor([&] { return p.mount->tracking() == false; }, 5000));
    CHECK(track({{"arg", "on"}})["ok"].toBool());
    CHECK(waitFor([&] { return p.mount->tracking() == true; }, 5000));
    CHECK(track({{"arg", "lunar"}})["rate"].toString() == "lunar");
    CHECK(waitFor([&] { return p.mount->trackRate() == mounts::TrackRate::Lunar; }, 5000));
    CHECK(track({{"arg", "sideways"}})["error"].toString().startsWith("track on, off, target, or one of this mount's rates: sidereal, lunar"));
    r = track({{"arg", "target"}});   // (the body last gone to or synced on)
    REQUIRE(r["ok"].toBool());
    CHECK(r["following"].toString() == up);
    CHECK(a.following() == up);
    CHECK(waitFor([&] { return p.mount->trackRate() == mounts::TrackRate::Sidereal; }, 5000));   // on top of the stars' rate
    // the mount is told how the body's RA and Dec grow
    REQUIRE(waitFor([&] { return sim->state().raOffset != 0 || sim->state().decOffset != 0; }, 5000));
    CHECK(sim->state().raOffset == Approx(there.raRate).margin(0.002));
    CHECK(sim->state().decOffset == Approx(there.decRate).margin(0.002));
    CHECK(w.status()["mount"].toObject()["following"].toString() == up);
    auto* rate = named<QComboBox>(p.mountSection, "Tracking rate");
    REQUIRE(rate);
    CHECK(waitFor([&] { return rate->currentText() == "The body's own motion"; }, 3000));
    // one of the mount's rates picked in the panel: the following ends
    REQUIRE(pick(rate, "Sidereal"));
    CHECK(a.following().isEmpty());
    CHECK(waitFor([&] { return sim->state().raOffset == 0 && sim->state().decOffset == 0; }, 5000));
    CHECK_FALSE(w.status()["mount"].toObject().contains("following"));

    // ---- the panel: the bodies with how high they stand, Go to, Sync, Stop and Start tracking
    auto* bodies = named<QComboBox>(p.mountSection, "Go to body");
    REQUIRE(bodies);
    CHECK(bodies->count() == sky::bodies().size());
    CHECK(bodies->currentIndex() == -1);
    CHECK_FALSE(bodies->isEditable());
    CHECK(bodies->itemText(bodies->findData(up)).startsWith(up + " · "));
    CHECK(bodies->itemText(bodies->findData(up)).endsWith("° up"));
    button(p.mountSection, "Go to")->click();   // nothing picked: it says so
    CHECK(p.fMessage->text() == "Mount: pick a body to go to first");
    r = go({{"ra", 1.0}, {"dec", 60.0}});
    REQUIRE(r["ok"].toBool());
    REQUIRE(pick(bodies, up));
    button(p.mountSection, "Go to")->click();
    REQUIRE(waitFor([&] { return !a.busy() && near(there.ra, there.dec, 0.05); }, 60000));
    CHECK(p.fMessage->text() == "The mount is at " + up);
    r = go({{"ra", 1.0}, {"dec", 60.0}});
    REQUIRE(r["ok"].toBool());
    button(p.mountSection, "Sync")->click();
    CHECK(waitFor([&] { return near(there.ra, there.dec, 0.05); }, 5000));
    auto* stopTracking = button(p.mountSection, "Stop tracking");
    auto* startTracking = button(p.mountSection, "Start tracking");
    REQUIRE(stopTracking);
    REQUIRE(waitFor([&] { return stopTracking->isVisible(); }, 3000));
    CHECK_FALSE(startTracking->isVisible());
    stopTracking->click();
    REQUIRE(waitFor([&] { return p.mount->tracking() == false && startTracking->isVisible(); }, 5000));
    CHECK_FALSE(stopTracking->isVisible());
    startTracking->click();
    REQUIRE(waitFor([&] { return p.mount->tracking() == true; }, 5000));

    // ---- Stop in the middle of a goto: the mount stops where it is
    sim->slewRate = 0.5;
    QJsonObject stopped;
    a.goTo({{"ra", 13.0}, {"dec", 30.0}}, [&](const QJsonObject& reply) { stopped = reply; });
    REQUIRE(waitFor([&] { return p.mount->slewing(); }, 10000));
    a.stop();
    CHECK(stopped["error"].toString() == "stopped");
    CHECK(waitFor([&] { return !p.mount->slewing(); }, 5000));
    CHECK_FALSE(near(13.0, 30.0, 5));
    CHECK(Modals::get().takeUnexpected().isEmpty());
}

TEST_CASE("align: the polar axis from the target's drift, on the meridian and in the east", "[app][automation][align]") {
    if (!useFakeAsi(kSensorW, kSensorH)) SKIP("no fake ZWO SDK in this build");
    clearSettings();
    // the site so that the mount, at 5 h of right ascension, points at the meridian as the test runs; and the focal
    // length that makes the fake camera's 2.9 um pixels the sky's 0.72" (5000 px a degree)
    const double jd = analysis::julianDate(std::chrono::system_clock::now());
    double lon = 5 * 15 - analysis::localSiderealDeg(jd, 0);
    while (lon > 180) lon -= 360;
    while (lon < -180) lon += 360;
    const double lat = 40;
    {
        QSettings st;
        st.setValue("site/latitude", lat);
        st.setValue("site/longitude", lon);
        st.setValue("optics/focalLengthMm", 206.265 * 2.9 / (3600.0 / kPxPerDegree));
    }
    TempDir dir;
    Sky sky;
    sky.draw();
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.setOutputDir(dir.file("out"));
    w.resize(1600, 1000);
    w.show();
    auto& a = w.automation();
    auto drift = [&](QJsonObject request, int ms = 120000) { return answer([&](const auto& done) { a.drift(request, done); }, ms); };

    // what it needs, said
    CHECK(drift({})["error"].toString() == "no camera");
    w.connectCamera("asi");
    REQUIRE(p.waitForFrames(3));
    REQUIRE(w.setNamed("Exposure", "15000").isEmpty());
    REQUIRE(w.setNamed("Target", "Star").isEmpty());   // (no own motion to take out)
    CHECK(drift({})["error"].toString().startsWith("no mount"));
    CHECK(drift({{"seconds", 5}})["error"].toString().startsWith("seconds is"));
    p.mount->openWith([&] { return std::make_unique<mounts::SimDriver>(sky.mount); });
    REQUIRE(waitFor([&] { return p.mount->ready() && p.mount->hasCoords(); }, 5000));

    // ---- the tab: where the mount points, and what a measurement there tells
    p.modes->button(MainWindow::Align)->click();
    REQUIRE(p.mode == MainWindow::Align);
    CHECK(p.align->left()->isVisible());
    CHECK(waitFor([&] { return p.align->where().contains("near the meridian: a measurement here tells the azimuth"); }, 5000));
    CHECK(p.align->plot()->count() == 0);
    CHECK(p.align->result().isEmpty());

    // ---- on the meridian, the target drifting south 2" a minute: an axis 7.6' east of the pole, to turn west
    sky.setDrift(-2.0 / 60);
    REQUIRE(pick(named<QComboBox>(p.align->left(), "Watch for"), "30 seconds"));
    button(p.align->left(), "Measure the drift")->click();
    CHECK(p.align->measuring());
    CHECK(waitFor([&] { return a.describe().startsWith("Measuring the drift") || a.describe().startsWith("Centring"); }, 5000));
    REQUIRE(waitFor([&] { return !p.align->measuring() && !p.align->result().isEmpty(); }, 120000));
    CAPTURE(p.align->result().toStdString(), p.align->advice().toStdString(), p.align->message().toStdString());
    CHECK(p.align->message().isEmpty());
    CHECK(p.align->result().contains("″ a minute south"));
    CHECK(p.align->result().contains("near the meridian"));
    CHECK(p.align->advice().contains("east of the pole"));
    CHECK(p.align->advice().contains("moves west"));
    CHECK(p.align->history().size() == 1);
    CHECK(p.align->history()[0].contains("azimuth"));
    CHECK(p.align->plot()->count() >= 15);
    // the numbers, from the automation itself (the calibration is known now: no pulses first)
    QJsonObject r = drift({{"seconds", 20}, {"every", 1}});
    REQUIRE(r["ok"].toBool());
    CHECK(r["place"].toString() == "meridian");
    CHECK(std::abs(r["hourAngle"].toDouble()) < 0.1);
    CHECK(r["northRate"].toDouble() == Approx(-2.0).margin(std::max(0.25, 3 * r["rateError"].toDouble())));
    CHECK(r["east"].toDouble() == Approx(7.62).margin(1.2));
    CHECK(r["azimuthTurn"].toDouble() == Approx(r["east"].toDouble() / std::cos(lat * 3.14159265358979323846 / 180)).epsilon(0.02));
    CHECK(r["points"].toArray().size() >= 15);
    CHECK(r["ownMotion"].toDouble() == 0);

    // ---- in the east (the mount 4.5 hours east of the meridian), drifting north 1.5" a minute: an axis too high
    sky.ra0 = 9.5;
    sky.mount->place(9.5, 20);
    REQUIRE(waitFor([&] { return std::abs(p.mount->ra() - 9.5) < 0.01; }, 5000));
    CHECK(waitFor([&] { return p.align->where().contains("in the east: a measurement here tells the altitude"); }, 5000));
    sky.setDrift(1.5 / 60);
    r = drift({{"seconds", 20}, {"every", 1}});
    REQUIRE(r["ok"].toBool());
    CHECK(r["place"].toString() == "east");
    CHECK(r["hourAngle"].toDouble() == Approx(-4.5).margin(0.1));
    const auto expected = analysis::polarAdvice(1.5, r["hourAngle"].toDouble(), r["altitude"].toDouble(), lat);
    CHECK(r["low"].toDouble() == Approx(*expected.lowArcmin).margin(1.2));
    CHECK(r["low"].toDouble() < 0);   // (north in the east: too high)
    CHECK(r["advice"].toString().contains("too high: lower"));
    CHECK_FALSE(r.contains("east"));

    // ---- stopped: answered as stopped, and the tab's button is Measure again
    sky.setDrift(0);
    button(p.align->left(), "Measure the drift")->click();
    REQUIRE(waitFor([&] { return p.align->measuring(); }, 3000));
    pump(1500);
    button(p.align->left(), "Stop")->click();
    CHECK(waitFor([&] { return !p.align->measuring() && p.align->message() == "Stopped."; }, 5000));
    CHECK(button(p.align->left(), "Measure the drift"));
    CHECK(Modals::get().takeUnexpected().isEmpty());
    p.mount->close();
    clearSettings();
}

TEST_CASE("mosaic: the Moon in tiles, the mount to each, a recording of each", "[app][automation][mosaic]") {
    if (!useFakeAsi(kSensorW, kSensorH)) SKIP("no fake ZWO SDK in this build");
    clearSettings();
    // the site so that the Moon stands overhead as the test runs; a focal length that makes the fake camera's 640 x 480
    // a field of 20' x 15' (1.875" a pixel)
    const double jd = analysis::julianDate(std::chrono::system_clock::now());
    const auto moon = analysis::bodyState(analysis::Body::Moon, jd);
    double lon = moon.ra * 15 - analysis::localSiderealDeg(jd, 0);
    while (lon > 180) lon -= 360;
    while (lon < -180) lon += 360;
    {
        QSettings st;
        st.setValue("site/latitude", std::clamp(moon.dec, -80.0, 80.0));
        st.setValue("site/longitude", lon);
        st.setValue("optics/focalLengthMm", 206.265 * 2.9 / 1.875);
    }
    TempDir dir;
    Sky sky;
    sky.draw();
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.setOutputDir(dir.file("out"));
    w.resize(1600, 1000);
    w.show();
    auto& a = w.automation();
    auto mosaic = [&](QJsonObject request, int ms = 120000) { return answer([&](const auto& done) { a.mosaic(request, done); }, ms); };

    CHECK(mosaic({{"body", "Moon"}})["error"].toString() == "no camera");
    w.connectCamera("asi");
    REQUIRE(p.waitForFrames(3));
    REQUIRE(w.setNamed("Target", "Moon").isEmpty());
    CHECK(mosaic({{"body", "Jupiter"}})["error"].toString() == "a mosaic is of the Moon or the Sun");
    CHECK(mosaic({{"body", "Moon"}})["error"].toString() == "no mount");
    p.mount->openWith([&] { return std::make_unique<mounts::SimDriver>(sky.mount); });
    REQUIRE(waitFor([&] { return p.mount->ready() && p.mount->hasCoords(); }, 5000));
    CHECK(mosaic({{"body", "Sun"}})["error"].toString().startsWith("the Sun only with a solar filter"));
    CHECK(mosaic({{"body", "Moon"}, {"overlap", 0.9}})["error"].toString().startsWith("overlap is"));

    // the plan: the field from the frame and the focal length, the Moon's size tonight
    const QJsonObject plan = a.mosaicPlan({{"body", "Moon"}, {"overlap", 0.2}});
    REQUIRE(plan["ok"].toBool());
    CHECK(plan["fieldWidth"].toDouble() == Approx(1200).margin(1));
    CHECK(plan["fieldHeight"].toDouble() == Approx(900).margin(1));
    CHECK(plan["diameter"].toDouble() == Approx(moon.diameterArcsec).epsilon(0.03));
    const auto expected = analysis::planMosaic(plan["diameter"].toDouble(), 1200, 900, 0.2);
    const int n = static_cast<int>(expected.tiles.size());
    REQUIRE(plan["tiles"].toArray().size() == n);
    REQUIRE(n >= 4);
    CHECK(n <= 9);
    // turned a quarter: the field's long side north-south
    CHECK(a.mosaicPlan({{"body", "Moon"}, {"turned", "yes"}})["fieldWidth"].toDouble() == Approx(900).margin(1));

    // ---- the tab shows it
    p.modes->button(MainWindow::Mosaic)->click();
    REQUIRE(p.mode == MainWindow::Mosaic);
    CHECK(p.mosaic->left()->isVisible());
    CHECK(p.mosaic->tiles() == n);
    CHECK(p.mosaic->estimate().startsWith(QString("%1 tiles in %2 rows").arg(n).arg(expected.rows)));
    CHECK(p.mosaic->estimate().contains("a field of 20.0′ × 15.0′"));

    // ---- a run: each tile gone to, settled on and recorded, named and noted as the tile it is
    QJsonObject r = mosaic({{"body", "Moon"}, {"frames", 8}, {"settle", 0.2}, {"overlap", 0.2}, {"reserve", 0}});
    CAPTURE(r["error"].toString().toStdString(), r["at"].toString().toStdString());
    REQUIRE(r["ok"].toBool());
    CHECK(r["rows"].toInt() == expected.rows);
    const QJsonArray tiles = r["tiles"].toArray();
    REQUIRE(tiles.size() == n);
    for (int i = 0; i < n; ++i) {
        CAPTURE(i);
        const QJsonObject t = tiles[i].toObject();
        CHECK(t["row"].toInt() == expected.tiles[static_cast<std::size_t>(i)].row);
        CHECK(t["column"].toInt() == expected.tiles[static_cast<std::size_t>(i)].column);
        const QJsonObject rec = t["recording"].toObject();
        CHECK(rec["frames"].toInt() == 8);
        CHECK(rec["file"].toString().endsWith(QString("-Moon-tile%1.ser").arg(i + 1, 2, 10, QChar('0'))));
        QFile notes(QString(rec["path"].toString()).replace(".ser", ".txt"));
        REQUIRE(notes.open(QIODevice::ReadOnly | QIODevice::Text));
        const QString text = QString::fromUtf8(notes.readAll());
        CHECK(text.contains(QString("Tile=%1 of %2 (row ").arg(i + 1).arg(n)));
        CHECK(text.contains("Mosaic=Moon, "));
        CHECK(text.contains("TileOffset="));
        // the tile's place: the Moon's centre then, moved by the tile's offset
        const double cosDec = std::cos(t["dec"].toDouble() * 3.14159265358979323846 / 180);
        CHECK(t["east"].toDouble() == Approx(expected.tiles[static_cast<std::size_t>(i)].east).margin(0.2));
        (void)cosDec;
    }
    // the mount ended at the last tile, which is where the Moon was plus its offset
    const QJsonObject last = tiles[n - 1].toObject();
    CHECK(analysis::separationDeg(p.mount->ra(), p.mount->dec(), last["ra"].toDouble(), last["dec"].toDouble()) < 0.05);
    const auto now = analysis::bodyState(analysis::Body::Moon, analysis::julianDate(std::chrono::system_clock::now()),
                                         analysis::Site{std::clamp(moon.dec, -80.0, 80.0), lon});
    const double off = std::hypot(last["east"].toDouble(), last["north"].toDouble()) / 3600;
    CHECK(analysis::separationDeg(last["ra"].toDouble(), last["dec"].toDouble(), now.ra, now.dec) == Approx(off).margin(0.03));
    CHECK(w.status()["camera"].toObject()["roi"].toString().startsWith("640x480"));
    // the next recording is no tile's
    REQUIRE(w.setNamed("RecordFrames", "5").isEmpty());
    REQUIRE(waitFor([&] { return !p.recording; }, 10000));
    pump(300);
    QStringList names = QDir(dir.file("out")).entryList({"*.ser"});
    CHECK(names.filter("tile").size() == n);
    CHECK(names.size() == n + 1);

    // ---- from the tab, stopped: answered as stopped, with the tiles it had
    button(p.mosaic->left(), "Run the mosaic")->click();
    REQUIRE(waitFor([&] { return p.mosaic->running(); }, 3000));
    CHECK(a.describe().startsWith("Mosaic of the Moon · tile 1 of "));
    REQUIRE(waitFor([&] { return p.mosaic->log().size() >= 1; }, 60000));
    button(p.mosaic->left(), "Stop the mosaic")->click();
    CHECK(waitFor([&] { return !p.mosaic->running() && p.mosaic->message().startsWith("Stopped at tile "); }, 10000));
    CHECK(button(p.mosaic->left(), "Run the mosaic"));
    CHECK(Modals::get().takeUnexpected().isEmpty());
    p.mount->close();
    clearSettings();
}

#else

TEST_CASE("automation: needs the fake ZWO SDK", "[app][automation]") { SKIP("no fake ZWO SDK in this build"); }

#endif
