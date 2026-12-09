#include "app/guider_panel.hpp"

#include "app/cameras_page.hpp"
#include "app/guider.hpp"
#include "app/guiding_pane.hpp"
#include "app/theme.hpp"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

namespace slopcap::app {

namespace {

const QString kDash = "—";

QVBoxLayout* part(QHBoxLayout* body, const QString& title, int minWidth, int maxWidth, int stretch) {
    auto* w = new QWidget;
    w->setMinimumWidth(minWidth);
    w->setMaximumWidth(maxWidth);
    auto* v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    v->addWidget(theme::section(title));
    body->addWidget(w, stretch, Qt::AlignTop);
    return v;
}

void note(QVBoxLayout* v, const QString& text) {
    auto* l = theme::label(text, "dim");
    l->setWordWrap(true);
    v->addWidget(l);
}

}  // namespace

// ------------------------------------------------------------------------------------------------ the picture

GuideView::GuideView(QWidget* parent) : QWidget(parent) {
    setMinimumSize(240, 180);
    setCursor(Qt::CrossCursor);
    setToolTip("The guide camera's picture: click a star to guide on it");
}

void GuideView::set(const QImage& image, double scale, std::optional<QPointF> star, std::optional<QPointF> lock, double radius) {
    image_ = image, scale_ = scale, star_ = star, lock_ = lock, radius_ = radius;
    update();
}

QRectF GuideView::placed() const {
    if (image_.isNull()) return {};
    const double k = std::min(width() / static_cast<double>(image_.width()), height() / static_cast<double>(image_.height()));
    const double w = image_.width() * k, h = image_.height() * k;
    return {(width() - w) / 2, (height() - h) / 2, w, h};
}

void GuideView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), Qt::black);
    if (image_.isNull()) {
        p.setPen(theme::kMuted);
        p.drawText(rect(), Qt::AlignCenter, "No guide frames");
        return;
    }
    const QRectF r = placed();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(r, image_);
    // camera pixels to the widget: through the picture's scale and the fit
    const double k = r.width() / (image_.width() * scale_);
    auto at = [&](const QPointF& c) { return QPointF(r.left() + (c.x() + 0.5) * k, r.top() + (c.y() + 0.5) * k); };
    p.setRenderHint(QPainter::Antialiasing);
    if (lock_) {
        p.setPen(QPen(theme::kChannel[2], 1));
        const QPointF c = at(*lock_);
        p.drawLine(c + QPointF(-10, 0), c + QPointF(10, 0));
        p.drawLine(c + QPointF(0, -10), c + QPointF(0, 10));
    }
    if (star_) {
        p.setPen(QPen(theme::kChannel[1], 1.5));
        const double s = std::max(6.0, radius_ * k);
        p.drawRect(QRectF(at(*star_) - QPointF(s, s), QSizeF(2 * s, 2 * s)));
    }
}

void GuideView::mousePressEvent(QMouseEvent* e) {
    const QRectF r = placed();
    if (r.isEmpty() || !r.contains(e->position())) return;
    const double k = r.width() / (image_.width() * scale_);
    emit clicked((e->position().x() - r.left()) / k - 0.5, (e->position().y() - r.top()) / k - 0.5);
}

// ------------------------------------------------------------------------------------------------ the panel

GuiderPanel::GuiderPanel(Guider& guider, QWidget* parent) : QWidget(parent), g_(guider) {
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    auto* body = new QHBoxLayout;
    body->setSpacing(28);

    facts_ = new FactsGrid;
    facts_->setMinimumWidth(380);
    facts_->setMaximumWidth(500);
    body->addWidget(facts_, 4, Qt::AlignTop);

    auto* gv = part(body, "Guiding", 260, 340, 3);
    auto row = [&](std::initializer_list<QPushButton*> buttons) {
        auto* h = new QHBoxLayout;
        h->setSpacing(8);
        for (auto* b : buttons) h->addWidget(b, 1);
        gv->addLayout(h);
    };
    loop_ = theme::button("Loop");
    loop_->setToolTip("Take frames and pick a guide star; nothing is sent to the mount");
    calibrate_ = theme::button("Calibrate");
    calibrate_->setToolTip("West and east, north and south pulses, to learn how the star moves for each");
    guide_ = theme::button("Guide", "accent");
    guide_->setToolTip("Guide on the star (calibrating first if there is no calibration yet)");
    stop_ = theme::button("Stop");
    pause_ = theme::button("Pause");
    pause_->setToolTip("Keep watching the star but send the mount nothing, until Resume");
    dither_ = theme::button("Dither");
    dither_->setToolTip("Move where the star is held by up to \"Dither by\" pixels, and settle there");
    forget_ = theme::button("Forget calibration");
    forget_->setToolTip("The next Guide calibrates first (after moving the camera on the guide scope, say)");
    row({loop_, calibrate_});
    row({guide_, stop_});
    row({pause_, dither_});
    row({forget_});
    status_ = theme::label("", "muted");
    status_->setWordWrap(true);
    status_->setAccessibleName("Guider status");
    status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    gv->addWidget(status_);

    const QSettings st;
    auto spin = [](int lo, int hi, int value, const QString& suffix) {
        auto* b = new QSpinBox;
        b->setRange(lo, hi), b->setValue(value), b->setSuffix(suffix);
        return b;
    };
    auto dspin = [](double lo, double hi, double value, int decimals, const QString& suffix) {
        auto* b = new QDoubleSpinBox;
        b->setRange(lo, hi), b->setDecimals(decimals), b->setValue(value), b->setSuffix(suffix), b->setSingleStep(decimals > 1 ? 0.05 : 0.5);
        return b;
    };
    raAggr_ = spin(10, 100, static_cast<int>(std::lround(g_.settings.raAggressiveness * 100)), " %");
    decAggr_ = spin(10, 100, static_cast<int>(std::lround(g_.settings.decAggressiveness * 100)), " %");
    minMove_ = dspin(0, 5, g_.settings.minMove, 2, " px");
    maxPulse_ = spin(50, 10000, g_.settings.maxPulseMs, " ms");
    calStep_ = spin(50, 5000, g_.calibrationStepMs, " ms");
    ditherBy_ = dspin(0.5, 50, st.value("guiding/own/ditherPixels", 3.0).toDouble(), 1, " px");
    settlePx_ = dspin(0.2, 20, st.value("guiding/own/settlePixels", g_.settle.pixels).toDouble(), 1, " px");
    settleS_ = dspin(1, 300, st.value("guiding/own/settleSeconds", g_.settle.seconds).toDouble(), 0, " s");
    g_.settle.pixels = settlePx_->value(), g_.settle.seconds = settleS_->value();
    auto* numbers = new QGridLayout;
    numbers->setHorizontalSpacing(10);
    numbers->setVerticalSpacing(6);
    numbers->setColumnStretch(1, 1);
    const std::pair<const char*, QAbstractSpinBox*> boxes[] = {{"RA aggressiveness", raAggr_}, {"Dec aggressiveness", decAggr_},
                                                               {"Minimum move", minMove_},     {"Longest pulse", maxPulse_},
                                                               {"Calibration step", calStep_}, {"Dither by", ditherBy_},
                                                               {"Settle within", settlePx_},   {"Settle for", settleS_}};
    int r = 0;
    for (const auto& [name, box] : boxes) {
        box->setKeyboardTracking(false);
        box->setProperty("role", "mono");
        box->setAccessibleName(name);
        numbers->addWidget(theme::label(name, "muted"), r, 0);
        numbers->addWidget(box, r++, 1);
    }
    gv->addLayout(numbers);
    raOnly_ = new QCheckBox("Dither in RA only");
    raOnly_->setChecked(st.value("guiding/own/ditherRaOnly", false).toBool());
    gv->addWidget(raOnly_);
    note(gv, "As PHD2's: each frame corrects that share of the star's offset (RA's smoothed with the last correction), "
             "nothing under the minimum move, and Dec one way at a time. The calibration step: each calibration pulse; "
             "longer for a slow guide rate or a long focal length.");

    auto* pv = part(body, "Guide camera", 300, 520, 4);
    view_ = new GuideView;
    view_->setMinimumHeight(220);
    pv->addWidget(view_, 1);
    graph_ = new GuideGraph;
    graph_->setMinimumHeight(170);
    graph_->setMaximumHeight(260);
    pv->addWidget(graph_);
    note(pv, QString("The star's distance from where it is held, in RA and Dec, over the last %1 steps; the RMS is over the same "
                     "steps, without those taken while settling.").arg(GuideGraph::kSteps));
    body->addStretch(1);
    v->addLayout(body);

    connect(loop_, &QPushButton::clicked, &g_, &Guider::loop);
    connect(calibrate_, &QPushButton::clicked, &g_, &Guider::calibrate);
    connect(guide_, &QPushButton::clicked, &g_, &Guider::guide);
    connect(stop_, &QPushButton::clicked, &g_, &Guider::stop);
    connect(pause_, &QPushButton::clicked, this, [this] { g_.setPaused(!g_.paused()); });
    connect(dither_, &QPushButton::clicked, this, [this] { g_.dither(ditherBy_->value(), raOnly_->isChecked()); });
    connect(forget_, &QPushButton::clicked, &g_, &Guider::clearCalibration);
    connect(view_, &GuideView::clicked, &g_, &Guider::selectStar);
    auto keep = [this](const char* key, auto value) { QSettings().setValue(QString("guiding/own/") + key, value); };
    connect(raAggr_, &QSpinBox::valueChanged, this, [this, keep](int p) {
        g_.settings.raAggressiveness = p / 100.0;
        keep("raAggressiveness", p / 100.0);
    });
    connect(decAggr_, &QSpinBox::valueChanged, this, [this, keep](int p) {
        g_.settings.decAggressiveness = p / 100.0;
        keep("decAggressiveness", p / 100.0);
    });
    connect(minMove_, &QDoubleSpinBox::valueChanged, this, [this, keep](double px) {
        g_.settings.minMove = px;
        keep("minMove", px);
    });
    connect(maxPulse_, &QSpinBox::valueChanged, this, [this, keep](int ms) {
        g_.settings.maxPulseMs = ms;
        keep("maxPulseMs", ms);
    });
    connect(calStep_, &QSpinBox::valueChanged, this, [this, keep](int ms) {
        g_.calibrationStepMs = ms;
        keep("calibrationStepMs", ms);
    });
    connect(ditherBy_, &QDoubleSpinBox::valueChanged, this, [keep](double px) { keep("ditherPixels", px); });
    connect(settlePx_, &QDoubleSpinBox::valueChanged, this, [this, keep](double px) {
        g_.settle.pixels = px;
        keep("settlePixels", px);
    });
    connect(settleS_, &QDoubleSpinBox::valueChanged, this, [this, keep](double s) {
        g_.settle.seconds = s;
        keep("settleSeconds", s);
    });
    connect(raOnly_, &QCheckBox::toggled, this, [keep](bool on) { keep("ditherRaOnly", on); });
    connect(&g_, &Guider::changed, this, &GuiderPanel::refresh);
    refresh();
}

QString GuiderPanel::fact(const QString& name) const { return facts_->fact(name); }

QPushButton* GuiderPanel::button(const QString& text) const {
    for (auto* b : findChildren<QPushButton*>())
        if (b->text() == text) return b;
    return nullptr;
}

void GuiderPanel::refresh() {
    using S = Guider::State;
    const S s = g_.state();
    loop_->setEnabled(s == S::Idle);
    calibrate_->setEnabled(s == S::Idle || s == S::Looping);
    guide_->setEnabled(s == S::Idle || s == S::Looping);
    stop_->setEnabled(s != S::Idle);
    pause_->setText(g_.paused() ? "Resume" : "Pause");
    pause_->setEnabled(s == S::Guiding);
    dither_->setEnabled(s == S::Guiding && !g_.settling());
    forget_->setEnabled(g_.calibrated() && s != S::Calibrating);
    if (status_->text() != g_.status()) status_->setText(g_.status());

    const auto scale = g_.arcsecPerPixel();
    const auto rms = g_.rms(GuideGraph::kSteps);
    auto distance = [&](double px) {
        return scale ? QString("%1″ (%2 px)").arg(px * *scale, 0, 'f', 2).arg(px, 0, 'f', 2) : QString("%1 px").arg(px, 0, 'f', 2);
    };
    const auto& c = g_.calibration();
    CameraFacts rows;
    const char* states[] = {"Stopped", "Looping", "Calibrating", "Guiding"};
    rows.emplace_back("State", QString(states[static_cast<int>(s)]) + (g_.paused() ? ", paused" : "") + (g_.settling() ? ", settling" : ""));
    rows.emplace_back("Guide star", g_.star() ? QString("%1, %2 · SNR %3").arg(g_.star()->x(), 0, 'f', 1).arg(g_.star()->y(), 0, 'f', 1).arg(g_.snr(), 0, 'f', 0)
                                              : kDash);
    rows.emplace_back("Lock position", g_.lock() && s == S::Guiding ? QString("%1, %2").arg(g_.lock()->x(), 0, 'f', 1).arg(g_.lock()->y(), 0, 'f', 1) : kDash);
    rows.emplace_back("Calibration RA", c.valid() ? QString("%1 px/s, %2°").arg(c.westRate() * 1000, 0, 'f', 2).arg(c.raAngle(), 0, 'f', 0) : QString("None"));
    rows.emplace_back("Calibration Dec", c.valid() ? QString("%1 px/s, %2° (%3° from square)")
                                                         .arg(c.northRate() * 1000, 0, 'f', 2)
                                                         .arg(c.decAngle(), 0, 'f', 0)
                                                         .arg(c.orthogonalityError(), 0, 'f', 1)
                                                   : kDash);
    rows.emplace_back("Pixel scale", scale ? QString("%1″/px (plate solved)").arg(*scale, 0, 'f', 2) : QString("Not known: plate solve the second camera"));
    rows.emplace_back("RMS RA", rms.steps > 0 ? distance(rms.ra) : kDash);
    rows.emplace_back("RMS Dec", rms.steps > 0 ? distance(rms.dec) : kDash);
    rows.emplace_back("RMS total", rms.steps > 0 ? distance(rms.total) : kDash);
    facts_->setFacts(rows);

    view_->set(g_.picture(), g_.pictureScale(), g_.star(), s == S::Guiding ? g_.lock() : std::nullopt, g_.searchRadius);
    graph_->setEmptyText(s == S::Guiding ? "No guide steps yet" : "Not guiding");
    if (g_.steps().empty()) {
        graph_->clear();
    } else {
        const QString unit = scale ? QString("″") : QString(" px");
        auto in = [&](double px) { return QString::number(px * scale.value_or(1.0), 'f', 2) + unit; };
        graph_->set(g_.steps(), scale, rms.steps > 0 ? QString("RMS %1 · RA %2 · Dec %3").arg(in(rms.total), in(rms.ra), in(rms.dec)) : QString());
    }
}

}  // namespace slopcap::app
