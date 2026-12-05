#include "app/tonight_page.hpp"

#include "analysis/sidecar.hpp"
#include "app/site.hpp"
#include "app/theme.hpp"

#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace slopcap::app {

namespace {

const QColor kBest = theme::kGood;
const QColor kUp = theme::kAccent;

qint64 msOf(double jdUtc) { return std::llround((jdUtc - 2440587.5) * 86400000.0); }

QString degrees(double v) { return QString("%1°").arg(std::lround(v)); }

/// "80 s" under two minutes, "3.5 min" under ten, "12 min" beyond.
QString duration(double seconds) {
    if (seconds < 120) return QString("%1 s").arg(std::lround(seconds / 5) * 5);
    if (seconds < 600) return QString("%1 min").arg(seconds / 60, 0, 'f', 1);
    return QString("%1 min").arg(std::lround(seconds / 60));
}

/// The clock's whole hours within a night, each with its number, for a curve's axis.
using Hours = QList<std::pair<double, QString>>;

QString magnitude(double m) { return QString("mag %1%2").arg(m < 0 ? QString::fromUtf8("−") : QString()).arg(std::abs(m), 0, 'f', 1); }

}  // namespace

// ---------------------------------------------------------------- a body's altitude through the night

class TonightPage::Curve : public QWidget {
public:
    explicit Curve(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumHeight(56);
        setMaximumHeight(56);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    void set(const analysis::BodyPlan& body, const analysis::NightPlan& night, double jdNow, const Hours& hours) {
        body_ = body;
        night_ = night;
        now_ = jdNow;
        hours_ = hours;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const double from = night_.from, to = night_.to;
        if (to <= from || body_.curve.empty()) return;
        const int axis = 13;   // the hours, under the picture
        const QRectF area(0, 0, width(), height() - axis);
        auto x = [&](double jd) { return area.left() + (jd - from) / (to - from) * area.width(); };
        auto y = [&](double altitude) { return area.bottom() - std::clamp(altitude, 0.0, 90.0) / 90.0 * (area.height() - 2); };

        // the sky behind: lighter while the Sun is near the horizon, the ground colour once it is fully dark
        p.setPen(Qt::NoPen);
        p.setBrush(theme::kGround);
        p.drawRoundedRect(area, 4, 4);
        const auto& n = night_.night;
        struct Band {
            std::optional<double> a, b;
            QColor colour;
        };
        const QColor civil(0x2b, 0x31, 0x3a), nautical(0x20, 0x25, 0x2c), astronomical(0x17, 0x1a, 0x20);
        const Band bands[] = {{n.sunset, n.civilDusk, civil},       {n.civilDusk, n.nauticalDusk, nautical},
                              {n.nauticalDusk, n.astronomicalDusk, astronomical}, {n.astronomicalDawn, n.nauticalDawn, astronomical},
                              {n.nauticalDawn, n.civilDawn, nautical}, {n.civilDawn, n.sunrise, civil}};
        p.setClipRect(area);
        for (const auto& band : bands) {
            // (a twilight that doesn't end that night, in summer far north, runs to the middle of the window)
            if (!band.a && !band.b) continue;
            const double a = band.a.value_or(0.5 * (from + to)), b = band.b.value_or(0.5 * (from + to));
            p.setBrush(band.colour);
            p.drawRect(QRectF(QPointF(x(std::min(a, b)), area.top()), QPointF(x(std::max(a, b)), area.bottom())));
        }
        // 30 and 60 degrees up
        p.setPen(QPen(theme::kLine, 1, Qt::DotLine));
        for (const double level : {30.0, 60.0}) p.drawLine(QPointF(area.left(), y(level)), QPointF(area.right(), y(level)));

        // the curve, filled under: amber while it is up, green for the best stretch
        auto under = [&](double a, double b) {
            QPainterPath path;
            bool begun = false;
            double last = a;
            auto add = [&](double jd, double altitude) {
                if (!begun) path.moveTo(x(jd), area.bottom());
                begun = true;
                path.lineTo(x(jd), y(altitude));
                last = jd;
            };
            const auto& c = body_.curve;
            for (std::size_t i = 0; i < c.size(); ++i) {
                if (c[i].jdUtc < a || c[i].jdUtc > b) {
                    // (an end of the stretch between two points: where the line between them is at that moment)
                    if (i > 0 && c[i - 1].jdUtc < b && c[i].jdUtc > b)
                        add(b, c[i - 1].altitudeDeg + (c[i].altitudeDeg - c[i - 1].altitudeDeg) * (b - c[i - 1].jdUtc) / (c[i].jdUtc - c[i - 1].jdUtc));
                    continue;
                }
                if (!begun && i > 0 && c[i - 1].jdUtc < a)
                    add(a, c[i - 1].altitudeDeg + (c[i].altitudeDeg - c[i - 1].altitudeDeg) * (a - c[i - 1].jdUtc) / (c[i].jdUtc - c[i - 1].jdUtc));
                add(c[i].jdUtc, c[i].altitudeDeg);
            }
            if (begun) {
                path.lineTo(x(last), area.bottom());
                path.closeSubpath();
            }
            return path;
        };
        p.setPen(Qt::NoPen);
        QColor fill = kUp;
        fill.setAlpha(70);
        p.setBrush(fill);
        p.drawPath(under(from, to));
        if (body_.bestFrom && body_.bestTo) {
            fill = kBest;
            fill.setAlpha(150);
            p.setBrush(fill);
            p.drawPath(under(*body_.bestFrom, *body_.bestTo));
        }
        QPainterPath line;
        bool begun = false;
        for (const auto& pt : body_.curve) {
            if (pt.altitudeDeg <= 0) {
                begun = false;
                continue;
            }
            if (begun) line.lineTo(x(pt.jdUtc), y(pt.altitudeDeg));
            else line.moveTo(x(pt.jdUtc), y(pt.altitudeDeg));
            begun = true;
        }
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(kUp, 1.4));
        p.drawPath(line);
        // now
        if (now_ >= from && now_ <= to) {
            p.setPen(QPen(theme::kText, 1));
            p.drawLine(QPointF(x(now_), area.top()), QPointF(x(now_), area.bottom()));
        }
        p.setClipping(false);

        // the hours: a tick at each, its number under every one, second or third so they don't run into each other
        QFont f = theme::monoFont();
        f.setPixelSize(10);
        p.setFont(f);
        p.setPen(theme::kDim);
        const double apart = hours_.size() > 1 ? x(hours_[1].first) - x(hours_[0].first) : area.width();
        const int every = apart >= 44 ? 1 : apart >= 22 ? 2 : 3;
        for (int k = 0; k < hours_.size(); ++k) {
            const double at = x(hours_[k].first);
            p.drawLine(QPointF(at, area.bottom()), QPointF(at, area.bottom() + 3));
            if (k % every != 0) continue;
            const double w = p.fontMetrics().horizontalAdvance(hours_[k].second);
            p.drawText(QPointF(std::clamp(at - w / 2, 0.0, width() - w), height() - 1), hours_[k].second);
        }
    }

private:
    analysis::BodyPlan body_;
    analysis::NightPlan night_;
    double now_ = 0;
    Hours hours_;
};

// ---------------------------------------------------------------- a body's row

class TonightPage::Row : public QFrame {
public:
    Row(const QString& body, TonightPage* page) : QFrame(page), body_(body) {
        setProperty("role", "card");
        auto* v = new QVBoxLayout(this);
        v->setContentsMargins(14, 8, 14, 8);
        v->setSpacing(5);
        auto* top = new QHBoxLayout;
        top->setSpacing(12);
        name_ = theme::label(body, "title");
        name_->setStyleSheet("font-size: 15px;");
        top->addWidget(name_);
        facts_ = theme::label("", "muted");
        facts_->setAccessibleName(body + " facts");
        top->addWidget(facts_, 1);
        target_ = theme::button("Target");
        target_->setAccessibleName("Target " + body);
        target_->setToolTip(QString("Make %1 the target: the name files and their notes carry").arg(body));
        goTo_ = theme::button("Go to");
        goTo_->setAccessibleName("Go to " + body);
        top->addWidget(target_);
        top->addWidget(goTo_);
        v->addLayout(top);
        curve_ = new Curve;
        v->addWidget(curve_);
        notes_ = theme::label("", "dim");
        notes_->setWordWrap(true);
        notes_->setAccessibleName(body + " notes");
        notes_->setStyleSheet("font-size: 12px;");
        v->addWidget(notes_);
        QObject::connect(target_, &QPushButton::clicked, page, [page, body] { emit page->targetRequested(body); });
        QObject::connect(goTo_, &QPushButton::clicked, page, [page, body] { emit page->goToRequested(body); });
    }
    QString body() const { return body_; }
    QString facts() const { return facts_->text(); }
    QString notes() const { return notes_->text(); }
    void set(const analysis::BodyPlan& b, const analysis::NightPlan& night, double jdNow, const QString& facts, const QString& notes,
             bool mountReady, bool upNow, const Hours& hours) {
        facts_->setText(facts);
        notes_->setText(notes);
        notes_->setVisible(!notes.isEmpty());
        curve_->setVisible(b.up);
        curve_->set(b, night, jdNow, hours);
        // a go-to wants a mount, and the body above the horizon now (the mount refuses one below it anyway)
        goTo_->setEnabled(mountReady && upNow);
        goTo_->setToolTip(!mountReady ? QString("Connect the mount first (Mount, in the rail)")
                          : !upNow    ? QString("%1 is below the horizon now").arg(body_)
                                      : QString("Send the mount to %1").arg(body_));
        // what isn't up is a line, in grey
        name_->setStyleSheet(QString("font-size: 15px;%1").arg(b.up ? QString() : QString(" color: %1;").arg(theme::kDim.name())));
    }

private:
    QString body_;
    QLabel* name_ = nullptr;
    QLabel* facts_ = nullptr;
    QLabel* notes_ = nullptr;
    QPushButton* target_ = nullptr;
    QPushButton* goTo_ = nullptr;
    Curve* curve_ = nullptr;
};

// ---------------------------------------------------------------- the page

TonightPage::TonightPage(QWidget* parent) : QWidget(parent), zone_(QTimeZone::systemTimeZone()) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(20, 16, 20, 16);
    v->setSpacing(12);

    auto* head = new QHBoxLayout;
    head->setSpacing(10);
    auto* titles = new QVBoxLayout;
    titles->setSpacing(2);
    title_ = theme::label("Tonight", "title");
    title_->setAccessibleName("Tonight title");
    where_ = theme::label("", "muted");
    where_->setAccessibleName("Tonight site");
    titles->addWidget(title_);
    titles->addWidget(where_);
    head->addLayout(titles, 1);
    earlier_ = theme::button("← Night before");
    tonight_ = theme::button("Tonight");
    later_ = theme::button("Night after →");
    for (auto* b : {earlier_, tonight_, later_}) head->addWidget(b, 0, Qt::AlignTop);
    v->addLayout(head);
    connect(earlier_, &QPushButton::clicked, this, [this] {
        offset_ = std::max(0, offset_ - 1);
        refresh();
    });
    connect(later_, &QPushButton::clicked, this, [this] {
        offset_ = std::min(offset_ + 1, 366);
        refresh();
    });
    connect(tonight_, &QPushButton::clicked, this, [this] {
        offset_ = 0;
        refresh();
    });

    // without a site: where to set one
    auto* none = new QFrame;
    none->setProperty("role", "note");
    {
        auto* h = new QHBoxLayout(none);
        h->setContentsMargins(14, 12, 14, 12);
        h->setSpacing(12);
        auto* text = theme::label("SlopCap doesn't know where you observe from, so it can't say what is up tonight. "
                                  "Options has the site: a button there opens a map to read your coordinates from.",
                                  "muted");
        text->setWordWrap(true);
        h->addWidget(text, 1);
        auto* set = theme::button("Set the site", "accent");
        connect(set, &QPushButton::clicked, this, &TonightPage::siteRequested);
        h->addWidget(set);
    }
    noSite_ = none;
    v->addWidget(noSite_);

    tiles_ = new QWidget;
    auto* th = new QHBoxLayout(tiles_);
    th->setContentsMargins(0, 0, 0, 0);
    th->setSpacing(10);
    for (const char* caption : {"Sunset", "Dark", "Sunrise", "Moon", "Now"}) {
        QLabel* value = nullptr;
        auto* card = theme::stat(caption, value);
        value->setAccessibleName(caption);
        tileValues_[caption] = value;
        th->addWidget(card, 1);
    }
    v->addWidget(tiles_);

    hint_ = theme::label("", "dim");
    hint_->setWordWrap(true);
    hint_->hide();
    v->addWidget(hint_);

    list_ = new QVBoxLayout;
    list_->setSpacing(8);
    v->addLayout(list_);

    // what the curves' colours are
    legend_ = new QWidget;
    auto* lh = new QHBoxLayout(legend_);
    lh->setContentsMargins(0, 0, 0, 0);
    lh->setSpacing(16);
    auto swatch = [&](const QColor& c, const QString& text) {
        auto* box = new QLabel;
        box->setFixedSize(10, 10);
        box->setStyleSheet(QString("background: %1; border-radius: 2px;").arg(c.name()));
        auto* row = new QHBoxLayout;
        row->setSpacing(6);
        row->addWidget(box);
        row->addWidget(theme::label(text, "dim"));
        lh->addLayout(row);
    };
    swatch(kUp, "above the horizon");
    swatch(kBest, "the best stretch: within a tenth of the least air it is seen through");
    swatch(QColor(0x2b, 0x31, 0x3a), "twilight");
    swatch(theme::kText, "now");
    lh->addStretch(1);
    v->addWidget(legend_);
    v->addStretch(1);

    timer_ = new QTimer(this);
    timer_->setInterval(60 * 1000);
    connect(timer_, &QTimer::timeout, this, &TonightPage::refresh);
    refresh();
}

void TonightPage::showEvent(QShowEvent* e) {
    QWidget::showEvent(e);
    refresh();
    timer_->start();
}

void TonightPage::hideEvent(QHideEvent* e) {
    QWidget::hideEvent(e);
    timer_->stop();
}

double TonightPage::now() const {
    if (fixedNow_) return *fixedNow_;
    return static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / 86400000.0 + 2440587.5;
}

QString TonightPage::timeText(double jdUtc) const { return QDateTime::fromMSecsSinceEpoch(msOf(jdUtc), QTimeZone::UTC).toTimeZone(zone_).toString("HH:mm"); }

void TonightPage::setSite(const std::optional<analysis::Site>& site, const QString& name) {
    const bool same = site.has_value() == site_.has_value() && (!site || (site->latitude == site_->latitude && site->longitude == site_->longitude));
    if (same && name == siteName_) return;
    site_ = site;
    siteName_ = name;
    if (isVisible()) refresh();
    else plan_.reset();
}

void TonightPage::setOptics(const Optics& optics) {
    if (optics == optics_) return;
    optics_ = optics;
    if (isVisible()) refresh();
}

void TonightPage::setMountReady(bool ready) {
    if (ready == mountReady_) return;
    mountReady_ = ready;
    if (isVisible()) refresh();
}

void TonightPage::setExtra(Extra extra) {
    extra_ = std::move(extra);
    if (isVisible()) refresh();
}

void TonightPage::setNow(std::optional<double> jdUtc) {
    fixedNow_ = jdUtc;
    refresh();
}

void TonightPage::setTimeZone(const QTimeZone& zone) {
    zone_ = zone;
    refresh();
}

QString TonightPage::headline() const { return title_->text(); }

QString TonightPage::tile(const QString& caption) const {
    const auto it = tileValues_.find(caption);
    return it == tileValues_.end() ? QString() : it->second->text();
}

QStringList TonightPage::bodies() const {
    QStringList out;
    for (const auto* row : order_) out << row->body();
    return out;
}

QString TonightPage::facts(const QString& body) const {
    for (const auto* row : order_)
        if (row->body().compare(body, Qt::CaseInsensitive) == 0) return row->facts();
    return {};
}

QString TonightPage::notes(const QString& body) const {
    for (const auto* row : order_)
        if (row->body().compare(body, Qt::CaseInsensitive) == 0) return row->notes();
    return {};
}

void TonightPage::refresh() {
    const bool have = site_.has_value();
    noSite_->setVisible(!have);
    tiles_->setVisible(have);
    legend_->setVisible(have);
    for (auto* b : {earlier_, tonight_, later_}) b->setVisible(have);
    if (!have) {
        plan_.reset();
        title_->setText("Tonight");
        where_->setText("No site set");
        hint_->hide();
        for (auto* row : order_) {
            list_->removeWidget(row);
            row->hide();
        }
        order_.clear();
        return;
    }
    const double jdNow = now();
    analysis::PlanOptics optics;
    if (optics_.focalLengthMm > 0 && optics_.focalRatio > 0) optics.apertureMm = optics_.focalLengthMm / optics_.focalRatio;
    optics.arcsecPerPixel = analysis::imageScale(optics_.focalLengthMm > 0 ? std::optional<double>(optics_.focalLengthMm) : std::nullopt,
                                                 optics_.pixelUm, std::max(1, optics_.binning))
                                .value_or(0);
    // another night: the one whose evening is that many days after tonight's
    analysis::NightPlan plan = analysis::planNight(jdNow, *site_, optics);
    if (offset_ > 0) plan = analysis::planNight(0.5 * (plan.from + plan.to) + offset_, *site_, optics);
    plan_ = plan;
    showPlan(plan, jdNow);
}

void TonightPage::showPlan(const analysis::NightPlan& plan, double jdNow) {
    const QLocale english(QLocale::English);
    const QDateTime evening = QDateTime::fromMSecsSinceEpoch(msOf(plan.from), QTimeZone::UTC).toTimeZone(zone_);
    title_->setText(offset_ == 0 ? QString("Tonight · %1").arg(english.toString(evening.date(), "ddd d MMM"))
                                 : QString("The night of %1").arg(english.toString(evening.date(), "ddd d MMM")));
    earlier_->setEnabled(offset_ > 0);
    tonight_->setEnabled(offset_ > 0);
    where_->setText(QString("%1%2 · times are %3")
                        .arg(siteName_.isEmpty() ? QString() : siteName_ + " · ", coordinatesText(site_->latitude, site_->longitude),
                             zone_ == QTimeZone::systemTimeZone() ? QString("this computer's (%1)").arg(evening.timeZoneAbbreviation())
                                                                   : evening.timeZoneAbbreviation()));

    // the tiles
    const auto& n = plan.night;
    auto at = [&](const std::optional<double>& jd) { return jd ? timeText(*jd) : QString("—"); };
    tileValues_["Sunset"]->setText(plan.sunStaysUp ? "Sun stays up" : plan.sunStaysDown ? "Sun stays down" : at(n.sunset));
    tileValues_["Sunrise"]->setText(plan.sunStaysUp || plan.sunStaysDown ? QString("—") : at(n.sunrise));
    tileValues_["Dark"]->setText(n.astronomicalDusk && n.astronomicalDawn ? QString("%1 – %2").arg(at(n.astronomicalDusk), at(n.astronomicalDawn))
                                 : plan.sunStaysDown                      ? QString("all day")
                                                                          : QString("not fully"));
    tileValues_["Moon"]->setText(QString("%1 % · %2").arg(std::lround(plan.moonIlluminated * 100)).arg(plan.moonWaxing ? "waxing" : "waning"));
    const double sun = analysis::bodyState(analysis::Body::Sun, jdNow, *site_).sky->altitudeDeg;
    tileValues_["Now"]->setText(sun > 0     ? QString("Sun %1 up").arg(degrees(sun))
                                : sun > -6  ? QString("civil twilight")
                                : sun > -12 ? QString("nautical twilight")
                                : sun > -18 ? QString("astronomical twilight")
                                            : QString("dark"));

    // one hint, when the page can't say how long a recording may be
    const bool optics = optics_.focalLengthMm > 0 && (optics_.focalRatio > 0 || optics_.pixelUm > 0);
    hint_->setText("For how long a recording may be before a planet's turning smears it: give the focal length and focal ratio in "
                   "Options (and connect the camera, for its pixel size).");
    hint_->setVisible(!optics);

    // the clock's whole hours within the window, for the curves' axes
    Hours hours;
    {
        const QDateTime start = QDateTime::fromMSecsSinceEpoch(msOf(plan.from), QTimeZone::UTC).toTimeZone(zone_);
        QDateTime hour(start.date(), QTime(start.time().hour(), 0), zone_);
        if (hour < start) hour = hour.addSecs(3600);
        for (; hour.toMSecsSinceEpoch() <= msOf(plan.to) && hours.size() < 30; hour = hour.addSecs(3600))
            hours.append({static_cast<double>(hour.toMSecsSinceEpoch()) / 86400000.0 + 2440587.5, hour.toString("HH")});
    }

    // the rows, in the plan's order
    for (auto* row : order_) {
        list_->removeWidget(row);
        row->hide();
    }
    order_.clear();
    for (const auto& b : plan.bodies) {
        const QString name = analysis::bodyName(b.body);
        Row*& row = rows_[b.body];
        if (!row) row = new Row(name, this);
        const auto& s = b.atHighest;

        QStringList facts;
        if (b.up) {
            facts << (b.body == analysis::Body::Moon ? QString("%1′ across").arg(s.diameterArcsec / 60, 0, 'f', 1)
                                                     : QString("%1″").arg(s.diameterArcsec, 0, 'f', s.diameterArcsec < 10 ? 2 : 1));
            if (b.body != analysis::Body::Moon) facts << magnitude(s.magnitude);
            if (s.illuminated < 0.995) facts << QString("%1 % lit").arg(std::lround(s.illuminated * 100));
            if (b.body == analysis::Body::Saturn) facts << QString("rings %1° open").arg(std::abs(s.ringTiltDeg), 0, 'f', 1);
            facts << (b.transits ? QString("highest %1 at %2").arg(timeText(b.highestJd), degrees(b.highestDeg))
                      : b.highestJd <= plan.from + 1e-6 ? QString("highest at sunset: %1").arg(degrees(b.highestDeg))
                                                        : QString("highest at sunrise: %1").arg(degrees(b.highestDeg)));
        } else {
            facts << "below the horizon all night";
        }

        QStringList notes;
        if (b.bestFrom && b.bestTo) {
            const bool fromStart = *b.bestFrom <= plan.from + 1e-6, toEnd = *b.bestTo >= plan.to - 1e-6;
            notes << (fromStart && toEnd ? QString("Best all night (above %1).").arg(degrees(b.bestAboveDeg))
                      : fromStart        ? QString("Best from sunset to %1 (above %2).").arg(timeText(*b.bestTo), degrees(b.bestAboveDeg))
                      : toEnd            ? QString("Best from %1 to sunrise (above %2).").arg(timeText(*b.bestFrom), degrees(b.bestAboveDeg))
                                         : QString("Best %1 to %2 (above %3).").arg(timeText(*b.bestFrom), timeText(*b.bestTo), degrees(b.bestAboveDeg)));
        } else if (b.up) {
            notes << "Stays under 10°: too low to be worth much.";
        }
        if (b.up) {
            if (b.rise) notes << QString("Rises %1.").arg(timeText(*b.rise));
            if (b.set) notes << QString("Sets %1.").arg(timeText(*b.set));
            if (b.longestRecordingSeconds) notes << QString("Keep a recording under %1.").arg(duration(*b.longestRecordingSeconds));
            if (b.highestDeg >= 10 && b.dispersionArcsec >= 0.7 && b.body != analysis::Body::Moon)
                notes << QString("The air spreads blue from red by %1″ even at its highest: use the ADC.").arg(b.dispersionArcsec, 0, 'f', 1);
            if (b.body == analysis::Body::Moon && s.colongitudeDeg) notes << QString("Colongitude %1°.").arg(std::lround(*s.colongitudeDeg));
            if (extra_) notes << extra_(b, plan);
        }
        const bool upNow = analysis::bodyState(b.body, jdNow, *site_).sky->altitudeDeg > 0;
        row->set(b, plan, jdNow, facts.join(" · "), notes.join(" "), mountReady_, upNow, hours);
        list_->addWidget(row);
        row->show();
        order_ << row;
    }
}

}  // namespace slopcap::app
