#include "app/sky_page.hpp"

#include "analysis/ephemeris.hpp"
#include "app/sky.hpp"
#include "app/theme.hpp"

#include <QCheckBox>
#include <QDateTime>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace slopcap::app {

namespace {

const QString kDash = "—";
const char* const kFacts[] = {"RA", "Dec", "Altitude", "Azimuth", "Magnitude", "Rises", "Transits", "Sets"};

/// A Julian date (UTC) as this computer's local time.
QDateTime local(double jdUtc) { return QDateTime::fromMSecsSinceEpoch(std::llround((jdUtc - 2440587.5) * 86400000.0)); }

QString clockText(double jdUtc) { return local(jdUtc).toString("HH:mm"); }

/// When something happens, for someone looking at the chart's moment: the time, with the day when it is another one.
QString whenText(std::optional<double> jdUtc, double chartJd) {
    if (!jdUtc) return kDash;
    const QDateTime at = local(*jdUtc);
    return at.date() == local(chartJd).date() ? at.toString("HH:mm") : at.toString("ddd HH:mm");
}

QString degreesText(double v) { return QString("%1°").arg(v, 0, 'f', 1); }

}  // namespace

SkyPage::SkyPage(QWidget* parent) : QWidget(parent) {
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(16, 16, 16, 16);
    h->setSpacing(20);
    view_ = new SkyView;
    h->addWidget(view_, 1);

    auto* side = new QWidget;
    side->setFixedWidth(300);
    h->addWidget(side);
    auto* v = new QVBoxLayout(side);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);

    // ---- the moment the chart shows
    v->addWidget(theme::section("Time"));
    auto* top = new QHBoxLayout;
    top->setSpacing(10);
    time_ = theme::label(kDash, "monoLarge");
    time_->setAccessibleName("Time");
    top->addWidget(time_);
    top->addStretch(1);
    now_ = theme::button("Now");
    now_->setCheckable(true);
    now_->setMinimumWidth(80);
    now_->setToolTip("The sky as it is now, kept up with the clock");
    top->addWidget(now_);
    v->addLayout(top);
    date_ = theme::label("", "dim");
    date_->setAccessibleName("Date");
    v->addWidget(date_);
    slider_ = new QSlider(Qt::Horizontal);
    slider_->setAccessibleName("Tonight");
    slider_->setToolTip("Tonight, from sunset to sunrise: the sky at that time");
    slider_->setPageStep(60);
    v->addWidget(slider_);
    auto* ends = new QHBoxLayout;
    dusk_ = theme::label("", "dim");
    dawn_ = theme::label("", "dim");
    ends->addWidget(dusk_);
    ends->addStretch(1);
    ends->addWidget(dawn_);
    v->addLayout(ends);
    needSite_ = {now_, slider_};
    connect(now_, &QPushButton::clicked, this, [this] {
        tonight();
        view_->followClock();
    });
    connect(slider_, &QSlider::valueChanged, this, [this](int minutes) { view_->setTime(from_ + minutes / 1440.0); });

    // ---- what the chart draws
    v->addSpacing(8);
    v->addWidget(theme::section("Show"));
    const std::pair<const char*, SkyView::Layer> layers[] = {{"Constellation lines", SkyView::Layer::ConstellationLines},
                                                             {"Constellation names", SkyView::Layer::ConstellationNames},
                                                             {"Star names", SkyView::Layer::StarNames},
                                                             {"Ecliptic", SkyView::Layer::Ecliptic},
                                                             {"Altitude circles", SkyView::Layer::AltitudeCircles}};
    for (const auto& [text, layer] : layers) {
        auto* box = new QCheckBox(text);
        box->setChecked(view_->shown(layer));
        const SkyView::Layer which = layer;
        connect(box, &QCheckBox::toggled, this, [this, which](bool on) { view_->setShown(which, on); });
        v->addWidget(box);
    }

    // ---- what was picked
    v->addSpacing(8);
    v->addWidget(theme::section("Picked"));
    name_ = theme::label("", "title");
    name_->setAccessibleName("Picked");
    v->addWidget(name_);
    what_ = theme::label("", "muted");
    what_->setAccessibleName("Kind");
    v->addWidget(what_);
    auto* grid = new QGridLayout;
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(3);
    grid->setColumnMinimumWidth(0, 78);
    grid->setColumnStretch(1, 1);
    for (const char* fact : kFacts) {
        auto* value = theme::label(kDash, "mono");
        value->setAccessibleName(fact);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        const int row = static_cast<int>(facts_.size());
        grid->addWidget(theme::label(fact, "dim"), row, 0);
        grid->addWidget(value, row, 1);
        facts_.emplace_back(fact, value);
    }
    v->addLayout(grid);

    v->addSpacing(6);
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    goTo_ = theme::button("Go to", "accent");
    goTo_->setToolTip("Send the mount to where it is now");
    sync_ = theme::button("Sync");
    sync_->setMinimumHeight(32);
    sync_->setToolTip("Tell the mount that this is what it points at now: centre it in the camera first");
    buttons->addWidget(goTo_, 1);
    buttons->addWidget(sync_, 1);
    v->addLayout(buttons);
    target_ = theme::button("Set as target");
    target_->setToolTip("Make it the target of the Capture tab: its name in the file names, its motion for the mount");
    v->addWidget(target_);
    note_ = theme::label("", "dim");
    note_->setWordWrap(true);
    note_->setAccessibleName("Note");
    v->addWidget(note_);
    connect(goTo_, &QPushButton::clicked, this, [this] { request(false); });
    connect(sync_, &QPushButton::clicked, this, [this] { request(true); });
    connect(target_, &QPushButton::clicked, this, [this] {
        if (const auto o = view_->picked(); o && o->kind == SkyView::Kind::Body) emit targetRequested(o->name);
    });

    // ---- no site: the one thing to do about it
    siteBox_ = new QWidget;
    auto* sv = new QVBoxLayout(siteBox_);
    sv->setContentsMargins(0, 8, 0, 0);
    sv->setSpacing(8);
    auto* why = theme::label("The chart is the sky over one place on Earth: it needs the site's latitude and longitude.", "dim");
    why->setWordWrap(true);
    sv->addWidget(why);
    auto* set = theme::button("Set the site");
    sv->addWidget(set);
    connect(set, &QPushButton::clicked, this, &SkyPage::siteRequested);
    v->addWidget(siteBox_);
    v->addStretch(1);

    connect(view_, &SkyView::timeChanged, this, [this] {
        if (view_->followsClock() && view_->time() > to_) tonight();   // (the night is over: the next one)
        refresh();
    });
    connect(view_, &SkyView::pickChanged, this, &SkyPage::refresh);
    tonight();
    refresh();
}

void SkyPage::setSite(std::optional<double> latitude, std::optional<double> longitude) {
    view_->setSite(latitude, longitude);
    tonight();
    refresh();
}

void SkyPage::setMountReady(bool ready) {
    if (ready == mountReady_) return;
    mountReady_ = ready;
    refresh();
}

void SkyPage::setMountPointing(std::optional<double> raHours, std::optional<double> decDegrees) { view_->setMountPointing(raHours, decDegrees); }

void SkyPage::setTarget(const QString& name) { view_->setTarget(name); }

QString SkyPage::fact(const QString& name) const {
    for (const auto& [caption, label] : facts_)
        if (caption == name) return label->text();
    return {};
}

void SkyPage::setFact(const QString& name, const QString& text) {
    for (const auto& [caption, label] : facts_)
        if (caption == name && label->text() != text) label->setText(text);
}

void SkyPage::showEvent(QShowEvent*) {
    tonight();
    refresh();
}

void SkyPage::tonight() {
    const auto site = view_->site();
    if (!site) return;
    const double present = view_->now();
    const analysis::Night night = analysis::night(present, *site);
    // from sunset to sunrise; where the Sun does neither (a polar summer or winter), the next 24 hours
    from_ = night.sunset.value_or(present);
    to_ = night.sunrise && *night.sunrise > from_ ? *night.sunrise : from_ + 1.0;
    dusk_->setText(night.sunset ? "Sunset " + clockText(from_) : QString("Now"));
    dawn_->setText(night.sunrise && *night.sunrise > from_ ? "Sunrise " + clockText(to_) : QString("24 hours on"));
    const QSignalBlocker block(slider_);
    slider_->setRange(0, static_cast<int>(std::lround((to_ - from_) * 1440.0)));
}

void SkyPage::refresh() {
    const bool site = view_->site().has_value();
    siteBox_->setVisible(!site);
    for (auto* w : needSite_) w->setEnabled(site);

    // the moment
    const double jd = view_->time();
    time_->setText(site ? clockText(jd) : kDash);
    date_->setText(site ? QString("%1 · %2 UTC").arg(local(jd).toString("ddd d MMM yyyy"), local(jd).toUTC().toString("HH:mm")) : QString());
    now_->setChecked(site && view_->followsClock());
    {
        const QSignalBlocker block(slider_);
        slider_->setValue(static_cast<int>(std::lround(std::clamp((jd - from_) * 1440.0, 0.0, static_cast<double>(slider_->maximum())))));
    }

    // what was picked, at that moment
    const auto o = view_->picked();
    name_->setText(o ? o->name : QString("Nothing yet"));
    if (!o) {
        what_->setText(site ? "Click a planet or a star on the chart" : "");
        for (const auto& [caption, label] : facts_) label->setText(kDash);
    } else {
        const auto body = analysis::bodyFromName(o->name.toStdString());
        what_->setText(o->kind == SkyView::Kind::Star ? (o->designation.isEmpty() ? QString("Star") : "Star · " + o->designation)
                       : body == analysis::Body::Sun || body == analysis::Body::Moon ? QString("The %1").arg(o->name)
                                                                                     : QString("Planet"));
        setFact("RA", sky::raText(o->ra));
        setFact("Dec", sky::decText(o->dec));
        setFact("Altitude", degreesText(o->altitude));
        setFact("Azimuth", degreesText(o->azimuth));
        setFact("Magnitude", QString::number(o->magnitude, 'f', 1));
        analysis::RiseTransitSet when;
        if (body) when = analysis::riseTransitSet(*body, jd, *view_->site());
        setFact("Rises", whenText(when.rise, jd));
        setFact("Transits", when.transit ? QString("%1 at %2").arg(whenText(when.transit, jd), degreesText(when.transitAltitudeDeg)) : kDash);
        setFact("Sets", whenText(when.set, jd));
    }

    // the mount goes where it is now, which is not where the chart has it when the chart shows another time
    const auto present = o ? view_->object(o->name, view_->now()) : std::nullopt;
    const bool isUp = present && present->altitude > 0;
    goTo_->setEnabled(mountReady_ && isUp);
    sync_->setEnabled(mountReady_ && isUp);
    target_->setEnabled(o && o->kind == SkyView::Kind::Body);
    QString note;
    if (o && !isUp) note = QString("%1 is below the horizon now.").arg(o->name);
    else if (o && !mountReady_) note = "No mount is connected.";
    else if (o && !view_->followsClock())
        note = QString("The chart shows %1. Go to and Sync use where %2 is now.").arg(clockText(jd), o->name);
    note_->setText(note);
}

void SkyPage::request(bool toSync) {
    const auto o = view_->picked();
    const auto present = o ? view_->object(o->name, view_->now()) : std::nullopt;
    if (!present) return;
    if (toSync) emit syncRequested(present->name, present->ra, present->dec);
    else emit goToRequested(present->name, present->ra, present->dec);
}

}  // namespace slopcap::app
