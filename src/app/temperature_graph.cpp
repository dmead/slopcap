#include "app/temperature_graph.hpp"

#include "app/theme.hpp"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>

namespace slopcap::app {

namespace {

const QColor kCooler{0x6a, 0xa8, 0xff};   // (the theme's blue: the second series, apart from the accent's amber)

/// A step for about `lines` grid lines over `span`: 1, 2 or 5 times a power of ten.
double niceStep(double span, int lines) {
    const double raw = span / std::max(1, lines), mag = std::pow(10.0, std::floor(std::log10(raw)));
    const double f = raw / mag;
    return (f <= 1 ? 1 : f <= 2 ? 2 : f <= 5 ? 5 : 10) * mag;
}

}  // namespace

TemperatureGraph::TemperatureGraph(QWidget* parent) : QWidget(parent) {
    setMinimumSize(220, 130);
    setAccessibleName("Temperature");
}

double TemperatureGraph::now() const { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

void TemperatureGraph::add(double value, std::optional<double> second, std::optional<double> at) {
    const double t = at.value_or(now());
    Sample s{t, value, second};
    // (in order of time: a past made up in a test may come after the present)
    const auto where = std::upper_bound(samples_.begin(), samples_.end(), t, [](double x, const Sample& y) { return x < y.at; });
    samples_.insert(where, s);
    const double oldest = std::max(samples_.back().at, now()) - kKeepSeconds;
    while (!samples_.empty() && (samples_.front().at < oldest || samples_.size() > kMaxSamples)) samples_.pop_front();
    update();
}

void TemperatureGraph::clear() {
    if (samples_.empty()) return;
    samples_.clear();
    update();
}

void TemperatureGraph::setEmptyText(const QString& text) {
    if (text == empty_) return;
    empty_ = text;
    update();
}

QString TemperatureGraph::readout() const {
    if (samples_.empty()) return empty_;
    const auto& s = samples_.back();
    QString text = QString("%1 °C").arg(s.value, 0, 'f', 1);
    if (s.second) text += QString(" · cooler %1 %").arg(*s.second, 0, 'f', 0);
    return text;
}

int TemperatureGraph::minutesShown() const {
    const double back = samples_.empty() ? 0 : (now() - samples_.front().at) / 60;
    for (int m : {5, 10, 15, 30})
        if (back <= m) return m;
    return 60;
}

void TemperatureGraph::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(theme::kControl);
    p.drawRoundedRect(rect(), 6, 6);
    QFont mono = theme::monoFont();
    mono.setPixelSize(10);
    p.setFont(mono);
    if (samples_.empty()) {
        p.setPen(theme::kDim);
        p.drawText(rect(), Qt::AlignCenter, empty_);
        return;
    }
    const bool second = std::any_of(samples_.begin(), samples_.end(), [](const Sample& s) { return s.second.has_value(); });
    const QRectF plot = QRectF(rect()).adjusted(40, 24, second ? -36 : -10, -18);

    // the y axis: the values, with room above and below, on whole steps
    double lo = samples_.front().value, hi = lo;
    for (const auto& s : samples_) lo = std::min(lo, s.value), hi = std::max(hi, s.value);
    const double pad = std::max(0.5, (hi - lo) * 0.15);
    const double step = niceStep(hi - lo + 2 * pad, 4);
    lo = std::floor((lo - pad) / step) * step;
    hi = std::ceil((hi + pad) / step) * step;
    const int minutes = minutesShown();
    const double t1 = now(), t0 = t1 - minutes * 60.0;
    auto X = [&](double t) { return plot.left() + std::clamp((t - t0) / (t1 - t0), 0.0, 1.0) * plot.width(); };
    auto Y = [&](double v) { return plot.bottom() - (v - lo) / (hi - lo) * plot.height(); };

    for (double v = lo; v <= hi + step / 2; v += step) {
        p.setPen(QPen(theme::kLine, 1));
        p.drawLine(QPointF(plot.left(), Y(v)), QPointF(plot.right(), Y(v)));
        p.setPen(theme::kDim);
        p.drawText(QRectF(0, Y(v) - 7, plot.left() - 5, 14), Qt::AlignRight | Qt::AlignVCenter, QString::number(v, 'f', step < 1 ? 1 : 0) + "°");
    }
    if (second) {   // its own axis, at the right: 0 to 100 %
        p.setPen(kCooler);
        for (int pct : {0, 50, 100})
            p.drawText(QRectF(plot.right() + 4, plot.bottom() - pct / 100.0 * plot.height() - 7, 34, 14), Qt::AlignLeft | Qt::AlignVCenter,
                       QString("%1%").arg(pct));
    }
    // the time, along the foot
    p.setPen(theme::kDim);
    p.drawText(QRectF(plot.left(), plot.bottom() + 3, 80, 13), Qt::AlignLeft | Qt::AlignVCenter, QString("−%1 min").arg(minutes));
    p.drawText(QRectF(plot.right() - 80, plot.bottom() + 3, 80, 13), Qt::AlignRight | Qt::AlignVCenter, "now");
    if (minutes >= 10) {
        p.drawText(QRectF(plot.center().x() - 40, plot.bottom() + 3, 80, 13), Qt::AlignCenter, QString("−%1").arg(minutes / 2));
        p.setPen(QPen(theme::kLine, 1));
        p.drawLine(QPointF(plot.center().x(), plot.top()), QPointF(plot.center().x(), plot.bottom()));
    }

    auto draw = [&](const QColor& colour, Qt::PenStyle style, const std::function<std::optional<QPointF>(const Sample&)>& at) {
        QPainterPath path;
        bool pen = false;
        std::optional<QPointF> last;
        for (const auto& s : samples_) {
            const auto q = at(s);
            if (!q) {   // (a stretch without this series: the line breaks)
                pen = false;
                continue;
            }
            if (pen) path.lineTo(*q);
            else path.moveTo(*q);
            pen = true;
            last = q;
        }
        p.setPen(QPen(colour, 1.6, style));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        if (last) {   // where it is now (and all there is to see of a single value)
            p.setPen(Qt::NoPen);
            p.setBrush(colour);
            p.drawEllipse(*last, 2.5, 2.5);
        }
    };
    if (second)
        draw(kCooler, Qt::DashLine, [&](const Sample& s) -> std::optional<QPointF> {
            if (!s.second) return std::nullopt;
            return QPointF(X(s.at), plot.bottom() - std::clamp(*s.second, 0.0, 100.0) / 100.0 * plot.height());
        });
    draw(theme::kAccent, Qt::SolidLine, [&](const Sample& s) -> std::optional<QPointF> { return QPointF(X(s.at), Y(s.value)); });

    // the value now
    QFont big = theme::monoFont();
    big.setPixelSize(12);
    p.setFont(big);
    p.setPen(theme::kText);
    p.drawText(QRectF(10, 5, width() - 20, 16), Qt::AlignLeft | Qt::AlignVCenter, readout());
}

}  // namespace slopcap::app
