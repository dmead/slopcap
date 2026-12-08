#include "app/framing_view.hpp"

#include "app/theme.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace slopcap::app {

using analysis::SkyOffset;

FramingView::FramingView(QWidget* parent) : QWidget(parent) {
    setMinimumSize(320, 320);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setMouseTracking(false);
}

void FramingView::setPicture(const QImage& picture, const SkyOffset& centre, double arcsecPerPixel, const QString& why) {
    const bool first = picture_.isNull() && why_.isEmpty();
    picture_ = picture;
    pictureCentre_ = centre;
    arcsecPerPixel_ = arcsecPerPixel > 0 ? arcsecPerPixel : 1;
    why_ = why;
    if (first) fit(fitAcross_);
    update();
}

void FramingView::setFrame(const analysis::FrameGeometry& frame) {
    frame_ = frame;
    update();
}

void FramingView::setFrameCentre(const SkyOffset& centre) {
    frameCentre_ = centre;
    update();
}

void FramingView::setMarkers(const std::vector<Marker>& markers) {
    markers_ = markers;
    update();
}

void FramingView::setMount(const std::optional<SkyOffset>& at) {
    mount_ = at;
    update();
}

void FramingView::setTiles(const std::vector<std::array<SkyOffset, 4>>& tiles) {
    tiles_ = tiles;
    update();
}

void FramingView::fit(double acrossArcsec) {
    fitAcross_ = acrossArcsec;
    const double across = acrossArcsec > 0 ? acrossArcsec : picture_.isNull() ? 3600 : picture_.width() * arcsecPerPixel_;
    scale_ = std::max(1, std::min(width(), height()) - 16) / std::max(1.0, across);
    viewCentre_ = acrossArcsec > 0 ? SkyOffset{} : pictureCentre_;
    update();
}

void FramingView::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    fit(fitAcross_);
}

QPointF FramingView::screenOf(const SkyOffset& at) const {
    // east to the left, north up
    return {width() / 2.0 - (at.east - viewCentre_.east) * scale_, height() / 2.0 - (at.north - viewCentre_.north) * scale_};
}

SkyOffset FramingView::skyOf(const QPointF& s) const {
    return {viewCentre_.east - (s.x() - width() / 2.0) / scale_, viewCentre_.north - (s.y() - height() / 2.0) / scale_};
}

void FramingView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.fillRect(rect(), QColor(0x05, 0x06, 0x08));
    QFont f = theme::monoFont();
    f.setPixelSize(11);
    p.setFont(f);
    if (!picture_.isNull()) {
        const double w = picture_.width() * arcsecPerPixel_ * scale_, h = picture_.height() * arcsecPerPixel_ * scale_;
        const QPointF c = screenOf(pictureCentre_);
        p.drawImage(QRectF(c.x() - w / 2, c.y() - h / 2, w, h), picture_);
    } else if (!why_.isEmpty()) {
        p.setPen(theme::kDim);
        p.drawText(rect().adjusted(20, 20, -20, -20), Qt::AlignCenter | Qt::TextWordWrap, why_);
    }
    // a mosaic's tiles
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(0x6a, 0xa8, 0xff, 160), 1, Qt::DashLine));
    for (const auto& t : tiles_) {
        QPolygonF poly;
        for (const auto& c : t) poly << screenOf(c);
        p.drawPolygon(poly);
    }
    // what is in the picture
    for (const auto& m : markers_) {
        const QPointF at = screenOf(m.at);
        double r = std::max(2.5, m.radiusArcsec * scale_);
        if (m.outline) {   // an ellipse traced on the sky, so that it lies as the sky does in the view
            const double pa = m.angleDeg * 3.14159265358979323846 / 180;
            const double ue = std::sin(pa), un = std::cos(pa), ve = std::cos(pa), vn = -std::sin(pa);   // long axis, short axis
            QPolygonF poly;
            for (int i = 0; i < 72; ++i) {
                const double t = i * 3.14159265358979323846 / 36, a = m.radiusArcsec * std::cos(t), b = m.minorArcsec * std::sin(t);
                poly << screenOf({m.at.east + a * ue + b * ve, m.at.north + a * un + b * vn});
            }
            p.setPen(QPen(m.colour, 1.2));
            p.setBrush(Qt::NoBrush);
            p.drawPolygon(poly);
            r = std::max(2.5, poly.boundingRect().right() - at.x());
        } else {
            p.setPen(QPen(m.colour, 1.2));
            p.setBrush(m.radiusArcsec > 0 ? QBrush(QColor(m.colour.red(), m.colour.green(), m.colour.blue(), 60)) : QBrush(m.colour));
            p.drawEllipse(at, r, r);
        }
        if (!m.name.isEmpty()) {   // (with a dark edge: names sit on bright nebulae and on the Sun)
            const QPointF t = at + QPointF(r + 4, 4);
            p.setPen(QColor(0, 0, 0, 200));
            for (const QPointF d : {QPointF(-1, 0), QPointF(1, 0), QPointF(0, -1), QPointF(0, 1)}) p.drawText(t + d, m.name);
            p.setPen(m.colour);
            p.drawText(t, m.name);
        }
    }
    // where the mount points
    if (mount_) {
        const QPointF at = screenOf(*mount_);
        p.setPen(QPen(theme::kGood, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(at, 10, 10);
        p.drawLine(at + QPointF(-16, 0), at + QPointF(-5, 0));
        p.drawLine(at + QPointF(5, 0), at + QPointF(16, 0));
        p.drawLine(at + QPointF(0, -16), at + QPointF(0, -5));
        p.drawLine(at + QPointF(0, 5), at + QPointF(0, 16));
        p.drawText(at + QPointF(14, -10), "Mount");
    }
    // the camera's frame, with a mark at its top (the top of the picture it will take)
    if (frame_.width > 0 && frame_.height > 0) {
        const auto c = analysis::frameCorners(frame_, frameCentre_);
        QPolygonF poly;
        for (const auto& k : c) poly << screenOf(k);
        // a dark line under the bright one: it shows on the Sun's orange and on the Moon's highlands alike
        p.setPen(QPen(QColor(0, 0, 0, 170), 4));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(poly);
        p.setPen(QPen(theme::kAccent, 2));
        p.setBrush(QColor(theme::kAccent.red(), theme::kAccent.green(), theme::kAccent.blue(), 25));
        p.drawPolygon(poly);
        const QPointF top = (poly[0] + poly[1]) / 2, mid = screenOf(frameCentre_);
        const QPointF up = top - mid;
        const double len = std::hypot(up.x(), up.y());
        if (len > 1) p.drawLine(top, top + up / len * 10);
    }
    // the compass
    p.setPen(theme::kDim);
    p.drawText(QPointF(12, 22), "N ↑   E ←");
    // the scale: the longest of these that takes no more than a quarter of the width
    static const std::pair<double, const char*> lengths[] = {{10, "10″"},   {30, "30″"},   {60, "1′"},     {120, "2′"},  {300, "5′"},
                                                             {600, "10′"}, {1800, "30′"}, {3600, "1°"}, {7200, "2°"}};
    const std::pair<double, const char*>* pick = nullptr;
    for (const auto& l : lengths)
        if (l.first * scale_ <= width() / 4.0) pick = &l;
    if (pick && pick->first * scale_ > 8) {
        const double len = pick->first * scale_;
        const QPointF a(12, height() - 14.0);
        p.setPen(QPen(theme::kMuted, 1.5));
        p.drawLine(a, a + QPointF(len, 0));
        p.drawText(a + QPointF(len + 6, 4), pick->second);
    }
}

void FramingView::mousePressEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton) return;
    pressAt_ = e->position();
    pressSky_ = skyOf(pressAt_);
    pressFrame_ = frameCentre_, pressView_ = viewCentre_;
    drag_ = frame_.width > 0 && analysis::insideFrame(frame_, frameCentre_, pressSky_) ? Drag::Frame : Drag::Pan;
    setCursor(drag_ == Drag::Frame ? Qt::SizeAllCursor : Qt::ClosedHandCursor);
}

void FramingView::mouseMoveEvent(QMouseEvent* e) {
    if (drag_ == Drag::None) return;
    const QPointF moved = e->position() - pressAt_;
    // (east is to the left: a move right is a move west)
    const SkyOffset by{-moved.x() / scale_, -moved.y() / scale_};
    if (drag_ == Drag::Frame) {
        frameCentre_ = {pressFrame_.east + by.east, pressFrame_.north + by.north};
        emit frameMoved(frameCentre_);
    } else {
        viewCentre_ = {pressView_.east - by.east, pressView_.north - by.north};
    }
    update();
}

void FramingView::mouseReleaseEvent(QMouseEvent*) {
    drag_ = Drag::None;
    unsetCursor();
}

void FramingView::mouseDoubleClickEvent(QMouseEvent*) { fit(fitAcross_); }

void FramingView::wheelEvent(QWheelEvent* e) {
    const double steps = e->angleDelta().y() / 120.0;
    if (steps == 0) return;
    const SkyOffset under = skyOf(e->position());
    scale_ = std::clamp(scale_ * std::pow(1.25, steps), 1e-4, 50.0);
    // the place under the pointer stays there
    const SkyOffset now = skyOf(e->position());
    viewCentre_ = {viewCentre_.east + under.east - now.east, viewCentre_.north + under.north - now.north};
    update();
    e->accept();
}

}  // namespace slopcap::app
