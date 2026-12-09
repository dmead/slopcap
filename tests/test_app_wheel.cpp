// The filter wheel: the simulated wheel through the window (the rail's Filter wheel pane with its slot buttons and
// names, the header's Filter box, names kept per wheel), bad specs, and ZWO's EFW backend against a fake of its SDK
// (tests/fakes/fake_efw.cpp).
#include "app/filter_wheel_pane.hpp"
#include "app_harness.hpp"
#include "devices/filter_wheel.hpp"
#include "devices/wheel.hpp"
#ifdef SLOPCAP_FAKE_EFW
#include "fakes/fake_efw.hpp"
#endif

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QStackedWidget>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;

namespace {

QStringList items(QComboBox* c) {
    QStringList out;
    for (int i = 0; i < c->count(); ++i) out << c->itemText(i);
    return out;
}

}  // namespace

TEST_CASE("wheel: the simulated wheel from the slot buttons and the Filter box", "[app][wheel]") {
    QSettings().remove("wheel");
    MainWindow w;
    MainWindowProbe p(w);
    w.show();
    CHECK_FALSE(p.wheel->ready());
    CHECK(items(p.filter).contains("UV"));   // no wheel: the usual filter list
    // the wheel is the rail's pane's now, not a section of the Capture tab
    CHECK_FALSE(labelWith(p.right, "FILTER WHEEL"));
    w.showPane("wheel");
    CHECK(p.wheelPane->isVisible());
    CHECK(button(p.wheelPane, "Connect")->isVisible());
    CHECK_FALSE(p.rail->connected("wheel"));

    w.openWheel("sim:5");
    REQUIRE(p.wheel->ready());
    CHECK(QSettings().value("wheel/spec").toString() == "sim:5");
    CHECK(p.wheel->model() == "Simulated wheel (5 slots)");
    REQUIRE(waitFor([&] { return p.wheel->position() == 0; }, 2000));
    CHECK(items(p.filter) == QStringList{"", "1", "2", "3", "4", "5"});
    CHECK(p.filter->currentText() == "1");
    REQUIRE(p.wheelPane->slotButton(0));
    CHECK(waitFor([&] { return p.wheelPane->slotButton(0)->isVisible(); }, 1000));   // (shown with the next pass of the event loop)
    CHECK(p.wheelPane->slotButton(0)->isChecked());
    CHECK_FALSE(p.wheelPane->slotButton(5));
    CHECK(p.rail->connected("wheel"));
    CHECK(labelWith(p.wheelPane, "Simulated wheel (5 slots) · 1 in place"));
    // which wheel, as --wheel named it, in a box as the Cameras and Focuser pages have, with a refresh beside it:
    // picked from, never typed into, and not to be changed while connected
    REQUIRE(p.wheelPane->box());
    CHECK_FALSE(p.wheelPane->box()->isEditable());
    CHECK(p.wheelPane->chosen() == "sim:5");
    CHECK(p.wheelPane->box()->currentText() == "Simulated wheel (5 slots)");
    CHECK_FALSE(p.wheelPane->box()->isEnabled());
    CHECK(named<QPushButton>(p.wheelPane, "Refresh"));
    CHECK(button(p.wheelPane, "Disconnect")->isVisible());
    CHECK_FALSE(button(p.wheelPane, "Connect"));

    // names, typed into the pane's fields, each taken when it's finished; blanks stay numbers
    auto& m = Modals::get();
    m.clear();
    REQUIRE(p.wheelPane->nameEdit(4));
    CHECK_FALSE(p.wheelPane->nameEdit(5));
    CHECK(p.wheelPane->nameEdit(0)->isVisible());
    CHECK(p.wheelPane->nameEdit(1)->text() == "2");
    const QStringList typed{"L", "R", "  ", "B", "Ha"};
    for (int i = 0; i < 5; ++i) type(p.wheelPane->nameEdit(i), typed[i]);
    CHECK(p.wheel->names() == QStringList{"L", "R", "3", "B", "Ha"});
    CHECK(p.wheelPane->nameEdit(2)->text() == "3");
    CHECK(items(p.filter) == QStringList{"", "L", "R", "3", "B", "Ha"});
    CHECK(p.filter->currentText() == "L");
    CHECK(p.wheelPane->slotButton(4)->text() == "Ha");
    CHECK(p.wheel->slotNamed("ha") == 4);
    CHECK(p.wheel->slotNamed("") == -1);
    CHECK(p.wheel->slotNamed("UV") == -1);
    // a name left as it was changes nothing; a new one doesn't take the other fields away (the next one may have
    // just been clicked); one being typed isn't a name yet
    QSignalSpy renamed(p.wheel, &devices::FilterWheel::namesChanged);
    auto* second = p.wheelPane->nameEdit(1);
    type(p.wheelPane->nameEdit(0), "L");
    CHECK(renamed.count() == 0);
    p.wheelPane->nameEdit(0)->setText("Lu");
    CHECK(renamed.count() == 0);
    CHECK(p.wheel->name(0) == "L");
    type(p.wheelPane->nameEdit(0), "Lum");
    CHECK(renamed.count() == 1);
    CHECK(p.wheelPane->nameEdit(1) == second);
    CHECK(p.wheelPane->slotButton(0)->text() == "Lum");
    CHECK(p.filter->currentText() == "Lum");
    type(p.wheelPane->nameEdit(0), "L");
    CHECK(p.wheel->names() == QStringList{"L", "R", "3", "B", "Ha"});
    CHECK(m.takeUnexpected().isEmpty());   // no dialog asked for the names

    // the Filter box turns the wheel
    QSignalSpy arrived(p.wheel, &devices::FilterWheel::arrived);
    p.filter->setCurrentIndex(p.filter->findText("B"));
    emit p.filter->activated(p.filter->currentIndex());
    CHECK(p.wheel->moving());
    CHECK(p.wheel->target() == 3);
    CHECK_FALSE(p.wheelPane->slotButton(1)->isEnabled());   // no new moves while it turns
    REQUIRE(waitFor([&] { return arrived.count() == 1; }, 5000));
    CHECK(arrived.at(0).at(0).toInt() == 3);
    CHECK(p.filter->currentText() == "B");
    CHECK(p.wheelPane->slotButton(3)->isChecked());
    CHECK(p.wheelPane->slotButton(1)->isEnabled());
    // ... and so does a slot button, the long way round
    p.wheelPane->slotButton(0)->click();
    REQUIRE(waitFor([&] { return arrived.count() == 2; }, 5000));
    CHECK(p.wheel->position() == 0);
    CHECK(p.filter->currentText() == "L");
    // already there: nothing to do
    p.wheel->goTo(0);
    CHECK_FALSE(p.wheel->moving());

    // turning one way only, and a calibration run, from the page (the simulated wheel has both, as an EFW does)
    REQUIRE(p.wheelPane->oneWayBox());
    CHECK(p.wheelPane->oneWayBox()->isVisible());
    CHECK_FALSE(p.wheelPane->oneWayBox()->isChecked());
    p.wheelPane->oneWayBox()->click();
    REQUIRE(p.wheel->unidirectional().has_value());
    CHECK(*p.wheel->unidirectional());
    p.wheelPane->slotButton(3)->click();   // B, from L
    REQUIRE(waitFor([&] { return arrived.count() == 3; }, 5000));
    REQUIRE(p.wheelPane->calibrateButton());
    CHECK(p.wheelPane->calibrateButton()->isVisible());
    QSignalSpy calibrated(p.wheel, &devices::FilterWheel::calibrated);
    p.wheelPane->calibrateButton()->click();
    CHECK(p.wheel->calibrating());
    CHECK_FALSE(p.wheelPane->calibrateButton()->isEnabled());
    CHECK(labelWith(p.wheelPane, "Simulated wheel (5 slots) · calibrating: finding its slots…"));
    REQUIRE(waitFor([&] { return calibrated.count() == 1; }, 5000));
    CHECK(calibrated.at(0).at(0).toBool());
    // back on B afterwards
    REQUIRE(waitFor([&] { return p.wheel->position() == 3 && !p.wheel->moving(); }, 5000));
    CHECK(p.filter->currentText() == "B");
    CHECK(p.wheelPane->calibrateButton()->isEnabled());
    p.wheelPane->oneWayBox()->click();
    CHECK_FALSE(*p.wheel->unidirectional());
    p.wheelPane->slotButton(0)->click();
    REQUIRE(waitFor([&] { return p.wheel->position() == 0 && !p.wheel->moving(); }, 5000));

    // Disconnect: the usual list again, and no connecting at the next start
    QSettings().setValue("wheel/autoConnect", true);
    QPushButton* off = nullptr;
    for (auto* b : p.wheelPane->findChildren<QPushButton*>())
        if (b->text() == "Disconnect") off = b;
    REQUIRE(off);
    off->click();
    CHECK_FALSE(p.wheel->ready());
    CHECK(items(p.filter).contains("UV"));
    CHECK_FALSE(QSettings().value("wheel/autoConnect").toBool());
    // Connect: the remembered spec, and the names kept for that wheel
    QPushButton* on = nullptr;
    for (auto* b : p.wheelPane->findChildren<QPushButton*>())
        if (b->text() == "Connect") on = b;
    REQUIRE(on);
    on->click();
    REQUIRE(p.wheel->ready());
    CHECK(p.wheel->names() == QStringList{"L", "R", "3", "B", "Ha"});
    CHECK(p.wheelPane->nameEdit(4)->text() == "Ha");
    CHECK(QSettings().value("wheel/autoConnect").toBool());
    // which wheel Connect opens is the pane's field: another one named there
    off = nullptr;
    for (auto* b : p.wheelPane->findChildren<QPushButton*>())
        if (b->text() == "Disconnect") off = b;
    REQUIRE(off);
    off->click();
    p.wheelPane->choose("sim:3");   // (none of the lines: one of its own)
    CHECK(p.wheelPane->box()->currentText() == "sim:3");
    on->click();
    REQUIRE(p.wheel->ready());
    CHECK(QSettings().value("wheel/spec").toString() == "sim:3");
    CHECK(p.wheel->slotCount() == 3);
    CHECK(p.wheelPane->slotButton(2));
    CHECK_FALSE(p.wheelPane->slotButton(3));
    CHECK_FALSE(p.wheelPane->nameEdit(3));
    off->click();
    REQUIRE(pick(p.wheelPane->box(), "Simulated wheel (5 slots)"));
    CHECK(QSettings().value("wheel/spec").toString() == "sim:5");   // picked: kept
    on->click();
    REQUIRE(p.wheel->ready());
    CHECK(p.wheel->names() == QStringList{"L", "R", "3", "B", "Ha"});

    // the next start connects it by itself
    MainWindow w2;
    MainWindowProbe p2(w2);
    REQUIRE(waitFor([&] { return p2.wheel->ready(); }, 2000));
    CHECK(waitFor([&] { return p2.filter->currentText() == "L"; }, 2000));
    QSettings().remove("wheel");
}

TEST_CASE("wheel: specs that don't open", "[app][wheel]") {
    devices::FilterWheel wheel;
    QSignalSpy failed(&wheel, &devices::FilterWheel::failed);
    for (const char* spec : {"nope", "sim:1", "sim:x", "simx", "efw:x", "efwx"}) {
        CHECK_FALSE(wheel.open(spec));
        CHECK_FALSE(wheel.ready());
    }
    CHECK(failed.count() == 6);
    CHECK(failed.at(0).at(0).toString().contains("unknown filter wheel"));
    CHECK_THROWS_AS(openWheel("sim:21"), WheelError);
    REQUIRE(openWheel("sim"));
    CHECK(openWheel("sim")->slotCount() == 5);
    // the simulated wheel refuses what the real one does
    auto sim = openWheel("sim:3");
    CHECK_THROWS_AS(sim->setPosition(3), WheelError);
    sim->setPosition(2);
    CHECK(sim->position() == -1);
    CHECK_THROWS_AS(sim->setPosition(1), WheelError);   // still turning
    CHECK_FALSE(listWheels().empty());
    wheel.goTo(1);   // nothing open: nothing happens
    CHECK(wheel.position() == -1);
    CHECK(wheel.name(0).isEmpty());
}

#ifdef SLOPCAP_FAKE_EFW
TEST_CASE("wheel: ZWO EFW through its SDK", "[app][wheel][efw]") {
    auto& e = fake::efw();
    e.reset();
    QSettings().remove("wheel");

    CHECK(listWheels() == std::vector<std::string>{"efw      ZWO EFW"});
    e.count = 2;
    CHECK(listWheels().size() == 2);
    CHECK(listWheels()[1].starts_with("efw:1"));
    e.count = 0;
    CHECK(listWheels() == std::vector<std::string>{"(no ZWO filter wheel found)"});
    CHECK_THROWS_WITH(openWheel("efw"), "no ZWO filter wheel at index 0 (0 found)");
    e.reset();

    devices::FilterWheel wheel;
    QSignalSpy failed(&wheel, &devices::FilterWheel::failed);
    QSignalSpy arrived(&wheel, &devices::FilterWheel::arrived);
    REQUIRE(wheel.open("efw"));
    CHECK(e.open);
    CHECK(e.busyProperty == 0);   // waited for it to count its slots
    CHECK(wheel.model() == "ZWO EFW (7 slots)");
    CHECK(wheel.slotCount() == 7);
    REQUIRE(waitFor([&] { return wheel.position() == 0; }, 2000));
    wheel.setNames({"lum", "red", "green", "blue", "sulfur", "halpha", "oxygen3"});
    CHECK(QSettings().value("wheel/a0a1a2a3a4a5a6a7/names").toStringList().size() == 7);   // kept per serial

    wheel.goTo(5);
    CHECK(e.moves == 1);
    REQUIRE(waitFor([&] { return arrived.count() == 1; }, 5000));
    CHECK(wheel.position() == 5);
    CHECK(wheel.name(wheel.position()) == "halpha");
    // turned by another program: followed
    e.target = 2;
    e.at = 2;
    REQUIRE(waitFor([&] { return wheel.position() == 2; }, 3000));
    CHECK(wheel.target() == 2);
    CHECK_FALSE(wheel.moving());

    // the one-way setting and a calibration run, as N.I.N.A.'s native driver offers them
    REQUIRE(wheel.unidirectional().has_value());
    CHECK_FALSE(*wheel.unidirectional());
    wheel.setUnidirectional(true);
    CHECK(e.unidirectional);
    CHECK(e.directionSets == 1);
    CHECK(*wheel.unidirectional());
    wheel.setUnidirectional(true);   // no change: nothing sent
    CHECK(e.directionSets == 1);
    // from slot 3 ("green"): the wheel finds its slots (the SDK answering "moving" meanwhile, which isn't an error), ends
    // on the first, and goes back to green
    QSignalSpy calibrated(&wheel, &devices::FilterWheel::calibrated);
    REQUIRE(wheel.canCalibrate());
    const int movesBefore = e.moves;
    wheel.calibrate();
    CHECK(e.calibrations == 1);
    CHECK(wheel.calibrating());
    CHECK(wheel.position() == -1);
    wheel.goTo(4);   // nothing while it calibrates
    wheel.calibrate();
    CHECK(e.calibrations == 1);
    CHECK(e.moves == movesBefore);
    REQUIRE(waitFor([&] { return calibrated.count() == 1; }, 5000));
    CHECK(calibrated.at(0).at(0).toBool());
    CHECK(wheel.ready());
    CHECK(failed.count() == 0);
    REQUIRE(waitFor([&] { return wheel.position() == 2 && !wheel.moving(); }, 5000));
    CHECK(e.moves == movesBefore + 1);
    CHECK_FALSE(wheel.calibrating());
    // the wheel forgets the setting once closed (as a real EFW does): kept for this wheel, and set again on opening
    wheel.close();
    REQUIRE(wheel.open("efw"));
    REQUIRE(wheel.unidirectional().has_value());
    CHECK(*wheel.unidirectional());
    CHECK(e.unidirectional);
    CHECK(e.directionSets == 2);
    CHECK(QSettings().value("wheel/a0a1a2a3a4a5a6a7/oneWay").toBool());
    REQUIRE(waitFor([&] { return wheel.position() == 2; }, 3000));

    // asked while turning (another program's move): said, not crashed
    e.target = 4;
    wheel.goTo(6);
    REQUIRE(failed.count() == 1);
    CHECK(failed.at(0).at(0).toString().contains("still turning"));
    e.at = e.target;

    // an error state closes it
    e.errorState = true;
    REQUIRE(waitFor([&] { return !wheel.ready(); }, 3000));
    CHECK(failed.last().at(0).toString().contains("error state"));
    CHECK(e.closes == 2);   // (once to be opened again above, once now)

    // unplugged before opening
    e.reset();
    e.removed = true;
    CHECK_FALSE(wheel.open("efw"));
    CHECK(failed.last().at(0).toString().contains("removed"));
    e.reset();
    QSettings().remove("wheel");
}
#endif
