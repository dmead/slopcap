// The planning and guiding pages as the window wires them (their own tests are test_app_tonight.cpp,
// test_app_sky.cpp and test_app_guiding.cpp): the Tonight rows' lines about Jupiter's moons, the Red Spot and the
// Moon's terminator; the Sky page fed the site, the mount and the target, and its Go to and Sync on a star sent to
// the mount; the Guiding entry's dot following PHD2.
#include "analysis/ephemeris.hpp"
#include "app/device_panes.hpp"
#include "app/guiding_pane.hpp"
#include "app/sky_page.hpp"
#include "app/sky_view.hpp"
#include "app/tonight_page.hpp"
#include "app_harness.hpp"
#include "devices/mount.hpp"
#include "fakes/fake_phd2.hpp"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QTest>
#include <QTimeZone>

#include <catch2/catch_test_macros.hpp>

#include <chrono>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;

TEST_CASE("planning: Tonight's rows tell of Jupiter's moons and Red Spot, and the Moon's terminator", "[app][planning]") {
    clearSettings();
    auto& m = Modals::get();
    m.clear();
    MainWindow w;
    MainWindowProbe p(w);
    w.resize(1500, 950);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    REQUIRE(p.optionsPane->takeSite("51.4779, -0.0015"));
    // 2026-12-05 22:00 UTC: Jupiter is up from the evening until dawn, the Moon past last quarter
    p.tonightPage->setTimeZone(QTimeZone::UTC);
    p.tonightPage->setNow(2461380.416667);
    w.showPane("tonight");
    const QString jupiter = p.tonightPage->notes("Jupiter");
    CHECK(jupiter.contains("While it is up: "));
    CHECK(jupiter.contains("the Red Spot crosses the middle"));
    CHECK(jupiter.contains("(The Red Spot taken at "));
    CHECK(jupiter.contains("check a current value"));
    const QString moon = p.tonightPage->notes("Moon");
    CHECK(moon.contains(" terminator: "));
    CHECK(moon.contains("evening terminator"));   // (waning: the Sun sets on what it shows)
    // nothing of the sort for the others
    CHECK_FALSE(p.tonightPage->notes("Saturn").contains("While it is up"));
    CHECK_FALSE(p.tonightPage->notes("Saturn").contains("terminator"));
    CHECK(m.takeUnexpected().isEmpty());
    clearSettings();
}

TEST_CASE("planning: the Sky page fed by the window, Go to and Sync on a star; the Guiding entry's dot", "[app][planning]") {
    clearSettings();
    auto& m = Modals::get();
    m.clear();
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);   // (a Sync asks first: here it is said yes to)
    w.resize(1500, 950);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    auto* sky = p.skyPage;
    REQUIRE(sky);

    // in the rail under Plan; without a site it says so, and its button goes to Options
    w.showPane("sky");
    CHECK(sky->isVisible());
    CHECK(sky->view()->hoverText().isEmpty());
    button(sky, "Set the site")->click();
    CHECK(p.rail->open() == "options");

    // a site, a mount, a target: the page has them
    REQUIRE(p.optionsPane->takeSite("51.4779, -0.0015"));
    w.openMount("sim");
    REQUIRE(waitFor([&] { return p.mount->ready(); }, 5000));
    p.target->setCurrentText("Saturn");
    w.showPane("sky");
    REQUIRE(sky->view()->positionOf("Saturn"));
    // a star high up now: whichever of these is highest above Greenwich as the test runs
    const double jd = analysis::julianDate(std::chrono::system_clock::now());
    QString star;
    double best = -90;
    for (const char* name : {"Vega", "Capella", "Deneb", "Arcturus", "Dubhe", "Alkaid", "Mirfak"}) {
        sky->view()->pick(name);
        const auto o = sky->view()->picked();
        if (!o) continue;
        const double alt = analysis::altitudeDeg(o->ra, o->dec, jd, 51.4779, -0.0015);
        if (alt > best) best = alt, star = name;
    }
    REQUIRE(best > 20);   // (one of them is always well up at 51° north)
    sky->view()->pick(star);
    REQUIRE(sky->view()->picked());
    const double ra = sky->view()->picked()->ra, dec = sky->view()->picked()->dec;
    auto* go = button(sky, "Go to");
    REQUIRE(go);
    REQUIRE(waitFor([&] { return go->isEnabled(); }, 2000));
    go->click();
    CHECK(waitFor([&] { return p.fMessage->text() == "The mount is at " + star; }, 30000));
    CHECK(analysis::separationDeg(p.mount->ra(), p.mount->dec(), ra, dec) < 0.05);
    // the chart's reticle follows the mount (it is on the star now)
    const auto reticle = sky->view()->positionOf(star);
    REQUIRE(reticle);
    // Sync on the star: the mount is told it points there (the simulated mount takes it as it is)
    button(sky, "Sync")->click();
    CHECK(waitFor([&] { return p.fMessage->text() == "The mount was told that it points at " + star; }, 5000));
    // Set as target is for the Sun, the Moon and the planets
    sky->view()->pick("Jupiter");
    auto* target = button(sky, "Set as target");
    REQUIRE(target);
    REQUIRE(target->isEnabled());
    target->click();
    CHECK(p.target->currentText() == "Jupiter");

    // the Guiding entry's dot: green while PHD2 is connected
    FakePhd2 phd2;
    REQUIRE(phd2.listening());
    CHECK_FALSE(p.rail->connected("guiding"));
    p.guidingPane->connectTo(QString("127.0.0.1:%1").arg(phd2.port()));
    REQUIRE(waitFor([&] { return p.guidingPane->connected(); }, 5000));
    CHECK(waitFor([&] { return p.rail->connected("guiding"); }, 2000));
    phd2.shutDown();
    CHECK(waitFor([&] { return !p.rail->connected("guiding"); }, 5000));
    CHECK(waitFor([&] { return p.fMessage->text().contains("PHD2"); }, 3000));
    p.guidingPane->disconnectNow();
    p.mount->close();
    CHECK(m.takeUnexpected().isEmpty());
    clearSettings();
}
