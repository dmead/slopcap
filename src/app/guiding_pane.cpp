#include "app/guiding_pane.hpp"

#include "app/cameras_page.hpp"
#include "app/theme.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <utility>

namespace slopcap::app {

using devices::Phd2;

namespace {

const QString kDash = "—";
const QColor& kRa = theme::kChannel[2];    // blue and red, as PHD2's own graph has RA and Dec
const QColor& kDec = theme::kChannel[0];

/// A column of the page's body, under a heading.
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

/// PHD2's own words as a sentence of ours: "... : could not start looping."
QString sentence(const QString& text) {
    const QString t = text.trimmed();
    return t.isEmpty() || t.endsWith('.') || t.endsWith('!') || t.endsWith('?') ? t : t + ".";
}

/// A distance on the guide camera: in arcseconds with the pixels after it where the scale is known, else in pixels.
QString distance(double pixels, std::optional<double> arcsec) {
    const QString px = QString("%1 px").arg(pixels, 0, 'f', 2);
    return arcsec ? QString("%1″ (%2)").arg(*arcsec, 0, 'f', 2).arg(px) : px;
}

QString stateText(const Phd2& p) {
    if (p.isConnecting()) return "Connecting…";
    if (!p.isConnected()) return "Not connected";
    QString text;
    switch (p.state()) {
        case Phd2::State::Unknown: text = "Connected"; break;
        case Phd2::State::Stopped: text = "Stopped"; break;
        case Phd2::State::Selected: text = "Star selected"; break;
        case Phd2::State::Calibrating: text = "Calibrating"; break;
        case Phd2::State::Guiding: text = "Guiding"; break;
        case Phd2::State::LostLock: text = "Star lost"; break;
        case Phd2::State::Paused: text = "Paused"; break;
        case Phd2::State::Looping: text = "Looping"; break;
    }
    return p.settling() ? text + " · settling" : text;
}

}  // namespace

// ---------------------------------------------------------------- GuideGraph

GuideGraph::GuideGraph(QWidget* parent) : QWidget(parent) {
    setMinimumSize(220, 130);
    setAccessibleName("Guide graph");
}

void GuideGraph::set(const std::deque<Phd2::GuideStep>& steps, std::optional<double> arcsecPerPixel, const QString& readout) {
    const std::size_t n = std::min(steps.size(), static_cast<std::size_t>(kSteps));
    const double scale = arcsecPerPixel.value_or(1.0);
    points_.clear();
    for (std::size_t i = steps.size() - n; i < steps.size(); ++i) points_.emplace_back(steps[i].ra * scale, steps[i].dec * scale);
    arcsec_ = arcsecPerPixel.has_value();
    readout_ = readout;
    update();
}

void GuideGraph::clear() {
    if (points_.empty()) return;
    points_.clear();
    update();
}

void GuideGraph::setEmptyText(const QString& text) {
    if (text == empty_) return;
    empty_ = text;
    update();
}

double GuideGraph::range() const {
    double most = 0;
    for (const auto& q : points_) most = std::max({most, std::abs(q.x()), std::abs(q.y())});
    double r = 0.5;
    while (r < most && r < 1e6) r *= 2;
    return r;
}

void GuideGraph::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(theme::kControl);
    p.drawRoundedRect(rect(), 6, 6);
    QFont mono = theme::monoFont();
    mono.setPixelSize(10);
    p.setFont(mono);
    if (points_.empty()) {
        p.setPen(theme::kDim);
        p.drawText(rect(), Qt::AlignCenter, empty_);
        return;
    }
    const QRectF plot = QRectF(rect()).adjusted(46, 32, -10, -18);
    const double r = range();
    auto Y = [&](double v) { return plot.center().y() - std::clamp(v / r, -1.0, 1.0) * plot.height() / 2; };
    // (a slot per step, the newest at the right edge: the lines grow in from the right as guiding starts)
    auto X = [&](std::size_t i) { return plot.right() - static_cast<double>(points_.size() - 1 - i) * plot.width() / (kSteps - 1); };

    // the axis: zero in the middle, its scale written at the left
    for (double v : {-r, -r / 2, 0.0, r / 2, r}) {
        p.setPen(QPen(v == 0 ? theme::kControlLine : theme::kLine, 1));
        p.drawLine(QPointF(plot.left(), Y(v)), QPointF(plot.right(), Y(v)));
        p.setPen(theme::kDim);
        const QString sign = v > 0 ? "+" : v < 0 ? "−" : "";
        p.drawText(QRectF(0, Y(v) - 7, plot.left() - 5, 14), Qt::AlignRight | Qt::AlignVCenter, sign + QString::number(std::abs(v), 'g', 4) + unit());
    }
    p.setPen(theme::kDim);
    p.drawText(QRectF(plot.left(), plot.bottom() + 3, 120, 13), Qt::AlignLeft | Qt::AlignVCenter, QString("−%1 steps").arg(kSteps));
    p.drawText(QRectF(plot.right() - 80, plot.bottom() + 3, 80, 13), Qt::AlignRight | Qt::AlignVCenter, "now");

    auto draw = [&](const QColor& colour, Qt::PenStyle style, bool dec) {
        QPainterPath path;
        for (std::size_t i = 0; i < points_.size(); ++i) {
            const QPointF q(X(i), Y(dec ? points_[i].y() : points_[i].x()));
            if (i == 0) path.moveTo(q);
            else path.lineTo(q);
        }
        p.setPen(QPen(colour, 1.6, style));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        p.setPen(Qt::NoPen);   // where it is now (and all there is to see of a single step)
        p.setBrush(colour);
        p.drawEllipse(path.currentPosition(), 2.5, 2.5);
    };
    draw(kDec, Qt::DashLine, true);
    draw(kRa, Qt::SolidLine, false);

    // which line is which, and the RMS
    const double right = width() - 10.0;
    p.setPen(QPen(kDec, 1.6, Qt::DashLine));
    p.drawLine(QPointF(right - 46, 13), QPointF(right - 28, 13));
    p.setPen(kDec);
    p.drawText(QRectF(right - 24, 5, 24, 16), Qt::AlignLeft | Qt::AlignVCenter, "Dec");
    p.setPen(QPen(kRa, 1.6));
    p.drawLine(QPointF(right - 92, 13), QPointF(right - 74, 13));
    p.setPen(kRa);
    p.drawText(QRectF(right - 70, 5, 20, 16), Qt::AlignLeft | Qt::AlignVCenter, "RA");
    QFont big = theme::monoFont();
    big.setPixelSize(12);
    p.setFont(big);
    p.setPen(theme::kText);
    p.drawText(QRectF(10, 5, right - 110, 16), Qt::AlignLeft | Qt::AlignVCenter, readout_);
}

// ---------------------------------------------------------------- GuidingPane

GuidingPane::GuidingPane(QWidget* parent) : QWidget(parent) {
    phd2_ = new Phd2(this);
    const QSettings st;

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(16, 16, 16, 16);
    // which guider: PHD2, or SlopCap's own with the second camera (setOwnGuider() gives its part)
    auto* withRow = new QHBoxLayout;
    withRow->setSpacing(8);
    auto* withTitle = theme::section("Guide with");
    withTitle->setFixedWidth(250);
    withRow->addWidget(withTitle);
    with_ = new QComboBox;
    with_->addItem("PHD2");
    with_->setAccessibleName("Guide with");
    with_->setMinimumWidth(320);
    with_->setMaximumWidth(620);
    withRow->addWidget(with_, 1);
    withRow->addStretch(0);
    outer->addLayout(withRow);
    outer->addSpacing(6);
    auto* frame = new QFrame;
    phd2Frame_ = frame;
    frame->setObjectName("deviceArea");
    frame->setStyleSheet(QString("QFrame#deviceArea { border: 1px solid %1; border-radius: 8px; }").arg(theme::kLine.name()));
    outer->addWidget(frame);
    ownFrame_ = new QFrame;
    ownFrame_->setObjectName("deviceArea");
    ownFrame_->setStyleSheet(frame->styleSheet());
    ownFrame_->setVisible(false);
    outer->addWidget(ownFrame_);
    outer->addStretch(1);
    auto* v = new QVBoxLayout(frame);
    v->setContentsMargins(14, 12, 14, 12);
    v->setSpacing(10);

    // where PHD2 is, as the other pages say which device
    auto* top = new QHBoxLayout;
    top->setSpacing(8);
    auto* title = theme::section("Guiding (PHD2)");
    title->setFixedWidth(250);   // (its field where the other pages' boxes are)
    top->addWidget(title);
    address_ = new QLineEdit(st.value("guiding/address", kDefaultAddress).toString());
    address_->setProperty("role", "mono");
    address_->setMinimumWidth(320);
    address_->setMaximumWidth(620);
    address_->setPlaceholderText(kDefaultAddress);
    address_->setAccessibleName("PHD2 address");
    address_->setToolTip("The computer PHD2 runs on, and its server's port: localhost:4400 for a PHD2 on this computer. A second PHD2 on the "
                         "same computer has port 4401. In PHD2, Tools > Enable Server has to be ticked.");
    top->addWidget(address_, 1);
    connect_ = theme::button("Connect");
    connect_->setMinimumWidth(110);
    top->addWidget(connect_);
    top->addStretch(0);
    v->addLayout(top);
    problem_ = theme::label("", "muted");
    problem_->setWordWrap(true);
    problem_->setStyleSheet("color: #ff6b6b;");
    problem_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    problem_->setVisible(false);
    v->addWidget(problem_);

    auto* body = new QHBoxLayout;
    body->setSpacing(28);
    // what PHD2 is and what it is doing, read-only
    facts_ = new FactsGrid;
    facts_->setMinimumWidth(400);
    facts_->setMaximumWidth(520);
    body->addWidget(facts_, 5, Qt::AlignTop);

    // what PHD2 is told to do, and with which numbers
    auto* gv = part(body, "Guiding", 240, 320, 3);
    auto* row1 = new QHBoxLayout;
    row1->setSpacing(8);
    start_ = theme::button("Start guiding", "accent");
    start_->setToolTip("PHD2 starts looping, picks a guide star, calibrates if it has no calibration, guides, and says when guiding is steady");
    stop_ = theme::button("Stop");
    stop_->setToolTip("PHD2 stops guiding and stops taking frames");
    row1->addWidget(start_, 2);
    row1->addWidget(stop_, 1);
    gv->addLayout(row1);
    auto* row2 = new QHBoxLayout;
    row2->setSpacing(8);
    pause_ = theme::button("Pause");
    pause_->setToolTip("Pause: PHD2 keeps watching the star but sends the mount nothing, until Resume");
    dither_ = theme::button("Dither");
    dither_->setToolTip("PHD2 shifts where it holds the star by a random few pixels (up to \"Dither by\") and settles there");
    row2->addWidget(pause_, 1);
    row2->addWidget(dither_, 1);
    gv->addLayout(row2);
    status_ = theme::label("", "muted");
    status_->setWordWrap(true);
    status_->setAccessibleName("Guiding status");
    status_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    status_->setVisible(false);
    gv->addWidget(status_);

    settlePixels_ = new QDoubleSpinBox;
    settlePixels_->setRange(0.1, 50);
    settlePixels_->setDecimals(1);
    settlePixels_->setSingleStep(0.5);
    settlePixels_->setSuffix(" px");
    settleSeconds_ = new QSpinBox;
    settleSeconds_->setRange(1, 600);
    settleSeconds_->setSuffix(" s");
    settleTimeout_ = new QSpinBox;
    settleTimeout_->setRange(1, 3600);
    settleTimeout_->setSuffix(" s");
    ditherPixels_ = new QDoubleSpinBox;
    ditherPixels_->setRange(0.1, 100);
    ditherPixels_->setDecimals(1);
    ditherPixels_->setSuffix(" px");
    const Phd2::Settle usual;
    settlePixels_->setValue(st.value("guiding/settlePixels", usual.pixels).toDouble());
    settleSeconds_->setValue(st.value("guiding/settleSeconds", static_cast<int>(usual.time)).toInt());
    settleTimeout_->setValue(st.value("guiding/settleTimeout", static_cast<int>(usual.timeout)).toInt());
    ditherPixels_->setValue(st.value("guiding/ditherPixels", 5.0).toDouble());
    // the numbers beside their names, a row each: they go with the buttons above
    auto* numbers = new QGridLayout;
    numbers->setHorizontalSpacing(10);
    numbers->setVerticalSpacing(6);
    numbers->setColumnStretch(1, 1);
    const std::pair<const char*, QAbstractSpinBox*> boxes[] = {
        {"Settle within", settlePixels_}, {"Settle for", settleSeconds_}, {"Settle timeout", settleTimeout_}, {"Dither by", ditherPixels_}};
    int row = 0;
    for (const auto& [name, box] : boxes) {
        box->setKeyboardTracking(false);   // a number counts when it's finished, not at every digit
        box->setProperty("role", "mono");
        box->setAccessibleName(name);
        numbers->addWidget(theme::label(name, "muted"), row, 0);
        numbers->addWidget(box, row++, 1);
    }
    gv->addLayout(numbers);
    ditherRaOnly_ = new QCheckBox("Dither in RA only");
    ditherRaOnly_->setChecked(st.value("guiding/ditherRaOnly", false).toBool());
    gv->addWidget(ditherRaOnly_);
    auto_ = new QCheckBox("Connect at start");
    auto_->setToolTip("Connect to PHD2 when SlopCap starts. PHD2 has to be running by then: SlopCap tries once.");
    auto_->setChecked(st.value("guiding/connectAtStart", false).toBool());
    gv->addWidget(auto_);
    note(gv, "Settle: after a start or a dither PHD2 calls guiding steady once the star has stayed within so many pixels of its "
             "place for so many seconds, and gives up at the timeout. Dither by: the most the star's place is shifted, times "
             "PHD2's own dither scale.");

    // the star's distance from its place, step by step
    auto* hv = part(body, "Guide graph", 280, 520, 4);
    graph_ = new GuideGraph;
    graph_->setMinimumHeight(200);
    graph_->setMaximumHeight(300);
    hv->addWidget(graph_, 1);
    note(hv, QString("The guide star's distance from where PHD2 holds it, in RA and in Dec, over the last %1 guide steps. The RMS is "
                     "over the same steps and counted as in PHD2's own graph: the scatter about the mean, without the steps taken "
                     "while PHD2 was settling.").arg(GuideGraph::kSteps));
    body->addStretch(1);
    v->addLayout(body);

    // ---- the buttons
    connect(connect_, &QPushButton::clicked, this, [this] {
        if (phd2_->isConnected() || phd2_->isConnecting()) disconnectNow();
        else connectNow();
    });
    connect(address_, &QLineEdit::returnPressed, this, [this] {
        if (!phd2_->isConnected() && !phd2_->isConnecting()) connectNow();
    });
    connect(start_, &QPushButton::clicked, this, [this] {
        say("Starting: PHD2 picks a star, calibrates if it has to, guides and settles…");
        phd2_->guide(settle(), false, [this](const Phd2::Reply& r) {
            if (!r.ok) say("PHD2 would not start guiding: " + sentence(r.error));
        });
    });
    connect(stop_, &QPushButton::clicked, this, [this] {
        say({});
        phd2_->stopCapture([this](const Phd2::Reply& r) {
            if (!r.ok) say("PHD2 would not stop: " + sentence(r.error));
        });
    });
    connect(pause_, &QPushButton::clicked, this, [this] {
        const bool resume = phd2_->state() == Phd2::State::Paused;
        say({});
        phd2_->setPaused(!resume, false, [this, resume](const Phd2::Reply& r) {
            if (!r.ok) say(QString("PHD2 would not %1: ").arg(resume ? "resume" : "pause") + sentence(r.error));
        });
    });
    connect(dither_, &QPushButton::clicked, this, [this] {
        say("Dithering: PHD2 shifts the star's place and settles…");
        phd2_->dither(ditherPixels_->value(), ditherRaOnly_->isChecked(), settle(), [this](const Phd2::Reply& r) {
            if (!r.ok) say("PHD2 would not dither: " + sentence(r.error));
        });
    });

    // ---- kept for the next start, as they are changed
    connect(address_, &QLineEdit::editingFinished, this, [this] {
        if (Phd2::parseAddress(address())) QSettings().setValue("guiding/address", address());   // (what is no address isn't kept)
    });
    connect(settlePixels_, &QDoubleSpinBox::valueChanged, this, [](double px) { QSettings().setValue("guiding/settlePixels", px); });
    connect(settleSeconds_, &QSpinBox::valueChanged, this, [](int s) { QSettings().setValue("guiding/settleSeconds", s); });
    connect(settleTimeout_, &QSpinBox::valueChanged, this, [](int s) { QSettings().setValue("guiding/settleTimeout", s); });
    connect(ditherPixels_, &QDoubleSpinBox::valueChanged, this, [](double px) { QSettings().setValue("guiding/ditherPixels", px); });
    connect(ditherRaOnly_, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("guiding/ditherRaOnly", on); });
    connect(auto_, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("guiding/connectAtStart", on); });

    // ---- what PHD2 says
    connect(phd2_, &Phd2::changed, this, &GuidingPane::refresh);
    connect(phd2_, &Phd2::connectedChanged, this, [this](bool on) {
        lost_ = false;
        said_.clear();
        if (on) setProblem({});
        refresh();
        emit connectedChanged(on);
        if (on) emit message("PHD2 " + phd2_->version() + " connected");
    });
    connect(phd2_, &Phd2::failed, this, [this](const QString& why) {
        setProblem(why);
        refresh();
        emit message(why);
    });
    connect(phd2_, &Phd2::stateChanged, this, [this](Phd2::State s) {
        // the star lost is said once, not once a frame; and once when it is back
        if (s == Phd2::State::LostLock && !lost_) {
            lost_ = true;
            const QString how = phd2_->starLostStatus();
            say(how.isEmpty() ? QString("PHD2 lost the guide star.") : QString("PHD2 lost the guide star (%1).").arg(how));
            emit message(said_);
        } else if (s == Phd2::State::Guiding && lost_) {
            lost_ = false;
            say("PHD2 has the guide star again.");
            emit message(said_);
        } else if (s != Phd2::State::LostLock) {
            lost_ = false;
        }
    });
    connect(phd2_, &Phd2::settlingProgress, this, [this](double pixels, double time, double settleTime, bool starLocked) {
        if (!starLocked) return say("Settling: the star isn't found in this frame.");
        say(QString("Settling: %1 px from its place, steady for %2 of %3 s.").arg(pixels, 0, 'f', 2).arg(time, 0, 'f', 0).arg(settleTime, 0, 'f', 0));
    });
    connect(phd2_, &Phd2::settleDone, this, [this](bool ok, const QString& why) {
        say(ok ? QString("Settled: guiding is steady.") : "Guiding did not settle: " + sentence(why));
        emit message(said_);
    });
    connect(phd2_, &Phd2::alert, this, [this](const QString& text, const QString&) {
        say("PHD2 says: " + sentence(text));
        emit message(said_);
    });

    refresh();
    // (once the window is up and has wired the pane: what the connection does is then heard)
    if (auto_->isChecked()) QMetaObject::invokeMethod(this, &GuidingPane::connectNow, Qt::QueuedConnection);
}

QString GuidingPane::address() const { return address_->text().trimmed(); }

void GuidingPane::connectTo(const QString& address) {
    address_->setText(address.trimmed());
    connectNow();
}

void GuidingPane::connectNow() {
    if (address().isEmpty()) address_->setText(kDefaultAddress);
    const auto where = Phd2::parseAddress(address());
    if (!where) {
        setProblem(QString("\"%1\" is not an address. Type the name or address of the computer PHD2 runs on, and after a colon its "
                           "port if that isn't 4400: localhost, or 192.168.1.20:4401.").arg(address()));
        return;
    }
    QSettings().setValue("guiding/address", address());
    setProblem({});
    phd2_->connectToPhd2(where->host, where->port);
    refresh();
}

void GuidingPane::disconnectNow() {
    setProblem({});
    phd2_->disconnectFromPhd2();
    refresh();
}

Phd2::Settle GuidingPane::settle() const {
    Phd2::Settle s;
    s.pixels = settlePixels_->value();
    s.time = settleSeconds_->value();
    s.timeout = settleTimeout_->value();
    return s;
}

void GuidingPane::setProblem(const QString& text) {
    problem_->setText(text);
    problem_->setVisible(!text.isEmpty());
}

QString GuidingPane::problem() const { return problem_->isHidden() ? QString() : problem_->text(); }

QString GuidingPane::status() const { return status_->isHidden() ? QString() : status_->text(); }

QString GuidingPane::fact(const QString& name) const { return facts_->fact(name); }

void GuidingPane::say(const QString& text) {
    said_ = text;
    refresh();
}

void GuidingPane::setOwnGuider(QWidget* part, std::function<bool()> busy) {
    ownBusy_ = std::move(busy);
    auto* v = new QVBoxLayout(ownFrame_);
    v->setContentsMargins(14, 12, 14, 12);
    v->addWidget(theme::section("Guiding with the second camera"));
    v->addWidget(part);
    with_->addItem("The second camera (SlopCap guides)");
    connect(with_, &QComboBox::currentIndexChanged, this, [this](int i) {
        QSettings().setValue("guiding/with", i == 1 ? "own" : "phd2");
        phd2Frame_->setVisible(i == 0);
        ownFrame_->setVisible(i == 1);
    });
    useOwn(QSettings().value("guiding/with").toString() == "own");
}

bool GuidingPane::usingOwn() const { return with_->currentIndex() == 1; }

void GuidingPane::useOwn(bool on) {
    if (with_->count() < 2) return;
    with_->setCurrentIndex(on ? 1 : 0);
    phd2Frame_->setVisible(!on);
    ownFrame_->setVisible(on);
}

void GuidingPane::refresh() {
    const Phd2& p = *phd2_;
    using S = Phd2::State;
    const bool on = p.isConnected(), busy = p.isConnecting();
    const S state = p.state();
    address_->setEnabled(!on && !busy);
    connect_->setText(on || busy ? "Disconnect" : "Connect");
    connect_->setToolTip(on ? "Leave PHD2: it goes on with what it is doing" : busy ? "Stop trying to connect" : "Connect to PHD2 at this address");

    // each button only while it can do something
    const bool gear = p.equipmentConnected().value_or(false);
    start_->setEnabled(on && gear && !p.settling() && (state == S::Stopped || state == S::Selected || state == S::Looping));
    stop_->setEnabled(on && (p.settling() || state == S::Looping || state == S::Calibrating || state == S::Guiding || state == S::LostLock ||
                             state == S::Paused));
    pause_->setText(state == S::Paused ? "Resume" : "Pause");
    pause_->setEnabled(on && (state == S::Guiding || state == S::LostLock || state == S::Paused));
    dither_->setEnabled(on && state == S::Guiding && !p.settling());

    // what was last said; with nothing said, what stands in the way
    QString line = on ? said_ : QString();
    if (line.isEmpty() && on && p.equipmentConnected() == false)
        line = "PHD2's equipment isn't connected. Connect it in PHD2 (Connect Equipment, the plug at the bottom left); then guiding can be "
               "started from here.";
    if (status_->text() != line) status_->setText(line);
    status_->setVisible(!line.isEmpty());

    const Phd2::Rms rms = p.rms(GuideGraph::kSteps);
    const auto scale = p.pixelScale();
    const auto lock = p.lockPosition();
    CameraFacts rows;
    rows.emplace_back("State", stateText(p));
    rows.emplace_back("PHD2 version", on ? p.version() : kDash);
    rows.emplace_back("Profile", on && !p.profile().isEmpty() ? p.profile() : kDash);
    rows.emplace_back("Equipment", !p.equipmentConnected() ? kDash : *p.equipmentConnected() ? QString("Connected") : QString("Not connected"));
    rows.emplace_back("Lock position", lock ? QString("%1, %2").arg(lock->x(), 0, 'f', 1).arg(lock->y(), 0, 'f', 1) : kDash);
    rows.emplace_back("Star SNR", p.snr() ? QString::number(*p.snr(), 'f', 1) : kDash);
    rows.emplace_back("Pixel scale", scale ? QString("%1″/px").arg(*scale, 0, 'f', 2) : on ? QString("Not known to PHD2") : kDash);
    rows.emplace_back("RMS RA", rms.steps > 0 ? distance(rms.ra, rms.raArcsec) : kDash);
    rows.emplace_back("RMS Dec", rms.steps > 0 ? distance(rms.dec, rms.decArcsec) : kDash);
    rows.emplace_back("RMS total", rms.steps > 0 ? distance(rms.total, rms.totalArcsec) : kDash);
    facts_->setFacts(rows);

    graph_->setEmptyText(!on ? "PHD2 not connected" : "No guide steps yet");
    if (p.steps().empty()) {
        graph_->clear();
    } else {
        const QString unit = scale ? QString("″") : QString(" px");
        auto in = [&](double pixels) { return QString::number(pixels * scale.value_or(1.0), 'f', 2) + unit; };
        graph_->set(p.steps(), scale, rms.steps > 0 ? QString("RMS %1 · RA %2 · Dec %3").arg(in(rms.total), in(rms.ra), in(rms.dec)) : QString());
    }
}

}  // namespace slopcap::app
