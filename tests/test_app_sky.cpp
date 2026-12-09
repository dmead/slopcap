// The Sky page (app/sky_page.hpp) and its chart (app/sky_view.hpp), driven as a user drives them: the sky over a site
// at a moment that stands still (the chart's clock is the test's), clicks and the pointer on the chart, the wheel and
// a drag, the column's time, toggles and buttons. The moment is one of the ephemeris tests': 2026-10-08 05:30 UT at
// Greenwich, before dawn, with Jupiter, Mars and the Moon up in the east and the Sun 7° below the horizon (the U.S.
// Naval Observatory, as in tests/test_stars.cpp, has Jupiter 39.5° up at azimuth 119.5° and Betelgeuse 45.1° up).
#include "analysis/ephemeris.hpp"
#include "analysis/stars.hpp"
#include "app/sky.hpp"
#include "app/sky_page.hpp"
#include "app/sky_view.hpp"
#include "app/theme.hpp"
#include "app_harness.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QImage>
#include <QLabel>
#include <QLineF>
#include <QPushButton>
#include <QMouseEvent>
#include <QSignalSpy>
#include <QSlider>
#include <QTest>
#include <QTimer>
#include <QWheelEvent>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <map>

using namespace slopcap;
using namespace slopcap::app;
using namespace slopcap::test;
using analysis::Body;
using Catch::Approx;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kOct2026 = 2461321.729166667;   ///< 2026-10-08 05:30 UT
const analysis::Site kGreenwich{51.4779, 0.0};
const QColor kJupiter{0xf2, 0xc4, 0x88};   ///< its sign's colour on the chart

/// The page on the screen, with a site and a clock that stands at `now` until the test moves it.
struct Shown {
    double now = kOct2026;
    SkyPage page;
    SkyView* view = page.view();

    explicit Shown(bool site = true) {
        view->setClock([this] { return now; });
        if (site) page.setSite(kGreenwich.latitude, kGreenwich.longitude);
        page.resize(1100, 760);
        page.show();
        REQUIRE(QTest::qWaitForWindowExposed(&page));
    }
    QPointF at(const char* name) const {
        const auto p = view->positionOf(name);
        REQUIRE(p);
        return *p;
    }
    QPointF middle() const { return QPointF(view->width() / 2.0, view->height() / 2.0); }
    double horizon() const { return std::min(view->width(), view->height()) / 2.0 - 26; }   ///< its radius with the whole sky in view
    /// Where the whole-sky chart has an altitude and azimuth: stereographic, north up, east to the left.
    QPointF chart(double altitude, double azimuth) const {
        const double r = horizon() * std::tan((90 - altitude) / 2 * kPi / 180), a = azimuth * kPi / 180;
        return middle() + r * QPointF(-std::sin(a), -std::cos(a));
    }
    void click(const QPointF& pos) { QTest::mouseClick(view, Qt::LeftButton, Qt::NoModifier, pos.toPoint()); }
    /// The pointer moved to a place, as the window system tells the chart. (QTest::mouseMove moves the real pointer
    /// on Windows, whose move arrives later, or not at all with another window over the chart.)
    void hover(const QPointF& pos) {
        QMouseEvent e(QEvent::MouseMove, pos, view->mapToGlobal(pos), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(view, &e);
    }
    void wheel(const QPointF& pos, int steps) {
        QWheelEvent e(pos, view->mapToGlobal(pos), QPoint(), QPoint(0, 120 * steps), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(view, &e);
    }
    /// The chart as drawn, a pixel of the picture for each of the widget's (whatever the screen's scaling).
    QImage grabbed() {
        QImage image = view->grab().toImage().convertToFormat(QImage::Format_RGB32);
        if (image.size() != view->size()) image = image.scaled(view->size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        image.setDevicePixelRatio(1);
        return image;
    }
    /// The same with the pointer away from it (nothing named at its foot).
    QImage picture() {
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(view, &leave);
        return grabbed();
    }
    QString said(const char* caption) {
        auto* label = named<QLabel>(&page, caption);
        REQUIRE(label);
        return label->text();
    }
};

bool alike(const QColor& a, const QColor& b, int within = 40) {
    return std::abs(a.red() - b.red()) <= within && std::abs(a.green() - b.green()) <= within && std::abs(a.blue() - b.blue()) <= within;
}

/// How many of a chart's pixels are neither its ground nor its sky (the colour most of it has): what is drawn on it.
int drawn(const QImage& image) {
    std::map<QRgb, int> colours;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) ++colours[image.pixel(x, y)];
    const QColor ground = image.pixelColor(1, 1);
    const QColor most = std::max_element(colours.begin(), colours.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
    int n = 0;
    for (const auto& [colour, count] : colours)
        if (!alike(colour, ground, 10) && !alike(colour, most, 10)) n += count;
    return n;
}

/// Is there a pixel of about this colour on the circle of this radius round a point (a ring drawn there)?
bool ringed(const QImage& image, const QPointF& centre, double radius, const QColor& colour) {
    for (int degrees = 0; degrees < 360; degrees += 5) {
        const QPoint at = (centre + radius * QPointF(std::cos(degrees * kPi / 180), std::sin(degrees * kPi / 180))).toPoint();
        if (image.rect().contains(at) && alike(image.pixelColor(at), colour)) return true;
    }
    return false;
}

/// The lightest pixel along a ray from a point, between two distances from it.
int lightest(const QImage& image, const QPointF& from, const QPointF& way, double near0, double far0) {
    int best = 0;
    for (double r = near0; r <= far0; r += 0.5) {
        const QPoint at = (from + way * r).toPoint();
        if (image.rect().contains(at)) best = std::max(best, image.pixelColor(at).lightness());
    }
    return best;
}

QDateTime local(double jd) { return QDateTime::fromMSecsSinceEpoch(std::llround((jd - 2440587.5) * 86400000.0)); }
QString clockText(double jd) { return local(jd).toString("HH:mm"); }
/// A time as the column writes it at a chart showing `chart`: with its day when that is another one.
QString whenText(double jd, double chart) { return local(jd).toString(local(jd).date() == local(chart).date() ? "HH:mm" : "ddd HH:mm"); }

}  // namespace

TEST_CASE("sky: the chart is the sky over the site, north up and east to the left", "[app][sky]") {
    Shown s;
    SkyView* view = s.view;
    CHECK(view->isVisible());
    CHECK(view->accessibleName() == "Sky chart");
    CHECK(view->followsClock());
    CHECK(view->time() == kOct2026);
    CHECK(view->zoom() == 1.0);

    // a picture with a sky on it: hundreds of stars, the planets, the lines
    const QImage image = s.picture();
    CHECK(image.width() == view->width());
    CAPTURE(drawn(image));
    CHECK(drawn(image) > 8000);

    // Jupiter where the sky has it: in the south-east, so left of the middle and below it, as far from the middle as
    // its zenith distance makes it (stereographic: the tangent of half of it, the horizon at 1)
    const auto jupiter = view->object("Jupiter");
    REQUIRE(jupiter);
    CHECK(jupiter->name == "Jupiter");
    CHECK(jupiter->kind == SkyView::Kind::Body);
    CHECK(jupiter->altitude == Approx(39.505).margin(0.01));   // (the USNO's, from the Earth's centre)
    CHECK(jupiter->azimuth == Approx(119.510).margin(0.01));
    const QPointF middle = s.middle(), at = s.at("Jupiter");
    CHECK(at.x() < middle.x() - 50);
    CHECK(at.y() > middle.y() + 50);
    CHECK(QLineF(at, s.chart(jupiter->altitude, jupiter->azimuth)).length() < 0.01);
    const QPointF polaris = s.at("Polaris"), capella = s.at("Capella");
    CHECK(polaris.y() < middle.y() - 50);   // north is up
    CHECK(std::abs(polaris.x() - middle.x()) < 10);
    CHECK(QLineF(polaris, s.chart(view->object("Polaris")->altitude, view->object("Polaris")->azimuth)).length() < 0.01);
    CHECK(QLineF(middle, capella).length() < QLineF(middle, at).length());   // (Capella is 76° up)
    // its sign is drawn there, in its colour; and the brightest stars are white dots
    CHECK(alike(image.pixelColor(at.toPoint()), kJupiter));
    CHECK(image.pixelColor(capella.toPoint()).lightness() > 200);
    // the Moon, a thin crescent that morning (7 % lit), has its lit edge toward the Sun, which is under the horizon
    // in the east: the limb on that side is light, the opposite one dark
    const auto moon = view->object("Moon"), sun = view->object("Sun");
    const QPointF disc = s.at("Moon");
    const QLineF toSun(disc, s.chart(sun->altitude, sun->azimuth));
    const QPointF way = (toSun.p2() - toSun.p1()) / toSun.length();
    CHECK(way.x() < -0.8);   // (to the left: the east)
    CHECK(lightest(image, disc, way, 5.5, 8) > lightest(image, disc, -way, 5.5, 8) + 60);
    CHECK(moon->altitude == Approx(17.214).margin(0.01));   // (JPL Horizons' from the site, as in tests/test_ephemeris.cpp)

    // what is below the horizon is not on the chart; nor is what isn't in the sky
    CHECK(sun->altitude == Approx(-7.35).margin(0.01));
    CHECK_FALSE(view->positionOf("Sun"));
    CHECK(view->object("Acrux")->altitude < -20);
    CHECK_FALSE(view->positionOf("Acrux"));
    CHECK_FALSE(view->object("Atlantis"));
    CHECK_FALSE(view->object(""));
    CHECK_FALSE(view->positionOf("Atlantis"));

    // a star's place is of date, with the aberration: not its catalogue place, which is 26 years of precession away
    const auto vega = view->object("vega");
    REQUIRE(vega);
    CHECK(vega->name == "Vega");
    CHECK(vega->kind == SkyView::Kind::Star);
    CHECK(vega->designation == "α Lyr");
    CHECK(vega->magnitude == Approx(0.03).margin(0.01));
    const analysis::Star* star = analysis::findStar("Vega");
    double ra = star->ra, dec = star->dec;
    analysis::j2000ToDate(ra, dec, kOct2026);
    CHECK(analysis::separationDeg(vega->ra, vega->dec, ra, dec) * 3600 < 21);
    CHECK(analysis::separationDeg(vega->ra, vega->dec, star->ra, star->dec) * 60 > 10);
    CHECK(vega->altitude == Approx(analysis::altitudeDeg(vega->ra, vega->dec, kOct2026, kGreenwich.latitude, kGreenwich.longitude)).margin(1e-6));
    // one without a name goes by its designation
    const auto cygni = view->object("61 Cyg");
    REQUIRE(cygni);
    CHECK(cygni->name == "61 Cyg");
    CHECK(cygni->designation.isEmpty());
    // at another moment it is elsewhere over the horizon, at the same place among the stars
    const auto later = view->object("Vega", kOct2026 + 0.25);
    REQUIRE(later);
    CHECK(std::abs(later->altitude - vega->altitude) > 10);
    CHECK(analysis::separationDeg(later->ra, later->dec, vega->ra, vega->dec) * 3600 < 30);
}

TEST_CASE("sky: a click picks the body or the named star there, the pointer names what it is over", "[app][sky]") {
    Shown s;
    SkyView* view = s.view;
    QSignalSpy picked(view, &SkyView::objectPicked);
    CHECK_FALSE(view->picked());
    CHECK(s.said("Picked") == "Nothing yet");
    CHECK(s.page.fact("RA") == "—");

    // a click on Jupiter: its name, what it is, and its place of date as the ephemeris has it from the site
    const QPointF jupiter = s.at("Jupiter");
    s.click(jupiter);
    REQUIRE(picked.count() == 1);
    const auto state = analysis::bodyState(Body::Jupiter, kOct2026, kGreenwich);
    CHECK(picked[0][0].toString() == "Jupiter");
    CHECK(picked[0][1].value<SkyView::Kind>() == SkyView::Kind::Body);
    CHECK(analysis::separationDeg(picked[0][2].toDouble(), picked[0][3].toDouble(), state.ra, state.dec) * 3600 < 0.001);   // (an arcminute would do)
    REQUIRE(view->picked());
    CHECK(view->picked()->name == "Jupiter");
    // and the column says so
    CHECK(s.said("Picked") == "Jupiter");
    CHECK(s.said("Kind") == "Planet");
    CHECK(s.page.fact("RA") == sky::raText(state.ra));
    CHECK(s.page.fact("Dec") == sky::decText(state.dec));
    CHECK(s.page.fact("Altitude") == "39.5°");
    CHECK(s.page.fact("Azimuth") == "119.5°");
    CHECK(s.page.fact("Magnitude") == QString::number(state.magnitude, 'f', 1));
    const auto when = analysis::riseTransitSet(Body::Jupiter, kOct2026, kGreenwich);
    REQUIRE(when.rise);
    REQUIRE(when.transit);
    REQUIRE(when.set);
    CHECK(*when.rise - kOct2026 > 0.7);   // (it rose four hours ago: the next rise is tomorrow's)
    CHECK(s.page.fact("Rises") == whenText(*when.rise, kOct2026));
    CHECK(s.page.fact("Transits") == QString("%1 at %2°").arg(whenText(*when.transit, kOct2026)).arg(when.transitAltitudeDeg, 0, 'f', 1));
    CHECK(s.page.fact("Sets") == whenText(*when.set, kOct2026));
    CHECK(s.page.fact("Nothing").isEmpty());
    // a white ring round it on the chart
    CHECK(ringed(s.picture(), jupiter, 9, theme::kText));

    // a few pixels off is still Jupiter; further off is nothing, and the pick stays
    s.click(jupiter + QPointF(6, -6));
    REQUIRE(picked.count() == 2);
    CHECK(picked[1][0].toString() == "Jupiter");
    QPointF empty;   // (a place with no star within reach)
    for (int x = 40; x < 200 && empty.isNull(); x += 7)
        if (view->textAt(s.middle() + QPointF(x, 97)).startsWith("altitude")) empty = s.middle() + QPointF(x, 97);
    REQUIRE_FALSE(empty.isNull());
    s.click(empty);
    CHECK(picked.count() == 2);
    CHECK(view->picked()->name == "Jupiter");

    // a named star: its name, and its place of date
    s.click(s.at("Betelgeuse"));
    REQUIRE(picked.count() == 3);
    CHECK(picked[2][0].toString() == "Betelgeuse");
    CHECK(picked[2][1].value<SkyView::Kind>() == SkyView::Kind::Star);
    const auto betelgeuse = view->object("Betelgeuse");
    CHECK(picked[2][2].toDouble() == betelgeuse->ra);
    CHECK(picked[2][3].toDouble() == betelgeuse->dec);
    CHECK(betelgeuse->altitude == Approx(45.1356).margin(0.001));   // (the USNO's)
    CHECK(s.said("Picked") == "Betelgeuse");
    CHECK(s.said("Kind") == "Star · α Ori");
    CHECK(s.page.fact("Altitude") == "45.1°");
    CHECK(s.page.fact("Rises") == "—");   // (rise and set are worked out for the bodies)
    // picked by name, as a click does it; a name that is nothing picks nothing
    view->pick("moon");
    REQUIRE(picked.count() == 4);
    CHECK(picked[3][0].toString() == "Moon");
    CHECK(s.said("Kind") == "The Moon");
    view->pick("Atlantis");
    CHECK(picked.count() == 4);
    CHECK_FALSE(view->picked());
    CHECK(s.said("Picked") == "Nothing yet");

    // the pointer over a body, a star, empty sky, and outside the horizon
    s.hover(jupiter);
    CHECK(view->hoverText() == QString("Jupiter · magnitude %1 · altitude 39.5° · azimuth 119.5°").arg(state.magnitude, 0, 'f', 1));
    s.hover(s.at("Capella"));
    CHECK(view->hoverText() == "Capella · α Aur · magnitude 0.1 · altitude 76.0° · azimuth 254.9°");   // (the USNO: 75.97°, 254.87°)
    s.hover(empty);
    CHECK(view->hoverText().startsWith("altitude "));
    CHECK(view->hoverText().contains(" · azimuth "));
    s.hover(QPointF(4, 4));
    CHECK(view->hoverText().isEmpty());
    CHECK(view->textAt(s.middle()).startsWith("altitude 90.0°"));   // the zenith is the middle
    // the foot of the chart says it, and no longer once the pointer has left
    s.hover(jupiter);
    const QImage withName = s.grabbed();
    const QImage without = s.picture();
    CHECK(without != withName);
    CHECK(view->hoverText().isEmpty());
    // (its last line of pixels but the margin: that is where the words were)
    int changed = 0;
    for (int y = 0; y < without.height(); ++y)
        for (int x = 0; x < without.width(); ++x) changed += without.pixel(x, y) != withName.pixel(x, y) && y < without.height() - 30;
    CHECK(changed == 0);

    // a faint star with neither name nor designation can be read off, but not picked
    const analysis::SkyFrame frame = analysis::skyFrame(kOct2026, kGreenwich);
    int tried = 0;
    for (const analysis::Star& faint : analysis::stars()) {
        if (faint.nameAt || faint.designationAt || faint.magnitude > 5.4f) continue;
        const analysis::Direction up = frame.starOverHorizon(analysis::directionOf(faint.ra, faint.dec));
        if (analysis::altitudeOf(up) < 30) continue;
        const QPointF there = s.chart(analysis::altitudeOf(up), analysis::azimuthOf(up));
        if (!view->textAt(there).startsWith(QString("HIP %1 · magnitude").arg(faint.hip))) continue;   // (a brighter neighbour is nearer)
        s.click(there);
        if (++tried == 5) break;
    }
    CHECK(tried == 5);
    CHECK(picked.count() == 4);
}

TEST_CASE("sky: Go to and Sync need a mount and say where the picked thing is now", "[app][sky]") {
    Shown s;
    SkyView* view = s.view;
    auto* goTo = button(&s.page, "Go to");
    auto* sync = button(&s.page, "Sync");
    auto* target = button(&s.page, "Set as target");
    REQUIRE(goTo);
    REQUIRE(sync);
    REQUIRE(target);
    QSignalSpy went(&s.page, &SkyPage::goToRequested), synced(&s.page, &SkyPage::syncRequested), chosen(&s.page, &SkyPage::targetRequested);

    // nothing picked, no mount: nothing to press
    CHECK_FALSE(goTo->isEnabled());
    CHECK_FALSE(sync->isEnabled());
    CHECK_FALSE(target->isEnabled());
    CHECK(s.said("Note").isEmpty());
    s.page.setMountReady(true);
    CHECK_FALSE(goTo->isEnabled());   // (a mount, but where to?)

    // Jupiter picked, no mount: it can be the target, and a line says why the mount's buttons can't be pressed
    s.page.setMountReady(false);
    s.click(s.at("Jupiter"));
    CHECK_FALSE(goTo->isEnabled());
    CHECK_FALSE(sync->isEnabled());
    CHECK(target->isEnabled());
    CHECK(s.said("Note") == "No mount is connected.");
    goTo->click();
    CHECK(went.count() == 0);

    // with a mount: Go to and Sync, with Jupiter's place of date as the site sees it now
    s.page.setMountReady(true);
    CHECK(goTo->isEnabled());
    CHECK(sync->isEnabled());
    CHECK(s.said("Note").isEmpty());
    const auto now = analysis::bodyState(Body::Jupiter, kOct2026, kGreenwich);
    goTo->click();
    REQUIRE(went.count() == 1);
    CHECK(went[0][0].toString() == "Jupiter");
    CHECK(went[0][1].toDouble() == now.ra);
    CHECK(went[0][2].toDouble() == now.dec);
    sync->click();
    REQUIRE(synced.count() == 1);
    CHECK(synced[0][0].toString() == "Jupiter");
    CHECK(synced[0][1].toDouble() == now.ra);
    CHECK(synced[0][2].toDouble() == now.dec);
    target->click();
    REQUIRE(chosen.count() == 1);
    CHECK(chosen[0][0].toString() == "Jupiter");

    // the chart at another time of the night: the column follows the chart, the mount still goes where Jupiter is now
    view->setTime(kOct2026 - 0.1);
    CHECK(s.page.fact("Altitude") != "39.5°");
    CHECK(s.said("Note") == QString("The chart shows %1. Go to and Sync use where Jupiter is now.").arg(clockText(kOct2026 - 0.1)));
    goTo->click();
    REQUIRE(went.count() == 2);
    CHECK(went[1][1].toDouble() == now.ra);
    CHECK(went[1][2].toDouble() == now.dec);
    // and the clock moves on: half an hour later it is where it is then
    s.now = kOct2026 + 0.5 / 24;
    const auto then = analysis::bodyState(Body::Jupiter, s.now, kGreenwich);
    sync->click();
    REQUIRE(synced.count() == 2);
    CHECK(synced[1][1].toDouble() == then.ra);
    CHECK(synced[1][2].toDouble() == then.dec);
    CHECK(then.ra != now.ra);
    s.now = kOct2026;
    view->followClock();
    CHECK(s.said("Note").isEmpty());
    CHECK(s.page.fact("Altitude") == "39.5°");

    // a star: the mount can go to it, but it is no target for the Capture tab
    s.click(s.at("Capella"));
    CHECK(goTo->isEnabled());
    CHECK_FALSE(target->isEnabled());
    goTo->click();
    REQUIRE(went.count() == 3);
    CHECK(went[2][0].toString() == "Capella");
    const auto capella = view->object("Capella");
    CHECK(went[2][1].toDouble() == capella->ra);
    CHECK(went[2][2].toDouble() == capella->dec);
    double ra = analysis::findStar("Capella")->ra, dec = analysis::findStar("Capella")->dec;
    analysis::j2000ToDate(ra, dec, kOct2026);
    CHECK(analysis::separationDeg(capella->ra, capella->dec, ra, dec) * 3600 < 21);   // (of date, but for the aberration)
    target->click();
    CHECK(chosen.count() == 1);

    // below the horizon now: not for the mount, whatever the chart shows; still a target to set
    view->pick("Sun");
    CHECK(s.said("Picked") == "Sun");
    CHECK(s.said("Kind") == "The Sun");
    CHECK_FALSE(goTo->isEnabled());
    CHECK_FALSE(sync->isEnabled());
    CHECK(s.said("Note") == "Sun is below the horizon now.");
    CHECK(target->isEnabled());
    target->click();
    REQUIRE(chosen.count() == 2);
    CHECK(chosen[1][0].toString() == "Sun");
    view->setTime(kOct2026 + 0.25);   // (the chart at 11:30, the Sun well up on it: the clock still says before dawn)
    CHECK(view->positionOf("Sun"));
    CHECK_FALSE(goTo->isEnabled());
    s.now = kOct2026 + 0.25;          // and when it is 11:30
    view->followClock();
    CHECK(goTo->isEnabled());
    CHECK(s.said("Note").isEmpty());

    // the mount goes away
    s.page.setMountReady(false);
    CHECK_FALSE(goTo->isEnabled());
    CHECK_FALSE(sync->isEnabled());
    CHECK(s.said("Note") == "No mount is connected.");
}

TEST_CASE("sky: each layer of the chart can be left out, and the mount and the target are marked on it", "[app][sky]") {
    Shown s;
    SkyView* view = s.view;
    const QImage whole = s.picture();
    const std::pair<const char*, SkyView::Layer> layers[] = {{"Constellation lines", SkyView::Layer::ConstellationLines},
                                                             {"Constellation names", SkyView::Layer::ConstellationNames},
                                                             {"Star names", SkyView::Layer::StarNames},
                                                             {"Ecliptic", SkyView::Layer::Ecliptic},
                                                             {"Altitude circles", SkyView::Layer::AltitudeCircles}};
    QImage before = whole;
    for (const auto& [text, layer] : layers) {
        CAPTURE(text);
        auto* box = checkBox(&s.page, text);
        REQUIRE(box);
        CHECK(box->isChecked());
        CHECK(view->shown(layer));
        box->click();
        CHECK_FALSE(view->shown(layer));
        const QImage without = s.picture();
        CHECK(without != before);   // something went
        CAPTURE(drawn(before), drawn(without));
        CHECK(drawn(without) < drawn(before) - 100);
        before = without;
    }
    // the stars and the planets are all that is left: still a sky
    CAPTURE(drawn(before));
    CHECK(drawn(before) > 4000);
    CHECK(alike(before.pixelColor(s.at("Jupiter").toPoint()), kJupiter));
    for (const auto& [text, layer] : layers) checkBox(&s.page, text)->click();
    CHECK(s.picture() == whole);   // and back: the same picture

    // where the mount points: a green reticle, there only while it is said
    const auto mars = view->object("Mars");
    const QPointF at = s.at("Mars");
    CHECK_FALSE(ringed(whole, at, 11, theme::kGood));
    s.page.setMountPointing(mars->ra, mars->dec);
    CHECK(ringed(s.picture(), at, 11, theme::kGood));
    s.page.setMountPointing(std::nullopt, std::nullopt);
    CHECK(s.picture() == whole);
    s.page.setMountPointing(12.0, -80.0);   // (below Greenwich's horizon: nothing to mark)
    CHECK(s.picture() == whole);
    s.page.setMountPointing(std::nullopt, std::nullopt);

    // the target: an amber ring, whatever the case of its name; none for a name that is nothing
    CHECK_FALSE(ringed(whole, at, 14, theme::kAccent));
    s.page.setTarget("mars");
    CHECK(view->target() == "mars");
    CHECK(ringed(s.picture(), at, 14, theme::kAccent));
    s.page.setTarget("Auto");
    CHECK(s.picture() == whole);
    s.page.setTarget("Capella");
    CHECK(ringed(s.picture(), s.at("Capella"), 14, theme::kAccent));
    s.page.setTarget("");
    CHECK(s.picture() == whole);
}

TEST_CASE("sky: without a site there is no chart, and a button to set one", "[app][sky]") {
    Shown s(false);
    SkyView* view = s.view;
    CHECK_FALSE(view->site());
    // the message and nothing else: a little text on the ground
    const QImage image = s.picture();
    int lit = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) lit += image.pixelColor(x, y) != theme::kGround;
    CAPTURE(lit);
    CHECK(lit > 200);
    CHECK(lit < 4000);
    CHECK(image.pixelColor(20, 20) == theme::kGround);
    CHECK(image.pixelColor(image.width() / 2, image.height() / 4) == theme::kGround);
    CHECK_FALSE(view->object("Jupiter"));
    CHECK_FALSE(view->positionOf("Jupiter"));
    CHECK(view->textAt(s.middle()).isEmpty());
    QSignalSpy picked(view, &SkyView::objectPicked);
    s.click(s.middle());
    s.wheel(s.middle(), 3);
    view->pick("Jupiter");
    CHECK(picked.count() == 0);
    CHECK(view->zoom() == 1.0);

    // the column: nothing to set the time with, nothing picked, the way to the site
    auto* now = button(&s.page, "Now");
    auto* slider = named<QSlider>(&s.page, "Tonight");
    auto* set = button(&s.page, "Set the site");
    REQUIRE(now);
    REQUIRE(slider);
    REQUIRE(set);
    CHECK_FALSE(now->isEnabled());
    CHECK_FALSE(slider->isEnabled());
    CHECK(set->isVisible());
    CHECK(s.said("Time") == "—");
    CHECK(s.said("Picked") == "Nothing yet");
    s.page.setMountReady(true);
    CHECK_FALSE(button(&s.page, "Go to")->isEnabled());
    QSignalSpy asked(&s.page, &SkyPage::siteRequested);
    set->click();
    CHECK(asked.count() == 1);

    // a site: the sky
    s.page.setSite(kGreenwich.latitude, kGreenwich.longitude);
    REQUIRE(view->site());
    CHECK(view->site()->latitude == kGreenwich.latitude);
    CHECK(drawn(s.picture()) > 8000);
    CHECK(view->positionOf("Jupiter"));
    CHECK_FALSE(set->isVisible());
    CHECK(now->isEnabled());
    CHECK(slider->isEnabled());
    CHECK(s.said("Time") == clockText(kOct2026));
    // another site: another sky (from 30° south, 70° west it is the middle of the night, and Jupiter has not risen)
    s.page.setSite(-30.0, -70.0);
    CHECK_FALSE(view->positionOf("Jupiter"));
    CHECK(view->positionOf("Acrux"));
    // half a site is none
    s.page.setSite(kGreenwich.latitude, std::nullopt);
    CHECK_FALSE(view->site());
    CHECK(s.picture() == image);
    CHECK(set->isVisible());
}

TEST_CASE("sky: the wheel zooms about the pointer, a drag moves the chart, a double click puts it back", "[app][sky]") {
    Shown s;
    SkyView* view = s.view;
    QSignalSpy picked(view, &SkyView::objectPicked);
    const QPointF star = s.at("Betelgeuse"), other = s.at("Capella");
    const QImage whole = s.picture();

    // three notches in, at the star: it stays under the pointer, and everything else moves away from it
    s.wheel(star, 3);
    CHECK(view->zoom() == Approx(1.25 * 1.25 * 1.25));
    CHECK(QLineF(s.at("Betelgeuse"), star).length() < 1e-6);
    CHECK(QLineF(s.at("Capella"), star).length() == Approx(QLineF(other, star).length() * view->zoom()).epsilon(1e-6));
    CHECK(view->hoverText().startsWith("Betelgeuse"));   // (the pointer is on it)
    const QImage closer = s.picture();
    CHECK(closer != whole);
    CHECK_FALSE(view->textAt(QPointF(10, 10)).isEmpty());   // the widget's corner is inside the horizon now
    // and out again, at the same place: as it was
    s.wheel(star, -3);
    CHECK(view->zoom() == 1.0);
    CHECK(QLineF(s.at("Betelgeuse"), star).length() < 1e-6);
    CHECK(s.picture() == whole);
    // no further out than the whole sky, no further in than 64 times
    s.wheel(star, -5);
    CHECK(view->zoom() == 1.0);
    CHECK(s.picture() == whole);
    s.wheel(star, 40);
    CHECK(view->zoom() == 64.0);
    CHECK(QLineF(s.at("Betelgeuse"), star).length() < 1e-6);
    view->resetView();
    CHECK(s.picture() == whole);

    // a drag: what was under the pointer goes with it (zoomed in: with the whole sky in view there is nowhere to go)
    s.wheel(star, 4);
    const QPointF from = s.at("Betelgeuse");
    const QPoint grab = from.toPoint(), drop = grab + QPoint(57, -33);
    QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, grab);
    QTest::mouseMove(view, grab + QPoint(20, -10));
    CHECK(QLineF(s.at("Betelgeuse"), from + QPointF(20, -10)).length() < 1e-6);
    QTest::mouseMove(view, drop);
    CHECK(QLineF(s.at("Betelgeuse"), from + QPointF(57, -33)).length() < 1e-6);
    QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, drop);
    CHECK(QLineF(s.at("Betelgeuse"), from + QPointF(57, -33)).length() < 1e-6);
    CHECK(picked.count() == 0);   // a drag is no click, though it began on a star
    // a click there after it is one
    s.click(s.at("Betelgeuse"));
    REQUIRE(picked.count() == 1);
    CHECK(picked[0][0].toString() == "Betelgeuse");
    // a press that hardly moves is a click too
    QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, s.at("Betelgeuse").toPoint());
    QTest::mouseMove(view, s.at("Betelgeuse").toPoint() + QPoint(1, 1));
    QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, s.at("Betelgeuse").toPoint() + QPoint(1, 1));
    CHECK(picked.count() == 2);
    CHECK(QLineF(s.at("Betelgeuse"), from + QPointF(57, -33)).length() < 1e-6);
    // the chart can't be dragged off the widget: its middle stays inside the horizon (dragged far to the right, the
    // eastern horizon is at the middle and the sky to the right of it)
    QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, s.middle().toPoint());
    QTest::mouseMove(view, s.middle().toPoint() + QPoint(3000, 0));
    QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, s.middle().toPoint() + QPoint(3000, 0));
    CHECK(view->textAt(s.middle() + QPointF(8, 0)).startsWith("altitude 0."));
    CHECK(view->textAt(s.middle() - QPointF(8, 0)).isEmpty());

    // a double click: the whole sky again, where it was
    QTest::mouseDClick(view, Qt::LeftButton, Qt::NoModifier, s.middle().toPoint());
    CHECK(view->zoom() == 1.0);
    CHECK(QLineF(s.at("Betelgeuse"), star).length() < 1e-6);
    CHECK(QLineF(s.at("Capella"), other).length() < 1e-6);
    // with the whole sky in view a drag leaves it where it is
    QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, s.middle().toPoint());
    QTest::mouseMove(view, s.middle().toPoint() + QPoint(80, 60));
    QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, s.middle().toPoint() + QPoint(80, 60));
    CHECK(QLineF(s.at("Betelgeuse"), star).length() < 1e-6);
}

TEST_CASE("sky: the time is the clock's while the page shows, or anywhere in tonight; hidden, no timer runs", "[app][sky]") {
    Shown s;
    SkyView* view = s.view;
    auto* now = button(&s.page, "Now");
    auto* slider = named<QSlider>(&s.page, "Tonight");
    REQUIRE(now);
    REQUIRE(slider);
    auto running = [&] {
        int n = 0;
        for (auto* t : s.page.findChildren<QTimer*>()) n += t->isActive();
        return n;
    };
    QSignalSpy changed(view, &SkyView::timeChanged);

    // following the clock: Now is lit, the time is the clock's, and a timer keeps it so
    CHECK(view->followsClock());
    CHECK(now->isChecked());
    CHECK(s.said("Time") == clockText(kOct2026));
    CHECK(s.said("Date").endsWith("05:30 UTC"));
    CHECK(running() == 1);
    for (auto* t : s.page.findChildren<QTimer*>()) {
        CHECK(t->interval() == 2000);
        t->setInterval(20);   // (for the test)
    }
    const QImage before = s.picture();
    s.now = kOct2026 + 10.0 / 1440;
    REQUIRE(waitFor([&] { return changed.count() > 0; }, 5000));
    CHECK(view->time() == s.now);
    CHECK(s.said("Time") == clockText(s.now));
    CHECK(s.picture() != before);   // the sky has turned
    // a clock that stands still makes no work
    changed.clear();
    pump(150);
    CHECK(changed.count() == 0);
    // what the foot of the chart says of the thing under the pointer keeps up with the clock too
    // (the move given to the view itself: a pointer moved through the window system may not have arrived yet, with
    // the clock's timer running this fast)
    const QPoint over = s.at("Jupiter").toPoint();
    QMouseEvent move(QEvent::MouseMove, QPointF(over), view->mapToGlobal(QPointF(over)), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QCoreApplication::sendEvent(view, &move);
    const QString said = view->hoverText();
    CHECK(said.startsWith("Jupiter · "));
    s.now = kOct2026 + 12.0 / 1440;
    REQUIRE(waitFor([&] { return view->time() == s.now; }, 5000));
    CHECK(view->hoverText().startsWith("Jupiter · "));
    CHECK(view->hoverText() != said);   // (it has climbed)
    changed.clear();

    // hidden: nothing runs; shown again: the time it is by then
    s.page.hide();
    CHECK(running() == 0);
    s.now = kOct2026 + 20.0 / 1440;
    pump(100);
    CHECK(changed.count() == 0);
    CHECK(view->time() != s.now);
    s.page.show();
    REQUIRE(QTest::qWaitForWindowExposed(&s.page));
    CHECK(view->time() == s.now);
    CHECK(running() == 1);
    s.now = kOct2026;

    // tonight on the slider: from the sunset before this dawn to the sunrise after it
    now->click();
    const auto night = analysis::night(kOct2026, kGreenwich);
    REQUIRE(night.sunset);
    REQUIRE(night.sunrise);
    CHECK(*night.sunset < kOct2026);
    CHECK(*night.sunrise > kOct2026);
    CHECK(slider->minimum() == 0);
    CHECK(slider->maximum() == std::lround((*night.sunrise - *night.sunset) * 1440));
    CHECK(slider->maximum() > 700);   // (a night of twelve and three quarter hours)
    CHECK(slider->value() == std::lround((kOct2026 - *night.sunset) * 1440));   // the handle is at now
    CHECK(labelWith(&s.page, "Sunset " + clockText(*night.sunset)));
    CHECK(labelWith(&s.page, "Sunrise " + clockText(*night.sunrise)));
    // at its start the Sun is setting in the west: on the horizon
    slider->setValue(0);
    CHECK_FALSE(view->followsClock());
    CHECK_FALSE(now->isChecked());
    CHECK(running() == 0);   // (a moment that stands still needs no timer)
    CHECK(view->time() == Approx(*night.sunset).margin(1e-9));
    CHECK(view->object("Sun")->altitude == Approx(-0.83).margin(0.15));   // (its upper limb on a refracted horizon)
    CHECK(view->object("Sun")->azimuth == Approx(261).margin(4));
    CHECK(s.said("Time") == clockText(*night.sunset));
    // at its end it is rising in the east; in between it is night, with Saturn up and Jupiter not yet
    slider->setValue(slider->maximum());
    CHECK(view->time() == Approx(*night.sunrise).margin(0.5 / 1440));
    CHECK(view->object("Sun")->azimuth == Approx(99).margin(4));
    slider->setValue(slider->maximum() / 2);
    CHECK(view->object("Sun")->altitude < -30);
    CHECK_FALSE(view->positionOf("Jupiter"));
    CHECK(view->positionOf("Saturn"));
    CHECK(s.said("Time") == clockText(*night.sunset + slider->value() / 1440.0));
    // the clock going on doesn't move a chart that was set
    s.now = kOct2026 + 5.0 / 1440;
    pump(100);
    CHECK(view->time() == Approx(*night.sunset + slider->value() / 1440.0).margin(1e-9));

    // Now: the clock again, the handle back where now is
    now->click();
    CHECK(view->followsClock());
    CHECK(now->isChecked());
    CHECK(view->time() == s.now);
    CHECK(running() == 1);
    CHECK(slider->value() == std::lround((s.now - *night.sunset) * 1440));

    // the clock runs past sunrise: the slider is the next night's (at noon: from this evening's sunset, which is to come)
    for (auto* t : s.page.findChildren<QTimer*>()) t->setInterval(20);
    s.now = kOct2026 + 6.5 / 24;
    REQUIRE(waitFor([&] { return view->time() == s.now; }, 5000));
    const auto next = analysis::night(s.now, kGreenwich);
    REQUIRE(next.sunset);
    REQUIRE(next.sunrise);
    CHECK(*next.sunset > s.now);
    CHECK(slider->maximum() == std::lround((*next.sunrise - *next.sunset) * 1440));
    CHECK(slider->value() == 0);   // (now is before it)
    CHECK(labelWith(&s.page, "Sunset " + clockText(*next.sunset)));

    // where the Sun doesn't set (80° north in June) the slider is the next 24 hours
    s.now = 2461212.0;   // 2026-06-20 12:00 UT
    s.page.setSite(80.0, 0.0);
    now->click();
    CHECK(slider->maximum() == 1440);
    CHECK(labelWith(&s.page, "24 hours on"));
    slider->setValue(720);
    CHECK(view->time() == Approx(s.now + 0.5).margin(1e-9));
    CHECK(view->object("Sun")->altitude > 5);   // the midnight Sun
}

// Not part of the normal run ([.] hides it): the Sky page, for the user guide.
//   SLOPCAP_DOCS_DIR=DIR slopcap-app-tests "[docs]"   writes DIR/sky.png and DIR/sky-zoomed.png (with the Focus tab's)
TEST_CASE("docs: the Sky page (screenshot)", "[.][docs]") {
    const QString out = qEnvironmentVariable("SLOPCAP_DOCS_DIR");
    if (out.isEmpty()) SKIP("set SLOPCAP_DOCS_DIR to where the screenshot goes");
    Shown s;
    s.page.resize(1280, 860);
    s.page.setMountReady(true);
    const auto mars = s.view->object("Mars");
    s.page.setMountPointing(mars->ra + 0.3, mars->dec - 6);
    s.page.setTarget("Jupiter");
    s.view->pick("Jupiter");
    pump(100);
    CHECK(s.page.grab().save(out + "/sky.png"));
    s.wheel(s.at("Jupiter"), 6);
    QTest::mouseMove(s.view, s.at("Jupiter").toPoint());
    pump(100);
    CHECK(s.page.grab().save(out + "/sky-zoomed.png"));
}
