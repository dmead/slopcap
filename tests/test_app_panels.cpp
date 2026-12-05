// The application's panels on their own: charts and histograms painted with and without data, the focus and mount
// panels with nothing connected, the settings panes' round trip, the theme's building blocks, the session log.
#include "app/adc_panel.hpp"
#include "app/binocular_panel.hpp"
#include "app/collimation_panel.hpp"
#include "app/device_panes.hpp"
#include "app/focus_controller.hpp"
#include "app/focus_views.hpp"
#include "app/mount_pane.hpp"
#include "app/mount_section.hpp"
#include "app/raw_histogram.hpp"
#include "app/session_log.hpp"
#include "app/theme.hpp"
#include "app/temperature_graph.hpp"
#include "app/tips_window.hpp"
#include "app_harness.hpp"
#include "fakes/fake_mounts.hpp"
#include "mounts/mount_log.hpp"
#include "mounts/onstep.hpp"
#include "preview/preview_widget.hpp"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStandardPaths>

#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;

namespace {

analysis::FocusScores scores(int channels, std::array<double, 3> s) {
    analysis::FocusScores f;
    f.channels = channels;
    for (std::size_t c = 0; c < 3; ++c) f.ch[c].sharpness = s[c];
    return f;
}

/// A sweep whose channels peak at 4950 / 5000 / 5050 (or one mono channel at 5000).
analysis::SweepResult sweep(int channels) {
    analysis::SweepAnalysis a;
    for (int pos = 4800; pos <= 5200; pos += 50)
        for (int i = 0; i < 4; ++i) {
            auto peak = [&](double at) { return 100 - std::pow((pos - at) / 40.0, 2) + i * 0.1; };
            a.add(pos, scores(channels, {peak(4950), peak(5000), peak(5050)}), analysis::Metric::Gradient);
        }
    return a.result(analysis::Metric::Gradient);
}

}  // namespace

TEST_CASE("panels: charts and histograms paint with and without data", "[app][panels]") {
    ChannelBars bars;
    bars.resize(240, 66);
    bars.grab();
    bars.setValues(1, {0.5, 0, 0}, {false, false, false});
    bars.grab();
    bars.setValues(3, {0.9, 1.2, 0.3}, {false, true, false});
    bars.grab();

    FocusChart chart;
    chart.resize(600, 360);
    chart.grab();   // no sweep yet
    const auto colour = sweep(3);
    REQUIRE(colour.channels == 3);
    chart.setData(colour, {true, true, true}, 5000.0, 30.0);
    chart.grab();
    chart.setData(colour, {true, false, true}, std::nullopt, std::nullopt);
    chart.grab();
    chart.setData(sweep(1), {true, true, true}, 5000.0, std::nullopt);
    chart.grab();

    RawHistogramSection raw;
    raw.resize(280, 220);
    raw.grab();
    preview::RawHistogram h;
    h.channels = 3;
    h.fullScale = 4095;
    h.adcBits = 12;
    for (std::size_t c = 0; c < 3; ++c) {
        h.bins[c].assign(128, 0);
        for (std::size_t i = 0; i < 128; ++i) h.bins[c][i] = static_cast<uint32_t>(1000 * std::exp(-std::pow((double(i) - 30.0 - 10.0 * double(c)) / 8, 2)));
        h.bins[c][127] = 50;
        h.median[c] = 400, h.max[c] = 4095, h.clipped[c] = c == 1 ? 0.02 : 0, h.samples[c] = 100000;
    }
    raw.setData(h);
    raw.grab();
    h.channels = 1;
    h.clipped = {};
    h.bins[0].assign(128, 0);   // nothing at all
    raw.setData(h);
    raw.grab();
    raw.clear();
    raw.grab();

    OffsetHistory hist;
    hist.resize(260, 110);
    hist.grab();
    for (int i = 0; i < 320; ++i) hist.add(5 + 3 * std::sin(i / 10.0));
    hist.grab();
    hist.clear();
}

TEST_CASE("panels: focus, mount and collimation with nothing connected", "[app][panels]") {
    FocusController fc;
    fc.setServer("localhost:1");
    FocuserSection section(fc);
    SweepPanel sweepPanel(fc);
    FocusChartPanel chartPanel(fc);
    FocusResultsPanel results(fc);
    CHECK(labelWith(&section, "Not connected · localhost:1"));
    CHECK(button(&sweepPanel, "Connect the focuser first"));
    button(&sweepPanel, "Coarse")->click();   // no focuser: around the range's middle
    chartPanel.update(analysis::Metric::Laplacian, {true, true, true}, std::nullopt);
    results.update(analysis::Metric::Gradient);
    CHECK(labelWith(&results, "Run a sweep"));
    CHECK_FALSE(results.chosen(analysis::Metric::Gradient));
    CHECK(results.target() == analysis::FocusTarget::Green);
    fc.setOptics(8, 2);
    REQUIRE(fc.criticalZoneSteps());
    chartPanel.update(analysis::Metric::Gradient, {true, true, true}, 5000.0);
    CHECK(labelWith(&chartPanel, "Critical focus zone (f/8)"));
    fc.setSmoothing(0);
    fc.resetPeaks();
    fc.startSweep({});   // nothing happens without a focuser
    CHECK_FALSE(fc.sweeping());
    fc.stopSweep();

    devices::Mount mount(fc.indi());
    MountSection ms(mount, fc);
    CHECK(labelWith(&ms, "Not connected · localhost:1"));
    ms.setPulseMs(1000);
    CHECK(ms.pulseMs() == 1000);
    ms.setPulseMs(7);   // not offered: unchanged
    CHECK(ms.pulseMs() == 1000);
    button(&ms, "Connect")->click();   // nothing listens there
    CHECK(waitFor([&] { return !fc.indi().isConnected(); }, 2000));
    CHECK(ms.speed().isEmpty());   // guide pulses until a mount says what speeds it has

    // a built-in mount: its speeds join "Guide pulse", and with one picked a held button moves the mount
    devices::Mount sim(fc.indi());
    sim.setSpec("sim");
    MountSection simSection(sim, fc);
    sim.openBuiltIn();
    REQUIRE(waitFor([&] { return sim.ready() && sim.hasCoords(); }, 5000));
    const auto rates = sim.slewRates();
    REQUIRE(rates.size() >= 2);
    // the panel lists them when the worker's "connected" reaches it, which can come a moment after ready()
    CHECK(waitFor([&] {
        simSection.setSpeed(rates.last());
        return simSection.speed() == rates.last();
    }, 5000));
    CHECK(sim.slewRate() == rates.last());
    const double dec0 = sim.dec();
    auto* north = button(&simSection, "N");
    REQUIRE(north);
    emit north->pressed();
    CHECK(waitFor([&] { return sim.dec() > dec0 + 0.05; }, 5000));
    emit north->released();
    waitFor([] { return false; }, 600);   // (the move stops)
    const double dec1 = sim.dec();
    waitFor([] { return false; }, 1200);
    CHECK(std::abs(sim.dec() - dec1) < 0.01);   // stopped on release
    simSection.setSpeed("");
    CHECK(simSection.speed().isEmpty());
    sim.close();

    preview::PreviewWidget pv;
    CollimationPanel collim(&pv);
    collim.setAnalysing(true);
    CHECK(labelWith(collim.right(), "Looking for a star"));
    collim.setAnalysing(false);
    CHECK(labelWith(collim.right(), "Analysis off"));
}

TEST_CASE("panels: an OnStep's own settings and the mount's log", "[app][panels]") {
    FocusController fc;
    fc.setServer("localhost:1");
    auto sim = std::make_shared<mounts::SimMount>();
    FakeOnStep fake(sim);
    devices::Mount mount(fc.indi());
    mount.setSpec("onstep:/dev/fake");
    MountSection ms(mount, fc);
    mount.openWith([&] {
        return std::make_unique<mounts::OnStepDriver>(std::vector<mounts::TransportFactory>{fakeLink(fake.device(), std::make_shared<LinkState>())});
    });
    REQUIRE(waitFor([&] { return mount.ready() && mount.hasSettings(); }, 5000));
    // its own settings and the log aren't a window of the mount panel's any more: the rail's Mount pane has them
    CHECK_FALSE(button(&ms, "Settings and log"));
    MountPane pane(mount, fc);
    QSignalSpy seen(&pane, &MountPane::logShown);
    pane.resize(1300, 800);
    pane.show();
    auto* d = &pane;
    CHECK(seen.count() == 1);   // its log is a column of the page: in view with it
    REQUIRE(waitFor([&] { return !d->valueOf("horizon").isEmpty(); }, 5000));
    CHECK(d->valueOf("horizon") == "-10");
    CHECK(d->valueOf("pierSide") == "E");
    CHECK(d->valueOf("buzzer") == "1");
    CHECK(d->valueOf("longitude") == "-0.1000");

    // only what was changed is written, and it's read back
    d->edit("horizon", "5");
    d->edit("buzzer", "0");
    d->applyOwn();
    auto fakeSays = [&](auto f) {
        std::lock_guard lock(fake.m);
        return f();
    };
    CHECK(waitFor([&] { return fakeSays([&] { return fake.horizon == 5 && !fake.buzzer; }); }, 5000));
    CHECK(waitFor([&] { return d->valueOf("horizon") == "5" && d->valueOf("buzzer") == "0"; }, 5000));
    CHECK(fakeSays([&] { return fake.overhead == 80 && fake.autoFlip && fake.pierSide == 'E' && fake.backlashDec == 70; }));

    // the log has the commands; an error goes to the log and shows in red in the panel, with a button to the log,
    // until the log is looked at
    d->showLog();
    CHECK(seen.count() == 2);
    CHECK(waitFor([&] { return d->logText().contains(":Sh+05#  < 1"); }, 3000));
    CHECK(d->logText().contains(":GU#"));         // read for the settings: shown
    CHECK_FALSE(d->logText().contains(":GDH#"));  // only the worker's polls read Dec: hidden
    CHECK_FALSE(button(&ms, "Log")->isVisibleTo(&ms));   // nothing went wrong yet
    mount.changeSetting("utcOffset", "+5:20");
    CHECK(waitFor([&] { return labelWith(&ms, "like +05:00") != nullptr; }, 3000));
    CHECK(waitFor([&] { return d->logText().contains("!! a UTC offset is like +05:00"); }, 3000));
    CHECK(labelWith(&ms, "like +05:00")->isVisibleTo(&ms));
    QSignalSpy toLog(&ms, &MountSection::logRequested);
    REQUIRE(button(&ms, "Log")->isVisibleTo(&ms));
    button(&ms, "Log")->click();
    CHECK(toLog.count() == 1);
    CHECK_FALSE(labelWith(&ms, "like +05:00")->isVisibleTo(&ms));
    CHECK_FALSE(button(&ms, "Log")->isVisibleTo(&ms));
    d->showLog();

    // the log's filters and Clear
    auto box = [&](const QString& text) -> QCheckBox* {
        for (auto* c : d->findChildren<QCheckBox*>())
            if (c->text() == text) return c;
        return nullptr;
    };
    REQUIRE(box("Hide status polls"));
    REQUIRE(box("Errors only"));
    box("Hide status polls")->setChecked(false);
    CHECK(waitFor([&] { return d->logText().contains(":GDH#"); }, 3000));
    box("Errors only")->setChecked(true);
    CHECK_FALSE(d->logText().contains(":Sh+05#"));
    CHECK(d->logText().contains("!! a UTC offset is like +05:00"));
    box("Errors only")->setChecked(false);
    button(d, "Clear")->click();
    CHECK(d->logText().isEmpty());

    // read again: what the mount has now
    fakeSays([&] { return fake.horizon = 7; });
    button(d, "Read from the mount")->click();
    CHECK(waitFor([&] { return d->valueOf("horizon") == "7"; }, 5000));

    // Go home and Park here move the mount or replace its park position: asked first, and No sends nothing
    auto& m = Modals::get();
    m.clear();
    m.answer(QMessageBox::No);
    button(d, "Park here")->click();
    REQUIRE(m.done());
    CHECK(m.lastSeen().contains("Replace the park position?"));
    waitFor([] { return false; }, 300);
    CHECK_FALSE(fakeSays([&] { return fake.parkSet; }));
    m.answer(QMessageBox::Yes);
    button(d, "Park here")->click();
    REQUIRE(m.done());
    CHECK(waitFor([&] { return fakeSays([&] { return fake.parkSet; }); }, 3000));
    // a read that lands while the question is open waits for it (rebuilding the page would delete the button under
    // its own click), then shows
    CHECK(waitFor([&] { return d->valueOf("horizon") == "7"; }, 3000));
    fakeSays([&] { return fake.horizon = 9; });
    mount.readSettings();
    m.answer(QMessageBox::Yes);
    button(d, "Go to the home position")->click();
    REQUIRE(m.done());
    CHECK(m.lastSeen().contains("Move the mount now?"));
    CHECK(waitFor([&] { return fakeSays([&] { return fake.atHome; }); }, 3000));
    CHECK(waitFor([&] { return d->valueOf("horizon") == "9"; }, 3000));
    mount.close();
}

TEST_CASE("panels: the same mount panel for every mount, and what only some have where they have it", "[app][panels]") {
    FocusController fc;
    fc.setServer("localhost:1");
    auto& m = Modals::get();
    m.clear();
    auto shown = [](QWidget* w, QWidget* in) { return w && w->isVisibleTo(in); };
    auto trackRates = [](MountSection& ms) {
        QStringList out;
        for (auto* c : ms.findChildren<QComboBox*>())
            if (c->accessibleName() == "Tracking rate")
                for (int i = 0; i < c->count(); ++i) out << c->itemText(i);
        return out;
    };
    // the core: where it points, the pad, its speeds and pulses (its settings and log: the rail's Mount pane)
    auto core = [&](MountSection& ms) {
        CHECK(labelWith(&ms, "RA ") != nullptr);
        for (const char* b : {"N", "E", "W", "S", "Stop"}) {
            CAPTURE(b);
            CHECK(shown(button(&ms, b), &ms));
            CHECK(button(&ms, b)->isEnabled());
        }
        CHECK_FALSE(button(&ms, "Settings and log"));
        int combos = 0;
        for (auto* c : ms.findChildren<QComboBox*>())
            if (c->accessibleName() == "Mount speed") {
                ++combos;
                CHECK(c->count() > 2);
                CHECK(c->itemText(0) == "Guide pulse");
            }
        CHECK(combos == 1);
    };
    auto open = [&](devices::Mount& mount, std::function<std::unique_ptr<mounts::IMountDriver>()> make) {
        mount.setSpec("onstep:/dev/fake");   // (any built-in spec: the driver comes from `make`)
        mount.openWith(std::move(make));
        REQUIRE(waitFor([&] { return mount.ready() && mount.hasCoords(); }, 5000));
    };

    SECTION("an LX200 Classic: the core and nothing else") {
        auto sim = std::make_shared<mounts::SimMount>();
        devices::Mount mount(fc.indi());
        MountSection ms(mount, fc);
        open(mount, [&] {
            return std::make_unique<mounts::Lx200Driver>(fakeLink(fakeLx200(sim, mounts::Lx200Dialect::MeadeClassic), std::make_shared<LinkState>()),
                                                         mounts::Lx200Dialect::MeadeClassic);
        });
        CHECK(waitFor([&] { return labelWith(&ms, "RA ") != nullptr && mount.slewRates().size() == 4; }, 3000));
        core(ms);
        for (const char* b : {"Park", "Unpark", "Start tracking"}) CHECK_FALSE(shown(button(&ms, b), &ms));
        CHECK(trackRates(ms).isEmpty());
        mount.close();
    }

    SECTION("a Meade Autostar: parks but can't unpark, tracks sidereal or lunar") {
        auto sim = std::make_shared<mounts::SimMount>();
        devices::Mount mount(fc.indi());
        MountSection ms(mount, fc);
        open(mount, [&] {
            return std::make_unique<mounts::Lx200Driver>(fakeLink(fakeLx200(sim, mounts::Lx200Dialect::Meade), std::make_shared<LinkState>()),
                                                         mounts::Lx200Dialect::Meade);
        });
        CHECK(waitFor([&] { return shown(button(&ms, "Park"), &ms); }, 3000));
        core(ms);
        CHECK_FALSE(shown(button(&ms, "Unpark"), &ms));
        CHECK(trackRates(ms) == QStringList{"Sidereal", "Lunar"});
        mount.close();
    }

    SECTION("an OnStep: all of it") {
        auto sim = std::make_shared<mounts::SimMount>();
        sim->slewRate = 30;   // (parking in a moment)
        FakeOnStep fake(sim);
        devices::Mount mount(fc.indi());
        MountSection ms(mount, fc);
        open(mount, [&] {
            return std::make_unique<mounts::OnStepDriver>(std::vector<mounts::TransportFactory>{fakeLink(fake.device(), std::make_shared<LinkState>())});
        });
        CHECK(waitFor([&] { return shown(button(&ms, "Park"), &ms); }, 3000));
        core(ms);
        CHECK(trackRates(ms) == QStringList{"Sidereal", "Lunar", "Solar", "King", "The body's own motion"});   // (the last: a mount with rate offsets)
        // a tracking rate picked here, and what the mount then says
        QComboBox* rate = nullptr;
        for (auto* c : ms.findChildren<QComboBox*>())
            if (c->accessibleName() == "Tracking rate") rate = c;
        REQUIRE(rate);
        emit rate->activated(1);
        CHECK(waitFor([&] { return sim->state().rate == mounts::TrackRate::Lunar; }, 3000));
        CHECK(waitFor([&] { return mount.trackRate() == mounts::TrackRate::Lunar && rate->currentText() == "Lunar"; }, 3000));
        // Park asks first; parked, Unpark takes its place and the pad waits
        m.answer(QMessageBox::No);
        button(&ms, "Park")->click();
        REQUIRE(m.done());
        CHECK(m.lastSeen().contains("Park the mount?"));
        waitFor([] { return false; }, 300);
        CHECK_FALSE(sim->state().parked);
        m.answer(QMessageBox::Yes);
        button(&ms, "Park")->click();
        REQUIRE(m.done());
        CHECK(waitFor([&] { return shown(button(&ms, "Unpark"), &ms); }, 10000));
        CHECK_FALSE(shown(button(&ms, "Park"), &ms));
        CHECK_FALSE(button(&ms, "N")->isEnabled());
        button(&ms, "Unpark")->click();
        CHECK(waitFor([&] { return shown(button(&ms, "Park"), &ms) && button(&ms, "N")->isEnabled(); }, 5000));
        mount.close();
    }
}

TEST_CASE("panels: the settings panes' round trip", "[app][panels]") {
    Settings s;
    s.indiServer = "mount.lan:7624";
    s.focuserAutoConnect = false;
    s.backlash = 250;
    s.approachOutward = false;
    s.focalRatio = 10;
    s.micronsPerStep = 1.25;
    s.focalLengthMm = 2800;
    s.latitude = -33.9;
    s.longitude = 151.2;
    s.mountSpec = "lx200:/dev/ttyUSB7";
    s.mountAutoConnect = true;
    FocusController fc;
    devices::Mount mount(fc.indi());
    FocuserPane focuserPane(fc);
    MountPane mountPane(mount, fc);
    OptionsPane optionsPane;
    QSignalSpy e1(&focuserPane, &FocuserPane::edited), e2(&mountPane, &MountPane::edited), e3(&optionsPane, &OptionsPane::edited);
    focuserPane.setFrom(s);
    mountPane.setFrom(s);
    optionsPane.setFrom(s);
    CHECK(e1.count() + e2.count() + e3.count() == 0);   // showing what is in force isn't a change
    Settings back;   // each pane writes its own fields, and between them all of them
    focuserPane.writeTo(back);
    mountPane.writeTo(back);
    optionsPane.writeTo(back);
    CHECK(back == s);
    CHECK(back.mountSpec == "lx200:/dev/ttyUSB7");
    CHECK(back.mountAutoConnect);
    CHECK(back.indiServer == s.indiServer);
    CHECK(back.focuserAutoConnect == s.focuserAutoConnect);
    CHECK(back.backlash == 250);
    CHECK_FALSE(back.approachOutward);
    CHECK(back.focalRatio == 10);
    CHECK(back.micronsPerStep == 1.25);
    CHECK(back.focalLengthMm == 2800);
    CHECK(back.latitude == -33.9);
    CHECK(back.longitude == 151.2);
    OptionsPane unset;
    unset.setFrom(Settings{});
    Settings none = s;
    unset.writeTo(none);
    CHECK_FALSE(none.latitude);
    CHECK_FALSE(none.longitude);
    CHECK(none.focalRatio == 0);
    // a field changed says so, once it's finished; a name being typed doesn't
    named<QSpinBox>(&focuserPane, "Backlash")->setValue(300);
    CHECK(e1.count() == 1);
    named<QLineEdit>(&focuserPane, "INDI server")->setText("mount.la");
    CHECK(e1.count() == 1);
    type(named<QLineEdit>(&focuserPane, "INDI server"), " scope.lan:7624 ");
    CHECK(e1.count() == 2);
    focuserPane.writeTo(back);
    CHECK(back.indiServer == "scope.lan:7624");
    CHECK(back.backlash == 300);
    // the mount's spec is two boxes and a speed: the port that was chosen is there also while it isn't found
    CHECK(named<QComboBox>(&mountPane, "Mount driver")->currentData().toString() == "lx200");
    CHECK(named<QComboBox>(&mountPane, "Mount port")->currentData().toString() == "/dev/ttyUSB7");
    CHECK(named<QComboBox>(&mountPane, "Mount port")->currentText() == "/dev/ttyUSB7  (not found now)");
    CHECK(named<QComboBox>(&mountPane, "Mount speed")->currentText() == "Usual speed");
    CHECK(e2.count() == 0);
    REQUIRE(pick(named<QComboBox>(&mountPane, "Mount speed"), "19200 baud"));
    CHECK(e2.count() == 1);
    mountPane.writeTo(back);
    CHECK(back.mountSpec == "lx200:/dev/ttyUSB7@19200");
    Settings fast = s;   // (a speed that isn't one of the usual ones is kept)
    fast.mountSpec = "onstep:/dev/ttyUSB7@460800";
    mountPane.setFrom(fast);
    CHECK(named<QComboBox>(&mountPane, "Mount speed")->currentText() == "460800 baud");
    mountPane.writeTo(back);
    CHECK(back.mountSpec == "onstep:/dev/ttyUSB7@460800");
    REQUIRE(pick(named<QComboBox>(&mountPane, "Mount driver"), "Simulated mount"));
    CHECK(e2.count() == 2);
    mountPane.writeTo(back);
    CHECK(back.mountSpec == "sim");
    // a spec that is none of SlopCap's own is INDI's, and is kept as it was written
    Settings other = s;
    other.mountSpec = "indi";
    mountPane.setFrom(other);
    mountPane.writeTo(back);
    CHECK(back.mountSpec == "indi");
    other.mountSpec = "";
    mountPane.setFrom(other);
    mountPane.writeTo(back);
    CHECK(back.mountSpec.isEmpty());
    CHECK(named<QComboBox>(&mountPane, "Mount driver")->count() == 11);   // (ten kinds and a rule)
    CHECK(e2.count() == 2);
    named<QDoubleSpinBox>(&optionsPane, "Focal length")->setValue(3000);
    CHECK(e3.count() == 1);
    // a value kept more exactly than its box shows isn't changed by another field's change
    Settings exact = s;
    exact.latitude = -33.912345678;
    optionsPane.setFrom(exact);
    Settings again = exact;
    optionsPane.writeTo(again);
    CHECK(again == exact);
    // one coordinate isn't a site yet, and stays in its box while the other is given
    unset.setFrom(Settings{});
    named<QDoubleSpinBox>(&unset, "Latitude")->setValue(40);
    unset.writeTo(none);
    CHECK_FALSE(none.latitude);
    unset.setFrom(none);
    CHECK(named<QDoubleSpinBox>(&unset, "Latitude")->value() == 40);
    named<QDoubleSpinBox>(&unset, "Longitude")->setValue(-3.5);
    unset.writeTo(none);
    CHECK(none.latitude == 40);
    CHECK(none.longitude == -3.5);
}

TEST_CASE("panels: the temperature graph: nothing, one value, a series, a jump, more than an hour, a cooler", "[app][panels]") {
    /// How many pixels of a picture are exactly this colour (a line's last point is a dot of its colour).
    auto pixels = [](const QImage& image, const QColor& colour) {
        int n = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (image.pixelColor(x, y) == colour) ++n;
        return n;
    };
    const QColor cooler(0x6a, 0xa8, 0xff);
    TemperatureGraph g;
    g.resize(300, 190);

    // nothing: it says so, and draws no line
    CHECK(g.samples().empty());
    CHECK(g.readout() == "No temperature reported");
    CHECK(g.minutesShown() == 5);
    QImage empty = g.grab().toImage();
    REQUIRE_FALSE(empty.isNull());
    CHECK(pixels(empty, theme::kAccent) == 0);
    g.setEmptyText("No focuser connected");
    CHECK(g.readout() == "No focuser connected");
    CHECK(g.grab().toImage() != empty);   // (the words are in the picture)
    g.setEmptyText("No temperature reported");

    // one value: a dot, and the number in the corner
    g.add(21.5);
    REQUIRE(g.samples().size() == 1);
    CHECK(g.readout() == "21.5 °C");
    CHECK(g.minutesShown() == 5);
    const QImage one = g.grab().toImage();
    CHECK(pixels(one, theme::kAccent) > 0);
    CHECK(pixels(one, cooler) == 0);   // no second series, no second axis

    // a rising series over the twenty minutes before: kept in order of time, the axis reaching back for it
    const double now = g.now();
    for (int i = 0; i < 40; ++i) g.add(10 + i * 0.1, std::nullopt, now - 1200 + i * 30);
    REQUIRE(g.samples().size() == 41);
    for (std::size_t i = 1; i < g.samples().size(); ++i) CHECK(g.samples()[i - 1].at <= g.samples()[i].at);
    CHECK(g.samples().front().value == 10);
    CHECK(g.samples().back().value == 21.5);
    CHECK(g.readout() == "21.5 °C");   // the newest, not the last one added
    CHECK(g.minutesShown() == 30);
    const QImage series = g.grab().toImage();
    CHECK(series != one);
    CHECK(pixels(series, theme::kAccent) > 0);

    // a jump (the cooler switched on): the axis takes it in, and the corner says it
    g.add(-15.5);
    CHECK(g.readout() == "-15.5 °C");
    CHECK(g.grab().toImage() != series);

    // a second series, in percent on its own axis
    g.add(-15.5, 40.0);
    CHECK(g.readout() == "-15.5 °C · cooler 40 %");
    CHECK(g.samples().back().second == 40.0);
    CHECK_FALSE(g.samples().front().second);
    const QImage both = g.grab().toImage();
    CHECK(pixels(both, cooler) > 0);
    CHECK(pixels(both, theme::kAccent) > 0);
    g.add(-15.5, 250.0);   // (a power it can't be: drawn at the top, not above it)
    CHECK_FALSE(g.grab().toImage().isNull());

    // more than the hour it keeps: the oldest go
    g.clear();
    CHECK(g.samples().empty());
    const double t = g.now();
    for (int i = 0; i < 1080; ++i) g.add(i * 0.01, std::nullopt, t - 5400 + i * 5);   // an hour and a half, one every 5 s
    CHECK(g.samples().size() <= 722);
    CHECK(g.samples().size() >= 718);
    CHECK(g.samples().front().at >= t - TemperatureGraph::kKeepSeconds - 1);
    CHECK(g.samples().back().value == 1079 * 0.01);
    CHECK(g.minutesShown() == 60);
    CHECK_FALSE(g.grab().toImage().isNull());
    // ... and it never holds more than its bound, however often it is given one
    for (int i = 0; i < 3000; ++i) g.add(5, std::nullopt, t - 3000 + i);
    CHECK(g.samples().size() <= TemperatureGraph::kMaxSamples);
    CHECK(g.samples().back().at >= t - 1);

    // small, and wide: it paints at any size
    g.resize(220, 130);
    CHECK_FALSE(g.grab().toImage().isNull());
    g.resize(620, 320);
    CHECK_FALSE(g.grab().toImage().isNull());
    if (const QString out = qEnvironmentVariable("SLOPCAP_TEST_PICTURES"); !out.isEmpty()) {   // (a picture for the docs or a look)
        TemperatureGraph shown;
        shown.resize(300, 190);
        const double s = shown.now();
        for (int i = 0; i <= 360; ++i) shown.add(21.5 - 36.5 * (1 - std::exp(-i / 60.0)), std::min(100.0, 100 * std::exp(-i / 150.0) + 35), s - 1800 + i * 5);
        shown.grab().save(out + "/temperature-graph.png");
    }
    g.clear();
    CHECK(g.readout() == "No temperature reported");
    CHECK(pixels(g.grab().toImage(), theme::kAccent) == 0);
}

TEST_CASE("panels: the theme's building blocks and the session log", "[app][panels]") {
    QWidget w;
    auto* flow = new theme::FlowLayout(&w);
    for (int i = 0; i < 12; ++i) flow->addWidget(theme::button(QString("chip %1").arg(i)));
    CHECK(flow->count() == 12);
    CHECK(flow->heightForWidth(120) > flow->heightForWidth(2000));
    CHECK(flow->minimumSize().width() > 0);
    w.resize(300, 200);
    w.show();
    pump(50);
    delete flow->takeAt(0);
    CHECK_FALSE(flow->takeAt(99));
    QLabel* text = nullptr;
    QLabel* dot = nullptr;
    auto* pill = theme::pill(text, dot);
    theme::setDot(dot, theme::kGood);
    text->setText("Connected");
    QButtonGroup* group = nullptr;
    auto* seg = theme::segmented({"One", "Two", "Three"}, group);
    CHECK(group->buttons().size() == 3);
    QLabel* value = nullptr;
    auto* stat = theme::stat("Caption", value);
    for (QWidget* x : {pill, seg, stat, static_cast<QWidget*>(theme::card()), static_cast<QWidget*>(theme::section("Heading"))}) {
        x->grab();
        delete x;
    }
    theme::monoFont(13);
    w.hide();

    // the session log: this run's file, and no more than 100 kept
    const QString path = sessionlog::path();
    REQUIRE_FALSE(path.isEmpty());
    qInfo() << "panels: a line for the log";
    qWarning() << "panels: a warning for the log";
    qCritical() << "panels: an error for the log";
    qDebug() << "panels: a debug line";
    QFile f(path);
    REQUIRE(f.open(QIODevice::ReadOnly));
    const QString log = QString::fromUtf8(f.readAll());
    CHECK(log.contains(" I panels: a line for the log"));
    CHECK(log.contains(" W panels: a warning"));
    CHECK(log.contains(" E panels: an error"));
    CHECK(QDir(QFileInfo(path).path()).entryList({"slopcap-*.log"}).size() <= 100);
}

TEST_CASE("tips: each screen's words in a window of their own, at start until told not to", "[app][panels]") {
    clearSettings();
    // the screens: a button where the paragraphs and the steps were
    preview::PreviewWidget pv;
    CollimationPanel collim(&pv);
    AdcPanel adc(&pv);
    int asked = 0;
    QObject::connect(&adc, &AdcPanel::howRequested, &adc, [&asked] { ++asked; });
    REQUIRE(button(adc.left(), "How this works"));
    button(adc.left(), "How this works")->click();
    CHECK(asked == 1);
    CHECK_FALSE(labelWith(adc.left(), "Low in the sky"));
    CHECK_FALSE(labelWith(adc.left(), "level with the horizon"));
    CHECK(button(collim.left(), "How this works"));
    CHECK_FALSE(labelWith(collim.left(), "Put a bright star"));

    // the window: every screen's words, and the box that stops it opening at start
    CHECK(TipsWindow::shownAtStart());
    {
        TipsWindow tips;
        CHECK(TipsWindow::tips().size() == 3);
        CHECK(labelWith(&tips, "Low in the sky"));
        CHECK(labelWith(&tips, "level with the horizon"));
        CHECK(labelWith(&tips, "Put a bright star"));
        CHECK(labelWith(&tips, "toward the arrow"));
        CHECK(labelWith(&tips, "Two cameras on two telescopes"));
        tips.showFor("adc");
        pump(50);
        CHECK(tips.isVisible());
        CHECK_FALSE(tips.isModal());
        REQUIRE(checkBox(&tips, "Don't show again"));
        CHECK_FALSE(tips.dontShowAgain()->isChecked());
        tips.dontShowAgain()->setChecked(true);
        CHECK_FALSE(TipsWindow::shownAtStart());
        button(&tips, "Close")->click();
        CHECK_FALSE(tips.isVisible());
        tips.showFor("no such screen");   // from the top
        pump(50);
        CHECK(tips.isVisible());
    }

    // in the program: not at start any more, still from a screen's button, and at start again once unticked
    MainWindow w;
    MainWindowProbe p(w);
    w.show();
    w.showTipsAtStart();
    CHECK(p.tips == nullptr);
    w.showTab("binocular");
    CHECK_FALSE(labelWith(p.bino->left(), "Two cameras on two telescopes"));
    REQUIRE(button(p.bino->left(), "How this works"));
    button(p.bino->left(), "How this works")->click();
    REQUIRE(p.tips);
    pump(50);
    CHECK(p.tips->isVisible());
    CHECK(p.tips->dontShowAgain()->isChecked());
    p.tips->dontShowAgain()->setChecked(false);
    p.tips->close();
    CHECK_FALSE(p.tips->isVisible());
    button(p.collim->left(), "How this works")->click();
    button(p.adc->left(), "How this works")->click();
    pump(50);
    CHECK(p.tips->isVisible());
    p.tips->close();
    w.showTab("capture");
    w.showTipsAtStart();
    pump(50);
    CHECK(p.tips->isVisible());
    p.tips->close();
    clearSettings();
}
