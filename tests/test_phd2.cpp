// The link to PHD2 (src/devices/phd2.*) against a fake PHD2 that speaks as PHD2's documentation says it does
// (tests/fakes/fake_phd2.*): connecting and what PHD2 says about itself, the requests as they go over the wire, the
// guide steps and their RMS, settling, the star lost, alerts, PHD2's errors, and PHD2 going away or going quiet.
#include "devices/phd2.hpp"
#include "fakes/fake_phd2.hpp"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTimer>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <string>
#include <vector>

using namespace slopcap::devices;
using slopcap::test::FakePhd2;
using Catch::Matchers::WithinAbs;

namespace {

/// Spin the event loop until `done` or the timeout.
template <typename F>
bool waitFor(F done, int ms) {
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return done();
}
void pump(int ms) { waitFor([] { return false; }, ms); }

/// What a test hears from a Phd2, in order.
struct Heard {
    std::vector<bool> connected;
    std::vector<QString> failed, lost, alerts;
    std::vector<Phd2::State> states;
    std::vector<std::pair<bool, QString>> settles;
    std::vector<QPointF> dithers;
    QStringList events;
    int settlingFrames = 0;
    explicit Heard(Phd2& p) {
        QObject::connect(&p, &Phd2::connectedChanged, [this](bool on) { connected.push_back(on); });
        QObject::connect(&p, &Phd2::failed, [this](const QString& why) { failed.push_back(why); });
        QObject::connect(&p, &Phd2::starLost, [this](const QString& status) { lost.push_back(status); });
        QObject::connect(&p, &Phd2::alert, [this](const QString& text, const QString& type) { alerts.push_back(type + ": " + text); });
        QObject::connect(&p, &Phd2::stateChanged, [this](Phd2::State s) { states.push_back(s); });
        QObject::connect(&p, &Phd2::settleDone, [this](bool ok, const QString& why) { settles.emplace_back(ok, why); });
        QObject::connect(&p, &Phd2::dithered, [this](double dx, double dy) { dithers.emplace_back(dx, dy); });
        QObject::connect(&p, &Phd2::settlingProgress, [this](double, double, double, bool) { ++settlingFrames; });
        QObject::connect(&p, &Phd2::eventReceived, [this](const QString& name, const QJsonObject&) { events << name; });
    }
    /// The states came in this order (others may lie between).
    bool went(std::initializer_list<Phd2::State> order) const {
        std::size_t i = 0;
        for (Phd2::State s : order) {
            while (i < states.size() && states[i] != s) ++i;
            if (i == states.size()) return false;
        }
        return true;
    }
};

/// The answers to requests, each with the request's name.
struct Answers {
    std::vector<std::pair<QString, Phd2::Reply>> got;
    Phd2::Callback to(const QString& name) {
        return [this, name](const Phd2::Reply& r) { got.emplace_back(name, r); };
    }
    int count(const QString& name) const {
        int n = 0;
        for (const auto& [what, r] : got) n += what == name;
        return n;
    }
    const Phd2::Reply& of(const QString& name) const {
        static const Phd2::Reply none;
        for (const auto& [what, r] : got)
            if (what == name) return r;
        return none;
    }
};

std::string json(const QJsonValue& v) {
    if (v.isArray()) return QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact).toStdString();
    return QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact).toStdString();
}

bool connectTo(Phd2& p, const FakePhd2& fake) {
    p.connectToPhd2("127.0.0.1", fake.port());
    // connected, and the facts it asks for on connecting answered
    return waitFor([&] { return p.isConnected() && p.equipmentConnected().has_value() && !p.profile().isEmpty() && p.state() != Phd2::State::Unknown; }, 5000);
}

int activeTimers(const QObject& o) {
    int n = 0;
    for (const QTimer* t : o.findChildren<QTimer*>()) n += t->isActive();
    return n;
}

}  // namespace

TEST_CASE("PHD2: connecting, and what PHD2 says about itself", "[phd2]") {
    FakePhd2 fake;
    fake.profile = "C14 on the P75";
    Phd2 phd2;
    Heard heard(phd2);
    CHECK_FALSE(phd2.isConnected());
    CHECK(phd2.state() == Phd2::State::Unknown);
    CHECK(activeTimers(phd2) == 0);   // nothing runs while nothing is connected

    phd2.connectToPhd2("localhost", fake.port());
    CHECK(phd2.isConnecting());
    REQUIRE(waitFor([&] { return phd2.isConnected(); }, 5000));
    CHECK_FALSE(phd2.isConnecting());
    CHECK(heard.connected == std::vector<bool>{true});
    CHECK(phd2.version() == "2.6.13dev4");
    CHECK(phd2.messageVersion() == 1);
    CHECK(phd2.host() == "localhost");
    CHECK(phd2.port() == fake.port());
    CHECK(phd2.where() == QString("localhost:%1").arg(fake.port()));
    CHECK(phd2.lastError().isEmpty());
    // the rest within moments: its state came with the greeting, the others are asked for
    REQUIRE(waitFor([&] { return phd2.equipmentConnected().has_value() && phd2.pixelScale().has_value() && !phd2.profile().isEmpty(); }, 3000));
    CHECK(phd2.state() == Phd2::State::Stopped);
    CHECK(phd2.equipmentConnected() == true);
    CHECK_THAT(*phd2.pixelScale(), WithinAbs(2.0, 1e-9));
    CHECK(phd2.profile() == "C14 on the P75");
    REQUIRE(waitFor([&] { return fake.count("get_lock_position") == 1; }, 2000));
    pump(50);
    CHECK_FALSE(phd2.lockPosition().has_value());   // none set: PHD2 answered null
    CHECK_FALSE(phd2.snr().has_value());
    CHECK(phd2.steps().empty());
    CHECK(phd2.rms().steps == 0);
    CHECK_FALSE(phd2.settling());
    CHECK(activeTimers(phd2) >= 1);   // (asking after the equipment now and then)

    // every request is a line with a method and an id of its own, as the page's examples have them
    REQUIRE(fake.requests.size() >= 4);
    QList<int> ids;
    for (const auto& r : fake.requests) {
        CHECK(r.value("method").isString());
        CHECK(r.value("id").isDouble());
        CHECK_FALSE(ids.contains(r.value("id").toInt()));
        ids << r.value("id").toInt();
        CHECK_FALSE(r.contains("params"));   // none of these has any
    }
    CHECK(fake.count("get_connected") == 1);
    CHECK(fake.count("get_pixel_scale") == 1);
    CHECK(fake.count("get_profile") == 1);

    // any other method of PHD2's, and its answer, once
    Answers answers;
    const int id = phd2.request("get_app_state", {}, answers.to("state"));
    CHECK(id > 0);
    CHECK(answers.got.empty());   // never from inside the call
    phd2.request("get_calibrated", {}, answers.to("calibrated"));
    phd2.request("no_such_method", QJsonArray{1, "two"}, answers.to("unknown"));
    REQUIRE(waitFor([&] { return answers.got.size() == 3; }, 3000));
    CHECK(answers.of("state").ok);
    CHECK(answers.of("state").result.toString() == "Stopped");
    CHECK(answers.of("calibrated").result.toBool());
    CHECK_FALSE(answers.of("unknown").ok);
    CHECK(answers.of("unknown").code == -32601);
    CHECK(answers.of("unknown").error == "method not found");
    CHECK(json(fake.last("no_such_method").value("params")) == R"([1,"two"])");
    pump(100);
    CHECK(answers.got.size() == 3);

    // a PHD2 found guiding: its greeting says so, with the lock position
    phd2.disconnectFromPhd2();
    CHECK_FALSE(phd2.isConnected());
    CHECK(heard.connected == std::vector<bool>{true, false});
    CHECK(heard.failed.empty());   // on purpose: nothing failed
    CHECK(phd2.version().isEmpty());
    CHECK(phd2.profile().isEmpty());
    CHECK_FALSE(phd2.pixelScale().has_value());
    CHECK(phd2.state() == Phd2::State::Unknown);
    CHECK(activeTimers(phd2) == 0);
    fake.setState("Guiding");
    REQUIRE(connectTo(phd2, fake));
    REQUIRE(waitFor([&] { return phd2.state() == Phd2::State::Guiding && phd2.lockPosition().has_value(); }, 3000));
    CHECK(*phd2.lockPosition() == QPointF(320, 240));
    CHECK(phd2.where() == QString("127.0.0.1:%1").arg(fake.port()));
    REQUIRE(waitFor([&] { return phd2.steps().size() >= 3; }, 3000));
    CHECK_THAT(*phd2.snr(), WithinAbs(25.0, 1e-9));
    for (const char* name : {"Version", "LockPositionSet", "StarSelected", "CalibrationComplete", "StartGuiding", "AppState", "GuideStep"})
        CHECK(heard.events.contains(name));
}

TEST_CASE("PHD2: where it is, as typed", "[phd2]") {
    auto parsed = [](const QString& text) {
        const auto a = Phd2::parseAddress(text);
        return a ? QString("%1|%2").arg(a->host).arg(a->port) : QString("no");
    };
    CHECK(parsed("localhost") == "localhost|4400");
    CHECK(parsed("  localhost:4400 ") == "localhost|4400");
    CHECK(parsed("nuc.lan:4401") == "nuc.lan|4401");
    CHECK(parsed("192.168.1.20") == "192.168.1.20|4400");
    CHECK(parsed("::1") == "::1|4400");
    CHECK(parsed("[::1]:4402") == "::1|4402");
    CHECK(parsed("[fe80::1]") == "fe80::1|4400");
    for (const char* bad : {"", "   ", "localhost:", ":4400", "localhost:phd", "localhost:0", "localhost:70000", "[::1", "[::1]4400", "[::1]:", "two words"})
        CHECK(parsed(bad) == "no");

#ifdef __linux__
    // PHD2's own port, 4400, is the one taken when none is said, and then isn't named. A real PHD2 on this computer
    // is left alone: the fake only gets the port where nothing has it, and only Linux is sure to refuse it otherwise
    // (Windows and macOS let a second program listen on a port's localhost side), so this is tried there alone.
    FakePhd2 usual(Phd2::kDefaultPort);
    if (!usual.listening()) return;
    Phd2 phd2;
    phd2.connectToPhd2("127.0.0.1");
    REQUIRE(waitFor([&] { return phd2.isConnected(); }, 5000));
    CHECK(phd2.port() == 4400);
    CHECK(phd2.where() == "127.0.0.1");
    usual.shutDown();
    REQUIRE(waitFor([&] { return !phd2.isConnected(); }, 3000));
    CHECK(phd2.lastError().startsWith("PHD2 on 127.0.0.1 closed the connection"));
#endif
}

TEST_CASE("PHD2: start guiding, the steps and their RMS", "[phd2]") {
    FakePhd2 fake;
    fake.calibrated = false;   // so `guide` calibrates on the way
    fake.settleFrames = 4;
    fake.offsets = {{0.3, 0.4}, {-0.3, -0.4}};
    Phd2 phd2;
    Heard heard(phd2);
    REQUIRE(connectTo(phd2, fake));
    std::vector<Phd2::GuideStep> stepped;
    QObject::connect(&phd2, &Phd2::guideStep, [&](const Phd2::GuideStep& s) { stepped.push_back(s); });

    Answers answers;
    Phd2::Settle settle;
    settle.pixels = 1.5;
    settle.time = 8;
    settle.timeout = 40;
    phd2.guide(settle, false, answers.to("guide"));
    REQUIRE(waitFor([&] { return answers.count("guide") == 1; }, 3000));
    CHECK(answers.of("guide").ok);
    CHECK(answers.of("guide").result.toInt(-1) == 0);
    // as the page's example: {"method": "guide", "params": {"settle": {"pixels": 1.5, "time": 8, "timeout": 40}, "recalibrate": false}}
    CHECK(json(fake.last("guide").value("params")) == R"({"recalibrate":false,"settle":{"pixels":1.5,"time":8,"timeout":40}})");
    CHECK(phd2.settling());   // from PHD2's yes until its SettleDone

    // PHD2 loops, picks a star, calibrates, guides and settles; the link keeps up from the events
    REQUIRE(waitFor([&] { return !heard.settles.empty(); }, 5000));
    CHECK(heard.settles.size() == 1);
    CHECK(heard.settles[0].first);
    CHECK(heard.settles[0].second.isEmpty());
    CHECK_FALSE(phd2.settling());
    CHECK(heard.went({Phd2::State::Looping, Phd2::State::Calibrating, Phd2::State::Guiding}));
    CHECK(phd2.state() == Phd2::State::Guiding);
    CHECK(heard.settlingFrames == 4);
    REQUIRE(phd2.lockPosition().has_value());
    CHECK(*phd2.lockPosition() == QPointF(320, 240));
    for (const char* name : {"LoopingExposures", "StarSelected", "StartCalibration", "Calibrating", "CalibrationComplete", "StartGuiding",
                             "SettleBegin", "Settling", "SettleDone"})
        CHECK(heard.events.contains(name));

    REQUIRE(waitFor([&] { return phd2.steps().size() >= 30; }, 5000));
    const auto& steps = phd2.steps();
    CHECK(stepped.size() == steps.size());
    CHECK(steps.front().frame == 1);
    CHECK(steps.back().frame == static_cast<int>(steps.size()));
    // a step as PHD2 sent it
    CHECK_THAT(steps[0].ra, WithinAbs(0.3, 1e-9));
    CHECK_THAT(steps[0].dec, WithinAbs(0.4, 1e-9));
    CHECK_THAT(steps[0].dx, WithinAbs(0.3, 1e-9));
    CHECK_THAT(steps[0].raGuide, WithinAbs(0.21, 1e-9));
    CHECK_THAT(steps[0].decGuide, WithinAbs(0.28, 1e-9));
    CHECK(steps[0].raPulse == 30);
    CHECK(steps[0].raDirection == "West");
    CHECK(steps[0].decPulse == 40);
    CHECK(steps[0].decDirection == "South");
    CHECK(steps[1].raDirection == "East");
    CHECK(steps[1].decDirection == "North");
    CHECK_THAT(steps[1].ra, WithinAbs(-0.3, 1e-9));
    CHECK_THAT(steps[0].snr, WithinAbs(25.0, 1e-9));
    CHECK_THAT(steps[0].hfd, WithinAbs(2.31, 1e-9));
    CHECK_THAT(steps[0].starMass, WithinAbs(51234, 1e-9));
    CHECK_THAT(steps[0].avgDist, WithinAbs(0.5, 1e-9));
    CHECK_THAT(steps[0].time, WithinAbs(0.02, 1e-9));
    CHECK_FALSE(steps[0].raLimited);
    CHECK(steps[0].errorCode == 0);
    CHECK_THAT(*phd2.snr(), WithinAbs(25.0, 1e-9));
    // the four frames of the settle are marked, and left out of the RMS
    for (std::size_t i = 0; i < steps.size(); ++i) CHECK(steps[i].settling == (i < 4));

    // the RMS: the scatter about the mean. 20 steps of +-0.3 px in RA and +-0.4 px in Dec, at 2 arcsec per pixel
    const Phd2::Rms rms = phd2.rms(20);
    CHECK(rms.steps == 20);
    CHECK_THAT(rms.ra, WithinAbs(0.3, 1e-9));
    CHECK_THAT(rms.dec, WithinAbs(0.4, 1e-9));
    CHECK_THAT(rms.total, WithinAbs(0.5, 1e-9));
    REQUIRE(rms.totalArcsec.has_value());
    CHECK_THAT(*rms.raArcsec, WithinAbs(0.6, 1e-9));
    CHECK_THAT(*rms.decArcsec, WithinAbs(0.8, 1e-9));
    CHECK_THAT(*rms.totalArcsec, WithinAbs(1.0, 1e-9));
    // over all of them: the settle's four are not counted
    CHECK(phd2.rms().steps == static_cast<int>(steps.size()) - 4);
    CHECK(phd2.rms(static_cast<int>(steps.size())).steps == static_cast<int>(steps.size()) - 4);
    CHECK(phd2.rms(100000).steps == static_cast<int>(steps.size()) - 4);
    CHECK(phd2.rms(1).steps == 1);
    CHECK_THAT(phd2.rms(1).total, WithinAbs(0.0, 1e-12));
    // a steady offset is no scatter: a star 2 px off and still has an RMS of 0
    fake.offsets = {{2.0, -1.0}};
    const std::size_t had = steps.size();
    REQUIRE(waitFor([&] { return phd2.steps().size() >= had + 12; }, 5000));
    CHECK_THAT(phd2.rms(10).total, WithinAbs(0.0, 1e-9));
    CHECK_THAT(phd2.steps().back().ra, WithinAbs(2.0, 1e-9));

    // PHD2 doesn't know its pixel scale any more (it says its settings changed, and answers null): pixels only
    fake.pixelScale.reset();
    fake.send({{"Event", "ConfigurationChange"}});
    REQUIRE(waitFor([&] { return !phd2.pixelScale().has_value(); }, 3000));
    CHECK_FALSE(phd2.rms(10).totalArcsec.has_value());
    CHECK(phd2.rms(10).steps == 10);

    // `guide` again while it guides: only another settle, the steps go on
    const int last = phd2.steps().back().frame;
    phd2.guide(settle, false, answers.to("again"));
    REQUIRE(waitFor([&] { return heard.settles.size() == 2; }, 5000));
    CHECK(answers.of("again").ok);
    CHECK(phd2.steps().back().frame > last);
    CHECK(phd2.steps().front().frame == 1);
    int marked = 0;
    for (const auto& s : phd2.steps()) marked += s.settling;
    CHECK(marked == 8);   // the first settle's four, and this one's

    // stopped and started: a new run, its steps counted from 1 again
    phd2.stopCapture(answers.to("stop"));
    REQUIRE(waitFor([&] { return phd2.state() == Phd2::State::Selected; }, 3000));   // (its star still selected)
    CHECK(answers.of("stop").ok);
    CHECK_FALSE(fake.last("stop_capture").contains("params"));
    CHECK(heard.events.contains("GuidingStopped"));
    CHECK(heard.events.contains("LoopingExposuresStopped"));
    CHECK_FALSE(phd2.snr().has_value());
    phd2.guide(settle, true, answers.to("recalibrated"));
    REQUIRE(waitFor([&] { return heard.settles.size() == 3; }, 5000));
    CHECK(json(fake.last("guide").value("params")) == R"({"recalibrate":true,"settle":{"pixels":1.5,"time":8,"timeout":40}})");
    CHECK(fake.sent("StartCalibration") == 2);
    CHECK(phd2.steps().front().frame == 1);
    CHECK(phd2.steps().size() < 10);
    phd2.clearSteps();
    CHECK(phd2.steps().empty());
}

TEST_CASE("PHD2: pause, dither, the lock position, loop and stop", "[phd2]") {
    FakePhd2 fake;
    fake.setState("Guiding");
    fake.settleFrames = 3;
    Phd2 phd2;
    Heard heard(phd2);
    REQUIRE(connectTo(phd2, fake));
    REQUIRE(waitFor([&] { return phd2.state() == Phd2::State::Guiding && phd2.steps().size() >= 2; }, 3000));
    Answers answers;
    Phd2::Settle settle;
    settle.pixels = 2;
    settle.time = 5;
    settle.timeout = 30;

    // pause: frames go on in PHD2 but nothing is sent to the mount; "full" stops the frames too
    phd2.setPaused(true, false, answers.to("pause"));
    REQUIRE(waitFor([&] { return phd2.state() == Phd2::State::Paused; }, 3000));
    CHECK(answers.of("pause").ok);
    CHECK(json(fake.last("set_paused").value("params")) == "[true]");
    phd2.setPaused(true, true);
    REQUIRE(waitFor([&] { return fake.count("set_paused") == 2; }, 3000));
    CHECK(json(fake.last("set_paused").value("params")) == R"([true,"full"])");
    const std::size_t paused = phd2.steps().size();
    pump(150);
    CHECK(phd2.steps().size() == paused);
    // resume: PHD2 says Resumed, which names no state, so it is asked
    const int asked = fake.count("get_app_state");
    phd2.setPaused(false, true);   // ("full" belongs to pausing only)
    REQUIRE(waitFor([&] { return phd2.state() == Phd2::State::Guiding; }, 3000));
    CHECK(json(fake.last("set_paused").value("params")) == "[false]");
    REQUIRE(waitFor([&] { return fake.count("get_app_state") > asked; }, 3000));
    CHECK(heard.events.contains("Paused"));
    CHECK(heard.events.contains("Resumed"));
    REQUIRE(waitFor([&] { return phd2.steps().size() > paused; }, 3000));

    // dither: the lock position shifts, PHD2 settles and says how it went
    phd2.dither(5, true, settle, answers.to("dither"));
    REQUIRE(waitFor([&] { return answers.count("dither") == 1; }, 3000));
    CHECK(answers.of("dither").ok);
    // as the page's example: {"amount": 10, "raOnly": false, "settle": {"pixels": 1.5, "time": 8, "timeout": 40}}
    CHECK(json(fake.last("dither").value("params")) == R"({"amount":5,"raOnly":true,"settle":{"pixels":2,"time":5,"timeout":30}})");
    CHECK(phd2.settling());
    REQUIRE(heard.dithers.size() == 1);
    CHECK(heard.dithers[0] == QPointF(2.5, 0));
    CHECK(*phd2.lockPosition() == QPointF(322.5, 240));
    // a second one while the first settles: PHD2 refuses, in its words
    phd2.dither(5, false, settle, answers.to("too soon"));
    REQUIRE(waitFor([&] { return answers.count("too soon") == 1; }, 3000));
    CHECK_FALSE(answers.of("too soon").ok);
    CHECK(answers.of("too soon").code == 1);
    CHECK(answers.of("too soon").error.contains("still settling"));
    REQUIRE(waitFor([&] { return heard.settles.size() == 1; }, 5000));
    CHECK(heard.settles[0].first);
    CHECK_FALSE(phd2.settling());
    int marked = 0;
    for (const auto& s : phd2.steps()) marked += s.settling;
    CHECK(marked == 3);
    // one that doesn't settle: why, from PHD2
    fake.settleError = "timed-out waiting for guider to settle";
    phd2.dither(8, false, settle, answers.to("dither 2"));
    REQUIRE(waitFor([&] { return heard.settles.size() == 2; }, 5000));
    CHECK(json(fake.last("dither").value("params")) == R"({"amount":8,"raOnly":false,"settle":{"pixels":2,"time":5,"timeout":30}})");
    CHECK_FALSE(heard.settles[1].first);
    CHECK(heard.settles[1].second == "timed-out waiting for guider to settle");
    CHECK_FALSE(phd2.settling());
    CHECK(*phd2.lockPosition() == QPointF(326.5, 238));
    fake.settleError.clear();

    // the lock position, moved: exactly there, or to the star near there
    phd2.setLockPosition(100.5, 200.25, true, answers.to("lock"));
    REQUIRE(waitFor([&] { return phd2.lockPosition() == QPointF(100.5, 200.25); }, 3000));
    CHECK(answers.of("lock").ok);
    CHECK(json(fake.last("set_lock_position").value("params")) == "[100.5,200.25,true]");
    CHECK(*fake.lock() == QPointF(100.5, 200.25));
    phd2.setLockPosition(64, 48, false);
    REQUIRE(waitFor([&] { return phd2.lockPosition() == QPointF(64, 48); }, 3000));
    CHECK(json(fake.last("set_lock_position").value("params")) == "[64,48,false]");
    // ... and lost (PHD2 says so): none
    fake.send({{"Event", "LockPositionLost"}});
    REQUIRE(waitFor([&] { return !phd2.lockPosition().has_value(); }, 3000));

    // loop: guiding stops, the frames go on
    phd2.loop(answers.to("loop"));
    REQUIRE(waitFor([&] { return phd2.state() == Phd2::State::Looping; }, 3000));
    CHECK(answers.of("loop").ok);
    CHECK_FALSE(fake.last("loop").contains("params"));
    CHECK(heard.events.contains("GuidingStopped"));
    // stop: nothing more
    phd2.stopCapture();
    REQUIRE(waitFor([&] { return phd2.state() == Phd2::State::Selected; }, 3000));
    CHECK(heard.went({Phd2::State::Looping, Phd2::State::Stopped, Phd2::State::Selected}));

    // PHD2's equipment, let go of and connected again
    phd2.setEquipmentConnected(false, answers.to("equipment off"));
    REQUIRE(waitFor([&] { return phd2.equipmentConnected() == false; }, 3000));
    CHECK(answers.of("equipment off").ok);
    CHECK(json(fake.last("set_connected").value("params")) == "[false]");
    // guiding can't start then: PHD2's error, and no settling to wait for
    phd2.guide(settle, false, answers.to("no gear"));
    REQUIRE(waitFor([&] { return answers.count("no gear") == 1; }, 3000));
    CHECK_FALSE(answers.of("no gear").ok);
    CHECK(answers.of("no gear").error == "all equipment must be connected first");
    CHECK_FALSE(phd2.settling());
    phd2.setEquipmentConnected(true);
    REQUIRE(waitFor([&] { return phd2.equipmentConnected() == true; }, 3000));
    for (const auto& [name, r] : answers.got) CHECK(answers.count(name) == 1);   // each answered once
}

TEST_CASE("PHD2: the star lost, alerts, and lines that come in pieces", "[phd2]") {
    FakePhd2 fake;
    fake.setState("Guiding");
    Phd2 phd2;
    Heard heard(phd2);
    REQUIRE(connectTo(phd2, fake));
    REQUIRE(waitFor([&] { return phd2.steps().size() >= 3; }, 3000));

    fake.loseStar("Star lost - low SNR");
    REQUIRE(waitFor([&] { return phd2.state() == Phd2::State::LostLock; }, 3000));
    REQUIRE_FALSE(heard.lost.empty());
    CHECK(heard.lost[0] == "Star lost - low SNR");
    CHECK(phd2.starLostStatus() == "Star lost - low SNR");
    CHECK_THAT(*phd2.snr(), WithinAbs(2.5, 1e-9));
    const std::size_t had = phd2.steps().size();
    REQUIRE(waitFor([&] { return heard.lost.size() >= 3; }, 3000));
    CHECK(phd2.steps().size() == had);   // a frame without the star is no guide step
    fake.findStar();
    REQUIRE(waitFor([&] { return phd2.state() == Phd2::State::Guiding; }, 3000));
    CHECK(phd2.steps().size() > had);
    CHECK_THAT(*phd2.snr(), WithinAbs(25.0, 1e-9));

    fake.alert("The camera was disconnected", "error");
    REQUIRE(waitFor([&] { return !heard.alerts.empty(); }, 3000));
    CHECK(heard.alerts[0] == "error: The camera was disconnected");

    // an event split across two packets, and two in one (its frames held back meanwhile)
    fake.setState("Selected");
    pump(50);
    fake.sendRaw(R"({"Event":"Alert","Msg":"in two)");
    pump(100);
    CHECK(heard.alerts.size() == 1);
    fake.sendRaw(" parts\",\"Type\":\"info\"}\r\n{\"Event\":\"Alert\",\"Msg\":\"and a second\",\"Type\":\"warning\"}\r\n");
    REQUIRE(waitFor([&] { return heard.alerts.size() == 3; }, 3000));
    CHECK(heard.alerts[1] == "info: in two parts");
    CHECK(heard.alerts[2] == "warning: and a second");
    // a line that is no JSON, one that is no event or answer, an answer to nothing asked: passed over
    fake.sendRaw("garbage\r\n[1,2,3]\r\n{\"jsonrpc\":\"2.0\",\"result\":0,\"id\":99999}\r\n{\"Event\":\"SomethingNew\",\"X\":1}\r\n");
    REQUIRE(waitFor([&] { return heard.events.contains("SomethingNew"); }, 3000));
    CHECK(phd2.isConnected());
    CHECK(heard.failed.empty());
}

TEST_CASE("PHD2: going away, going quiet, and requests without a connection", "[phd2]") {
    FakePhd2 fake;
    fake.setState("Guiding");
    Phd2 phd2;
    Heard heard(phd2);
    Answers answers;

    // not connected: said through the callback, later, and nothing sent
    CHECK(phd2.request("get_app_state", {}, answers.to("early")) == 0);
    phd2.guide({}, false, answers.to("early guide"));
    phd2.refresh();   // (nothing to ask)
    CHECK(answers.got.empty());
    REQUIRE(waitFor([&] { return answers.got.size() == 2; }, 2000));
    CHECK_FALSE(answers.of("early").ok);
    CHECK(answers.of("early").code == 0);
    CHECK(answers.of("early").error == "Not connected to PHD2.");
    CHECK(answers.of("early guide").error == "Not connected to PHD2.");

    // PHD2 closes while three requests wait and it guides: each is answered, and it is said plainly, once
    REQUIRE(connectTo(phd2, fake));
    REQUIRE(waitFor([&] { return phd2.steps().size() >= 3; }, 3000));
    fake.mute = true;
    phd2.guide({}, false, answers.to("guide"));
    phd2.dither(3, false, {}, answers.to("dither"));
    phd2.request("get_exposure", {}, answers.to("exposure"));
    REQUIRE(waitFor([&] { return fake.count("get_exposure") == 1; }, 3000));
    CHECK(answers.got.size() == 2);
    fake.shutDown();
    REQUIRE(waitFor([&] { return !phd2.isConnected(); }, 3000));
    REQUIRE(waitFor([&] { return answers.got.size() == 5; }, 2000));
    const QString closed = "PHD2 on " + fake.address() + " closed the connection: it was shut down, or its server was switched off (Tools > Enable Server).";
    for (const char* name : {"guide", "dither", "exposure"}) {
        CHECK(answers.count(name) == 1);
        CHECK_FALSE(answers.of(name).ok);
        CHECK(answers.of(name).code == 0);
        CHECK(answers.of(name).error == closed);
    }
    REQUIRE(heard.failed.size() == 1);
    CHECK(heard.failed[0] == closed);
    CHECK(phd2.lastError() == closed);
    CHECK(heard.connected == std::vector<bool>{true, false});
    CHECK(phd2.state() == Phd2::State::Unknown);
    CHECK(heard.states.back() == Phd2::State::Unknown);
    CHECK(phd2.version().isEmpty());
    CHECK(phd2.steps().empty());
    CHECK_FALSE(phd2.settling());
    CHECK_FALSE(phd2.snr().has_value());
    CHECK(activeTimers(phd2) == 0);
    pump(100);
    CHECK(answers.got.size() == 5);
    CHECK(heard.failed.size() == 1);

    // PHD2 is gone: connecting again says so, in the words for it
    phd2.connectToPhd2("127.0.0.1", fake.port());
    CHECK(phd2.lastError().isEmpty());
    REQUIRE(waitFor([&] { return heard.failed.size() == 2; }, 8000));
    CHECK(heard.failed[1] == "PHD2 isn't running on " + fake.address() + ", or its server is off: in PHD2, Tools > Enable Server.");
    CHECK(phd2.lastError() == heard.failed[1]);
    CHECK_FALSE(phd2.isConnecting());
    CHECK(heard.connected.size() == 2);   // it never was connected
    CHECK(activeTimers(phd2) == 0);

    // ... and it is back (another one): a disconnect on purpose answers what waits, and is no failure
    FakePhd2 second;
    second.mute = true;
    phd2.connectToPhd2("127.0.0.1", second.port());
    REQUIRE(waitFor([&] { return phd2.isConnected(); }, 5000));
    CHECK(phd2.lastError().isEmpty());
    phd2.stopCapture(answers.to("stop"));
    REQUIRE(waitFor([&] { return second.count("stop_capture") == 1; }, 3000));
    phd2.disconnectFromPhd2();
    REQUIRE(waitFor([&] { return answers.count("stop") == 1; }, 2000));
    CHECK_FALSE(answers.of("stop").ok);
    CHECK(answers.of("stop").error == "Disconnected from PHD2 before it answered.");
    CHECK(heard.failed.size() == 2);
    CHECK(phd2.lastError().isEmpty());
    REQUIRE(waitFor([&] { return second.clients() == 0; }, 3000));

    // a PHD2 that goes quiet (hung, or the network gone without a word): the request is answered when its time is up,
    // and with nothing at all heard since, the connection is given up
    phd2.setRequestTimeout(300);
    phd2.connectToPhd2("127.0.0.1", second.port());
    REQUIRE(waitFor([&] { return phd2.isConnected(); }, 5000));
    phd2.loop(answers.to("loop"));
    REQUIRE(waitFor([&] { return answers.count("loop") == 1; }, 5000));
    const QString quiet = "PHD2 on " + second.address() + " stopped answering (nothing from it for 0.3 seconds).";
    CHECK(answers.of("loop").error == quiet);
    CHECK_FALSE(phd2.isConnected());
    REQUIRE(heard.failed.size() == 3);
    CHECK(heard.failed[2] == quiet);

    // one request unanswered while PHD2 goes on talking: only that request is given up
    second.mute = false;
    second.setState("Guiding");
    REQUIRE(connectTo(phd2, second));
    REQUIRE(waitFor([&] { return phd2.steps().size() >= 2; }, 3000));
    second.mute = true;
    phd2.request("get_exposure", {}, answers.to("exposure 2"));
    REQUIRE(waitFor([&] { return answers.count("exposure 2") == 1; }, 5000));
    CHECK(answers.of("exposure 2").error == "PHD2 didn't answer \"get_exposure\" within 0.3 seconds.");
    CHECK(phd2.isConnected());
    CHECK(heard.failed.size() == 3);
    // its answer, late: nobody waits for it any more
    second.sendRaw("{\"jsonrpc\":\"2.0\",\"result\":1000,\"id\":" + QByteArray::number(second.last("get_exposure").value("id").toInt()) + "}\r\n");
    pump(100);
    CHECK(answers.count("exposure 2") == 1);

    // the server switched off under it (its clients dropped): the same plain words
    second.drop();
    REQUIRE(waitFor([&] { return heard.failed.size() == 4; }, 3000));
    CHECK(heard.failed[3].startsWith("PHD2 on " + second.address() + " closed the connection"));
    for (const auto& [name, r] : answers.got) CHECK(answers.count(name) == 1);

    // whoever hears failed() may connect again there and then: after a refusal, and after a connection lost
    {
        FakePhd2 third;
        Phd2 eager;
        int failures = 0;
        QObject::connect(&eager, &Phd2::failed, [&](const QString&) {
            ++failures;
            eager.connectToPhd2("127.0.0.1", third.port());
        });
        eager.connectToPhd2("127.0.0.1", fake.port());   // (shut down above: refused)
        REQUIRE(waitFor([&] { return eager.isConnected(); }, 8000));
        CHECK(failures == 1);
        CHECK(eager.port() == third.port());
        third.drop();
        REQUIRE(waitFor([&] { return failures == 2 && eager.isConnected() && third.clients() == 1; }, 8000));
        REQUIRE(waitFor([&] { return eager.equipmentConnected() == true; }, 3000));   // and it works
    }

    // a callback that connects again from inside its answer, and a Phd2 deleted with requests waiting: no harm
    second.mute = false;
    auto* gone = new Phd2;
    bool again = false;
    gone->request("get_app_state", {}, [&](const Phd2::Reply&) {
        again = true;
        gone->connectToPhd2("127.0.0.1", second.port());
    });
    REQUIRE(waitFor([&] { return gone->isConnected(); }, 5000));
    CHECK(again);
    second.mute = true;
    bool answered = false;
    gone->request("get_exposure", {}, [&](const Phd2::Reply&) { answered = true; });
    REQUIRE(waitFor([&] { return second.count("get_exposure") == 2; }, 3000));
    delete gone;
    pump(100);
    CHECK_FALSE(answered);   // (whoever asked went with it)
}

TEST_CASE("PHD2: something on the port that isn't PHD2", "[phd2]") {
    Phd2 phd2;
    Heard heard(phd2);
    phd2.setConnectTimeout(400);
    {
        // it connects and says nothing
        FakePhd2 silent;
        silent.greets = false;
        phd2.connectToPhd2("127.0.0.1", silent.port());
        REQUIRE(waitFor([&] { return heard.failed.size() == 1; }, 5000));
        CHECK(heard.failed[0] == QString("Something answered at 127.0.0.1 (port %1), but not as PHD2 does. PHD2's server is on port 4400; a second "
                                         "PHD2 on the same computer is on 4401.").arg(silent.port()));
        CHECK_FALSE(phd2.isConnected());
        CHECK_FALSE(phd2.isConnecting());
        CHECK(heard.connected.empty());
        REQUIRE(waitFor([&] { return silent.clients() == 0; }, 3000));   // let go of
    }
    {
        // it greets as something else
        FakePhd2 other;
        other.greeting = "220 mail.example.org ESMTP ready\r\n";
        phd2.connectToPhd2("127.0.0.1", other.port());
        REQUIRE(waitFor([&] { return heard.failed.size() == 2; }, 5000));
        CHECK(heard.failed[1].contains("but not as PHD2 does"));
        // JSON, but no Version first
        other.greeting = "{\"Event\":\"AppState\",\"State\":\"Guiding\"}\r\n";
        phd2.connectToPhd2("127.0.0.1", other.port());
        REQUIRE(waitFor([&] { return heard.failed.size() == 3; }, 5000));
        CHECK(heard.failed[2].contains("but not as PHD2 does"));
        CHECK(phd2.state() == Phd2::State::Unknown);
        // megabytes without a line's end
        phd2.setConnectTimeout(8000);
        other.greeting = QByteArray(5 << 20, 'x');
        phd2.connectToPhd2("127.0.0.1", other.port());
        REQUIRE(waitFor([&] { return heard.failed.size() == 4; }, 8000));
        CHECK(heard.failed[3].contains("is not what PHD2 sends"));
    }
    {
        // it hangs up at once
        FakePhd2 rude;
        rude.greets = false;
        phd2.setConnectTimeout(5000);
        phd2.connectToPhd2("127.0.0.1", rude.port());
        REQUIRE(waitFor([&] { return rude.clients() == 1; }, 5000));
        rude.drop();
        REQUIRE(waitFor([&] { return heard.failed.size() == 5; }, 5000));
        CHECK(heard.failed[4] == QString("127.0.0.1 (port %1) closed the connection before saying anything: that is not PHD2's server.").arg(rude.port()));
    }
    CHECK(heard.connected.empty());
    CHECK(activeTimers(phd2) == 0);
    // and after all that a real one is still found
    FakePhd2 fake;
    REQUIRE(connectTo(phd2, fake));
    CHECK(phd2.lastError().isEmpty());
}

TEST_CASE("PHD2: equipment connected in PHD2 later is noticed", "[phd2]") {
    FakePhd2 fake;
    fake.equipment = false;
    fake.pixelScale.reset();
    Phd2 phd2;
    phd2.setPollInterval(50);
    REQUIRE(connectTo(phd2, fake));
    CHECK(phd2.equipmentConnected() == false);
    REQUIRE(waitFor([&] { return fake.count("get_pixel_scale") == 1; }, 2000));
    pump(50);
    CHECK_FALSE(phd2.pixelScale().has_value());
    int changes = 0;
    QObject::connect(&phd2, &Phd2::changed, [&] { ++changes; });
    const int asked = fake.count("get_connected");
    REQUIRE(waitFor([&] { return fake.count("get_connected") >= asked + 3; }, 3000));
    pump(50);
    CHECK(changes == 0);   // asked again and again, and nothing new: nothing said
    CHECK(fake.count("get_pixel_scale") == 1);

    // the user connects the equipment in PHD2, a camera whose scale it knows
    fake.equipment = true;
    fake.pixelScale = 1.25;
    fake.profile = "Guide scope";
    REQUIRE(waitFor([&] { return phd2.equipmentConnected() == true && phd2.pixelScale().has_value() && phd2.profile() == "Guide scope"; }, 3000));
    CHECK_THAT(*phd2.pixelScale(), WithinAbs(1.25, 1e-9));
    CHECK(changes >= 1);
}
