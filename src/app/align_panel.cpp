#include "app/align_panel.hpp"

#include "analysis/align.hpp"
#include "analysis/ephemeris.hpp"
#include "app/automation.hpp"
#include "app/main_window.hpp"
#include "app/theme.hpp"
#include "devices/mount.hpp"

#include <QComboBox>
#include <QDateTime>
#include <QJsonArray>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QTime>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace slopcap::app {

namespace {
/// The automation's answers are for scripts too, so they begin in lower case: as a sentence on the page, a capital.
QString sentence(QString s) {
    if (!s.isEmpty()) s[0] = s[0].toUpper();
    return s;
}

}  // namespace

// ---------------------------------------------------------------- the plot

DriftPlot::DriftPlot(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(180);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void DriftPlot::set(const std::vector<std::pair<double, double>>& points, double ratePerMin) {
    points_ = points;
    rate_ = ratePerMin;
    update();
}

void DriftPlot::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF area(0.5, 0.5, width() - 1, height() - 1);
    p.setPen(Qt::NoPen);
    p.setBrush(theme::kGround);
    p.drawRoundedRect(area, 4, 4);
    QFont f = theme::monoFont();
    f.setPixelSize(10);
    p.setFont(f);
    if (points_.size() < 2) {
        p.setPen(theme::kDim);
        p.drawText(area, Qt::AlignCenter, "No drift measured yet");
        return;
    }
    const double t0 = points_.front().first, t1 = std::max(points_.back().first, t0 + 1);
    // the line through the points, as the fit has it: the same slope, through their middle
    double mt = 0, mn = 0;
    for (const auto& [t, n] : points_) mt += t, mn += n;
    mt /= static_cast<double>(points_.size()), mn /= static_cast<double>(points_.size());
    auto line = [&](double t) { return mn + rate_ / 60 * (t - mt); };
    double top = 1;   // (an arcsecond either way at least)
    for (const auto& [t, n] : points_) top = std::max(top, std::abs(n));
    top = std::max({top, std::abs(line(t0)), std::abs(line(t1))}) * 1.15;
    const QRectF plot = area.adjusted(36, 10, -10, -18);
    auto x = [&](double t) { return plot.left() + (t - t0) / (t1 - t0) * plot.width(); };
    auto y = [&](double n) { return plot.center().y() - n / top * plot.height() / 2; };
    p.setPen(QPen(theme::kLine, 1));
    p.drawLine(QPointF(plot.left(), y(0)), QPointF(plot.right(), y(0)));
    p.setPen(theme::kDim);
    p.drawText(QRectF(area.left() + 2, plot.top() - 6, 32, 12), Qt::AlignRight | Qt::AlignVCenter, QString("+%1″").arg(top, 0, 'f', 1));
    p.drawText(QRectF(area.left() + 2, plot.bottom() - 6, 32, 12), Qt::AlignRight | Qt::AlignVCenter, QString("−%1″").arg(top, 0, 'f', 1));
    p.drawText(QRectF(area.left() + 2, y(0) - 6, 32, 12), Qt::AlignRight | Qt::AlignVCenter, "N 0");
    p.drawText(QRectF(plot.left(), plot.bottom() + 4, plot.width(), 12), Qt::AlignRight | Qt::AlignVCenter, QString("%1 s").arg(std::lround(t1 - t0)));
    p.setPen(Qt::NoPen);
    p.setBrush(theme::kMuted);
    for (const auto& [t, n] : points_) p.drawEllipse(QPointF(x(t), y(n)), 2.2, 2.2);
    p.setPen(QPen(theme::kAccent, 1.6));
    p.drawLine(QPointF(x(t0), y(line(t0))), QPointF(x(t1), y(line(t1))));
}

// ---------------------------------------------------------------- the panel

AlignPanel::AlignPanel(MainWindow& window, QObject* parent) : QObject(parent), w_(window) {
    left_ = new QWidget;
    auto* l = new QVBoxLayout(left_);
    l->setContentsMargins(16, 16, 16, 16);
    l->setSpacing(10);
    l->addWidget(theme::section("Drift alignment"));
    auto* how = theme::label("The mount's polar axis, from how the target drifts north or south while the mount tracks it at the sidereal "
                             "rate.\n\n1. Point near the meridian (within two hours of it), not far from the celestial equator, and "
                             "Measure: that tells the azimuth. Turn the mount as it says.\n2. Point three to nine hours east or west, "
                             "above 15°, and Measure: that tells the altitude.\n3. Again, until both are small.",
                             "dim");
    how->setWordWrap(true);
    l->addWidget(how);
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    row->addWidget(theme::label("Watch for", "muted"));
    watch_ = new QComboBox;
    watch_->setAccessibleName("Watch for");
    for (const int s : {30, 60, 120, 300, 600}) watch_->addItem(s < 60 ? "30 seconds" : s < 120 ? "1 minute" : QString("%1 minutes").arg(s / 60), s);
    watch_->setCurrentIndex(std::max(0, watch_->findData(QSettings().value("align/seconds", 120).toInt())));
    watch_->setToolTip("Longer tells a smaller error from the seeing's jitter");
    row->addWidget(watch_, 1);
    l->addLayout(row);
    measure_ = theme::button("Measure the drift", "accent");
    l->addWidget(measure_);
    message_ = theme::label("", "dim");
    message_->setWordWrap(true);
    message_->setAccessibleName("Align message");
    message_->hide();
    l->addWidget(message_);
    l->addWidget(theme::section("Found"));
    result_ = theme::label("Nothing measured yet", "mono");
    result_->setWordWrap(true);
    result_->setAccessibleName("Drift result");
    l->addWidget(result_);
    advice_ = theme::label("", "accent");
    advice_->setWordWrap(true);
    advice_->setAccessibleName("Drift advice");
    l->addWidget(advice_);
    l->addWidget(theme::section("This session"));
    history_ = theme::label("", "monoDim");
    history_->setWordWrap(true);
    history_->setAccessibleName("Drift history");
    l->addWidget(history_);
    l->addStretch(1);

    right_ = new QWidget;
    auto* r = new QVBoxLayout(right_);
    r->setContentsMargins(16, 16, 16, 16);
    r->setSpacing(10);
    r->addWidget(theme::section("Drift north and south"));
    plot_ = new DriftPlot;
    r->addWidget(plot_);
    r->addWidget(theme::section("Where the mount points"));
    where_ = theme::label("", "muted");
    where_->setWordWrap(true);
    where_->setAccessibleName("Where the mount points");
    r->addWidget(where_);
    r->addStretch(1);

    timer_ = new QTimer(this);
    timer_->setInterval(2000);
    connect(timer_, &QTimer::timeout, this, &AlignPanel::lookWhere);
    connect(measure_, &QPushButton::clicked, this, &AlignPanel::measure);
    connect(watch_, &QComboBox::currentIndexChanged, this, [this] { QSettings().setValue("align/seconds", watch_->currentData().toInt()); });
    connect(&w_.automation(), &Automation::changed, this, &AlignPanel::follow);
    lookWhere();
}

void AlignPanel::setActive(bool on) {
    if (on) {
        lookWhere();
        timer_->start();
    } else {
        timer_->stop();
    }
}

bool AlignPanel::measuring() const { return w_.automation().progress().value("running").toString() == "drift"; }
QString AlignPanel::result() const { return lines_.isEmpty() ? QString() : result_->text(); }
QString AlignPanel::advice() const { return advice_->text(); }
QString AlignPanel::where() const { return where_->text(); }
QString AlignPanel::message() const { return message_->isHidden() ? QString() : message_->text(); }
QStringList AlignPanel::history() const { return lines_; }

void AlignPanel::measure() {
    if (measuring()) return w_.automation().stop();
    message_->hide();
    w_.automation().drift({{"seconds", watch_->currentData().toInt()}}, [this](const QJsonObject& r) {
        if (!r["ok"].toBool()) {
            message_->setText(r["error"].toString() == "stopped" ? QString("Stopped.") : sentence(r["error"].toString()));
            message_->show();
            return;
        }
        show(r);
    });
    follow();
}

void AlignPanel::follow() {
    const bool on = measuring();
    measure_->setText(on ? "Stop" : "Measure the drift");
    measure_->setProperty("variant", on ? "stop" : "accent");
    theme::restyle(measure_);
}

void AlignPanel::show(const QJsonObject& r) {
    const double rate = r["northRate"].toDouble(), error = r["rateError"].toDouble();
    std::vector<std::pair<double, double>> points;
    for (const auto& v : r["points"].toArray()) points.emplace_back(v.toArray()[0].toDouble(), v.toArray()[1].toDouble());
    plot_->set(points, rate + r["ownMotion"].toDouble());   // (the plot is what was seen: the target's own motion in)
    const QString place = r["place"].toString();
    result_->setText(QString("%1%2″ a minute %3 (± %4)\n%5 · hour angle %6 h · %7° up%8")
                         .arg(rate >= 0 ? "+" : "−")
                         .arg(std::abs(rate), 0, 'f', 2)
                         .arg(rate >= 0 ? "north" : "south")
                         .arg(error, 0, 'f', 2)
                         .arg(place == "meridian" ? "near the meridian" : place == "east" ? "in the east" : place == "west" ? "in the west" : place)
                         .arg(r["hourAngle"].toDouble(), 0, 'f', 1)
                         .arg(std::lround(r["altitude"].toDouble()))
                         .arg(r["ownMotion"].toDouble() != 0 ? QString("\n(its own motion, %1″ a minute, taken out)").arg(r["ownMotion"].toDouble(), 0, 'f', 2) : QString()));
    advice_->setText(r["advice"].toString());
    QString what = place == "meridian" && r.contains("east") ? QString("azimuth %1′ %2").arg(std::abs(r["east"].toDouble()), 0, 'f', 0).arg(r["east"].toDouble() > 0 ? "E" : "W")
                   : r.contains("low")                    ? QString("altitude %1′ %2").arg(std::abs(r["low"].toDouble()), 0, 'f', 0).arg(r["low"].toDouble() > 0 ? "low" : "high")
                                                          : place;
    lines_.prepend(QString("%1  %2  %3″/min").arg(QTime::currentTime().toString("HH:mm"), what).arg(rate, 0, 'f', 2));
    while (lines_.size() > 12) lines_.removeLast();
    history_->setText(lines_.join("\n"));
}

void AlignPanel::lookWhere() {
    auto& mount = w_.mountDevice();
    const Settings& s = w_.settings();
    if (!mount.ready() || !mount.hasCoords()) return where_->setText("No mount connected (Mount, in the rail): the drift is the mount's.");
    if (!s.latitude || !s.longitude) return where_->setText("No site set (Options): it says which way the pole is.");
    const double jd = analysis::julianDate(std::chrono::system_clock::now());
    double h = analysis::localSiderealDeg(jd, *s.longitude) / 15 - mount.ra();
    while (h > 12) h -= 24;
    while (h < -12) h += 24;
    const double alt = analysis::altitudeDeg(mount.ra(), mount.dec(), jd, *s.latitude, *s.longitude);
    const auto place = analysis::polarAdvice(0, h, alt, *s.latitude).place;
    const QString tells = place == analysis::DriftPlace::Meridian ? "near the meridian: a measurement here tells the azimuth"
                          : place == analysis::DriftPlace::East   ? "in the east: a measurement here tells the altitude"
                          : place == analysis::DriftPlace::West   ? "in the west: a measurement here tells the altitude"
                          : place == analysis::DriftPlace::TooLow ? "too low: the air spoils a measurement here"
                                                                  : "between the meridian and the east or west: move nearer one of them";
    where_->setText(QString("Hour angle %1 h · %2° up · Dec %3°\n%4")
                        .arg(h, 0, 'f', 1)
                        .arg(std::lround(alt))
                        .arg(std::lround(mount.dec()))
                        .arg(tells));
}

}  // namespace slopcap::app
