#include "app/mosaic_panel.hpp"

#include "app/automation.hpp"
#include "app/main_window.hpp"
#include "app/theme.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTime>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace slopcap::app {

namespace {
/// The automation's answers are for scripts too, so they begin in lower case: as a sentence on the page, a capital.
QString sentence(QString s) {
    if (!s.isEmpty()) s[0] = s[0].toUpper();
    return s;
}

}  // namespace

// ---------------------------------------------------------------- the diagram

MosaicDiagram::MosaicDiagram(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(240);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void MosaicDiagram::set(const QJsonObject& plan, int current, int done) {
    plan_ = plan, current_ = current, done_ = done;
    update();
}

void MosaicDiagram::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF area(0.5, 0.5, width() - 1, height() - 1);
    p.setPen(Qt::NoPen);
    p.setBrush(theme::kGround);
    p.drawRoundedRect(area, 4, 4);
    QFont f = theme::monoFont();
    f.setPixelSize(10);
    p.setFont(f);
    if (!plan_["ok"].toBool()) {
        p.setPen(theme::kDim);
        p.drawText(area.adjusted(10, 10, -10, -10), Qt::AlignCenter | Qt::TextWordWrap, plan_["error"].toString().isEmpty() ? QString("No plan") : sentence(plan_["error"].toString()));
        return;
    }
    const double d = plan_["diameter"].toDouble(), fw = plan_["fieldWidth"].toDouble(), fh = plan_["fieldHeight"].toDouble();
    const QJsonArray tiles = plan_["tiles"].toArray();
    // the extent of disc and tiles, to fit
    double half = d / 2;
    for (const auto& v : tiles) {
        const auto t = v.toArray();
        half = std::max({half, std::abs(t[0].toDouble()) + fw / 2, std::abs(t[1].toDouble()) + fh / 2});
    }
    const double scale = (std::min(area.width(), area.height()) - 20) / (2 * half);
    const QPointF c = area.center();
    // east to the left, north up
    auto at = [&](double east, double north) { return QPointF(c.x() - east * scale, c.y() - north * scale); };
    p.setPen(QPen(theme::kMuted, 1));
    p.setBrush(QColor(0x2b, 0x31, 0x3a));
    p.drawEllipse(c, d / 2 * scale, d / 2 * scale);
    for (int i = 0; i < tiles.size(); ++i) {
        const auto t = tiles[i].toArray();
        const QPointF m = at(t[0].toDouble(), t[1].toDouble());
        const QRectF r(m.x() - fw / 2 * scale, m.y() - fh / 2 * scale, fw * scale, fh * scale);
        QColor fill = theme::kGood;
        fill.setAlpha(i < done_ ? 70 : 0);
        p.setBrush(fill);
        p.setPen(QPen(i == current_ ? theme::kAccent : theme::kDim, i == current_ ? 2 : 1));
        p.drawRect(r);
        p.setPen(i == current_ ? theme::kAccent : theme::kMuted);
        p.drawText(r, Qt::AlignCenter, QString::number(i + 1));
    }
    p.setPen(theme::kDim);
    p.drawText(QRectF(area.left() + 6, area.top() + 4, 20, 12), Qt::AlignLeft, "N");
    p.drawText(QRectF(area.left() + 6, area.top() + 16, 20, 12), Qt::AlignLeft, "E←");
}

// ---------------------------------------------------------------- the panel

MosaicPanel::MosaicPanel(MainWindow& window, QObject* parent) : QObject(parent), w_(window) {
    QSettings st;
    st.beginGroup("mosaic");
    left_ = new QWidget;
    auto* l = new QVBoxLayout(left_);
    l->setContentsMargins(16, 16, 16, 16);
    l->setSpacing(10);
    l->addWidget(theme::section("Mosaic"));
    auto* what = theme::label("The Moon or the Sun larger than the frame, in tiles: the mount goes to each in turn, lets the picture settle "
                              "and records, for a stitching program to put together after stacking. Square the camera with the sky "
                              "first (its long side east-west), and track at the lunar or solar rate.",
                              "dim");
    what->setWordWrap(true);
    l->addWidget(what);
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(6);
    auto row = [&](int r, const QString& caption, QWidget* w) {
        grid->addWidget(theme::label(caption, "muted"), r, 0);
        grid->addWidget(w, r, 1);
        w->setAccessibleName(caption);
        w->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        w->setMinimumWidth(60);
    };
    body_ = new QComboBox;
    body_->addItems({"Moon", "Sun"});
    body_->setCurrentText(st.value("body", "Moon").toString());
    row(0, "Body", body_);
    overlap_ = new QSpinBox;
    overlap_->setRange(5, 60);
    overlap_->setSuffix(" %");
    overlap_->setValue(st.value("overlap", 20).toInt());
    overlap_->setToolTip("How much of the field neighbouring tiles share: the stitching program needs some to match them");
    row(1, "Overlap", overlap_);
    auto* amount = new QWidget;
    auto* ah = new QHBoxLayout(amount);
    ah->setContentsMargins(0, 0, 0, 0);
    ah->setSpacing(6);
    amount_ = new QSpinBox;
    amount_->setRange(1, 10'000'000);
    amount_->setValue(st.value("amount", 500).toInt());
    amount_->setAccessibleName("Per tile amount");
    unit_ = new QComboBox;
    unit_->addItems({"frames", "seconds"});
    unit_->setCurrentIndex(st.value("seconds", false).toBool() ? 1 : 0);
    unit_->setAccessibleName("Per tile unit");
    for (QWidget* w : {static_cast<QWidget*>(amount_), static_cast<QWidget*>(unit_)}) w->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    ah->addWidget(amount_, 1);
    ah->addWidget(unit_, 1);
    row(2, "Each tile", amount);
    settle_ = new QSpinBox;
    settle_->setRange(0, 60);
    settle_->setSuffix(" s");
    settle_->setValue(st.value("settle", 3).toInt());
    settle_->setToolTip("After each slew, before recording: the mount stops ringing");
    row(3, "Settle", settle_);
    grid->setColumnStretch(1, 1);
    l->addLayout(grid);
    turned_ = new QCheckBox("Camera turned a quarter");
    turned_->setToolTip("The frame's long side north-south");
    turned_->setChecked(st.value("turned", false).toBool());
    l->addWidget(turned_);
    l->addStretch(1);
    estimate_ = theme::label("", "muted");
    estimate_->setWordWrap(true);
    estimate_->setAccessibleName("Mosaic estimate");
    l->addWidget(estimate_);
    run_ = theme::button("Run the mosaic", "accent");
    l->addWidget(run_);
    message_ = theme::label("", "dim");
    message_->setWordWrap(true);
    message_->setAccessibleName("Mosaic message");
    message_->hide();
    l->addWidget(message_);

    right_ = new QWidget;
    auto* r = new QVBoxLayout(right_);
    r->setContentsMargins(16, 16, 16, 16);
    r->setSpacing(10);
    r->addWidget(theme::section("The tiles"));
    diagram_ = new MosaicDiagram;
    r->addWidget(diagram_);
    now_ = theme::label("", "muted");
    now_->setWordWrap(true);
    now_->setAccessibleName("Mosaic now");
    r->addWidget(now_);
    log_ = theme::label("", "monoDim");
    log_->setWordWrap(true);
    log_->setAccessibleName("Mosaic log");
    r->addWidget(log_);
    r->addStretch(1);

    timer_ = new QTimer(this);
    timer_->setInterval(10000);
    connect(timer_, &QTimer::timeout, this, &MosaicPanel::replan);
    for (auto* b : {overlap_, amount_, settle_}) connect(b, &QSpinBox::valueChanged, this, &MosaicPanel::replan);
    for (auto* c : {body_, unit_}) connect(c, &QComboBox::currentIndexChanged, this, &MosaicPanel::replan);
    connect(turned_, &QCheckBox::toggled, this, &MosaicPanel::replan);
    connect(run_, &QPushButton::clicked, this, &MosaicPanel::run);
    connect(&w_.automation(), &Automation::changed, this, &MosaicPanel::follow);
    // each tile's recording, as it is saved
    connect(&w_, &MainWindow::recordingEnded, this, [this](const QJsonObject& rec) {
        if (!running()) return;
        lines_ << QString("%1  %2  %3 frames").arg(QTime::currentTime().toString("HH:mm:ss"), rec["file"].toString(), QLocale(QLocale::English).toString(rec["frames"].toInteger()));
        log_->setText(lines_.join("\n"));
    });
}

void MosaicPanel::setActive(bool on) {
    active_ = on;
    if (on) {
        replan();
        timer_->start();
    } else {
        timer_->stop();
    }
}

bool MosaicPanel::running() const { return w_.automation().progress().value("running").toString() == "mosaic"; }
QString MosaicPanel::estimate() const { return estimate_->text(); }
QString MosaicPanel::message() const { return message_->isHidden() ? QString() : message_->text(); }
QStringList MosaicPanel::log() const { return lines_; }
int MosaicPanel::tiles() const { return plan_["ok"].toBool() ? static_cast<int>(plan_["tiles"].toArray().size()) : 0; }

void MosaicPanel::say(const QString& text, bool wrong) {
    message_->setText(text);
    message_->setVisible(!text.isEmpty());
    theme::setStyleIfChanged(message_, wrong ? QString("color: %1;").arg(theme::kRecText.name()) : QString());
}

QJsonObject MosaicPanel::request() const {
    QJsonObject r{{"body", body_->currentText()},
                  {"overlap", overlap_->value() / 100.0},
                  {"settle", settle_->value()},
                  {"turned", turned_->isChecked() ? "yes" : "no"}};
    if (unit_->currentIndex() == 1) r["seconds"] = amount_->value();
    else r["frames"] = amount_->value();
    return r;
}

void MosaicPanel::save() const {
    QSettings st;
    st.beginGroup("mosaic");
    st.setValue("body", body_->currentText());
    st.setValue("overlap", overlap_->value());
    st.setValue("amount", amount_->value());
    st.setValue("seconds", unit_->currentIndex() == 1);
    st.setValue("settle", settle_->value());
    st.setValue("turned", turned_->isChecked());
}

void MosaicPanel::replan() {
    save();
    plan_ = w_.automation().mosaicPlan(request());
    const QJsonObject progress = w_.automation().progress();
    const bool on = running();
    diagram_->set(plan_, on ? progress["tile"].toInt() : -1, on ? progress["tile"].toInt() : 0);
    if (!plan_["ok"].toBool()) {
        estimate_->setText(sentence(plan_["error"].toString()));
        return;
    }
    const int n = tiles();
    const QJsonObject status = w_.status();
    const double fps = status["fps"].toDouble(), frameBytes = status["camera"].toObject()["frameBytes"].toDouble();
    const double perTile = unit_->currentIndex() == 1 ? amount_->value() : (fps > 0 ? amount_->value() / fps : 0);
    const double frames = unit_->currentIndex() == 1 ? amount_->value() * fps : amount_->value();
    QStringList parts{QString("%1 tiles in %2 rows").arg(n).arg(plan_["rows"].toInt()),
                      QString("a field of %1′ × %2′ on a disc %3′ across")
                          .arg(plan_["fieldWidth"].toDouble() / 60, 0, 'f', 1)
                          .arg(plan_["fieldHeight"].toDouble() / 60, 0, 'f', 1)
                          .arg(plan_["diameter"].toDouble() / 60, 0, 'f', 1)};
    if (fps > 0) {
        const double minutes = n * (perTile + settle_->value() + 5) / 60;   // (some 5 s a slew between neighbours)
        parts << QString("about %1 min and %2 GB").arg(minutes, 0, 'f', minutes < 10 ? 1 : 0).arg(n * frames * frameBytes / 1e9, 0, 'f', 1);
    }
    estimate_->setText(parts.join(" · "));
}

void MosaicPanel::run() {
    if (running()) return w_.automation().stop();
    QJsonObject r = request();
    if (body_->currentText() == "Sun") {
        if (w_.unattended() || QMessageBox::question(left_->window(), "SlopCap",
                                                     "A mosaic of the Sun?\n\nOnly with a solar filter over the whole aperture, and the finder covered "
                                                     "or filtered too.") != QMessageBox::Yes)
            return;
        r["sun"] = "yes";
    }
    say({});
    lines_.clear();
    log_->clear();
    w_.automation().mosaic(r, [this](const QJsonObject& a) {
        const int made = static_cast<int>(a["tiles"].toArray().size());
        if (a["ok"].toBool()) say(QString("Done: %1 tiles, named …-tile01 to …-tile%2.").arg(made).arg(made, 2, 10, QChar('0')));
        else if (a["error"].toString() == "stopped") say(QString("Stopped at %1, after %2 tiles.").arg(a["at"].toString()).arg(made));
        else say(sentence(QString("%1%2").arg(a.contains("at") ? a["at"].toString() + ": " : QString(), a["error"].toString())), true);
        replan();
    });
    follow();
}

void MosaicPanel::follow() {
    const bool on = running();
    run_->setText(on ? "Stop the mosaic" : "Run the mosaic");
    run_->setProperty("variant", on ? "stop" : "accent");
    theme::restyle(run_);
    now_->setText(on ? w_.automation().describe() : lines_.isEmpty() ? QString() : QString("The mosaic has ended"));
    if (on) {
        const int at = w_.automation().progress()["tile"].toInt();
        diagram_->set(plan_, at, at);
    }
}

}  // namespace slopcap::app
