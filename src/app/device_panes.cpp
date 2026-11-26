#include "app/device_panes.hpp"

#include "app/focus_controller.hpp"
#include "app/theme.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

#include <cmath>

namespace slopcap::app {

namespace {

/// A pane's column: the same margins as the tabs' side columns.
QVBoxLayout* column(QWidget* pane) {
    auto* v = new QVBoxLayout(pane);
    v->setContentsMargins(16, 16, 16, 16);
    v->setSpacing(12);
    return v;
}

/// A field under its name: a pane is a narrow column, with no room for the name beside it.
void field(QVBoxLayout* v, const QString& name, QWidget* w) {
    auto* box = new QVBoxLayout;
    box->setSpacing(4);
    box->addWidget(theme::label(name, "muted"));
    box->addWidget(w);
    w->setAccessibleName(name);
    v->addLayout(box);
}

void note(QVBoxLayout* v, const QString& text) {
    auto* l = theme::label(text, "dim");
    l->setWordWrap(true);
    v->addWidget(l);
}

/// A number that counts when it's finished (Enter, the arrows, leaving the box), not at every digit typed.
QDoubleSpinBox* number(double lo, double hi, int decimals, const QString& suffix) {
    auto* b = new QDoubleSpinBox;
    b->setRange(lo, hi);
    b->setDecimals(decimals);
    b->setSuffix(suffix);
    b->setKeyboardTracking(false);
    b->setProperty("role", "mono");
    return b;
}

void put(QDoubleSpinBox* b, double v) {
    const QSignalBlocker block(b);
    b->setValue(v);
}

/// The box's value; `was` when that is what the box shows, rounded to its decimals: a value kept more exactly than the
/// box shows it doesn't change because another field did.
double read(const QDoubleSpinBox* b, double was) { return std::abs(b->value() - was) < 0.5 * std::pow(10.0, -b->decimals()) ? was : b->value(); }

}  // namespace

// ---------------------------------------------------------------- FocuserPane

FocuserPane::FocuserPane(FocusController& fc, QWidget* parent) : QWidget(parent), fc_(fc) {
    auto* v = column(this);
    v->addWidget(theme::section("Focuser"));
    auto* top = new QHBoxLayout;
    top->setSpacing(8);
    state_ = theme::label("", "muted");
    state_->setWordWrap(true);
    connect_ = theme::button("Connect");
    top->addWidget(state_, 1);
    top->addWidget(connect_, 0, Qt::AlignTop);
    v->addLayout(top);
    connect(connect_, &QPushButton::clicked, this, [this] {
        if (fc_.indi().isConnected()) fc_.disconnectFocuser();
        else fc_.connectFocuser(fc_.server());
        refresh();
    });

    server_ = new QLineEdit;
    server_->setProperty("role", "mono");
    field(v, "INDI server", server_);
    auto_ = new QCheckBox("Connect at start");
    v->addWidget(auto_);
    note(v, "The computer and port where INDI runs the focuser's driver (here: localhost:7624). INDI's mount is on the same server.");

    v->addSpacing(6);
    v->addWidget(theme::section("Moves"));
    backlash_ = new QSpinBox;
    backlash_->setRange(0, 5000);
    backlash_->setSuffix(" steps");
    backlash_->setKeyboardTracking(false);
    backlash_->setProperty("role", "mono");
    field(v, "Backlash", backlash_);
    approach_ = new QComboBox;
    approach_->addItems({"Outward (increasing position)", "Inward (decreasing position)"});
    field(v, "Final approach", approach_);
    note(v, "Every move finishes in this direction, overshooting by the backlash first when it comes from the other side, so "
            "a position means the same focus each time.");

    v->addSpacing(6);
    v->addWidget(theme::section("Step size"));
    umStep_ = number(0, 100, 2, " µm/step");
    umStep_->setSpecialValueText("unknown");
    field(v, "Focuser step", umStep_);
    note(v, "With the focal ratio (Options): the critical focus zone (±2.44 λN²) on the focus sweep.");
    v->addStretch(1);

    // a name is taken when it's finished, not letter by letter: each new one reconnects
    connect(server_, &QLineEdit::editingFinished, this, &FocuserPane::edited);
    connect(auto_, &QCheckBox::toggled, this, &FocuserPane::edited);
    connect(backlash_, &QSpinBox::valueChanged, this, &FocuserPane::edited);
    connect(approach_, &QComboBox::currentIndexChanged, this, &FocuserPane::edited);
    connect(umStep_, &QDoubleSpinBox::valueChanged, this, &FocuserPane::edited);
    connect(&fc_, &FocusController::focuserChanged, this, &FocuserPane::refresh);
    refresh();
}

void FocuserPane::setFrom(const Settings& s) {
    const QSignalBlocker b1(server_), b2(auto_), b3(backlash_), b4(approach_);
    if (server_->text().trimmed() != s.indiServer) server_->setText(s.indiServer);
    auto_->setChecked(s.focuserAutoConnect);
    backlash_->setValue(s.backlash);
    approach_->setCurrentIndex(s.approachOutward ? 0 : 1);
    put(umStep_, s.micronsPerStep);
    refresh();
}

void FocuserPane::writeTo(Settings& s) const {
    s.indiServer = server_->text().trimmed();
    s.focuserAutoConnect = auto_->isChecked();
    s.backlash = backlash_->value();
    s.approachOutward = approach_->currentIndex() == 0;
    s.micronsPerStep = read(umStep_, s.micronsPerStep);
}

void FocuserPane::refresh() {
    auto& f = fc_.focuser();
    const bool indi = fc_.indi().isConnected();
    state_->setText(f.ready() ? "Connected · " + f.device() : indi ? QString("INDI connected · no focuser yet") : "Not connected · " + fc_.server());
    connect_->setText(indi ? "Disconnect" : "Connect");
    connect_->setToolTip(indi ? "Leave the INDI server (INDI's mount goes with it)" : QString());
}

// ---------------------------------------------------------------- OptionsPane

OptionsPane::OptionsPane(QWidget* parent) : QWidget(parent) {
    auto* v = column(this);
    v->addWidget(theme::section("Optics"));
    fRatio_ = number(0, 100, 1, {});
    fRatio_->setSpecialValueText("unknown");
    fRatio_->setPrefix("f/");
    field(v, "Focal ratio", fRatio_);
    focalLength_ = number(0, 50000, 0, " mm");
    focalLength_->setSingleStep(100);
    focalLength_->setSpecialValueText("unknown");
    field(v, "Focal length", focalLength_);
    note(v, "Focal ratio, with the focuser's step size (Focuser): the critical focus zone on the focus sweep. Focal length "
            "(effective, with any Barlow): the image scale, so the automatic target can check the target's size.");

    // The site, for which targets are above the horizon (the automatic target; the mount is never asked).
    v->addSpacing(6);
    v->addWidget(theme::section("Site"));
    auto coordinate = [](double limit, const QString& suffix) {
        auto* b = number(-limit - 1, limit, 4, suffix);   // the extra step below the range means "unknown"
        b->setSpecialValueText("unknown");
        b->setValue(-limit - 1);
        return b;
    };
    latitude_ = coordinate(90, "° N");
    longitude_ = coordinate(180, "° E");
    field(v, "Latitude", latitude_);
    field(v, "Longitude", longitude_);
    note(v, "South and west are negative. With the time, it tells the automatic target what is above the horizon. It counts once "
            "both are given.");
    v->addStretch(1);

    for (auto* b : {fRatio_, focalLength_, latitude_, longitude_}) connect(b, &QDoubleSpinBox::valueChanged, this, &OptionsPane::edited);
}

void OptionsPane::setFrom(const Settings& s) {
    put(fRatio_, s.focalRatio);
    put(focalLength_, s.focalLengthMm);
    // A site with one coordinate given is no site yet: the one typed stays in its box while the other is filled in.
    if (s.latitude && s.longitude) {
        put(latitude_, *s.latitude);
        put(longitude_, *s.longitude);
    } else if (latitude_->value() >= -90 && longitude_->value() >= -180) {
        put(latitude_, -91);
        put(longitude_, -181);
    }
}

void OptionsPane::writeTo(Settings& s) const {
    s.focalRatio = read(fRatio_, s.focalRatio);
    s.focalLengthMm = read(focalLength_, s.focalLengthMm);
    const bool given = latitude_->value() >= -90 && longitude_->value() >= -180;
    const double was[2] = {s.latitude.value_or(-91), s.longitude.value_or(-181)};
    s.latitude.reset();
    s.longitude.reset();
    if (given) s.latitude = read(latitude_, was[0]), s.longitude = read(longitude_, was[1]);
}

}  // namespace slopcap::app
