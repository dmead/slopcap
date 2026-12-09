// Guiding with the second camera, in the window: the fake ZWO camera as the second camera, drawing a few stars where a
// simulated mount's pointing puts them (the camera turned 25° on it), and drifting east by itself as an unguided mount
// does. From the Guiding pane, with "Guide with" on the second camera: Loop picks a star, Calibrate learns both axes,
// Guide holds the star against the drift, Dither moves it and it settles, Stop stops; the calibration is kept for the
// next window; and without a second camera it says so.
#include "app/binocular_panel.hpp"
#include "app/guider.hpp"
#include "app/guider_panel.hpp"
#include "app/guiding_pane.hpp"
#include "app_harness.hpp"
#include "devices/mount.hpp"
#include "fakes/fake_sdk.hpp"
#include "mounts/sim_mount.hpp"

#include <QComboBox>
#include <QPushButton>
#include <QSignalSpy>
#include <QTest>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cmath>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;
using Catch::Approx;

#ifdef SLOPCAP_FAKE_ASI

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kPxPerDegree = 1800;   // 2" a pixel
constexpr double kTurn = 25 * kPi / 180;

/// The guide camera's sky: stars at fixed places, moved on the sensor by the mount's pointing and by a drift.
struct GuideSky {
    std::shared_ptr<mounts::SimMount> mount = std::make_shared<mounts::SimMount>();
    double ra0 = 7, dec0 = 30;
    std::atomic<double> driftPerSecond{0};   // east on the sky, pixels a second
    std::chrono::steady_clock::time_point from = std::chrono::steady_clock::now();

    GuideSky() {
        mount->guideRate = 0.01;   // 18 px a second at 1800 px a degree: calibration steps of 300 ms move 5 px
        mount->place(ra0, dec0);
    }
    /// The sensor's offset of everything now (x, y)
    std::pair<double, double> shift() const {
        const auto s = mount->state();
        const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
        const double east = -(s.ra - ra0) * 15 * std::cos(dec0 * kPi / 180) * kPxPerDegree + driftPerSecond * t;
        const double north = (s.dec - dec0) * kPxPerDegree;
        return {east * std::cos(kTurn) - north * std::sin(kTurn), east * std::sin(kTurn) + north * std::cos(kTurn)};
    }
    void draw() {
        fake::setAsiDraw([this](uint8_t* px, int w, int h, int bps, int) {
            const auto [sx, sy] = shift();
            const double stars[][3] = {{320, 240, 1.0}, {180, 120, 0.5}, {470, 330, 0.35}, {250, 380, 0.25}, {420, 100, 0.2}};
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    double v = 0.05 + 0.003 * std::sin(x * 12.9898 + y * 78.233);   // the sky, with a little texture
                    for (const auto& s : stars) {
                        const double dx = x - (s[0] + sx), dy = y - (s[1] + sy);
                        const double d2 = dx * dx + dy * dy;
                        if (d2 < 100) v += 0.6 * s[2] * std::exp(-d2 / (2 * 1.6 * 1.6));
                    }
                    v = std::min(v, 1.0);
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

}  // namespace

TEST_CASE("Guiding with the second camera: loop, calibrate, guide, dither, stop", "[app][guider]") {
    if (!useFakeAsi(640, 480)) SKIP("no fake ZWO SDK in this build");
    clearSettings();
    GuideSky sky;
    sky.draw();
    MainWindow w;
    MainWindowProbe p(w);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    Guider& g = *p.guider;
    GuidingPane* pane = nullptr;
    for (auto* gp : w.findChildren<GuidingPane*>()) pane = gp;
    REQUIRE(pane);
    auto* with = pane->findChild<QComboBox*>();
    REQUIRE(with);
    REQUIRE(with->count() == 2);
    pane->useOwn(true);
    CHECK(pane->usingOwn());
    auto* panel = pane->findChild<GuiderPanel*>();
    REQUIRE(panel);

    // ---- no second camera: said
    panel->button("Loop")->click();
    CHECK(g.state() == Guider::State::Idle);
    CHECK(g.status().startsWith("No second camera"));

    // ---- the second camera, and Loop: a star picked, the brightest
    w.connectSecondCamera("asi");
    REQUIRE(waitFor([&] { return p.bino->hasSecond(); }, 5000));
    panel->button("Loop")->click();
    REQUIRE(waitFor([&] { return g.star().has_value(); }, 10000));
    CHECK(g.star()->x() == Approx(320).margin(1));
    CHECK(g.star()->y() == Approx(240).margin(1));
    CHECK(g.state() == Guider::State::Looping);
    CHECK_FALSE(g.picture().isNull());
    CHECK(panel->fact("Guide star").startsWith("320."));

    // ---- Calibrate: without a mount, said; with one, both axes learnt
    panel->button("Stop")->click();
    g.calibrate();
    CHECK(g.status().startsWith("No mount"));
    p.mount->setSpec("sim");
    p.mount->openWith([&] { return std::make_unique<mounts::SimDriver>(sky.mount); });
    REQUIRE(waitFor([&] { return p.mount->ready(); }, 5000));
    g.calibrationStepMs = 300;
    panel->button("Calibrate")->click();
    CHECK(g.state() == Guider::State::Calibrating);
    REQUIRE(waitFor([&] { return g.state() != Guider::State::Calibrating; }, 60000));
    INFO(g.status().toStdString());
    REQUIRE(g.calibrated());
    const auto& c = g.calibration();
    // a west pulse turns the mount west: the stars go east on the sky, which is +x turned by the camera's angle
    CHECK(c.raAngle() == Approx(25).margin(3));
    CHECK(c.decAngle() == Approx(115).margin(3));
    CHECK(c.westRate() == Approx(0.01 * kPxPerDegree * std::cos(30 * kPi / 180) / 1000 * 15 / 15).epsilon(0.1));
    CHECK(c.northRate() == Approx(0.01 * kPxPerDegree / 1000).epsilon(0.1));
    CHECK(c.declination == Approx(30).margin(0.5));
    CHECK(panel->fact("Calibration RA").contains("px/s"));

    // ---- Guide, against a drift of 1.5 px a second
    sky.from = std::chrono::steady_clock::now();
    sky.driftPerSecond = 1.5;
    QSignalSpy settled(&g, &Guider::settled);
    g.settle.pixels = 1.0, g.settle.seconds = 1.5, g.settle.timeout = 30;
    panel->button("Guide")->click();
    REQUIRE(g.state() == Guider::State::Guiding);
    REQUIRE(waitFor([&] { return settled.count() == 1; }, 40000));
    CHECK(settled.takeFirst().at(0).toBool());
    pump(4000);
    const auto r = g.rms(30);
    INFO("RMS RA " << r.ra << " Dec " << r.dec << " px over " << r.steps << " steps");
    CHECK(r.steps >= 10);
    CHECK(r.total < 1.0);
    CHECK(std::hypot(g.star()->x() - g.lock()->x(), g.star()->y() - g.lock()->y()) < 2);
    // the mount was steered: the steps sent pulses east (the drift is the stars going east: the mount must go east too)
    int east = 0;
    for (const auto& s : g.steps()) east += s.raDirection == "East";
    CHECK(east >= 5);
    CHECK(pane->connected());   // the rail's dot: guiding

    // ---- Dither: moved, settled again
    const QPointF before = *g.lock();
    g.settle.seconds = 1;
    panel->button("Dither")->click();
    CHECK(*g.lock() != before);
    CHECK(g.settling());
    REQUIRE(waitFor([&] { return settled.count() == 1; }, 40000));
    CHECK(settled.takeFirst().at(0).toBool());

    // ---- Pause: watched, nothing sent
    panel->button("Pause")->click();
    CHECK(g.paused());
    const auto n = g.steps().size();
    pump(1500);
    REQUIRE(g.steps().size() > n);
    for (auto i = n; i < g.steps().size(); ++i) CHECK(g.steps()[i].raPulse == 0);
    panel->button("Resume")->click();
    CHECK_FALSE(g.paused());

    // ---- Stop
    panel->button("Stop")->click();
    CHECK(g.state() == Guider::State::Idle);
    CHECK_FALSE(pane->connected());
    sky.driftPerSecond = 0;

    // ---- the calibration is kept: a new guider has it
    {
        Guider again(*p.mount, {[] { return nullptr; }, [] { return nullptr; }, [] { return std::nullopt; }});
        CHECK(again.calibrated());
        CHECK(again.calibration().raAngle() == Approx(c.raAngle()).margin(0.01));
    }
    panel->button("Forget calibration")->click();
    CHECK_FALSE(g.calibrated());
    p.mount->close();
    w.connectSecondCamera("");
    fake::setAsiDraw({});
}

#endif
