// The focusers SlopCap drives itself (devices/focuser_driver.hpp, serial_focusers.hpp), without an INDI server: the
// simulated one; ZWO's EAF against a fake of its SDK (tests/fakes/fake_eaf.cpp) through devices::Focuser (moves,
// limits, backlash legs, the probe, its own settings, a focuser held by another program, unplugged, in an error
// state); the serial ones (myFocuserPro2 / Gemini EAF, MoonLite, QHY Q-Focuser) against fakes of their wire protocols
// (tests/fakes/fake_focusers.cpp); the rail's Focuser page (the box listing them with INDI's, connecting the right one, the facts, the EAF's settings, the choice
// kept); and a focus sweep on the simulated focuser. INDI's focuser is in test_indi.cpp and test_app_focus.cpp.
#include "app/device_panes.hpp"
#include "app/focus_controller.hpp"
#include "app/focus_views.hpp"
#include "app/temperature_graph.hpp"
#include "app_harness.hpp"
#include "devices/focuser.hpp"
#include "devices/serial_focusers.hpp"
#include "fakes/fake_focusers.hpp"
#include "mounts/transport.hpp"
#ifdef SLOPCAP_FAKE_EAF
#include "fakes/fake_eaf.hpp"

#include <libasi/EAF_focuser.h>
#endif

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTest>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <atomic>
#include <format>
#include <thread>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;
using Catch::Matchers::ContainsSubstring;

namespace {

[[maybe_unused]] QStringList lines(QComboBox* box) {   // (used by the tests with the fake EAF SDK: not on every build)
    QStringList out;
    for (int i = 0; i < box->count(); ++i) out << box->itemText(i);
    return out;
}

bool arrive(devices::Focuser& f, int at, int ms = 10000) {
    f.goTo(at);
    return waitFor([&] { return f.ready() && !f.moving() && f.position() == at; }, ms);
}

}  // namespace

TEST_CASE("focuser: specs, the list, and the simulated focuser", "[app][focuser]") {
    CHECK(isFocuserDriverSpec("sim"));
    CHECK(isFocuserDriverSpec("eaf"));
    CHECK(isFocuserDriverSpec("eaf:2"));
    for (const char* other : {"indi", "indi:localhost:7624", "localhost:7624", "simulator", "eafx", ""}) CHECK_FALSE(isFocuserDriverSpec(other));
    CHECK_THROWS_WITH(openFocuserDriver("nope"), ContainsSubstring("unknown focuser 'nope'"));
    CHECK_THROWS_AS(openFocuserDriver("indi"), FocuserError);   // (INDI's needs the client: devices::Focuser's)
    const auto listed = listFocusers();
    REQUIRE_FALSE(listed.empty());
    CHECK(listed.back() == "sim      Simulated focuser");   // always there, last
    CHECK(listSdkFocusers().back() == "sim      Simulated focuser");
    // the serial ones: a maker's prefix and a port; each maker offered on each serial port this computer has, and no
    // port written to for it
    for (const char* serial : {"myfp2:COM6", "gemini:/dev/ttyUSB0", "moonlite:COM3@19200", "qfocuser:/dev/ttyACM0", "myfp2:tcp://192.168.4.1"}) {
        CAPTURE(serial);
        CHECK(isSerialFocuserSpec(serial));
        CHECK(isFocuserDriverSpec(serial));
        CHECK_FALSE(isSdkFocuserSpec(serial));
    }
    for (const char* not_ : {"myfp2", "myfp2:", "moonlite", "qfocuser", "gemini", "eaf:1", "sim", "indi:myfp2:1"}) CHECK_FALSE(isSerialFocuserSpec(not_));
    CHECK_THROWS_WITH(openFocuserDriver("moonlite"), "moonlite needs its serial port: moonlite:PORT (COM6, /dev/ttyUSB0)");
    CHECK_THROWS_WITH(openFocuserDriver("gemini"), ContainsSubstring("needs its serial port"));
    CHECK_THROWS_AS(openFocuserDriver("qfocuser:/dev/slopcap-no-such-port"), FocuserError);
    const auto ports = mounts::listSerialPorts();
    CHECK(listed.size() == listSdkFocusers().size() + std::max<std::size_t>(1, 3 * ports.size()));
    if (ports.empty()) {
        CHECK(listed[listed.size() - 2] == "(no serial port found: myfp2:PORT, moonlite:PORT and qfocuser:PORT take one)");
    } else {
        CHECK(std::find(listed.begin(), listed.end(), std::format("myfp2:{}  myFocuserPro2 (Gemini EAF) on {}", ports[0], ports[0])) != listed.end());
        CHECK(std::find(listed.begin(), listed.end(), std::format("moonlite:{}  MoonLite or compatible on {}", ports[0], ports[0])) != listed.end());
        CHECK(std::find(listed.begin(), listed.end(), std::format("qfocuser:{}  QHY Q-Focuser on {}", ports[0], ports[0])) != listed.end());
    }

    // the simulated one: a range, a finite speed, a probe; it stops where it is, and refuses what is outside its range
    auto sim = openFocuserDriver("sim");
    CHECK(sim->facts().maker == "Simulated");
    CHECK(sim->maxPosition() == 60000);
    const int start = sim->position();
    CHECK(start == 30000);
    CHECK_FALSE(sim->moving());
    CHECK_FALSE(sim->ownSettings());
    CHECK_THROWS_AS(sim->setOwnSettings({}), FocuserError);
    const auto t = sim->temperature();
    REQUIRE(t);
    CHECK(*t > 7.9);
    CHECK(*t <= 12.0);
    CHECK_THROWS_WITH(sim->moveTo(60001), ContainsSubstring("outside 0 to 60000"));
    CHECK_THROWS_AS(sim->moveTo(-1), FocuserError);
    sim->moveTo(40000);   // 2.5 s away
    CHECK(sim->moving());
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const int under = sim->position();
    CHECK(under > start);
    CHECK(under < 40000);
    sim->stop();
    CHECK_FALSE(sim->moving());
    const int stopped = sim->position();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(sim->position() == stopped);
    sim->moveTo(stopped - 200);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    CHECK(sim->position() == stopped - 200);
    CHECK_FALSE(sim->moving());

    // through the device: the same moves, backlash legs and probe as any focuser
    devices::IndiClient client;
    devices::Focuser f(client);
    QSignalSpy failed(&f, &devices::Focuser::failed);
    CHECK_FALSE(f.ready());
    CHECK_FALSE(f.open("nope"));
    REQUIRE(failed.count() == 1);
    CHECK(failed.at(0).at(0).toString().contains("unknown focuser"));
    REQUIRE(f.open("sim"));
    CHECK(f.ready());
    CHECK(f.builtIn());
    CHECK(f.spec() == "sim");
    CHECK(f.device() == "Simulated focuser");
    CHECK(f.position() == 30000);
    CHECK(f.maxPosition() == 60000);
    CHECK(f.temperature());
    f.setBacklash(100);
    QSignalSpy arrived(&f, &devices::Focuser::arrived);
    f.goTo(30400);
    CHECK(f.moving());
    REQUIRE(waitFor([&] { return arrived.count() == 1; }, 5000));
    CHECK(f.position() == 30400);
    CHECK_FALSE(f.moving());
    REQUIRE(arrive(f, 30200));   // (from above: via 30100, the backlash taken up outward)
    f.moveBy(50);
    f.moveBy(50);   // clicks add up
    REQUIRE(waitFor([&] { return !f.moving() && f.position() == 30300; }, 5000));
    f.goTo(999999);   // past its range: to its end, no further
    CHECK(f.target() == 60000);
    f.abort();
    CHECK_FALSE(f.moving());
    f.close();
    CHECK_FALSE(f.ready());
    CHECK_FALSE(f.builtIn());
    CHECK_FALSE(f.temperature());
    f.goTo(100);   // nothing open: said, nothing happens
    CHECK(failed.last().at(0).toString() == "no focuser");
}

#ifdef SLOPCAP_FAKE_EAF
TEST_CASE("focuser: ZWO EAF through its SDK: listing, moves, limits, the probe, its own settings, held, unplugged", "[app][focuser][eaf]") {
    auto& e = fake::eaf();
    e.reset();

    // the list: each one plugged in by its index, then the simulated one
    CHECK(listSdkFocusers() == std::vector<std::string>{"eaf      ZWO EAF", "sim      Simulated focuser"});
    e.devices.push_back(fake::EafDevice{});
    e.dev(1).name = "EAF Pro";
    e.dev(1).at = e.dev(1).target = 1234;
    CHECK(listSdkFocusers() == std::vector<std::string>{"eaf      ZWO EAF", "eaf:1    ZWO EAF Pro", "sim      Simulated focuser"});
    e.devices.clear();
    CHECK(listSdkFocusers() == std::vector<std::string>{"(no ZWO EAF found)", "sim      Simulated focuser"});
    CHECK_THROWS_WITH(openFocuserDriver("eaf"), "no ZWO EAF at index 0 (0 found)");
    e.reset();
    CHECK_THROWS_WITH(openFocuserDriver("eaf:1"), "no ZWO EAF at index 1 (1 found)");
    CHECK_THROWS_WITH(openFocuserDriver("eaf:x"), "bad focuser spec 'eaf:x'");
    CHECK_THROWS_WITH(openFocuserDriver("eaf:-1"), "bad focuser spec 'eaf:-1'");
    e.devices.push_back(fake::EafDevice{});
    e.dev(1).name = "EAF Pro";
    e.dev(1).at = e.dev(1).target = 1234;

    devices::IndiClient client;
    devices::Focuser f(client);
    QSignalSpy failed(&f, &devices::Focuser::failed);
    QSignalSpy arrived(&f, &devices::Focuser::arrived);

    // open by index: the second one, then the first
    REQUIRE(f.open("eaf:1"));
    CHECK(e.dev(1).open);
    CHECK_FALSE(e.dev(0).open);
    CHECK(f.device() == "EAF Pro");
    CHECK(f.position() == 1234);
    CHECK(f.facts().serial == "f0f1f2f3f4f5f6f7");
    REQUIRE(f.open("eaf"));   // (another one: the first is let go of)
    CHECK_FALSE(e.dev(1).open);
    CHECK(e.dev(1).closes == 1);
    auto& d = e.dev(0);
    CHECK(d.open);
    CHECK(f.ready());
    CHECK(f.builtIn());
    CHECK(f.spec() == "eaf");
    CHECK(f.device() == "EAF");
    CHECK(f.position() == 30000);
    CHECK(f.maxPosition() == 60000);
    CHECK(f.temperature() == 7.5);
    const auto facts = f.facts();
    CHECK(facts.model == "EAF");
    CHECK(facts.maker == "ZWO");
    CHECK(facts.serial == "e0e1e2e3e4e5e6e7");
    CHECK(facts.firmware == "2.1.7");
    CHECK(facts.sdk == "ZWO EAF SDK 1, 6, 0");
    REQUIRE(f.ownSettings());
    CHECK(*f.ownSettings() == FocuserOwnSettings{60000, 120000, false, true, 15});

    // moves reach their target, moving meanwhile; SlopCap's backlash is the one at work (the EAF's own is left alone)
    f.setBacklash(100);
    f.setApproachOutward(true);
    f.goTo(40000);   // half a second away
    CHECK(f.moving());
    CHECK(f.target() == 40000);
    CHECK(waitFor([&] { return f.position() > 30000 && f.position() < 40000 && f.moving(); }, 2000));
    REQUIRE(waitFor([&] { return arrived.count() == 1; }, 5000));
    CHECK(arrived.at(0).at(0).toInt() == 40000);
    CHECK(f.position() == 40000);
    CHECK_FALSE(f.moving());
    CHECK(d.movedTo == std::vector<int>{40000});   // outward with room to spare: one leg
    REQUIRE(arrive(f, 39500));
    CHECK(d.movedTo == std::vector<int>{40000, 39400, 39500});   // inward: past it by the backlash, then out to it
    CHECK(d.backlash == 15);

    // stop: where it is, at once
    f.goTo(60000);
    REQUIRE(waitFor([&] { return f.position() > 41000; }, 2000));
    f.abort();
    CHECK_FALSE(f.moving());
    CHECK(d.stops == 1);
    const int stopped = d.position();
    CHECK(stopped < 60000);
    pump(300);
    CHECK(d.position() == stopped);
    CHECK(waitFor([&] { return f.position() == stopped; }, 2000));

    // A new target while it runs: a real EAF refuses the move ("the focuser is moving"), which once closed the focuser
    // when +100 was pressed twice in a row. It is stopped and sent on its way again, and the clicks add up.
    d.stepsPerSecond = 400;
    const int startedAt = f.position();
    const int refusedBefore = d.refusals, stopsBefore = d.stops;
    const auto failuresBefore = failed.count();
    f.moveBy(100);
    REQUIRE(waitFor([&] { return d.moving(); }, 2000));
    f.moveBy(100);   // while the first is under way
    f.moveBy(100);
    CHECK(f.ready());
    CHECK(d.open);
    CHECK(d.refusals > refusedBefore);   // the fake refused, as the real one does,
    CHECK(d.stops > stopsBefore);        // and was stopped before the new move
    REQUIRE(waitFor([&] { return !f.moving() && f.position() == startedAt + 300; }, 15000));
    CHECK(failed.count() == failuresBefore);
    CHECK(f.ready());
    d.stepsPerSecond = 20000;

    // its limits: never asked to go outside 0 to its maximum step
    d.stepsPerSecond = 400000;
    f.goTo(999999);
    CHECK(f.target() == 60000);
    REQUIRE(waitFor([&] { return !f.moving() && f.position() == 60000; }, 5000));
    f.goTo(-500);
    CHECK(f.target() == 0);
    REQUIRE(waitFor([&] { return !f.moving() && f.position() == 0; }, 5000));
    for (int to : d.movedTo) {
        CHECK(to >= 0);
        CHECK(to <= 60000);
    }
    REQUIRE(arrive(f, 30000));
    d.stepsPerSecond = 20000;

    // the probe: followed; no reading while it says it has none
    d.temperature = 6.25f;
    CHECK(waitFor([&] { return f.temperature() == 6.25; }, 3000));
    d.temperatureOk = false;
    CHECK(waitFor([&] { return !f.temperature(); }, 3000));
    CHECK(f.ready());   // (not a lost focuser)
    d.temperatureOk = true;
    CHECK(waitFor([&] { return f.temperature() == 6.25; }, 3000));
    // moved by its hand controller: followed too
    d.target = 30250;
    CHECK(waitFor([&] { return f.position() == 30250; }, 3000));

    // its own settings: written when asked, read back, and kept by the focuser
    QSignalSpy own(&f, &devices::Focuser::ownSettingsChanged);
    f.setOwnSettings({50000, 0, true, false, 0});
    CHECK(own.count() == 1);
    CHECK(d.maxStep == 50000);
    CHECK(d.reverse);
    CHECK_FALSE(d.beep);
    CHECK(d.backlash == 0);
    CHECK(*f.ownSettings() == FocuserOwnSettings{50000, 120000, true, false, 0});
    CHECK(f.maxPosition() == 50000);
    f.goTo(55000);   // the new maximum is the limit now
    CHECK(f.target() == 50000);
    f.abort();
    // what it refuses is said, and what it has is shown
    const auto before = failed.count();
    f.setOwnSettings({50000, 0, true, false, 300});
    REQUIRE(failed.count() == before + 1);
    CHECK(failed.last().at(0).toString().contains("between 0 and 255"));
    CHECK(f.ownSettings()->backlash == 0);
    f.setOwnSettings({500000, 0, true, false, 0});
    CHECK(failed.last().at(0).toString().contains("between 1 and 120000"));
    CHECK(f.maxPosition() == 50000);
    e.fail["EAFSetMaxStep"] = EAF_ERROR_MOVING;
    f.setOwnSettings({45000, 0, true, false, 0});
    CHECK(failed.last().at(0).toString().contains("the focuser is moving"));
    CHECK(f.ownSettings()->maxStep == 50000);
    CHECK(f.ready());
    e.fail.clear();
    f.close();
    CHECK_FALSE(d.open);
    REQUIRE(f.open("eaf"));
    CHECK(*f.ownSettings() == FocuserOwnSettings{50000, 120000, true, false, 0});   // (the focuser kept them)
    f.setOwnSettings({60000, 0, false, true, 15});
    f.close();

    // held by another program: it doesn't open, and says so
    d.heldElsewhere = true;
    failed.clear();
    CHECK_FALSE(f.open("eaf"));
    CHECK_FALSE(f.ready());
    REQUIRE(failed.count() == 1);
    CHECK(failed.at(0).at(0).toString() == "ZWO EAF open: general error (open in another program?)");
    d.heldElsewhere = false;

    // unplugged in the middle of a move: closed, with a plain message
    REQUIRE(f.open("eaf"));
    REQUIRE(arrive(f, 30000));
    failed.clear();
    QSignalSpy ready(&f, &devices::Focuser::readyChanged);
    f.goTo(50000);
    REQUIRE(waitFor([&] { return f.position() > 31000; }, 2000));
    d.removed = true;
    REQUIRE(waitFor([&] { return !f.ready(); }, 3000));
    CHECK_FALSE(f.moving());
    CHECK_FALSE(f.builtIn());
    CHECK_FALSE(d.open);
    REQUIRE(failed.count() == 1);
    CHECK(failed.at(0).at(0).toString().contains("focuser removed (unplugged?)"));
    CHECK(failed.at(0).at(0).toString().contains("The focuser was closed"));
    CHECK(ready.last().at(0).toBool() == false);
    CHECK_FALSE(f.open("eaf"));   // still unplugged
    CHECK(failed.last().at(0).toString().contains("removed"));
    d.removed = false;
    d.target = static_cast<int>(d.at);

    // its calls start failing (an error state): the same
    REQUIRE(f.open("eaf"));
    failed.clear();
    d.errorState = true;
    REQUIRE(waitFor([&] { return !f.ready(); }, 3000));
    CHECK(failed.at(0).at(0).toString().contains("error state"));
    d.errorState = false;
    REQUIRE(f.open("eaf"));
    failed.clear();
    e.fail["EAFMove"] = EAF_ERROR_ERROR_STATE;
    f.goTo(f.position() + 1000);
    CHECK_FALSE(f.ready());
    CHECK_FALSE(f.moving());
    REQUIRE(failed.count() == 1);
    CHECK(failed.at(0).at(0).toString().startsWith("ZWO EAF move: the focuser is in an error state"));
    e.reset();
}

TEST_CASE("focuser: the Focuser page: a box of focusers, the EAF's facts and settings, the choice kept", "[app][focuser][eaf]") {
    auto& e = fake::eaf();
    e.reset();
    clearSettings();
    auto& m = Modals::get();
    m.clear();
    MainWindow w;
    MainWindowProbe p(w);
    w.resize(1500, 950);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    auto* pane = p.focuserPane;
    auto& f = p.focus->focuser();
    pane->setSampleInterval(100);
    w.showPane("cameras");   // (laid out once, for where its boxes are)
    w.showPane("focuser");

    // laid out as a camera's area: the box, refresh and Connect in a row, the facts under them
    CHECK(pane->isVisible());
    CHECK(pane->box()->isVisible());
    CHECK_FALSE(pane->box()->isEditable());   // picked from, never typed into
    CHECK(pane->againButton()->isVisible());
    CHECK(pane->againButton()->accessibleName() == "Refresh");
    CHECK(pane->againButton()->text().isEmpty());
    CHECK_FALSE(pane->againButton()->icon().isNull());
    CHECK(pane->connectButton()->text() == "Connect");
    CHECK(pane->box()->x() < pane->againButton()->x());
    CHECK(pane->againButton()->x() < pane->connectButton()->x());
    CHECK(pane->box()->x() == p.camerasPage->first()->box()->x());   // (where the cameras' boxes are)
    for (const char* name : {"State", "Name", "Maker", "Serial", "Position", "Range", "Temperature", "Own backlash", "Reversed", "Firmware", "SDK"}) {
        CAPTURE(name);
        CHECK(labelWith(pane, name));
        if (QString(name) != "State") CHECK(pane->fact(name) == "—");
    }
    CHECK(pane->fact("State") == "Not connected");
    CHECK(pane->message().isEmpty());
    CHECK_FALSE(named<QSpinBox>(pane, "Maximum step")->isVisible());   // (no focuser with settings of its own yet)
    CHECK(pane->graph()->isVisible());

    // the box lists what was found first: the EAFs plugged in. Under a rule, the ways to a focuser that can't be
    // looked for, worded as what they are: INDI's, each maker of serial focusers (never a maker on a port: the port
    // is picked afterwards, by the user), the simulated one. INDI's is the choice until another is made
    const QStringList kinds{"INDI server's focuser (localhost:7624)", "myFocuserPro2 (Gemini EAF), on a serial port…",
                            "MoonLite or compatible, on a serial port…", "QHY Q-Focuser, on a serial port…", "Simulated focuser"};
    CHECK(lines(pane->box()) == QStringList{"eaf ZWO EAF", ""} + kinds);
    for (const QString& line : lines(pane->box())) {
        CHECK_FALSE(line.contains("COM"));
        CHECK_FALSE(line.contains("tty"));
        CHECK_FALSE(line.startsWith("("));
    }
    CHECK(pane->box()->currentText() == kinds[0]);
    CHECK_FALSE(pane->ports()->isVisible());   // (a port is asked for a serial focuser only)
    const auto listedBefore = lines(pane->box()).size();
    CHECK(pane->chosen() == "indi");
    CHECK(p.settings.focuserSpec == "indi");
    e.devices.push_back(fake::EafDevice{});
    e.dev(1).name = "EAF Pro";
    auto& first = e.dev(0);   // (the vector grew: look it up again)
    CHECK(lines(pane->box()).size() == listedBefore);
    pane->againButton()->click();
    CHECK(lines(pane->box()) == QStringList{"eaf ZWO EAF", "eaf:1 ZWO EAF Pro", ""} + kinds);
    CHECK(lines(pane->box()).size() == listedBefore + 1);
    CHECK(lines(pane->box())[1] == "eaf:1 ZWO EAF Pro");
    CHECK(pane->chosen() == "indi");

    // INDI's, with no server there: said under the box, and not connected
    pane->connectButton()->click();
    // (Windows takes seconds to say a port on this computer is closed, and tries localhost both ways)
    CHECK(waitFor([&] { return pane->message().startsWith("The INDI server at localhost:7624: "); }, 20000));
    const QLabel* said = labelWith(pane, "The INDI server at localhost:7624");
    REQUIRE(said);
    CHECK(said->isVisible());
    CHECK_FALSE(f.ready());
    CHECK(pane->connectButton()->text() == "Connect");

    // the EAF, held by another program (N.I.N.A.'s ASCOM driver): why, and what to do, under the box
    first.heldElsewhere = true;
    REQUIRE(pick(pane->box(), "eaf ZWO EAF"));
    CHECK(pane->chosen() == "eaf");
    CHECK(p.settings.focuserSpec == "eaf");   // picked: kept
    pane->connectButton()->click();
    CHECK_FALSE(f.ready());
    CHECK(pane->message().startsWith("ZWO EAF open: general error (open in another program?)."));
    CHECK(pane->message().contains("Another program may be using it (N.I.N.A."));
    CHECK(labelWith(pane, "Another program may be using it")->isVisible());
    CHECK(pane->box()->isEnabled());
    CHECK(pane->connectButton()->text() == "Connect");
    CHECK(m.takeUnexpected().isEmpty());   // (no dialog over the page)
    first.heldElsewhere = false;

    // let go of there: Connect opens it; the message goes
    pane->connectButton()->click();
    REQUIRE(f.ready());
    CHECK(f.builtIn());
    CHECK(f.spec() == "eaf");
    CHECK(first.open);
    CHECK_FALSE(e.dev(1).open);
    CHECK(pane->message().isEmpty());
    CHECK(pane->connectButton()->text() == "Disconnect");
    CHECK_FALSE(pane->box()->isEnabled());
    CHECK(p.rail->connected("focuser"));
    CHECK(QSettings().value("focuser/spec").toString() == "eaf");
    CHECK_FALSE(p.focus->indi().isConnected());   // (no INDI server in it)

    // its facts
    CHECK(pane->fact("State") == "Idle");
    CHECK(pane->fact("Name") == "EAF");
    CHECK(pane->fact("Maker") == "ZWO");
    CHECK(pane->fact("Serial") == "e0e1e2e3e4e5e6e7");
    CHECK(pane->fact("Position") == "30,000");
    CHECK(pane->fact("Range") == "0 – 60,000");
    CHECK(pane->fact("Temperature") == "7.5 °C");
    CHECK(pane->fact("Own backlash") == "15 steps");
    CHECK(pane->fact("Reversed") == "no");
    CHECK(pane->fact("Firmware") == "2.1.7");
    CHECK(pane->fact("SDK") == "ZWO EAF SDK 1, 6, 0");

    // its probe, as a number and in the graph
    auto* graph = pane->graph();
    CHECK(named<QLabel>(pane, "Focuser temperature")->text() == "7.5 °C");
    REQUIRE(waitFor([&] { return !graph->samples().empty(); }, 3000));
    CHECK(graph->samples().front().value == 7.5);
    first.temperature = 5.0f;
    CHECK(waitFor([&] { return graph->samples().back().value == 5.0 && pane->fact("Temperature") == "5.0 °C"; }, 3000));
    CHECK(graph->samples().front().value == 7.5);
    CHECK(graph->readout() == "5.0 °C");

    // the move buttons are the tabs' as before, and the page follows: moving, then idle at the new position
    p.focus->focuser().setBacklash(0);
    first.stepsPerSecond = 500;
    auto* controls = p.right->widget(MainWindow::Capture)->findChild<FocuserControls*>();
    REQUIRE(controls);
    CHECK(labelWith(controls, "FOCUSER · EAF"));
    button(controls, "+100")->click();
    button(controls, "+100")->click();
    CHECK(waitFor([&] { return pane->fact("State") == "Moving to 30,200"; }, 2000));
    REQUIRE(waitFor([&] { return !f.moving() && f.position() == 30200; }, 5000));
    CHECK(pane->fact("State") == "Idle");
    CHECK(pane->fact("Position") == "30,200");
    CHECK(first.movedTo.back() == 30200);
    first.stepsPerSecond = 20000;

    // the settings kept in the EAF: each written as it is changed, and shown as the focuser then has it
    auto* maxStep = named<QSpinBox>(pane, "Maximum step");
    auto* ownBacklash = named<QSpinBox>(pane, "Its own backlash");
    auto* reverse = checkBox(pane, "Reverse direction");
    auto* beep = checkBox(pane, "Beep when it moves");
    REQUIRE(maxStep);
    REQUIRE(ownBacklash);
    REQUIRE(reverse);
    REQUIRE(beep);
    CHECK(maxStep->isVisible());
    CHECK(maxStep->value() == 60000);
    CHECK(maxStep->maximum() == 120000);
    CHECK(ownBacklash->value() == 15);
    CHECK_FALSE(reverse->isChecked());
    CHECK(beep->isChecked());
    maxStep->setValue(40000);
    CHECK(first.maxStep == 40000);
    CHECK(f.maxPosition() == 40000);
    CHECK(pane->fact("Range") == "0 – 40,000");
    reverse->click();
    CHECK(first.reverse);
    CHECK(pane->fact("Reversed") == "yes");
    beep->click();
    CHECK_FALSE(first.beep);
    ownBacklash->setValue(0);
    CHECK(first.backlash == 0);
    CHECK(pane->fact("Own backlash") == "0 steps");
    CHECK(pane->message().isEmpty());
    // one it refuses: said, and the box shows what it still has
    e.fail["EAFSetMaxStep"] = EAF_ERROR_MOVING;
    maxStep->setValue(35000);
    CHECK(pane->message().startsWith("ZWO EAF maximum step: the focuser is moving."));
    CHECK_FALSE(pane->message().contains("Another program"));   // (it is open: nobody else has it)
    CHECK(maxStep->value() == 40000);
    CHECK(first.maxStep == 40000);
    CHECK(f.ready());
    e.fail.clear();
    // SlopCap's own settings for it, as for any focuser
    named<QSpinBox>(pane, "Backlash")->setValue(250);
    CHECK(f.backlash() == 250);
    CHECK(first.backlash == 0);   // (the EAF's own is not SlopCap's)

    // Disconnect lets go of it; connected again, the focuser has kept its settings
    pane->connectButton()->click();
    CHECK_FALSE(f.ready());
    CHECK_FALSE(first.open);
    CHECK(pane->fact("State") == "Not connected");
    CHECK(pane->fact("Name") == "—");
    CHECK_FALSE(maxStep->isVisible());
    CHECK_FALSE(p.rail->connected("focuser"));
    CHECK(waitFor([&] { return graph->samples().empty(); }, 2000));
    CHECK(pane->chosen() == "eaf");
    pane->connectButton()->click();
    REQUIRE(f.ready());
    CHECK(maxStep->value() == 40000);
    CHECK(reverse->isChecked());
    CHECK_FALSE(beep->isChecked());
    CHECK(ownBacklash->value() == 0);

    // unplugged: closed, and said under the box (without the other-program hint: it was open here)
    first.removed = true;
    REQUIRE(waitFor([&] { return !f.ready(); }, 3000));
    CHECK(pane->message().contains("focuser removed (unplugged?)"));
    CHECK(pane->message().contains("Connect opens it again"));
    CHECK_FALSE(pane->message().contains("Another program"));
    CHECK(pane->connectButton()->text() == "Connect");
    CHECK(pane->fact("State") == "Not connected");
    first.removed = false;

    // the other EAF, and the simulated one: each pick connects that one
    REQUIRE(pick(pane->box(), "eaf:1 ZWO EAF Pro"));
    pane->connectButton()->click();
    REQUIRE(f.ready());
    CHECK(e.dev(1).open);
    CHECK_FALSE(e.dev(0).open);
    CHECK(pane->fact("Name") == "EAF Pro");
    CHECK(p.settings.focuserSpec == "eaf:1");
    pane->connectButton()->click();
    CHECK_FALSE(e.dev(1).open);
    REQUIRE(pick(pane->box(), "Simulated focuser"));
    pane->connectButton()->click();
    REQUIRE(f.ready());
    CHECK(f.spec() == "sim");
    CHECK(pane->fact("Maker") == "Simulated");
    CHECK(pane->fact("Temperature").endsWith(" °C"));
    CHECK(pane->fact("Firmware") == "—");
    CHECK(pane->fact("Own backlash") == "—");
    CHECK_FALSE(maxStep->isVisible());
    CHECK(waitFor([&] { return !graph->samples().empty(); }, 3000));
    pane->connectButton()->click();
    CHECK_FALSE(f.ready());

    // a serial focuser: its maker picked and its port not yet is no focuser to keep or to connect, and no port is
    // put there for the user
    REQUIRE(pick(pane->box(), "myFocuserPro2"));
    CHECK(pane->ports()->isVisible());
    CHECK_FALSE(pane->ports()->portBox()->isEditable());
    CHECK(pane->ports()->portBox()->currentIndex() == -1);
    CHECK(p.settings.focuserSpec == "sim");
    pane->connectButton()->click();
    CHECK(pane->message().startsWith("Pick the focuser's port first"));
    CHECK_FALSE(f.ready());
    // ... on a port that isn't there (as --focuser names it): it doesn't open, the reason and the hint are under the
    // box, and it is the choice kept
    pane->choose("myfp2:/dev/slopcap-no-such-port");
    CHECK(pane->box()->currentText().startsWith("myFocuserPro2"));
    CHECK(pane->ports()->portBox()->currentText() == "/dev/slopcap-no-such-port  (not found now)");
    CHECK(pane->chosen() == "myfp2:/dev/slopcap-no-such-port");
    pane->connectButton()->click();
    CHECK_FALSE(f.ready());
    CHECK(p.settings.focuserSpec == "myfp2:/dev/slopcap-no-such-port");
    CHECK(pane->message().contains("there is no port /dev/slopcap-no-such-port on this computer now"));
    CHECK(pane->message().contains("The refresh button lists the ports that are there"));
    CHECK_FALSE(pane->message().contains("Another program"));   // (nobody has a port that isn't there)
    CHECK(pane->connectButton()->text() == "Connect");

    // another INDI server: its address under Settings (the list's line names it), and INDI's line picked
    type(named<QLineEdit>(pane, "INDI server"), "127.0.0.1:1");
    REQUIRE(pick(pane->box(), "INDI server's focuser (127.0.0.1:1)"));
    CHECK_FALSE(pane->ports()->isVisible());
    pane->connectButton()->click();
    CHECK(p.settings.focuserSpec == "indi");
    CHECK(p.settings.indiServer == "127.0.0.1:1");
    CHECK(named<QLineEdit>(pane, "INDI server")->text() == "127.0.0.1:1");
    CHECK(p.focus->server() == "127.0.0.1:1");
    CHECK(waitFor([&] { return pane->message().startsWith("The INDI server at 127.0.0.1:1: "); }, 5000));
    CHECK(pane->chosen() == "indi");

    // the choice is kept: with connect at start, the next start opens the EAF by itself
    REQUIRE(pick(pane->box(), "eaf ZWO EAF"));
    checkBox(pane, "Connect at start")->setChecked(true);
    CHECK(QSettings().value("focuser/spec").toString() == "eaf");
    CHECK(QSettings().value("focuser/autoConnect").toBool());
    w.close();
    MainWindow next;
    MainWindowProbe p2(next);
    CHECK(p2.settings.focuserSpec == "eaf");
    REQUIRE(waitFor([&] { return p2.focus->focuser().ready(); }, 3000));
    CHECK(p2.focus->focuser().spec() == "eaf");
    CHECK(e.dev(0).open);
    CHECK(p2.focuserPane->chosen() == "eaf");
    CHECK(p2.focuserPane->connectButton()->text() == "Disconnect");
    CHECK(p2.rail->connected("focuser"));
    // --focuser's names: a focuser's, or an INDI server's HOST:PORT as before
    next.startFocuser("sim", false, 0, 0, 0);
    CHECK(p2.focus->focuser().spec() == "sim");
    CHECK_FALSE(e.dev(0).open);
    CHECK(p2.settings.focuserSpec == "sim");
    CHECK(p2.focuserPane->chosen() == "sim");
    next.startFocuser("127.0.0.1:2", false, 0, 0, 0);
    CHECK_FALSE(p2.focus->focuser().builtIn());
    CHECK(p2.settings.focuserSpec == "indi");
    CHECK(p2.settings.indiServer == "127.0.0.1:2");
    CHECK(p2.focus->server() == "127.0.0.1:2");
    CHECK(m.takeUnexpected().isEmpty());
    e.reset();
    clearSettings();
}
#endif

#ifdef SLOPCAP_FAKE_ASI
TEST_CASE("focuser: a focus sweep on the simulated focuser, without an INDI server", "[app][focuser]") {
    if (!useFakeAsi()) SKIP("no fake ZWO SDK in this build");
    clearSettings();
    {
        QSettings st;
        st.setValue("focuser/backlash", 20);
    }
    auto& m = Modals::get();
    m.clear();
    TempDir dir;
    std::atomic<int> position{30000};
    MainWindow w;
    MainWindowProbe p(w);
    w.setOutputDir(dir.q());
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    auto& f = p.focus->focuser();
    QObject::connect(&f, &devices::Focuser::positionChanged, &w, [&](int pos) { position = pos; });
    drawFocusFrames(&position, {30100, 30100, 30100});   // sharpest a little outward of where the focuser starts
    w.connectCamera("asi");
    REQUIRE(p.waitForFrames(3));

    // as --focuser sim --sweep: connected, and swept around where it is
    w.startFocuser("sim", true, 300, 100, 5);
    REQUIRE(f.ready());
    CHECK(f.builtIn());
    CHECK_FALSE(p.focus->indi().isConnected());
    CHECK(labelWith(p.right->widget(MainWindow::Capture), "FOCUSER · SIMULATED FOCUSER"));
    REQUIRE(waitFor([&] { return p.focus->sweeping(); }, 10000));
    CHECK(p.mode == MainWindow::Focus);
    REQUIRE(waitFor([&] { return !p.focus->sweeping(); }, 120000));
    CHECK(labelWith(p.sweepPanel, "Sweep complete"));
    // it went through the range, found the peak and went to it
    CHECK(waitFor([&] { return !f.moving(); }, 10000));
    CHECK(std::abs(f.position() - 30100) <= 100);
    const auto best = p.focus->sweep().result(p.focus->liveMetric()).position(analysis::FocusTarget::Green);
    REQUIRE(best);
    CHECK(std::abs(*best - 30100) <= 100);

    // the tabs' buttons drive it, and a sweep run from the Focus tab too
    auto* controls = p.left->widget(MainWindow::Focus)->findChild<FocuserControls*>();
    REQUIRE(controls);
    const int before = f.position();
    button(controls, "+100")->click();
    CHECK(waitFor([&] { return !f.moving() && f.position() == before + 100; }, 10000));
    button(p.sweepPanel, "Run sweep")->click();
    REQUIRE(p.focus->sweeping());
    pump(500);
    button(p.sweepPanel, "Stop sweep")->click();
    CHECK_FALSE(p.focus->sweeping());
    CHECK(labelWith(p.sweepPanel, "Sweep stopped"));
    CHECK(waitFor([&] { return !f.moving(); }, 10000));
    p.focus->disconnectFocuser();
    CHECK_FALSE(f.ready());
    w.close();
    CHECK(m.takeUnexpected().isEmpty());
    clearSettings();
}
#endif

namespace {

struct SerialMaker {
    const char* spec;
    const char* maker;
    const char* firmware;
    int max;
    Device (*fake)(std::shared_ptr<FakeSerialFocuser>);
    const char* goTo8000;   ///< what goes over the wire for "go to 8000"
    const char* halt;
};

const SerialMaker kSerialMakers[] = {
    {"myfp2:COM9", "myFocuserPro2", "291", 60000, fakeMyFocuserPro2, ":058000#", ":27#"},
    {"gemini:COM9", "myFocuserPro2", "291", 60000, fakeMyFocuserPro2, ":058000#", ":27#"},
    {"moonlite:COM9", "MoonLite (or compatible)", "1.0", 65535, fakeMoonLite, ":SN1F40#", ":FQ#"},
    {"qfocuser:COM9", "QHY", "20230915 (board 3)", 64000, fakeQFocuser, R"({"cmd_id":6,"tar":8000})", R"({"cmd_id":3})"},
};

}  // namespace

TEST_CASE("focuser: serial focusers by their makers' protocols: myFocuserPro2 (Gemini EAF), MoonLite, QHY Q-Focuser", "[app][focuser][serial]") {
    for (const auto& maker : kSerialMakers) {
        DYNAMIC_SECTION(maker.spec) {
            auto fake = std::make_shared<FakeSerialFocuser>();
            auto link = std::make_shared<LinkState>();
            auto open = [&](devices::Focuser& f) {
                return f.openWith(maker.spec, [&] { return openSerialFocuser(maker.spec, fakeLink(maker.fake(fake), link)); });
            };
            devices::IndiClient client;
            devices::Focuser f(client);
            QSignalSpy failed(&f, &devices::Focuser::failed);
            QSignalSpy arrived(&f, &devices::Focuser::arrived);

            // who is on the port, where it is, its range and its probe
            REQUIRE(open(f));
            CHECK(f.ready());
            CHECK(f.builtIn());
            CHECK(f.spec() == maker.spec);
            CHECK(f.facts().maker == maker.maker);
            CHECK(f.facts().firmware == maker.firmware);
            CHECK(f.position() == 5000);
            CHECK(f.maxPosition() == maker.max);
            CHECK(f.temperature() == 18.5);
            CHECK_FALSE(f.ownSettings());   // (none of these protocols' settings are SlopCap's to change yet)
            CHECK(failed.count() == 0);

            // moves reach their target, moving meanwhile, with SlopCap's backlash legs
            f.setBacklash(100);
            f.setApproachOutward(true);
            f.goTo(8000);
            CHECK(f.moving());
            CHECK(waitFor([&] { return f.position() > 5000 && f.position() < 8000 && f.moving(); }, 2000));
            REQUIRE(waitFor([&] { return arrived.count() == 1; }, 5000));
            CHECK(f.position() == 8000);
            CHECK_FALSE(f.moving());
            CHECK(fake->position() == 8000);
            CHECK(fake->movedTo() == std::vector<int>{8000});
            CHECK(link->wrote(maker.goTo8000));   // (as the protocol writes it)
            REQUIRE(arrive(f, 7500));
            CHECK(fake->movedTo() == std::vector<int>{8000, 7400, 7500});

            // stop: where it is
            f.goTo(30000);
            REQUIRE(waitFor([&] { return f.position() > 9000; }, 3000));
            f.abort();
            CHECK_FALSE(f.moving());
            REQUIRE(waitFor([&] { return fake->halts == 1; }, 2000));
            CHECK(link->wrote(maker.halt));
            const int stopped = fake->position();
            CHECK(stopped < 30000);
            pump(400);
            CHECK(fake->position() == stopped);
            CHECK(waitFor([&] { return f.position() == stopped; }, 2000));

            // its limits: never told to go outside 0 to its range
            fake->stepsPerSecond = 400000;
            f.goTo(9999999);
            CHECK(f.target() == maker.max);
            REQUIRE(waitFor([&] { return !f.moving() && f.position() == maker.max; }, 5000));
            f.goTo(-500);
            CHECK(f.target() == 0);
            REQUIRE(waitFor([&] { return !f.moving() && f.position() == 0; }, 5000));
            for (int to : fake->movedTo()) {
                CHECK(to >= 0);
                CHECK(to <= maker.max);
            }
            fake->stepsPerSecond = 5000;

            // the probe: followed (asked every couple of seconds)
            fake->temperature = -3.5;
            CHECK(waitFor([&] { return f.temperature() == -3.5; }, 6000));

            // the link goes (unplugged): closed, and said
            failed.clear();
            link->dead = true;
            REQUIRE(waitFor([&] { return !f.ready(); }, 4000));
            CHECK_FALSE(f.builtIn());
            REQUIRE(failed.count() == 1);
            CHECK(failed.at(0).at(0).toString().contains("the link went away"));
            CHECK(failed.at(0).at(0).toString().contains("The focuser was closed"));
            link->dead = false;

            // it stops answering (switched off): the same, in words
            fake->put(5000);
            REQUIRE(open(f));
            failed.clear();
            fake->silent = true;
            REQUIRE(waitFor([&] { return !f.ready(); }, 8000));
            CHECK(failed.at(0).at(0).toString().contains("no answer from the focuser on a fake link"));
            // ... and nothing of this kind on the port: it doesn't open, and says what it looked for
            failed.clear();
            CHECK_FALSE(open(f));
            REQUIRE(failed.count() == 1);
            CHECK(failed.at(0).at(0).toString().contains("answered on a fake link"));
            CHECK_FALSE(f.ready());
            fake->silent = false;
        }
    }

    // a port with another maker's focuser on it: each protocol's first question goes unanswered or is answered wrongly
    {
        auto fake = std::make_shared<FakeSerialFocuser>();
        auto link = std::make_shared<LinkState>();
        CHECK_THROWS_WITH(openSerialFocuser("moonlite:COM9", fakeLink(fakeMyFocuserPro2(fake), link)), ContainsSubstring("no MoonLite focuser answered"));
        CHECK_THROWS_WITH(openSerialFocuser("myfp2:COM9", fakeLink(fakeQFocuser(fake), link)), ContainsSubstring("no myFocuserPro2 focuser answered"));
        CHECK_THROWS_WITH(openSerialFocuser("qfocuser:COM9", fakeLink(fakeMoonLite(fake), link)), ContainsSubstring("no QHY Q-Focuser answered"));
        CHECK_THROWS_WITH(openSerialFocuser("eaf", fakeLink(fakeMoonLite(fake), link)), ContainsSubstring("names no serial focuser"));
        // a myFocuserPro2 without a probe says so: no temperature, rather than a number that means nothing
        fake->probe = false;
        auto plain = openSerialFocuser("myfp2:COM9", fakeLink(fakeMyFocuserPro2(fake), link));
        CHECK_FALSE(plain->temperature());
        CHECK(plain->position() == 5000);
        CHECK_THROWS_AS(plain->moveTo(60001), FocuserError);
        CHECK(fake->movedTo().empty());
    }
}
