#include "app/sky_view.hpp"

#include "analysis/stars.hpp"
#include "app/star_catalogue.hpp"
#include "app/theme.hpp"

#include <QLineF>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iterator>
#include <vector>

namespace slopcap::app {

using analysis::Body;
using analysis::Direction;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180.0;
constexpr double kMaxZoom = 64;
constexpr double kBodyReach = 10, kStarReach = 8;   ///< pixels from the pointer within which a click or the pointer finds one

const QColor kNight{0x07, 0x0a, 0x11}, kDay{0x1b, 0x33, 0x55};   ///< the sky's ground, by the Sun's altitude
const QColor kFigure{0x35, 0x46, 0x66};                          ///< the constellations' lines
const QColor kMoonDark{0x3b, 0x40, 0x4a}, kMoonLit{0xea, 0xe7, 0xda};

/// Every star's catalogue place as a J2000 direction, worked out once for each catalogue (Options → Catalogues).
const std::vector<Direction>& starDirections() {
    static std::vector<Direction> all;
    static int made = -1;
    if (made != analysis::starsGeneration()) {
        made = analysis::starsGeneration();
        all.clear();
        all.reserve(analysis::stars().size());
        for (const auto& s : analysis::stars()) all.push_back(analysis::directionOf(s.ra, s.dec));
    }
    return all;
}

Direction overHorizon(double altitude, double azimuth) {
    const double a = altitude * kDeg, z = azimuth * kDeg;
    return {std::cos(a) * std::cos(z), std::cos(a) * std::sin(z), std::sin(a)};
}

QColor mix(const QColor& a, const QColor& b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t);
}

/// A star's tint from its B-V: blue-white, white, yellow, orange.
QColor starColour(float bv) {
    static const struct {
        float bv;
        QColor colour;
    } stops[] = {{-0.3f, {0xa8, 0xc4, 0xff}}, {0.0f, {0xd6, 0xe2, 0xff}}, {0.4f, {0xff, 0xfb, 0xf2}},
                 {0.8f, {0xff, 0xec, 0xc4}},  {1.3f, {0xff, 0xcf, 0x96}}, {1.9f, {0xff, 0xae, 0x78}}};
    if (bv == analysis::kNoColour) return stops[2].colour;
    for (std::size_t i = 1; i < std::size(stops); ++i)
        if (bv < stops[i].bv) return mix(stops[i - 1].colour, stops[i].colour, (bv - stops[i - 1].bv) / (stops[i].bv - stops[i - 1].bv));
    return stops[std::size(stops) - 1].colour;
}

/// A body's sign on the chart: a disc of its colour, this many pixels in radius (signs, not to scale).
struct Look {
    QColor colour;
    double radius;
};
Look look(Body b) {
    switch (b) {
        case Body::Sun: return {{0xff, 0xd0, 0x50}, 7.5};
        case Body::Moon: return {kMoonLit, 7.5};
        case Body::Mercury: return {{0xb9, 0xb2, 0xa8}, 3.5};
        case Body::Venus: return {{0xff, 0xf6, 0xd6}, 4.5};
        case Body::Mars: return {{0xff, 0x7a, 0x55}, 4.0};
        case Body::Jupiter: return {{0xf2, 0xc4, 0x88}, 5.0};
        case Body::Saturn: return {{0xe8, 0xd2, 0x92}, 4.0};
        case Body::Uranus: return {{0x9a, 0xe2, 0xde}, 3.5};
        case Body::Neptune: return {{0x7d, 0x98, 0xff}, 3.5};
    }
    return {theme::kText, 4.0};
}

/// A star's radius on the chart, pixels.
double starRadius(float magnitude, double zoom) {
    return std::clamp(4.0 - 0.62 * magnitude, 0.6, 5.2) * (1.0 + 0.14 * std::log2(zoom));
}

QString degreesText(double v) { return QString("%1°").arg(v, 0, 'f', 1); }

SkyView::Object bodyObject(const analysis::BodyState& s) {
    SkyView::Object o;
    o.name = analysis::bodyName(s.body);
    o.kind = SkyView::Kind::Body;
    o.ra = s.ra, o.dec = s.dec;
    if (s.sky) o.altitude = s.sky->altitudeDeg, o.azimuth = s.sky->azimuthDeg;
    o.magnitude = s.magnitude;
    return o;
}

SkyView::Object starObject(const analysis::Star& star, const analysis::SkyFrame& frame) {
    SkyView::Object o;
    o.name = QString::fromStdString(star.label());
    o.kind = SkyView::Kind::Star;
    if (star.nameAt) o.designation = QString::fromUtf8(star.designation().data(), static_cast<qsizetype>(star.designation().size()));
    const Direction j2000 = analysis::directionOf(star.ra, star.dec);
    analysis::raDecOf(frame.starOfDate(j2000), o.ra, o.dec);
    const Direction up = frame.starOverHorizon(j2000);
    o.altitude = analysis::altitudeOf(up), o.azimuth = analysis::azimuthOf(up);
    o.magnitude = star.magnitude;
    return o;
}

/// The Moon as it looks: its disc, the part the Sun lights (a fraction `lit` of it) on the side `towardSun` (an angle
/// on the screen, radians).
void drawMoon(QPainter& p, const QPointF& at, double r, double lit, double towardSun) {
    p.save();
    p.translate(at);
    p.rotate(towardSun / kDeg);   // the Sun is along +x now
    p.setPen(Qt::NoPen);
    p.setBrush(kMoonDark);
    p.drawEllipse(QPointF(0, 0), r, r);
    QPainterPath path;
    path.moveTo(0, -r);
    path.arcTo(QRectF(-r, -r, 2 * r, 2 * r), 90, -180);   // the lit limb, from the top round the Sun's side to the foot
    const double k = 1.0 - 2.0 * std::clamp(lit, 0.0, 1.0);   // and back along the terminator: half an ellipse
    for (int i = 1; i <= 24; ++i) path.lineTo(k * r * std::sin(i * kPi / 24), r * std::cos(i * kPi / 24));
    path.closeSubpath();
    p.setBrush(kMoonLit);
    p.drawPath(path);
    p.restore();
}

}  // namespace

struct SkyView::Sky {
    struct Placed {
        analysis::BodyState state;
        Direction up;
    };
    analysis::SkyFrame frame;
    int catalogue = -1;                      ///< the star catalogue's generation these were placed from
    std::vector<Direction> stars;            ///< over the horizon, in the catalogue's order
    std::vector<Placed> bodies;              ///< in kAllBodies' order
    std::vector<Direction> ecliptic;         ///< every two degrees along it
    std::vector<Direction> constellations;   ///< where each one's name goes
    const Placed& body(Body b) const {
        return *std::find_if(bodies.begin(), bodies.end(), [b](const Placed& p) { return p.state.body == b; });
    }
};

SkyView::SkyView(QWidget* parent) : QWidget(parent), tick_(this) {
    clock_ = [] { return analysis::julianDate(std::chrono::system_clock::now()); };
    jd_ = clock_();
    setMinimumSize(320, 320);
    setMouseTracking(true);
    setAccessibleName("Sky chart");
    tick_.setInterval(2000);
    connect(&tick_, &QTimer::timeout, this, [this] { moment(clock_()); });
    // the stars downloaded, or removed: drawn again from the new catalogue (sky() notices it)
    connect(&StarCatalogueFiles::stars(), &StarCatalogueFiles::changed, this, [this] {
        if (pointer_) hover_ = textAt(*pointer_);
        update();
    });
}

// ---------------------------------------------------------------- the moment and the site

const SkyView::Sky& SkyView::sky() const {
    if (sky_ && sky_->catalogue == analysis::starsGeneration()) return *sky_;
    auto s = std::make_shared<Sky>();
    s->frame = analysis::skyFrame(jd_, *site_);
    s->catalogue = analysis::starsGeneration();
    const auto& places = starDirections();
    s->stars.reserve(places.size());
    for (const auto& d : places) s->stars.push_back(s->frame.starOverHorizon(d));   // one matrix each
    for (const Body b : analysis::kAllBodies) {
        const auto state = analysis::bodyState(b, jd_, site_);
        s->bodies.push_back({state, overHorizon(state.sky->altitudeDeg, state.sky->azimuthDeg)});
    }
    // the ecliptic: the equator tilted by the obliquity (J2000's: it changes by under an arcminute in a century)
    const double tilt = 23.4392911 * kDeg;
    for (int longitude = 0; longitude <= 360; longitude += 2) {
        const double l = longitude * kDeg;
        s->ecliptic.push_back(s->frame.starOverHorizon({std::cos(l), std::sin(l) * std::cos(tilt), std::sin(l) * std::sin(tilt)}));
    }
    for (const auto& c : analysis::constellations())
        s->constellations.push_back(s->frame.starOverHorizon(analysis::directionOf(c.labelRa, c.labelDec)));
    sky_ = std::move(s);
    return *sky_;
}

void SkyView::moment(double jdUtc, bool say) {
    if (jdUtc == jd_ && !say) return;
    jd_ = jdUtc;
    sky_.reset();
    if (pointer_) hover_ = textAt(*pointer_);   // (what is under the pointer has moved on with the sky)
    update();
    emit timeChanged(jd_);
}

void SkyView::setSite(std::optional<double> latitude, std::optional<double> longitude) {
    std::optional<analysis::Site> where;
    if (latitude && longitude) where = analysis::Site{*latitude, *longitude};
    if (where.has_value() == site_.has_value() && (!where || (where->latitude == site_->latitude && where->longitude == site_->longitude))) return;
    site_ = where;
    sky_.reset();
    hover_.clear();
    update();
}

void SkyView::setTime(double jdUtc) {
    follow_ = false;
    tick_.stop();
    moment(jdUtc, true);
}

void SkyView::followClock() {
    follow_ = true;
    if (isVisible()) tick_.start();
    moment(clock_(), true);
}

void SkyView::setClock(std::function<double()> jdNow) {
    clock_ = std::move(jdNow);
    if (follow_) moment(clock_(), true);
}

void SkyView::showEvent(QShowEvent*) {
    if (!follow_) return;
    moment(clock_());   // (the time it was hidden for)
    tick_.start();
}

void SkyView::hideEvent(QHideEvent*) {
    tick_.stop();
    pointer_.reset();
    hover_.clear();
}

void SkyView::setMountPointing(std::optional<double> raHours, std::optional<double> decDegrees) {
    std::optional<Direction> to;
    if (raHours && decDegrees) to = analysis::directionOf(*raHours, *decDegrees);
    const bool same = to.has_value() == mount_.has_value() && (!to || (to->x == mount_->x && to->y == mount_->y && to->z == mount_->z));
    mount_ = to;
    if (!same) update();
}

void SkyView::setTarget(const QString& name) {
    if (name.trimmed() == target_) return;
    target_ = name.trimmed();
    update();
}

void SkyView::setShown(Layer layer, bool on) {
    bool& flag = shown_[static_cast<int>(layer)];
    if (flag == on) return;
    flag = on;
    update();
}

// ---------------------------------------------------------------- what is where

std::optional<SkyView::Object> SkyView::object(const QString& name, std::optional<double> jdUtc) const {
    if (!site_ || name.trimmed().isEmpty()) return std::nullopt;
    const double at = jdUtc.value_or(jd_);
    const std::string text = name.toStdString();
    if (const auto body = analysis::bodyFromName(text))
        return bodyObject(at == jd_ ? sky().body(*body).state : analysis::bodyState(*body, at, site_));
    if (const auto* star = analysis::findStar(text)) return starObject(*star, at == jd_ ? sky().frame : analysis::skyFrame(at, *site_));
    return std::nullopt;
}

void SkyView::pick(const QString& name) { setPicked(object(name)); }

void SkyView::setPicked(const std::optional<Object>& o) {
    const QString name = o ? o->name : QString();
    const bool other = name != picked_;
    picked_ = name;
    update();
    if (other) emit pickChanged();
    if (o) emit objectPicked(o->name, o->kind, o->ra, o->dec);
}

std::optional<QPointF> SkyView::positionOf(const QString& name) const {
    const auto o = object(name);
    if (!o || o->altitude <= 0) return std::nullopt;
    return toWidget(overHorizon(o->altitude, o->azimuth));
}

double SkyView::radius() const { return std::max(60.0, std::min(width(), height()) / 2.0 - 26.0); }

QPointF SkyView::toWidget(const Direction& d) const {
    // stereographic, from the nadir on to the horizon's plane: the zenith at the origin, the horizon at radius 1;
    // east (y) to the left and north (x) up
    const double k = 1.0 / (1.0 + d.z);
    return QPointF(width() / 2.0, height() / 2.0) + (QPointF(-d.y * k, -d.x * k) - centre_) * (radius() * zoom_);
}

std::optional<Direction> SkyView::fromWidget(const QPointF& pos) const {
    const QPointF chart = centre_ + (pos - QPointF(width() / 2.0, height() / 2.0)) / (radius() * zoom_);
    const double r2 = chart.x() * chart.x() + chart.y() * chart.y();
    if (r2 > 1.0) return std::nullopt;
    const double up = (1.0 - r2) / (1.0 + r2);
    return Direction{-chart.y() * (1.0 + up), -chart.x() * (1.0 + up), up};
}

double SkyView::faintest() const { return std::min(6.7, 5.5 + 1.2 * std::log2(zoom_)); }

std::optional<SkyView::Object> SkyView::objectNear(const QPointF& pos, bool anyStar) const {
    if (!site_) return std::nullopt;
    const Sky& s = sky();
    // a body before a star: the planets are what the chart is for, and a faint star beside one would take the click
    const Sky::Placed* body = nullptr;
    double nearest = kBodyReach;
    for (const auto& b : s.bodies) {
        if (b.up.z <= 0) continue;
        const double away = QLineF(toWidget(b.up), pos).length();
        if (away <= nearest) nearest = away, body = &b;
    }
    if (body) return bodyObject(body->state);

    const auto all = analysis::stars();
    const analysis::Star* star = nullptr;
    nearest = kStarReach;
    const double limit = faintest();
    for (std::size_t i = 0; i < all.size() && all[i].magnitude <= limit; ++i) {
        if (s.stars[i].z <= 0) continue;
        const QPointF at = toWidget(s.stars[i]);
        if (std::abs(at.x() - pos.x()) > kStarReach || std::abs(at.y() - pos.y()) > kStarReach) continue;
        const double away = QLineF(at, pos).length();
        if (away >= nearest) continue;   // (of two at one place the brighter, which comes first)
        // to click on, a star its name finds again: not one with neither name nor designation, nor the fainter of a
        // pair under one designation
        if (!anyStar && ((!all[i].nameAt && !all[i].designationAt) || analysis::findStar(all[i].label()) != &all[i])) continue;
        nearest = away, star = &all[i];
    }
    if (!star) return std::nullopt;
    return starObject(*star, s.frame);
}

QString SkyView::textAt(const QPointF& pos) const {
    if (!site_) return {};
    if (const auto o = objectNear(pos, true)) {
        QString text = o->name;
        if (!o->designation.isEmpty()) text += " · " + o->designation;
        return text + QString(" · magnitude %1 · altitude %2 · azimuth %3").arg(o->magnitude, 0, 'f', 1).arg(degreesText(o->altitude), degreesText(o->azimuth));
    }
    if (const auto d = fromWidget(pos))
        return QString("altitude %1 · azimuth %2").arg(degreesText(analysis::altitudeOf(*d)), degreesText(analysis::azimuthOf(*d)));
    return {};
}

// ---------------------------------------------------------------- the pointer

void SkyView::clampCentre() {
    // the middle of the widget stays inside the horizon, and at zoom 1 the chart stays where it is
    const double limit = std::min(1.0, 2.0 * (1.0 - 1.0 / zoom_));
    const double length = std::hypot(centre_.x(), centre_.y());
    if (length > limit) centre_ *= length > 0 ? limit / length : 0.0;
}

void SkyView::resetView() {
    zoom_ = 1;
    centre_ = {0, 0};
    update();
}

void SkyView::hover(const QPointF& pos) {
    pointer_ = pos;
    const QString text = textAt(pos);
    setCursor(objectNear(pos, false) ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (text == hover_) return;
    hover_ = text;
    update();
}

void SkyView::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    pressed_ = true, dragging_ = false;
    pressAt_ = e->position(), centreAtPress_ = centre_;
}

void SkyView::mouseMoveEvent(QMouseEvent* e) {
    if (!pressed_) return hover(e->position());
    const QPointF moved = e->position() - pressAt_;
    if (!dragging_ && moved.manhattanLength() < 4) return;   // (a click with an unsteady hand is a click)
    dragging_ = true;
    setCursor(Qt::ClosedHandCursor);
    centre_ = centreAtPress_ - moved / (radius() * zoom_);   // what was under the pointer stays under it
    clampCentre();
    update();
}

void SkyView::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || !pressed_) return;
    pressed_ = false;
    if (!dragging_) {   // a click: on empty sky it changes nothing
        if (const auto o = objectNear(e->position(), false)) setPicked(o);
    }
    dragging_ = false;
    hover(e->position());
}

void SkyView::mouseDoubleClickEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton) resetView();
}

void SkyView::wheelEvent(QWheelEvent* e) {
    const double steps = e->angleDelta().y() / 120.0;
    if (!site_ || steps == 0) return;
    double to = std::clamp(zoom_ * std::pow(1.25, steps), 1.0, kMaxZoom);
    if (to < 1.0 + 1e-9) to = 1.0;   // (as many notches out as in is the whole sky again, to the last bit)
    // the chart's point under the pointer stays under it
    const QPointF off = (e->position() - QPointF(width() / 2.0, height() / 2.0)) / radius();
    centre_ += off / zoom_ - off / to;
    zoom_ = to;
    clampCentre();
    hover(e->position());
    update();
    e->accept();
}

void SkyView::leaveEvent(QEvent*) {
    pointer_.reset();
    if (hover_.isEmpty()) return;
    hover_.clear();
    update();
}

// ---------------------------------------------------------------- the picture

void SkyView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), theme::kGround);
    QFont text = font();
    if (!site_) {   // no horizon to draw the sky over
        text.setPixelSize(14);
        p.setFont(text);
        p.setPen(theme::kDim);
        p.drawText(rect(), Qt::AlignCenter, "Set the site in Options");
        return;
    }
    const Sky& s = sky();
    const auto all = analysis::stars();
    const double scale = radius() * zoom_;
    const QPointF zenith = QPointF(width() / 2.0, height() / 2.0) - centre_ * scale;
    const QRectF seen = QRectF(rect()).adjusted(-8, -8, 8, 8);
    auto up = [](const Direction& d) { return d.z > 0; };
    // a name beside its star or planet: to the right of it, but in the west of the chart to the left, where the
    // horizon would cut it off
    auto name = [&](const QPointF& at, double gap, const QString& words) {
        if (at.x() - zenith.x() > 0.6 * scale) p.drawText(QRectF(at.x() - gap - 300, at.y() - 9, 300, 18), Qt::AlignRight | Qt::AlignVCenter, words);
        else p.drawText(QRectF(at.x() + gap, at.y() - 9, 300, 18), Qt::AlignLeft | Qt::AlignVCenter, words);
    };

    // the sky inside the horizon: black by night, a dull blue while the Sun is up
    QPainterPath horizon;
    horizon.addEllipse(zenith, scale, scale);
    p.fillPath(horizon, mix(kNight, kDay, (analysis::altitudeOf(s.body(Body::Sun).up) + 18.0) / 18.0));
    p.save();
    p.setClipPath(horizon);
    p.setBrush(Qt::NoBrush);

    text.setPixelSize(10);
    p.setFont(text);
    if (shown(Layer::AltitudeCircles)) {
        for (const int altitude : {30, 60}) {   // (a little lighter than the sky, by night and by day)
            const double r = scale * std::tan((90 - altitude) / 2.0 * kDeg);
            p.setPen(QPen(QColor(255, 255, 255, 30), 1));
            p.drawEllipse(zenith, r, r);
            p.setPen(QColor(255, 255, 255, 110));
            p.drawText(QRectF(zenith.x() + 4, zenith.y() + r - 16, 40, 14), Qt::AlignLeft | Qt::AlignVCenter, QString("%1°").arg(altitude));
        }
    }
    if (shown(Layer::Ecliptic)) {
        p.setPen(QPen(theme::kAccentLine, 1.2, Qt::DashLine));
        for (std::size_t i = 1; i < s.ecliptic.size(); ++i)
            if (s.ecliptic[i - 1].z > -0.2 && s.ecliptic[i].z > -0.2 && (up(s.ecliptic[i - 1]) || up(s.ecliptic[i])))
                p.drawLine(toWidget(s.ecliptic[i - 1]), toWidget(s.ecliptic[i]));
    }
    if (shown(Layer::ConstellationLines)) {
        p.setPen(QPen(kFigure, 1));
        for (const auto& c : analysis::constellations())
            for (const auto& line : c.lines()) {
                const Direction &a = s.stars[line.from], &b = s.stars[line.to];
                if ((!up(a) && !up(b)) || a.z < -0.4 || b.z < -0.4) continue;   // (the horizon cuts one that crosses it)
                p.drawLine(toWidget(a), toWidget(b));
            }
    }
    if (shown(Layer::ConstellationNames)) {
        QFont spaced = text;
        spaced.setLetterSpacing(QFont::AbsoluteSpacing, 1.2);
        p.setFont(spaced);
        p.setPen(theme::kGrey);
        const auto figures = analysis::constellations();
        for (std::size_t i = 0; i < figures.size(); ++i) {
            // (with the whole sky in view, the lesser ones' names would only crowd it)
            if (!up(s.constellations[i]) || (figures[i].rank > 2 && zoom_ < 1.5)) continue;
            const QPointF at = toWidget(s.constellations[i]);
            if (seen.contains(at)) p.drawText(QRectF(at.x() - 100, at.y() - 8, 200, 16), Qt::AlignCenter, QString(figures[i].name).toUpper());
        }
        p.setFont(text);
    }

    // the stars, the faint ones first so that a bright one lies over its neighbours
    const double limit = faintest();
    const auto count = static_cast<std::size_t>(
        std::upper_bound(all.begin(), all.end(), limit, [](double m, const analysis::Star& star) { return m < star.magnitude; }) - all.begin());
    p.setPen(Qt::NoPen);
    for (std::size_t i = count; i-- > 0;) {
        if (!up(s.stars[i])) continue;
        const QPointF at = toWidget(s.stars[i]);
        if (!seen.contains(at)) continue;
        const double r = starRadius(all[i].magnitude, zoom_);
        QColor colour = starColour(all[i].colour);
        if (r < 1.0) colour.setAlphaF(0.55 + 0.45 * r);   // the faintest are dim as well as small
        p.setBrush(colour);
        p.drawEllipse(at, r, r);
    }
    if (shown(Layer::StarNames)) {
        // the names of the brightest: more of them the closer one looks
        const double named = 1.6 + 1.6 * std::log2(zoom_);
        p.setPen(theme::kMuted);
        for (std::size_t i = 0; i < count && all[i].magnitude <= named; ++i) {
            if (!all[i].nameAt || !up(s.stars[i])) continue;
            const QPointF at = toWidget(s.stars[i]);
            if (!seen.contains(at)) continue;
            name(at, starRadius(all[i].magnitude, zoom_) + 4, QString::fromLatin1(all[i].name().data(), static_cast<qsizetype>(all[i].name().size())));
        }
    }

    // the Sun, the Moon and the planets: signs with their names
    text.setPixelSize(12);
    text.setWeight(QFont::DemiBold);
    p.setFont(text);
    const Direction& sun = s.body(Body::Sun).up;
    for (const auto& b : s.bodies) {
        if (!up(b.up)) continue;
        const QPointF at = toWidget(b.up);
        if (!seen.contains(at)) continue;
        const Look l = look(b.state.body);
        if (b.state.body == Body::Moon) {
            // which way the Sun is from the Moon, on the chart: along the great circle to it
            const double along = sun.x * b.up.x + sun.y * b.up.y + sun.z * b.up.z;
            const Direction toSun{sun.x - along * b.up.x, sun.y - along * b.up.y, sun.z - along * b.up.z};
            const QPointF step = toWidget({b.up.x + 0.02 * toSun.x, b.up.y + 0.02 * toSun.y, b.up.z + 0.02 * toSun.z}) - at;
            drawMoon(p, at, l.radius, b.state.illuminated, std::atan2(step.y(), step.x()));
        } else {
            if (b.state.body == Body::Saturn) {   // its rings: a stroke across the disc
                p.save();
                p.translate(at);
                p.rotate(-20);
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(l.colour, 1.3));
                p.drawEllipse(QPointF(0, 0), l.radius * 2.1, l.radius * 0.7);
                p.restore();
            }
            p.setPen(QPen(theme::kGround, 1));
            p.setBrush(l.colour);
            p.drawEllipse(at, l.radius, l.radius);
        }
        p.setPen(theme::kText);
        name(at, l.radius + 6, analysis::bodyName(b.state.body));
    }

    // where the mount points, the target, what was picked
    p.setBrush(Qt::NoBrush);
    if (mount_) {
        if (const Direction to = s.frame.overHorizon(*mount_); up(to)) {
            const QPointF at = toWidget(to);
            p.setPen(QPen(theme::kGood, 1.6));
            p.drawEllipse(at, 11, 11);
            for (const QPointF& d : {QPointF(1, 0), QPointF(-1, 0), QPointF(0, 1), QPointF(0, -1)}) p.drawLine(at + d * 11, at + d * 17);
            text.setPixelSize(10);
            p.setFont(text);
            p.drawText(QPointF(at.x() + 14, at.y() - 12), "Mount");
        }
    }
    if (const auto at = positionOf(target_)) {
        p.setPen(QPen(theme::kAccent, 1.8));
        p.drawEllipse(*at, 14, 14);
    }
    if (const auto at = positionOf(picked_)) {
        p.setPen(QPen(theme::kText, 1.2));
        p.drawEllipse(*at, 9, 9);
    }
    p.restore();

    // the horizon and its four points: north up, east to the left
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(theme::kControlLine, 1.5));
    p.drawEllipse(zenith, scale, scale);
    text.setPixelSize(13);
    text.setWeight(QFont::DemiBold);
    p.setFont(text);
    const struct {
        const char* letter;
        QPointF way;
    } points[] = {{"N", {0, -1}}, {"E", {-1, 0}}, {"S", {0, 1}}, {"W", {1, 0}}};
    for (const auto& point : points) {
        const QPointF at = zenith + point.way * (scale + 13);
        p.setPen(point.letter[0] == 'N' ? theme::kText : theme::kMuted);
        p.drawText(QRectF(at.x() - 12, at.y() - 10, 24, 20), Qt::AlignCenter, point.letter);
    }

    // what is under the pointer, and how far in the chart is
    QFont mono = theme::monoFont();
    mono.setPixelSize(11);
    p.setFont(mono);
    p.setPen(theme::kText);
    p.drawText(QRectF(10, height() - 24, width() - 20, 18), Qt::AlignLeft | Qt::AlignVCenter, hover_);
    if (analysis::stars().empty()) {   // (the stars are an optional download)
        p.setPen(theme::kDim);
        p.drawText(QRectF(10, 6, width() - 20, 18), Qt::AlignLeft | Qt::AlignVCenter, "No stars: Options → Catalogues");
    }
    if (zoom_ > 1) {
        p.setPen(theme::kDim);
        p.drawText(QRectF(10, 6, width() - 20, 18), Qt::AlignRight | Qt::AlignVCenter, QString("×%1 · double click: the whole sky").arg(zoom_, 0, 'f', 1));
    }
}

}  // namespace slopcap::app
