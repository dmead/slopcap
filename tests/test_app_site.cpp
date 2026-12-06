// The observing site in Options (app/site.hpp, app/device_panes.hpp): coordinates read out of what a map gives or a
// person writes, the sites saved under a name to switch between, the map opened in the browser, and what was copied
// there offered when the user is back.
#include "app/device_panes.hpp"
#include "app/site.hpp"
#include "app_harness.hpp"

#include <QClipboard>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGuiApplication>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QTest>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;
using Catch::Approx;

namespace {

struct Case {
    const char* text;
    double latitude, longitude;
};

}  // namespace

TEST_CASE("site: coordinates out of what a map gives and what people write", "[app][site]") {
    // what is taken, and as what
    const Case good[] = {
        // decimal degrees, as a right-click in Google Maps copies them
        {"40.71280, -74.00600", 40.7128, -74.006},
        {"  40.7128 -74.0060  ", 40.7128, -74.006},
        {"(40.7128, -74.0060)", 40.7128, -74.006},
        {"-33.8688; 151.2093", -33.8688, 151.2093},
        {"51.4779,-0.0015", 51.4779, -0.0015},
        {"40.7128° N, 74.0060° W", 40.7128, -74.006},
        {"N40.7128 W74.0060", 40.7128, -74.006},
        {"33.8688 S 151.2093 E", -33.8688, 151.2093},
        {"74.0060W 40.7128N", 40.7128, -74.006},               // letters say which is which: longitude first
        {"lat 40.7128 lon -74.0060", 40.7128, -74.006},
        {"Latitude: 40.7128, Longitude: -74.0060", 40.7128, -74.006},
        {"lng=-74.0060 lat=40.7128", 40.7128, -74.006},
        {"40.7128 north, 74.0060 west", 40.7128, -74.006},
        {"\u221233.8688, 151.2093", -33.8688, 151.2093},        // a typeset minus
        // degrees and minutes, and seconds
        {"40\u00b042.767'N 74\u00b00.360'W", 40.71278333, -74.006},
        {"40 42.767 N, 74 0.36 W", 40.71278333, -74.006},
        {"40\u00b042'46.1\"N 74\u00b000'21.6\"W", 40.71280556, -74.006},
        {"40 42 46.1 N 74 0 21.6 W", 40.71280556, -74.006},
        {"40\u00b0 42\u2032 46.1\u2033 N, 74\u00b0 0\u2032 21.6\u2033 W", 40.71280556, -74.006},
        {"S 33 52 7.7 E 151 12 33.5", -33.86880556, 151.20930556},
        {"-33 52 7.7, 151 12 33.5", -33.86880556, 151.20930556},
        {"0 30 S 0 30 W", -0.5, -0.5},
        // a map page's address
        {"https://www.google.com/maps/@40.7128,-74.006,15z", 40.7128, -74.006},
        {"https://www.google.com/maps/@-33.8688,151.2093,14.5z?entry=ttu", -33.8688, 151.2093},
        // (the pin, not the view it is seen from)
        {"https://www.google.com/maps/place/Some+Place/@40.70,-74.01,17z/data=!3m1!4b1!4m6!3m5!1s0x0:0x0!8m2!3d40.7127753!4d-74.0059728!16zL20v",
         40.7127753, -74.0059728},
        {"https://www.google.com/maps?q=40.7128,-74.0060", 40.7128, -74.006},
        {"https://maps.google.com/?ll=40.7128,-74.0060&z=12", 40.7128, -74.006},
        {"https://www.google.com/maps/search/?api=1&query=47.59515%2C-122.33164", 47.59515, -122.33164},
        {"https://www.google.com/maps/place/40.7128,-74.0060", 40.7128, -74.006},
        {"https://www.openstreetmap.org/#map=15/40.7128/-74.0060", 40.7128, -74.006},
        {"https://www.openstreetmap.org/?mlat=40.7128&mlon=-74.0060#map=12/40.7/-74.0", 40.7128, -74.006},
        {"https://www.bing.com/maps?cp=40.7128~-74.006&lvl=12", 40.7128, -74.006},
        {"https://maps.apple.com/?ll=40.7128,-74.0060", 40.7128, -74.006},
        {"geo:40.7128,-74.0060", 40.7128, -74.006},
        {"www.google.com/maps/@51.4779,-0.0015,17z", 51.4779, -0.0015},
    };
    for (const auto& c : good) {
        CAPTURE(c.text);
        QString why;
        const auto got = coordinatesIn(QString::fromUtf8(c.text), &why);
        REQUIRE(got);
        CHECK(got->latitude == Approx(c.latitude).margin(2e-6));
        CHECK(got->longitude == Approx(c.longitude).margin(2e-6));
        CHECK(why.isEmpty());
    }

    // what is not: prose, other numbers, what is out of range or contradicts itself
    const char* bad[] = {
        "",
        "   ",
        "hello",
        "42",
        "1, 2, 3",
        "Gain=120 Exposure=5",
        "see you at 10, 20 tomorrow",
        "2026-12-05 14:15",
        "192.168.1.20",
        "91.0, 10.0",
        "45.0, 181.0",
        "40.7128 N 74.0060 N",          // two latitudes
        "-40.7128 S, 74.0060 W",        // a sign and a letter
        "40 61 0 N 74 0 0 W",           // sixty-one minutes
        "40.5 30 N 74 0 W",             // a fraction before the last part
        "lat 40.7128",                  // half a place
        "https://example.com/page?id=40.7128",
        "https://www.google.com/maps",
        "C:\\Users\\someone\\40.7128, -74.0060.txt",
    };
    for (const char* text : bad) {
        CAPTURE(text);
        CHECK_FALSE(coordinatesIn(QString::fromUtf8(text)));
    }
    // a short link says nothing by itself: the user is told what to do instead
    QString why;
    CHECK_FALSE(coordinatesIn("https://maps.app.goo.gl/AbCdEf123", &why));
    CHECK(why.contains("short link"));
    CHECK_FALSE(coordinatesIn("https://www.google.com/maps/place/Somewhere", &why));
    CHECK(why.contains("right-click"));
    CHECK_FALSE(coordinatesIn("95, 10", &why));
    CHECK(why.contains("latitude first"));
    CHECK_FALSE(coordinatesIn("hello", &why));
    CHECK(why.isEmpty());   // (not coordinates at all: nothing to explain)

    // as text, and the maps
    CHECK(coordinatesText(40.7128, -74.006) == QString::fromUtf8("40.7128\u00b0 N, 74.0060\u00b0 W"));
    CHECK(coordinatesText(-33.8688, 151.2093) == QString::fromUtf8("33.8688\u00b0 S, 151.2093\u00b0 E"));
    CHECK(mapUrl().toString() == "https://www.google.com/maps");
    CHECK(mapUrl().query().isEmpty());   // nothing of the user's in it
    const QUrl at = mapUrl(40.7128, -74.006);
    CHECK(at.host() == "www.google.com");
    CHECK(coordinatesIn(at.toString())->latitude == Approx(40.7128));
    CHECK(coordinatesIn(at.toString())->longitude == Approx(-74.006));
    const QList<SavedSite> sites{{"Garden", 40.7128, -74.006}, {"Dark field", 41.5, -75.25}};
    CHECK(siteNamed(sites, " garden ") == 0);
    CHECK(siteNamed(sites, "DARK FIELD") == 1);
    CHECK(siteNamed(sites, "roof") == -1);
    CHECK(siteAt(sites, 41.5, -75.25) == 1);
    CHECK(siteAt(sites, 41.5001, -75.25) == -1);
}

TEST_CASE("site: Options: found on a map, saved under a name, switched between", "[app][site]") {
    clearSettings();
    auto& m = Modals::get();
    m.clear();
    QGuiApplication::clipboard()->setText("nothing to do with a place");
    MainWindow w;
    MainWindowProbe p(w);
    w.resize(1500, 950);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    w.showPane("options");
    auto* pane = p.optionsPane;
    auto* box = named<QComboBox>(pane, "Saved site");
    auto* latitude = named<QDoubleSpinBox>(pane, "Latitude");
    auto* longitude = named<QDoubleSpinBox>(pane, "Longitude");
    auto* name = named<QLineEdit>(pane, "Site name");
    auto* paste = named<QLineEdit>(pane, "Coordinates or a map address");
    auto* offered = named<QLabel>(pane, "Coordinates on the clipboard");
    REQUIRE(box);
    REQUIRE(latitude);
    REQUIRE(longitude);
    REQUIRE(name);
    REQUIRE(paste);
    REQUIRE(offered);
    QList<QUrl> opened;
    pane->setOpener([&](const QUrl& url) {
        opened << url;
        return true;
    });

    // nothing yet: no site, none saved, nothing offered, and the buttons that need a site wait for one
    CHECK_FALSE(p.settings.latitude);
    CHECK(latitude->text() == "unknown");
    CHECK(box->count() == 0);
    CHECK_FALSE(box->isEnabled());
    CHECK_FALSE(box->isEditable());   // picked from, never typed into
    CHECK(box->placeholderText() == "No saved sites yet");
    CHECK_FALSE(button(pane, "Remove")->isEnabled());
    CHECK_FALSE(button(pane, "Show this site on the map")->isEnabled());
    CHECK_FALSE(offered->isVisible());
    CHECK(pane->siteMessage().isEmpty());
    CHECK(labelWith(pane, "FIND IT ON A MAP"));

    // the map opens in the browser, with nothing of the user's in its address
    button(pane, "Open Google Maps")->click();
    REQUIRE(opened.size() == 1);
    CHECK(opened.back().toString() == "https://www.google.com/maps");
    // back from the map with a place copied (a right-click on the map does that): it is offered, and one press takes it
    QGuiApplication::clipboard()->setText("40.71280, -74.00600");
    REQUIRE(waitFor([&] { return offered->isVisible(); }, 2000));
    CHECK(offered->text() == QString::fromUtf8("Copied: 40.7128\u00b0 N, 74.0060\u00b0 W"));
    CHECK_FALSE(p.settings.latitude);   // offered, not taken
    button(pane, "Use these")->click();
    REQUIRE(p.settings.latitude);
    CHECK(*p.settings.latitude == Approx(40.7128));
    CHECK(*p.settings.longitude == Approx(-74.006));
    CHECK(latitude->value() == Approx(40.7128));
    CHECK(longitude->value() == Approx(-74.006));
    CHECK(QSettings().value("site/latitude").toDouble() == Approx(40.7128));
    CHECK_FALSE(offered->isVisible());   // (it is the site now: not offered again)
    CHECK(pane->siteMessage().contains("Give it a name"));
    CHECK(button(pane, "Show this site on the map")->isEnabled());
    CHECK(w.status()["site"].toObject()["latitude"].toDouble() == Approx(40.7128));
    CHECK_FALSE(w.status()["site"].toObject().contains("name"));

    // saving wants a name
    button(pane, "Save site")->click();
    CHECK(pane->siteMessage().contains("Give the site a name"));
    CHECK(p.settings.sites.isEmpty());
    name->setText("  Garden ");
    button(pane, "Save site")->click();
    REQUIRE(p.settings.sites.size() == 1);
    CHECK(p.settings.sites[0] == SavedSite{"Garden", latitude->value(), longitude->value()});
    CHECK(pane->siteMessage() == "Saved as Garden.");
    CHECK(box->isEnabled());
    CHECK(box->count() == 1);
    CHECK(box->currentIndex() == 0);
    CHECK(box->currentText().startsWith("Garden"));
    CHECK(box->currentText().contains("40.7128"));
    CHECK(button(pane, "Remove")->isEnabled());
    CHECK(w.status()["site"].toObject()["name"].toString() == "Garden");

    // another place, from a map page's address pasted into the field: the boxes follow, and no saved site is picked
    type(paste, "https://www.google.com/maps/place/Field/@41.49,-75.26,15z/data=!3m1!4b1!8m2!3d41.5!4d-75.25");
    CHECK(*p.settings.latitude == Approx(41.5));
    CHECK(*p.settings.longitude == Approx(-75.25));
    CHECK(paste->text().isEmpty());   // taken: the field is free again
    CHECK(box->currentIndex() == -1);
    CHECK(box->placeholderText() == "Not one of the saved sites");
    CHECK_FALSE(button(pane, "Remove")->isEnabled());
    name->setText("Dark field");
    QTest::keyClick(name, Qt::Key_Return);   // Enter in the name saves too
    REQUIRE(p.settings.sites.size() == 2);
    CHECK(box->currentIndex() == 1);
    CHECK(box->currentText().startsWith("Dark field"));

    // switching: picking a saved site makes it the site, at once; a mount that is connected stays so (its driver is
    // given the new site)
    w.openMount("sim");
    REQUIRE(waitFor([&] { return p.mount->ready(); }, 5000));
    REQUIRE(pick(box, "Garden"));
    CHECK(waitFor([&] { return p.mount->ready(); }, 5000));
    CHECK(*p.settings.latitude == Approx(40.7128));
    CHECK(*p.settings.longitude == Approx(-74.006));
    CHECK(name->text() == "Garden");
    CHECK(QSettings().value("site/longitude").toDouble() == Approx(-74.006));
    REQUIRE(pick(box, "Dark field"));
    CHECK(*p.settings.latitude == Approx(41.5));
    CHECK(name->text() == "Dark field");
    // the site can be seen on the map, to check it
    button(pane, "Show this site on the map")->click();
    REQUIRE(opened.size() == 2);
    CHECK(coordinatesIn(opened.back().toString())->latitude == Approx(41.5));
    CHECK(coordinatesIn(opened.back().toString())->longitude == Approx(-75.25));

    // a number changed by hand: no saved site any more, until it is saved under the name again, which moves that site
    latitude->setValue(41.6);
    CHECK(*p.settings.latitude == Approx(41.6));
    CHECK(box->currentIndex() == -1);
    name->setText("dark field");
    button(pane, "Save site")->click();
    REQUIRE(p.settings.sites.size() == 2);
    CHECK(p.settings.sites[1].latitude == Approx(41.6));
    CHECK(pane->siteMessage().startsWith("dark field is now at"));
    CHECK(box->currentIndex() == 1);

    // what isn't a place says so, and changes nothing
    type(paste, "somewhere nice");
    CHECK(pane->siteMessage().contains("No coordinates in that"));
    CHECK(paste->text() == "somewhere nice");
    CHECK(*p.settings.latitude == Approx(41.6));
    type(paste, "https://maps.app.goo.gl/AbCdEf123");
    CHECK(pane->siteMessage().contains("short link"));
    CHECK(*p.settings.latitude == Approx(41.6));
    paste->clear();
    // what is on the clipboard and is no place is not offered; a saved site's place is named when taken
    QGuiApplication::clipboard()->setText("Gain=120");
    pump(100);
    CHECK_FALSE(offered->isVisible());
    QGuiApplication::clipboard()->setText(QString::fromUtf8("40\u00b042'46.1\"N 74\u00b000'21.6\"W"));
    REQUIRE(waitFor([&] { return offered->isVisible(); }, 2000));
    CHECK(pane->takeSite("40.7128, -74.0060"));
    CHECK(pane->siteMessage().startsWith("The site is Garden"));
    CHECK(box->currentText().startsWith("Garden"));
    CHECK_FALSE(offered->isVisible());

    // by name and by numbers from a script
    CHECK(w.setNamed("Site", "dark FIELD").isEmpty());
    CHECK(*p.settings.latitude == Approx(41.6));
    CHECK(box->currentText().startsWith("dark field"));
    CHECK(w.setNamed("Site", "-33.8688,151.2093").isEmpty());
    CHECK(*p.settings.longitude == Approx(151.2093));
    CHECK(box->currentIndex() == -1);
    CHECK(w.setNamed("Site", "the moon").contains("Garden, dark field"));
    CHECK(*p.settings.longitude == Approx(151.2093));
    CHECK(w.setNamed("Site", "Garden").isEmpty());

    // Remove forgets the picked one and leaves the coordinates
    button(pane, "Remove")->click();
    REQUIRE(p.settings.sites.size() == 1);
    CHECK(p.settings.sites[0].name == "dark field");
    CHECK(*p.settings.latitude == Approx(40.7128));
    CHECK(box->currentIndex() == -1);
    CHECK(pane->siteMessage().contains("no longer saved"));
    CHECK(name->text().isEmpty());
    REQUIRE(pick(box, "dark field"));
    w.close();

    // the next start: the site in use and the saved ones
    MainWindow next;
    MainWindowProbe p2(next);
    REQUIRE(p2.settings.sites.size() == 1);
    CHECK(p2.settings.sites[0] == SavedSite{"dark field", 41.6, -75.25});
    CHECK(*p2.settings.latitude == Approx(41.6));
    next.show();
    next.showPane("options");
    auto* box2 = named<QComboBox>(p2.optionsPane, "Saved site");
    CHECK(box2->count() == 1);
    CHECK(box2->currentText().startsWith("dark field"));
    CHECK(named<QLineEdit>(p2.optionsPane, "Site name")->text() == "dark field");
    CHECK(opened.size() == 2);   // (nothing opened a browser by itself)
    p.mount->close();
    CHECK(m.takeUnexpected().isEmpty());
    QGuiApplication::clipboard()->clear();
    clearSettings();
}
