#include "app/seeing.hpp"

#include "app/theme.hpp"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <vector>

namespace slopcap::app {

void Seeing::add(double sharpness, qint64 ms) {
    if (!(sharpness > 0)) return;   // (no target in the frame, or a figure that is none)
    if (!samples_.empty() && ms < samples_.back().ms) clear();   // (the clock went back: another clock)
    // one per quarter second of the clock: the last that came in it, at the time its quarter began
    if (!samples_.empty() && ms / kEveryMs == samples_.back().ms / kEveryMs) {
        samples_.back().value = sharpness;
        return;
    }
    samples_.push_back({ms / kEveryMs * kEveryMs, sharpness});
    while (!samples_.empty() && samples_.back().ms - samples_.front().ms > kWindowMs) samples_.pop_front();
    emit changed();
}

void Seeing::clear() {
    if (samples_.empty()) return;
    samples_.clear();
    emit changed();
}

namespace {
double medianOf(std::vector<double>& v) {
    std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2), v.end());
    return v[v.size() / 2];
}
}  // namespace

double Seeing::best() const {
    // the best second, not the best frame: one frame's figure is noisy, and the best of hundreds of noisy figures
    // would be a height the air never reached
    double top = 0;
    std::vector<double> second;
    qint64 at = samples_.empty() ? 0 : samples_.front().ms / 1000;
    for (const auto& s : samples_) {
        if (s.ms / 1000 != at) {
            if (!second.empty()) top = std::max(top, medianOf(second));
            second.clear();
            at = s.ms / 1000;
        }
        second.push_back(s.value);
    }
    if (!second.empty()) top = std::max(top, medianOf(second));
    return top;
}

std::optional<double> Seeing::now() const {
    if (samples_.size() < 2 || samples_.back().ms - samples_.front().ms < kWarmUpMs) return std::nullopt;
    const double top = best();
    if (top <= 0) return std::nullopt;
    std::vector<double> last;
    for (auto it = samples_.rbegin(); it != samples_.rend() && samples_.back().ms - it->ms < 1000; ++it) last.push_back(it->value);
    return std::min(1.0, medianOf(last) / top);
}

SeeingGraph::SeeingGraph(Seeing& seeing, QWidget* parent) : QWidget(parent), seeing_(seeing) {
    setMinimumHeight(54);
    setMaximumHeight(54);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(&seeing_, &Seeing::changed, this, [this] {
        if (isVisible()) update();
    });
}

void SeeingGraph::setLevel(std::optional<double> level) {
    if (level == level_) return;
    level_ = level;
    update();
}

void SeeingGraph::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF area(0.5, 0.5, width() - 1, height() - 1);
    p.setPen(Qt::NoPen);
    p.setBrush(theme::kGround);
    p.drawRoundedRect(area, 4, 4);
    const auto& samples = seeing_.samples();
    const double top = seeing_.best();
    // 100 % is the top edge; the floor is half of it (the air seldom halves the figure, and the line would hug the top)
    auto y = [&](double share) { return area.bottom() - 2 - std::clamp((share - 0.5) / 0.5, 0.0, 1.0) * (area.height() - 6); };
    p.setPen(QPen(theme::kLine, 1, Qt::DotLine));
    p.drawLine(QPointF(area.left(), y(0.75)), QPointF(area.right(), y(0.75)));
    if (level_) {
        p.setPen(QPen(theme::kGood, 1, Qt::DashLine));
        p.drawLine(QPointF(area.left(), y(*level_)), QPointF(area.right(), y(*level_)));
    }
    if (samples.size() < 2 || top <= 0) return;
    // the newest at the right edge, the window's length across
    const qint64 end = samples.back().ms;
    auto x = [&](qint64 ms) { return area.right() - static_cast<double>(end - ms) / Seeing::kWindowMs * area.width(); };
    QPainterPath line;
    line.moveTo(x(samples.front().ms), y(samples.front().value / top));
    for (const auto& s : samples) line.lineTo(x(s.ms), y(s.value / top));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(theme::kAccent, 1.2));
    p.drawPath(line);
}

}  // namespace slopcap::app
