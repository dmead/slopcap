// The rail's Tonight page (app/tonight_page.hpp) in the window: what it says without a site, the night's tiles and
// rows for a site and a moment, another night, a body made the target, the mount sent to one, and that it does no
// work while it isn't showing.
#include "analysis/ephemeris.hpp"
#include "app/device_panes.hpp"
#include "app/tonight_page.hpp"
#include "app_harness.hpp"
#include "devices/mount.hpp"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QTest>
#include <QTimeZone>
#include <QTimer>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;
using Catch::Approx;

TEST_CASE("tonight: the night ahead from the site: tiles, a row per body, another night, target and go-to", "[app][tonight]") {
    clearSettings();
    auto& m = Modals::get();
    m.clear();
    MainWindow w;
    MainWindowProbe p(w);
    w.resize(1500, 950);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    auto* page = p.tonightPage;
    REQUIRE(page);
    auto* timer = page->findChild<QTimer*>();
    REQUIRE(timer);
    CHECK_FALSE(timer->isActive());   // not showing: not working

    // in the rail, first; without a site it says where to set one, and the button goes there
    p.rail->entry("tonight")->click();
    CHECK(p.rail->open() == "tonight");
    CHECK(page->isVisible());
    CHECK(timer->isActive());
    CHECK(page->headline() == "Tonight");
    CHECK(labelWith(page, "SlopCap doesn't know where you observe from")->isVisible());
    CHECK_FALSE(page->plan());
    CHECK(page->bodies().isEmpty());
    CHECK_FALSE(named<QLabel>(page, "Sunset")->isVisible());
    CHECK_FALSE(button(page, "Tonight")->isVisible());
    button(page, "Set the site")->click();
    CHECK(p.rail->open() == "options");
    CHECK_FALSE(timer->isActive());

    // a site, a moment (2026-12-05 22:00 UTC) and a zone: Greenwich in winter, where the clock reads UTC
    const double jd = 2461380.416667;
    REQUIRE(p.optionsPane->takeSite("51.4779, -0.0015"));
    page->setTimeZone(QTimeZone::UTC);
    page->setNow(jd);
    w.showPane("tonight");
    REQUIRE(page->plan());
    CHECK(page->headline() == "Tonight · Sat 5 Dec");
    CHECK(named<QLabel>(page, "Tonight site")->text() == QString::fromUtf8("51.4779° N, 0.0015° W · times are UTC"));
    CHECK_FALSE(labelWith(page, "SlopCap doesn't know where you observe from")->isVisible());
    const auto& plan = *page->plan();
    // the tiles are the plan's times, on the clock
    CHECK(page->tile("Sunset") == page->timeText(*plan.night.sunset));
    CHECK(page->tile("Sunset").startsWith("15:5"));
    CHECK(page->tile("Sunrise") == page->timeText(*plan.night.sunrise));
    CHECK(page->tile("Sunrise").startsWith("07:"));   // (a quarter to eight, the morning after)
    CHECK(page->tile("Dark") == page->timeText(*plan.night.astronomicalDusk) + " – " + page->timeText(*plan.night.astronomicalDawn));
    CHECK(page->tile("Moon").endsWith("waning"));
    CHECK(page->tile("Now") == "dark");
    CHECK(named<QLabel>(page, "Sunset")->isVisible());

    // a row per body in the plan's order, each with its facts and what is under its curve
    QStringList expected;
    for (const auto& b : plan.bodies) expected << analysis::bodyName(b.body);
    CHECK(page->bodies() == expected);
    CHECK(expected.size() == 8);
    for (const auto& b : plan.bodies) {
        const QString name = analysis::bodyName(b.body);
        CAPTURE(name.toStdString());
        auto* facts = named<QLabel>(page, name + " facts");
        REQUIRE(facts);
        CHECK(facts->isVisible());
        CHECK(page->facts(name) == facts->text());
        if (!b.up) {
            CHECK(facts->text() == "below the horizon all night");
            CHECK(page->notes(name).isEmpty());
            continue;
        }
        CHECK(facts->text().contains("highest"));
        CHECK(facts->text().contains(QString("%1°").arg(std::lround(b.highestDeg))));
        if (b.transits) CHECK(facts->text().contains("highest " + page->timeText(b.highestJd)));
        if (b.bestFrom) CHECK(page->notes(name).startsWith("Best "));
        else CHECK(page->notes(name).startsWith("Stays under 10°"));
        if (b.rise) CHECK(page->notes(name).contains("Rises " + page->timeText(*b.rise)));
        if (b.set) CHECK(page->notes(name).contains("Sets " + page->timeText(*b.set)));
        CHECK_FALSE(page->notes(name).contains("Keep a recording"));   // (no optics yet)
    }
    CHECK(page->facts("Jupiter").contains("″"));
    CHECK(page->facts("Jupiter").contains("mag −2."));
    CHECK(page->facts("Saturn").contains("rings "));
    CHECK(page->facts("Moon").contains("′ across"));
    CHECK(page->facts("Moon").contains("% lit"));
    CHECK(page->notes("Moon").contains("Colongitude "));
    CHECK(page->notes("Jupiter").contains(" to "));
    // with the optics it says how long a recording may be, and the hint that asked for them goes
    CHECK(labelWith(page, "For how long a recording may be")->isVisible());
    named<QDoubleSpinBox>(p.optionsPane, "Focal length")->setValue(2800);
    named<QDoubleSpinBox>(p.optionsPane, "Focal ratio")->setValue(10);
    CHECK(p.settings.focalLengthMm == 2800);
    CHECK(page->notes("Jupiter").contains("Keep a recording under "));
    CHECK(page->notes("Saturn").contains("Keep a recording under "));
    CHECK_FALSE(page->notes("Moon").contains("Keep a recording"));
    CHECK_FALSE(labelWith(page, "For how long a recording may be")->isVisible());

    // another night: the one after, and back
    CHECK_FALSE(button(page, "Tonight")->isEnabled());
    CHECK_FALSE(button(page, "← Night before")->isEnabled());
    const double from = plan.from;
    button(page, "Night after →")->click();
    CHECK(page->nightOffset() == 1);
    CHECK(page->headline() == "The night of Sun 6 Dec");
    CHECK(page->plan()->from == Approx(from + 1.0).margin(0.01));
    CHECK(button(page, "Tonight")->isEnabled());
    button(page, "Night after →")->click();
    CHECK(page->headline() == "The night of Mon 7 Dec");
    button(page, "← Night before")->click();
    CHECK(page->headline() == "The night of Sun 6 Dec");
    button(page, "Tonight")->click();
    CHECK(page->nightOffset() == 0);
    CHECK(page->headline() == "Tonight · Sat 5 Dec");
    CHECK(page->plan()->from == Approx(from).margin(1e-6));

    // Target makes the body the window's target
    p.target->setCurrentText("Auto");
    named<QPushButton>(page, "Target Saturn")->click();
    CHECK(p.target->currentText() == "Saturn");
    CHECK(p.fMessage->text() == "The target is Saturn");

    // Go to wants a mount
    for (const auto& name : expected) CHECK_FALSE(named<QPushButton>(page, "Go to " + name)->isEnabled());
    CHECK(named<QPushButton>(page, "Go to Jupiter")->toolTip().contains("Connect the mount first"));
    // ... and the body above the horizon now: by the real clock, as the mount's go-to goes by it
    page->setNow(std::nullopt);
    w.openMount("sim");
    REQUIRE(waitFor([&] { return p.mount->ready(); }, 5000));
    // (the page hears of it by a queued signal: under load a moment later)
    REQUIRE(waitFor([&] { return !named<QPushButton>(page, "Go to " + page->bodies().front())->toolTip().startsWith("Connect the mount first"); }, 5000));
    const double real = analysis::julianDate(std::chrono::system_clock::now());
    QString up;
    for (const auto& name : page->bodies()) {
        const auto body = analysis::bodyFromName(name.toStdString());
        const bool above = analysis::bodyState(*body, real, analysis::Site{51.4779, -0.0015}).sky->altitudeDeg > 1;
        const bool below = analysis::bodyState(*body, real, analysis::Site{51.4779, -0.0015}).sky->altitudeDeg < -1;
        auto* go = named<QPushButton>(page, "Go to " + name);
        if (above) {
            CHECK(waitFor([&] { return go->isEnabled(); }, 2000));
            if (up.isEmpty()) up = name;
        }
        if (below) {
            CAPTURE(name.toStdString(), go->toolTip().toStdString());
            CHECK_FALSE(go->isEnabled());
            CHECK(go->toolTip().contains("below the horizon now"));
        }
    }
    if (!up.isEmpty()) {
        named<QPushButton>(page, "Go to " + up)->click();
        const auto body = *analysis::bodyFromName(up.toStdString());
        CHECK(waitFor([&] { return p.fMessage->text() == "The mount is at " + up; }, 30000));
        const auto there = analysis::bodyState(body, analysis::julianDate(std::chrono::system_clock::now()), analysis::Site{51.4779, -0.0015});
        CHECK(analysis::separationDeg(p.mount->ra(), p.mount->dec(), there.ra, there.dec) < 0.1);
    } else {
        WARN("neither the Moon nor a planet is above Greenwich's horizon as this runs: the go-to wasn't pressed");
    }

    // closed: its timer rests; the site gone: it says so again when opened
    w.showPane("");
    CHECK_FALSE(timer->isActive());
    named<QDoubleSpinBox>(p.optionsPane, "Latitude")->setValue(-91);
    CHECK_FALSE(p.settings.latitude);
    w.showPane("tonight");
    CHECK(page->headline() == "Tonight");
    CHECK(page->bodies().isEmpty());
    CHECK_FALSE(named<QLabel>(page, "Jupiter facts")->isVisible());
    CHECK(m.takeUnexpected().isEmpty());
    p.mount->close();
    clearSettings();
}
