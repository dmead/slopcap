// The Framing page (app/framing_page.hpp) with pictures made here instead of fetched: the Moon drawn from a map
// whose colours say each point's longitude and latitude, the Sun from a picture with a spot where it should be, the
// sky from a cut-out (and what was asked for it), the frame dragged and sent to, the cache, and doing without.
#include "analysis/deepsky.hpp"
#include "analysis/ephemeris.hpp"
#include "analysis/framing.hpp"
#include "analysis/stars.hpp"
#include "app/framing_page.hpp"
#include "app/framing_view.hpp"
#include "app_harness.hpp"
#include "devices/mount.hpp"

#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QTableWidget>
#include <QTest>
#include <QUrlQuery>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;
using analysis::SkyOffset;
using Catch::Approx;

namespace {

QByteArray encoded(const QImage& img) {
    QByteArray bytes;
    QBuffer b(&bytes);
    b.open(QIODevice::WriteOnly);
    img.save(&b, "PNG");   // (a picture is a picture: PNG keeps the colours exact)
    return bytes;
}

/// A map of the Moon whose red says the longitude and green the latitude, equirectangular as NASA's is.
QImage codedMap() {
    QImage m(720, 360, QImage::Format_RGB32);
    for (int y = 0; y < m.height(); ++y)
        for (int x = 0; x < m.width(); ++x)
            m.setPixel(x, y, qRgb(static_cast<int>((x + 0.5) / m.width() * 255), static_cast<int>(255 - (y + 0.5) / m.height() * 255), 128));
    return m;
}

/// A picture of the Sun as SDO's are: a disc on black, with a dark spot in its north-east (solar north up, east left).
QImage sunWithSpot() {
    QImage s(1024, 1024, QImage::Format_RGB32);
    s.fill(Qt::black);
    QPainter p(&s);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 160, 60));
    p.drawEllipse(QPointF(512, 512), 400, 400);
    p.setBrush(QColor(20, 10, 5));
    p.drawEllipse(QPointF(512 - 200, 512 - 200), 14, 14);   // half a radius east (left) and north (up)
    // a caption in the corner, as SDO's have ("SDO/HMI Quick-Look Continuum: ...")
    p.setPen(QColor(170, 170, 170));
    QFont f;
    f.setPixelSize(12);
    p.setFont(f);
    p.drawText(QPointF(4, 1018), "SDO/HMI Quick-Look Continuum: 20261206_033000");
    return s;
}

struct Fake {
    QList<QUrl> asked;
    QString fail;   ///< answer with this error instead
    FramingPage::Fetch fetch() {
        return [this](const QUrl& url, std::function<void(const QByteArray&, const QString&)> done) {
            asked << url;
            if (!fail.isEmpty()) return done({}, fail);
            if (url == FramingPage::kMoonMap) return done(encoded(codedMap()), {});
            if (url == FramingPage::kSunNow) return done(encoded(sunWithSpot()), {});
            QImage sky(1000, 1000, QImage::Format_RGB32);
            sky.fill(QColor(10, 12, 30));
            done(encoded(sky), {});
        };
    }
};

/// The page on its own, with a camera field of 20' x 15', a site at Greenwich, and a mount to be.
struct Page {
    TempDir cache;
    Fake fake;
    FramingPage page;
    bool mountReady = false;
    std::optional<std::pair<double, double>> pointing;
    std::optional<double> angle;
    bool hasSite = true, hasField = true;
    explicit Page(double jd) {
        FramingPage::Context c;
        c.site = [this] { return hasSite ? std::make_optional(std::make_pair(51.4779, -0.0015)) : std::nullopt; };
        c.field = [this](bool whole) {
            return hasField ? std::make_optional(whole ? std::make_pair(2400.0, 1800.0) : std::make_pair(1200.0, 900.0)) : std::nullopt;
        };
        c.cameraAngle = [this] { return angle; };
        c.mountReady = [this] { return mountReady; };
        c.mountPointing = [this] { return pointing; };
        c.target = [] { return QString("Moon"); };
        page.setContext(c);
        page.setCacheDir(cache.q());
        page.setFetcher(fake.fetch());
        page.setNow(jd);
        page.resize(1200, 800);
    }
};

}  // namespace

TEST_CASE("framing: the Moon from its map, as it is tonight; the frame dragged and gone to", "[app][framing]") {
    clearSettings();
    // 2026-12-24 20:00 UTC, some 19 hours after the full Moon: all but its western edge lit
    const double jd = 2461399.333333;
    Page t(jd);
    auto& page = t.page;
    page.show();
    REQUIRE(QTest::qWaitForWindowExposed(&page));
    CHECK(page.target() == "Moon");   // (the window's target)
    REQUIRE(waitFor([&] { return page.source().startsWith("The Moon tonight"); }, 5000));
    REQUIRE(t.fake.asked.size() == 1);
    CHECK(t.fake.asked[0] == FramingPage::kMoonMap);
    CHECK(named<QLabel>(&page, "Framing credit")->text().contains("Scientific Visualization Studio"));

    // each lit point of the drawn Moon has the map's colour for the longitude and latitude the geometry says
    const auto st = analysis::bodyState(analysis::Body::Moon, jd, analysis::Site{51.4779, -0.0015});
    const analysis::MoonView m{st.diameterArcsec, st.poleAngleDeg, *st.librationLongitudeDeg, *st.librationLatitudeDeg, *st.colongitudeDeg};
    const QImage pic = page.view()->picture();
    const double per = page.view()->arcsecPerPixel();
    CHECK(per * pic.width() == Approx(st.diameterArcsec * 1.3).epsilon(1e-6));
    int checked = 0;
    for (int y = 40; y < pic.height(); y += 60)
        for (int x = 40; x < pic.width(); x += 60) {
            const SkyOffset off{-(x + 0.5 - pic.width() / 2.0) * per, -(y + 0.5 - pic.height() / 2.0) * per};
            const auto p = analysis::moonPointAt(off, m);
            const QRgb c = pic.pixel(x, y);
            if (!p) {
                CHECK(qAlpha(c) == 0);   // off the disc: nothing
                continue;
            }
            if (p->sunCos < 0.06 || std::abs(p->latitudeDeg) > 85) continue;
            CAPTURE(x, y, p->longitudeDeg, p->latitudeDeg);
            CHECK(qRed(c) / 255.0 * 360 - 180 == Approx(p->longitudeDeg).margin(1.5));
            CHECK(90 - (255 - qGreen(c)) / 255.0 * 180 == Approx(p->latitudeDeg).margin(1.5));
            ++checked;
        }
    CHECK(checked > 40);

    // the frame: 20' x 15' at the angle typed, on the centre
    CHECK(page.frameText() == "20.0′ × 15.0′ at 0.0°");
    CHECK(page.view()->frame().width == 1200);
    CHECK(page.placeText().startsWith("On the centre of Moon"));
    // dragged 100 px right and 50 down: west and south by that many of the view's arcseconds
    const QPointF from = page.view()->screenOf({});
    const double scale = (page.view()->screenOf({-100, 0}).x() - from.x()) / 100;   // screen px per arcsec
    REQUIRE(scale > 0);
    QTest::mousePress(page.view(), Qt::LeftButton, Qt::NoModifier, from.toPoint());
    QMouseEvent move(QEvent::MouseMove, from + QPointF(100, 50), page.view()->mapToGlobal(from + QPointF(100, 50)), Qt::NoButton, Qt::LeftButton,
                     Qt::NoModifier);
    QCoreApplication::sendEvent(page.view(), &move);
    QTest::mouseRelease(page.view(), Qt::LeftButton, Qt::NoModifier, (from + QPointF(100, 50)).toPoint());
    CHECK(page.frameOffset().east == Approx(-100 / scale).epsilon(0.02));
    CHECK(page.frameOffset().north == Approx(-50 / scale).epsilon(0.02));
    CHECK(page.placeText().contains(" west, "));
    CHECK(page.placeText().contains(" south of Moon's centre"));
    // a drag outside the frame pans and leaves the frame be
    const SkyOffset before = page.frameOffset();
    const QPointF away = page.view()->screenOf({3000, 3000});
    QTest::mousePress(page.view(), Qt::LeftButton, Qt::NoModifier, away.toPoint());
    QMouseEvent pan(QEvent::MouseMove, away + QPointF(30, 0), page.view()->mapToGlobal(away + QPointF(30, 0)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(page.view(), &pan);
    QTest::mouseRelease(page.view(), Qt::LeftButton, Qt::NoModifier, (away + QPointF(30, 0)).toPoint());
    CHECK(page.frameOffset().east == before.east);

    // Go to: wants a mount; then the frame's place now, of date, for the Moon (its rate)
    auto* go = button(&page, "Go to the frame");
    CHECK_FALSE(go->isEnabled());
    t.mountReady = true;
    t.pointing = std::make_pair(st.ra + 0.01, st.dec);
    page.setNow(jd);   // (looked at again)
    QSignalSpy asked(&page, &FramingPage::goToRequested);
    REQUIRE(waitFor([&] { return go->isEnabled(); }, 3000));
    go->click();
    REQUIRE(asked.size() == 1);
    double ra = 0, dec = 0;
    analysis::placeAt(page.frameOffset(), st.ra, st.dec, ra, dec);
    CHECK(asked[0][1].toDouble() == Approx(ra).margin(1e-6));
    CHECK(asked[0][2].toDouble() == Approx(dec).margin(1e-6));
    CHECK(asked[0][3].toString() == "Moon");
    CHECK(asked[0][0].toString() == "the frame on Moon");
    // the mount's place, as a frame; back on the centre
    button(&page, "Where the mount is")->click();
    CHECK(page.frameOffset().east == Approx(0.01 * 15 * 3600 * std::cos(st.dec * 3.14159265358979 / 180)).epsilon(0.01));
    button(&page, "On the target")->click();
    CHECK(page.frameOffset().east == 0);

    // the camera's angle from the mount's pulses, and the whole sensor
    CHECK_FALSE(button(&page, "From the mount")->isEnabled());
    t.angle = 33.3;
    page.setNow(jd);
    REQUIRE(waitFor([&] { return button(&page, "From the mount")->isEnabled(); }, 3000));
    button(&page, "From the mount")->click();
    CHECK(named<QDoubleSpinBox>(&page, "Camera angle")->value() == Approx(33.3));
    CHECK(page.frameText() == "20.0′ × 15.0′ at 33.3°");
    checkBox(&page, "Whole sensor")->setChecked(true);
    CHECK(page.frameText() == "40.0′ × 30.0′ at 33.3°");
    checkBox(&page, "Whole sensor")->setChecked(false);
    named<QDoubleSpinBox>(&page, "Camera angle")->setValue(0);

    // kept: a page made again asks for nothing
    Page again(jd);
    again.page.setCacheDir(t.cache.q());
    again.page.show();
    REQUIRE(waitFor([&] { return again.page.source().startsWith("The Moon tonight"); }, 5000));
    CHECK(again.fake.asked.isEmpty());
    // Load again asks again
    button(&again.page, "Load again")->click();
    CHECK(waitFor([&] { return again.fake.asked.size() == 1; }, 3000));
    clearSettings();
}

TEST_CASE("framing: the Sun today, turned to its pole; the sky around a planet; doing without", "[app][framing]") {
    clearSettings();
    const double jd = 2461380.5;   // 2026-12-06 0h UTC
    Page t(jd);
    auto& page = t.page;
    page.show();
    REQUIRE(QTest::qWaitForWindowExposed(&page));
    // (the window's target first, once the page is up: the Moon's map fetched and kept, for doing without below)
    REQUIRE(waitFor([&] { return page.source().startsWith("The Moon tonight"); }, 5000));

    // ---- the Sun: the spot half a radius toward solar east and north is drawn where the Sun's pole angle puts it
    REQUIRE(page.chooseTarget("Sun"));
    REQUIRE(waitFor([&] { return t.fake.asked.contains(FramingPage::kSunNow) && page.source().startsWith("The Sun today"); }, 5000));
    CHECK(named<QLabel>(&page, "Framing credit")->text().contains("NASA/SDO"));
    const auto sun = analysis::bodyState(analysis::Body::Sun, jd, analysis::Site{51.4779, -0.0015});
    const QImage pic = page.view()->picture();
    const double per = page.view()->arcsecPerPixel();
    // the darkest point on the disc
    int bx = 0, by = 0, best = 1000;
    for (int y = 0; y < pic.height(); ++y)
        for (int x = 0; x < pic.width(); ++x) {
            const QRgb c = pic.pixel(x, y);
            if (qAlpha(c) == 0) continue;
            const SkyOffset o{-(x + 0.5 - pic.width() / 2.0) * per, -(y + 0.5 - pic.height() / 2.0) * per};
            const SkyOffset s = analysis::sunPictureAt(o, sun.diameterArcsec, sun.poleAngleDeg);
            if (std::hypot(s.east, s.north) > 0.9) continue;   // (well inside the disc)
            const int v = qRed(c) + qGreen(c);
            if (v < best) best = v, bx = x, by = y;
        }
    CHECK(best < 100);
    const SkyOffset spot{-(bx + 0.5 - pic.width() / 2.0) * per, -(by + 0.5 - pic.height() / 2.0) * per};
    const SkyOffset onPicture = analysis::sunPictureAt(spot, sun.diameterArcsec, sun.poleAngleDeg);
    CHECK(onPicture.east == Approx(-0.5).margin(0.04));   // (solar east is the picture's left)
    CHECK(onPicture.north == Approx(0.5).margin(0.04));

    // ---- a planet: the sky there from the survey, asked for by its place; the planet and its moons drawn on it
    REQUIRE(page.chooseTarget("Jupiter"));
    REQUIRE(waitFor([&] { return page.source().startsWith("The sky here: the DSS2 survey"); }, 5000));
    const QUrl url = t.fake.asked.back();
    CHECK(url.host() == "alasky.cds.unistra.fr");
    const QUrlQuery q(url);
    const auto jup = analysis::bodyState(analysis::Body::Jupiter, jd, analysis::Site{51.4779, -0.0015});
    CHECK(q.queryItemValue("hips") == "CDS/P/DSS2/color");
    CHECK(q.queryItemValue("format") == "jpg");
    CHECK(q.queryItemValue("projection") == "TAN");
    CHECK(q.queryItemValue("ra").toDouble() == Approx(jup.raJ2000 * 15).margin(1e-4));
    CHECK(q.queryItemValue("dec").toDouble() == Approx(jup.decJ2000).margin(1e-4));
    const double fov = q.queryItemValue("fov").toDouble();
    CHECK(fov == Approx(std::max(0.4, 1200 * 5 / 3600.0)).margin(1e-3));
    CHECK(page.view()->arcsecPerPixel() == Approx(fov * 3600 / 1000).epsilon(1e-4));
    bool planet = false, io = false;
    for (const auto& m : page.view()->markers()) {
        if (m.name == "Jupiter") planet = std::hypot(m.at.east, m.at.north) < 1 && m.radiusArcsec == Approx(jup.diameterArcsec / 2);
        if (m.name == "Io") io = std::hypot(m.at.east, m.at.north) < 600;
    }
    CHECK(planet);
    CHECK(io);
    CHECK(named<QLabel>(&page, "Framing credit")->text().contains("CDS"));
    // nothing about the site or the user in what was asked: the place in the sky, the survey, the size
    for (const auto& item : q.queryItems())
        CHECK(QStringList{"hips", "width", "height", "fov", "projection", "coordsys", "ra", "dec", "format"}.contains(item.first));

    // ---- without the internet: the sky from the catalogue, the Moon as a disc; nothing asked for
    const auto before = t.fake.asked.size();
    checkBox(&page, "Images from the internet")->setChecked(false);
    REQUIRE(page.chooseTarget("Saturn"));
    CHECK(waitFor([&] { return page.source().contains("from the star catalogue"); }, 3000));
    CHECK(page.source().contains("images from the internet are off"));
    CHECK(t.fake.asked.size() == before);
    // (the Moon's map, fetched before, is drawn offline too; a page that never had it draws a disc)
    REQUIRE(page.chooseTarget("Moon"));
    CHECK(waitFor([&] { return page.source().startsWith("The Moon tonight"); }, 3000));
    {
        Page fresh(jd);
        fresh.page.show();
        REQUIRE(QTest::qWaitForWindowExposed(&fresh.page));
        CHECK(waitFor([&] { return fresh.page.source().startsWith("The Moon as a disc"); }, 3000));
        CHECK_FALSE(fresh.page.view()->picture().isNull());   // (drawn all the same)
        CHECK(fresh.fake.asked.isEmpty());
    }
    // ... and when a fetch fails it says why, and draws what it can
    checkBox(&page, "Images from the internet")->setChecked(true);
    t.fake.fail = "Host not found";
    REQUIRE(page.chooseTarget("Mars"));
    CHECK(waitFor([&] { return page.source().contains("Host not found"); }, 3000));
    clearSettings();
}

TEST_CASE("framing: the deep sky that fits tonight, one picked from the list and framed", "[app][framing]") {
    clearSettings();
    const double jd = 2461383.25;   // 2026-12-08 18:00 UTC: the frame 20' x 15', the site Greenwich
    Page t(jd);
    auto& page = t.page;
    page.show();
    REQUIRE(QTest::qWaitForWindowExposed(&page));
    REQUIRE(waitFor([&] { return page.shortList().size() == 20; }, 5000));

    // the list is the analysis's, the best first, and the table shows it
    const auto expected = analysis::deepSkyShortList(jd, analysis::Site{51.4779, -0.0015}, {1200, 900, 0});
    REQUIRE(expected.entries.size() == 20);
    for (std::size_t i = 0; i < 20; ++i) CHECK(page.shortList()[i].object == expected.entries[i].object);
    auto* list = named<QTableWidget>(&page, "Deep sky list");
    REQUIRE(list->rowCount() == 20);
    const auto& first = page.shortList()[0];
    CHECK(list->item(0, 0)->text().toStdString() == first.object->title());
    CHECK(list->item(0, 1)->text().startsWith(QString::number(std::lround(first.fill * 100)) + " %"));
    CHECK(list->item(0, 0)->toolTip().contains("Fills "));
    CHECK(page.shortListNote().startsWith(QString("%1 fit the frame").arg(expected.candidates)));
    CHECK(page.shortListNote().contains("the best 20 here"));

    // picked: the target, the sky there asked for by its place and size, its outline on it
    const QRect cell = list->visualItemRect(list->item(2, 0));
    QTest::mouseClick(list->viewport(), Qt::LeftButton, Qt::NoModifier, cell.center());
    const auto* o = page.shortList()[2].object;
    const QString title = QString::fromStdString(o->title());
    CHECK(page.target() == title);
    REQUIRE(waitFor([&] { return page.source().startsWith(title + ": "); }, 5000));
    CHECK(page.source().contains("The DSS2 survey in colour"));
    const QUrlQuery q(t.fake.asked.back());
    CHECK(q.queryItemValue("ra").toDouble() == Approx(o->ra * 15).margin(1e-4));
    CHECK(q.queryItemValue("dec").toDouble() == Approx(o->dec).margin(1e-4));
    CHECK(q.queryItemValue("fov").toDouble() == Approx(std::clamp(std::max(1200 * 2.2, o->major * 60 * 1.5) / 3600, 0.3, 5.0)).margin(1e-3));
    bool outline = false;
    for (const auto& m : page.view()->markers())
        if (m.outline && m.name.toStdString() == o->label()) outline = std::hypot(m.at.east, m.at.north) < 1 && m.radiusArcsec == Approx(o->major * 30);
    CHECK(outline);
    CHECK(named<QLabel>(&page, "Framing credit")->text().contains("OpenNGC"));
    CHECK(list->selectionModel()->isRowSelected(2, {}));

    // Go to: its place of date now, with no body's rate
    t.mountReady = true;
    page.setNow(jd);
    auto* go = button(&page, "Go to the frame");
    REQUIRE(waitFor([&] { return go->isEnabled(); }, 3000));
    QSignalSpy asked(&page, &FramingPage::goToRequested);
    go->click();
    REQUIRE(asked.size() == 1);
    double ra = o->ra, dec = o->dec;
    analysis::j2000ToDate(ra, dec, jd);
    CHECK(asked[0][0].toString() == title);
    CHECK(asked[0][1].toDouble() == Approx(ra).margin(1e-6));
    CHECK(asked[0][2].toDouble() == Approx(dec).margin(1e-6));
    CHECK(asked[0][3].toString().isEmpty());

    // by name, from anywhere: "M31" is in the box at once
    REQUIRE(page.chooseTarget("M31"));
    CHECK(page.target() == "M 31 Andromeda Galaxy");
    CHECK_FALSE(page.chooseTarget("Nothing at all"));

    // galaxies only (kept for next time)
    button(&page, "Galaxies")->click();
    REQUIRE_FALSE(page.shortList().empty());
    for (const auto& e : page.shortList()) CHECK(analysis::groupOf(e.object->kind) == analysis::DeepSkyGroup::Galaxies);
    CHECK_FALSE(list->selectionModel()->hasSelection());   // (M 31, the target, isn't on it: too big)
    CHECK(QSettings().value("framing/deepSky").toInt() == 1);
    button(&page, "All")->click();

    // without a frame, or a site: what it needs
    t.hasField = false;
    page.setNow(jd + 0.001);
    CHECK(page.shortList().empty());
    CHECK(page.shortListNote().startsWith("Needs the camera's frame"));
    t.hasSite = false;
    page.setNow(jd + 0.002);
    CHECK(page.shortListNote().startsWith("Set the site"));
    CHECK(list->rowCount() == 0);
    clearSettings();
}

// Hidden: the page drawn from the real pictures, for a person to look at. SLOPCAP_FRAMING_LIVE=DIR holds moon.jpg
// (FramingPage::kMoonMap), sun.jpg (kSunNow, fetched the moment it is run) and sky.jpg (hips2fits, DSS2 colour,
// 1000 x 1000, 1.5 degrees about Alcyone); the pictures drawn go to DIR as *-drawn.png, with the catalogue's names on
// the sky's stars.
TEST_CASE("framing: drawn from the real pictures", "[.live]") {
    const QString dir = qEnvironmentVariable("SLOPCAP_FRAMING_LIVE");
    if (dir.isEmpty()) SKIP("SLOPCAP_FRAMING_LIVE is not set");
    clearSettings();
    TempDir cache;
    FramingPage page;
    FramingPage::Context c;
    c.site = [] { return std::make_optional(std::make_pair(51.4779, -0.0015)); };
    c.field = [](bool) { return std::make_optional(std::make_pair(1080.0, 810.0)); };   // (a sky cut-out 1.5 degrees across)
    page.setContext(c);
    page.setCacheDir(cache.q());
    page.setFetcher([dir](const QUrl& url, std::function<void(const QByteArray&, const QString&)> done) {
        QFile f(dir + (url == FramingPage::kMoonMap ? "/moon.jpg" : url == FramingPage::kSunNow ? "/sun.jpg" : "/sky.jpg"));
        if (!f.open(QIODevice::ReadOnly)) return done({}, "no such file");
        done(f.readAll(), {});
    });
    page.resize(1300, 900);
    page.show();
    REQUIRE(QTest::qWaitForWindowExposed(&page));
    auto shoot = [&](const QString& name) {
        pump(300);
        page.grab().save(dir + "/" + name + "-drawn.png");
    };
    page.setNow(2461399.333333);   // 2026-12-24 20:00 UTC, the evening after the full Moon
    REQUIRE(page.chooseTarget("Moon"));
    REQUIRE(waitFor([&] { return page.source().startsWith("The Moon tonight"); }, 5000));
    shoot("moon");
    page.setNow(std::nullopt);
    REQUIRE(page.chooseTarget("Sun"));
    REQUIRE(waitFor([&] { return page.source().startsWith("The Sun today"); }, 5000));
    shoot("sun");
    const auto* alcyone = analysis::findStar("Alcyone");
    REQUIRE(alcyone);
    double ra = alcyone->ra, dec = alcyone->dec;
    analysis::j2000ToDate(ra, dec, analysis::julianDate(std::chrono::system_clock::now()));
    page.setSkyPick("Alcyone", ra, dec);
    REQUIRE(page.chooseTarget("Alcyone"));
    REQUIRE(waitFor([&] { return page.source().startsWith("The sky here: the DSS2 survey"); }, 5000));
    page.view()->fit(5400);
    shoot("sky");
}

TEST_CASE("framing: in the window, the mount sent to the frame", "[app][framing]") {
    clearSettings();
    // the site so that the Moon is overhead now
    const double jd = analysis::julianDate(std::chrono::system_clock::now());
    const auto moon = analysis::bodyState(analysis::Body::Moon, jd);
    double lon = moon.ra * 15 - analysis::localSiderealDeg(jd, 0);
    while (lon > 180) lon -= 360;
    while (lon < -180) lon += 360;
    {
        QSettings st;
        st.setValue("site/latitude", std::clamp(moon.dec, -80.0, 80.0));
        st.setValue("site/longitude", lon);
        st.setValue("framing/online", false);   // (no network in a test)
    }
    MainWindow w;
    MainWindowProbe p(w);
    w.setUnattended(true);
    w.resize(1500, 950);
    w.show();
    REQUIRE(QTest::qWaitForWindowExposed(&w));
    w.showPane("framing");
    auto* page = p.framingPage;
    REQUIRE(page->isVisible());
    // it follows the window's Target box (where that names one of its targets)
    p.target->setCurrentText("Saturn");
    CHECK(page->target() == "Saturn");
    p.target->setCurrentText("Auto");
    CHECK(page->target() == "Saturn");
    p.target->setCurrentText("Moon");
    CHECK(page->target() == "Moon");
    CHECK(page->frameText().startsWith("No frame: give the focal length"));
    w.openMount("sim");
    REQUIRE(waitFor([&] { return p.mount->ready(); }, 5000));
    page->setFrameOffset({600, -300});   // 10' east, 5' south of the centre
    auto* go = button(page, "Go to the frame");
    REQUIRE(waitFor([&] { return go->isEnabled(); }, 5000));
    go->click();
    REQUIRE(waitFor([&] { return p.fMessage->text() == "The mount is at the frame on Moon"; }, 30000));
    const auto place = page->framePlace();
    REQUIRE(place);
    CHECK(analysis::separationDeg(p.mount->ra(), p.mount->dec(), place->first, place->second) < 0.02);
    p.mount->close();
    clearSettings();
}
