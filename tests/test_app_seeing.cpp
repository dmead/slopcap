// How steady the air is (app/seeing.hpp) and a recording started when it is (Automation::gate): the share of the
// last minutes' best, the warm-up, what one lucky frame doesn't do; the window's graph, readout and button; a
// sequence that waits for the air.
#include "app/automation.hpp"
#include "app/seeing.hpp"
#include "app_harness.hpp"

#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTest>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;
using Catch::Approx;

TEST_CASE("seeing: the share of the last minutes' best", "[app][seeing]") {
    Seeing s;
    QSignalSpy changed(&s, &Seeing::changed);
    CHECK_FALSE(s.now());
    CHECK(s.best() == 0);
    // not before it has watched for a while
    for (qint64 ms = 0; ms < Seeing::kWarmUpMs; ms += 100) s.add(10, ms);
    CHECK_FALSE(s.now());
    // one kept per quarter second, the last of it
    CHECK(s.samples().size() == static_cast<std::size_t>(Seeing::kWarmUpMs / Seeing::kEveryMs));
    CHECK(s.samples()[1].ms == Seeing::kEveryMs);
    s.add(10, Seeing::kWarmUpMs);
    REQUIRE(s.now());
    CHECK(*s.now() == Approx(1.0));
    CHECK_FALSE(changed.isEmpty());
    // a good spell, then mush: now is the share of the best
    qint64 t = Seeing::kWarmUpMs;
    for (int i = 0; i < 20; ++i) s.add(20, t += 250);
    CHECK(*s.now() == Approx(1.0));
    CHECK(s.best() == 20);
    for (int i = 0; i < 20; ++i) s.add(14, t += 250);
    CHECK(*s.now() == Approx(0.7));
    // single good frames among the bad don't make a best second
    for (int i = 0; i < 40; ++i) s.add(i % 4 == 0 ? 40 : 14, t += 250);
    CHECK(s.best() == 20);
    CHECK(*s.now() == Approx(0.7));
    // one lucky frame is no good spell: the middle of the last second
    s.add(20, t += 250);
    CHECK(*s.now() == Approx(0.7));
    // nothing (no target in the frame) changes nothing
    s.add(0, t += 250);
    s.add(-1, t += 250);
    CHECK(*s.now() == Approx(0.7));
    // the best is the last few minutes' best: an old good spell is forgotten
    for (int i = 0; i < Seeing::kWindowMs / 250 + 8; ++i) s.add(14, t += 250);
    CHECK(s.best() == 14);
    CHECK(*s.now() == Approx(1.0));
    CHECK(s.samples().front().ms >= t - Seeing::kWindowMs);
    // cleared: it watches afresh; a clock that goes back is another clock
    s.clear();
    CHECK(s.samples().empty());
    CHECK_FALSE(s.now());
    s.add(5, 1000);
    s.add(5, 500);
    CHECK(s.samples().size() == 1);
    // the graph draws with and without a level
    SeeingGraph g(s);
    g.resize(260, 54);
    CHECK_FALSE(g.grab().isNull());
    g.setLevel(0.85);
    CHECK_FALSE(g.grab().isNull());
}

TEST_CASE("seeing: the window's readout and Record when steady", "[app][seeing]") {
    clearSettings();
    auto& m = Modals::get();
    m.clear();
    TempDir dir;
    MainWindow w;
    MainWindowProbe p(w);
    w.setOutputDir(dir.file("out"));
    w.resize(1500, 950);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    auto* now = named<QLabel>(&w, "Seeing now");
    auto* level = named<QSpinBox>(&w, "Steady level");
    REQUIRE(now);
    REQUIRE(level);
    REQUIRE(p.gate);
    CHECK(level->value() == 85);
    CHECK_FALSE(p.gate->isEnabled());   // no camera
    QJsonObject r;
    w.automation().gate({}, [&](const QJsonObject& a) { r = a; });
    CHECK(r["error"].toString() == "no camera");

    // a recording replayed over and over: the same sharpness again and again, steady air
    const QString ser = makeSer(dir.file("moon.ser"));
    w.connectCamera("sim-loop:" + ser);
    REQUIRE(p.cam);
    REQUIRE(p.waitForFrames());
    CHECK(p.gate->isEnabled());
    CHECK(waitFor([&] { return now->text() == "Watching the target's sharpness: a few seconds more"; }, 3000));
    // a recording the air starts has to end by itself
    w.automation().gate({}, [&](const QJsonObject& a) { r = a; });
    CHECK(r["error"].toString().startsWith("a recording the air starts has to end by itself"));
    w.automation().gate({{"level", 0.3}}, [&](const QJsonObject& a) { r = a; });
    CHECK(r["error"].toString().startsWith("level is"));
    // it doesn't wait for ever: nothing to say yet within a second
    r = {};
    w.automation().gate({{"wait", 1}, {"frames", 10}}, [&](const QJsonObject& a) { r = a; });
    CHECK(w.automation().describe() == "Waiting for steady air: still watching, 85 % wanted");
    REQUIRE(waitFor([&] { return !r.isEmpty(); }, 5000));
    CHECK(r["error"].toString().startsWith("the air did not get steady enough in 1 s"));
    CHECK_FALSE(p.recording);

    // pressed: it waits, the strip and the button say so; once the air is steady it records for the limit
    REQUIRE(w.setNamed("Limit", "15f").isEmpty());
    QSignalSpy ended(&w, &MainWindow::recordingEnded);
    p.gate->click();
    CHECK(p.gate->text() == "Stop waiting");
    CHECK(w.automation().describe().startsWith("Waiting for steady air"));
    // ... pressed again: it stops waiting
    p.gate->click();
    CHECK(p.gate->text() == "Record when steady");
    CHECK(waitFor([&] { return p.fMessage->text() == "Stopped waiting for steady air"; }, 2000));
    CHECK_FALSE(p.recording);
    p.gate->click();
    const bool recorded = waitFor([&] { return ended.size() == 1; }, Seeing::kWarmUpMs + 15000);
    CAPTURE(p.seeing->samples().size(), p.seeing->best(), p.seeing->now().value_or(-1), w.automation().describe().toStdString());
    REQUIRE(recorded);
    CHECK(ended[0][0].toJsonObject()["frames"].toInt() == 15);
    CHECK(waitFor([&] { return p.fMessage->text().startsWith("Saved 15 frames"); }, 2000));
    CHECK(now->text().startsWith("Now "));
    CHECK(now->text().endsWith("% of the best in the last minutes"));
    CHECK(p.gate->text() == "Record when steady");
    CHECK(p.gate->isEnabled());

    // a format change is another sharpness: watched afresh
    REQUIRE(w.setNamed("Roi", "160x120").isEmpty());
    CHECK_FALSE(p.seeing->now());

    // a sequence whose recordings wait for the air
    r = {};
    w.automation().sequence({{"arg", "-:12"}, {"level", "0"}, {"sweep", "off"}, {"centre", "off"}, {"steady", 0.8}, {"reserve", "0"}},
                            [&](const QJsonObject& a) { r = a; });
    REQUIRE(waitFor([&] { return w.automation().describe().endsWith("waiting for steady air"); }, 5000));
    CHECK_FALSE(p.recording);
    REQUIRE(waitFor([&] { return !r.isEmpty(); }, Seeing::kWarmUpMs + 15000));
    CHECK(r["ok"].toBool());
    CHECK(r["filters"].toArray()[0].toObject()["recording"].toObject()["frames"].toInt() == 12);
    w.automation().sequence({{"arg", "-:12"}, {"steady", 0.2}}, [&](const QJsonObject& a) { r = a; });
    CHECK(r["error"].toString().startsWith("steady is"));
    // level kept for the next start
    level->setValue(90);
    CHECK(m.takeUnexpected().isEmpty());
    p.disconnectCamera();
    w.close();
    MainWindow next;
    CHECK(named<QSpinBox>(&next, "Steady level")->value() == 90);
    clearSettings();
}
