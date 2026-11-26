#include "app/cameras_page.hpp"

#include "app/temperature_graph.hpp"
#include "app/theme.hpp"
#include "pipeline/capture_session.hpp"

#include <QPixmap>
#include <QPainter>
#include <QIcon>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStandardItemModel>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace slopcap::app {

namespace {

const char* const kMakers[] = {"asi", "qhy", "playerone", "touptek", "mallincam"};
const QString kDash = "—";
const QString kReplay = "replay…";   ///< the box's "Replay a recording…" line, as its spec

/// A real camera's spec (one of the makers' SDKs), not a replayed recording or something mistyped.
bool realCamera(const QString& spec) {
    const QString maker = spec.section(':', 0, 0).trimmed().toLower();
    return std::any_of(std::begin(kMakers), std::end(kMakers), [&](const char* m) { return maker == m; });
}

QString number(double v) { return QString::number(v, 'g', 7); }

QString exposure(double us) {
    if (us < 1e6) return QString("%1 ms").arg(us / 1000.0, 0, 'g', 4);
    return QString("%1 s").arg(us / 1e6, 0, 'g', 4);
}

const ControlInfo* find(const std::vector<ControlInfo>& controls, const char* name) {
    for (const auto& c : controls)
        if (c.name == name) return &c;
    return nullptr;
}

std::optional<double> value(const CameraNow& now, const char* name) {
    const auto it = now.values.find(name);
    return it == now.values.end() ? std::nullopt : std::optional(it->second);
}

/// "200 (0 – 600)": where a control is, and how far it goes.
QString withRange(const std::vector<ControlInfo>& controls, const CameraNow& now, const char* name, QString (*text)(double)) {
    const auto* c = find(controls, name);
    if (!c) return kDash;
    const QString range = QString("%1 – %2").arg(text(c->min), text(c->max));
    const auto v = value(now, name);
    return v ? QString("%1 (%2)").arg(text(*v), range) : range;
}

}  // namespace

QString cameraSettingsKey(const CameraInfo& info) {
    QString out;
    for (QChar c : QString::fromStdString(info.vendor + "-" + info.model + "-" + info.serial)) out += (c.isLetterOrNumber() || c == '-') ? c : QChar('_');
    return out;
}

QString cameraSpecKey(const QString& spec) {
    const QString s = spec.trimmed();
    if (!realCamera(s)) return s;
    return s.contains(':') ? s.toLower() : s.toLower() + ":0";
}

bool sameCamera(const QString& a, const QString& b) { return realCamera(a) && realCamera(b) && cameraSpecKey(a) == cameraSpecKey(b); }

QString cameraOpenError(const QString& spec, const QString& why) {
    QString text = QString("Could not open %1: %2.").arg(spec.trimmed(), why);
    // the usual reason with a camera that is plugged in and listed: a program that has it doesn't share it
    if (realCamera(spec))
        text += " Another program may be using it (N.I.N.A., SharpCap, the maker's own): disconnect the camera there, or close that program, "
                "then Connect again.";
    return text;
}

void readCamera(ICamera& camera, CaptureSession* session, const std::vector<ControlInfo>& controls, const std::shared_ptr<CameraReadings>& into) {
    std::vector<std::string> names;
    for (const auto& c : controls)
        if (!c.writable) names.push_back(c.name);
    if (names.empty()) return;
    auto read = [names, into](ICamera& cam) {
        for (const auto& n : names) {
            std::optional<double> v;
            try {
                v = cam.control(n);
            } catch (const CameraError&) {
            }
            const std::lock_guard lock(into->mutex);
            if (v) into->values[n] = *v;
            else into->values.erase(n);
        }
    };
    if (session) session->post(read);
    else read(camera);
}

std::optional<double> cameraTemperature(const CameraInfo& info, const std::map<std::string, double>& values) {
    const auto it = values.find("Temperature");
    if (it == values.end()) return std::nullopt;
    return info.vendor == "ZWO" ? it->second / 10 : it->second;   // (ZWO: tenths of a degree)
}

std::optional<double> coolerPercent(const std::vector<ControlInfo>& controls, const std::map<std::string, double>& values) {
    for (const char* name : {"CoolPowerPerc", "CoolerPowerPerc", "CoolerPower"})
        if (const auto it = values.find(name); it != values.end()) {
            const auto* c = find(controls, name);
            return c && c->max > 0 ? 100 * it->second / c->max : it->second;   // (QHY's is 0 to 255)
        }
    return std::nullopt;
}

CameraFacts cameraFacts(const CameraInfo* info, const std::vector<ControlInfo>& controls, const CameraNow& now) {
    CameraFacts f;
    auto add = [&](const char* name, const QString& text) { f.emplace_back(name, !info || text.isEmpty() ? kDash : text); };
    const CameraInfo none;
    const CameraInfo& i = info ? *info : none;
    f.emplace_back("State", now.state);
    // what the camera is
    add("Name", QString::fromStdString(i.model));
    add("Maker", QString::fromStdString(i.vendor));
    add("Serial", QString::fromStdString(i.serial));
    add("Sensor", i.bayer == Bayer::None ? QString("Mono") : QString("Colour · %1").arg(bayerName(i.bayer)));
    add("Sensor size", QString("%1 × %2 px").arg(i.sensorWidth).arg(i.sensorHeight));
    add("Pixel size", i.pixelUm > 0 ? QString("%1 µm").arg(i.pixelUm, 0, 'f', 2) : QString());
    add("ADC", i.adcBits ? QString("%1-bit").arg(*i.adcBits) : QString());
    QStringList bins;
    for (int b : i.bins) bins << QString("%1×").arg(b);
    add("Binning", bins.join(", "));
    // what it is doing
    add("In use", now.roi ? QString("%1 × %2 at %3, %4 · %5-bit%6")
                                .arg(now.roi->width)
                                .arg(now.roi->height)
                                .arg(now.roi->x)
                                .arg(now.roi->y)
                                .arg(now.bitDepth)
                                .arg(now.roi->bin > 1 ? QString(" · bin %1").arg(now.roi->bin) : QString())
                          : QString());
    add("Exposure", withRange(controls, now, "Exposure", exposure));   // (every backend takes it in microseconds)
    add("Gain", withRange(controls, now, "Gain", number));
    add("Offset", withRange(controls, now, "Offset", number));
    add("Frame rate", now.fps ? QString("%1 fps").arg(*now.fps, 0, 'f', 1) : QString());
    add("Dropped", now.dropped);
    const auto t = cameraTemperature(i, now.values);
    add("Temperature", t ? QString("%1 °C").arg(*t, 0, 'f', 1) : QString());
    QStringList cooler;
    if (const auto on = value(now, "CoolerOn")) cooler << (*on != 0 ? "on" : "off");
    if (const auto power = coolerPercent(controls, now.values)) cooler << QString("%1 %").arg(*power, 0, 'f', 0);
    if (const auto target = value(now, "TargetTemp"); target && !cooler.isEmpty()) cooler << QString("to %1 °C").arg(*target, 0, 'f', 0);
    add("Cooler", cooler.join(" · "));
    add("SDK", QString::fromStdString(i.sdk));
    return f;
}

// ---------------------------------------------------------------- ControlsGrid

ControlsGrid::ControlsGrid(int pairsPerRow, QWidget* parent) : QWidget(parent), pairs_(pairsPerRow) {
    grid_ = new QGridLayout(this);
    grid_->setContentsMargins(0, 0, 0, 0);
    grid_->setHorizontalSpacing(8);
    grid_->setVerticalSpacing(6);
    for (int p = 0; p < pairs_; ++p) grid_->setColumnStretch(2 * p + 1, 1);
}

void ControlsGrid::clear() {
    while (auto* item = grid_->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    boxes_.clear();
}

void ControlsGrid::set(const std::vector<ControlInfo>& controls, const std::function<std::optional<double>(const std::string&)>& value) {
    clear();
    int n = 0;
    for (const auto& c : controls) {
        if (!c.writable) continue;
        auto* box = new QDoubleSpinBox;
        box->setRange(c.min, c.max);
        const double step = c.step > 0 ? c.step : 1;
        box->setSingleStep(step);
        box->setDecimals(step < 1 ? 3 : 0);
        box->setKeyboardTracking(false);
        box->setProperty("role", "mono");
        box->setAccessibleName(QString::fromStdString(c.name));
        box->setMinimumWidth(84);
        if (c.name == "Exposure") box->setSuffix(" µs");   // ZWO and QHY both take exposure in microseconds
        if (const auto v = value(c.name)) box->setValue(*v);
        const std::string name = c.name;
        connect(box, &QDoubleSpinBox::valueChanged, this, [this, name](double v) { emit changed(name, v); });
        auto* label = theme::label(QString::fromStdString(c.name), "muted");
        label->setToolTip(label->text());
        grid_->addWidget(label, n / pairs_, 2 * (n % pairs_));
        grid_->addWidget(box, n / pairs_, 2 * (n % pairs_) + 1);
        boxes_[c.name] = box;
        ++n;
    }
}

// ---------------------------------------------------------------- FactsGrid

FactsGrid::FactsGrid(QWidget* parent) : QWidget(parent) {
    setStyleSheet("QLabel[role=\"mono\"] { font-size: 12px; }");
    grid_ = new QGridLayout(this);
    grid_->setContentsMargins(0, 0, 0, 0);
    grid_->setHorizontalSpacing(10);
    grid_->setVerticalSpacing(3);
    grid_->setColumnMinimumWidth(0, 78);
    grid_->setColumnStretch(1, 5);
    grid_->setColumnMinimumWidth(2, 14);
    grid_->setColumnMinimumWidth(3, 78);
    grid_->setColumnStretch(4, 6);
}

void FactsGrid::setFacts(const CameraFacts& facts) {
    bool same = facts.size() == shown_.size();
    for (std::size_t i = 0; same && i < facts.size(); ++i) same = facts[i].first == shown_[i].first;
    if (!same) {   // (once: the names are always the same)
        while (auto* item = grid_->takeAt(0)) {
            delete item->widget();
            delete item;
        }
        shown_.clear();
        const int rows = static_cast<int>(facts.size() + 1) / 2;
        for (int i = 0; i < static_cast<int>(facts.size()); ++i) {
            auto* name = theme::label(facts[static_cast<std::size_t>(i)].first, "dim");
            auto* shown = theme::label("", "mono");
            shown->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);   // a long value is cut short, not the area widened
            shown->setTextInteractionFlags(Qt::TextSelectableByMouse);
            shown->setAccessibleName(facts[static_cast<std::size_t>(i)].first);
            grid_->addWidget(name, i % rows, i < rows ? 0 : 3);
            grid_->addWidget(shown, i % rows, i < rows ? 1 : 4);
            shown_.emplace_back(facts[static_cast<std::size_t>(i)].first, shown);
        }
    }
    for (std::size_t i = 0; i < facts.size(); ++i)
        if (shown_[i].second->text() != facts[i].second) {
            shown_[i].second->setText(facts[i].second);
            shown_[i].second->setToolTip(facts[i].second);
        }
}

QString FactsGrid::fact(const QString& name) const {
    for (const auto& [n, label] : shown_)
        if (n == name) return label->text();
    return {};
}

// ---------------------------------------------------------------- CameraArea

CameraArea::CameraArea(const QString& role, bool replay, QWidget* parent) : QWidget(parent), replay_(replay) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto* frame = new QFrame;
    frame->setObjectName("cameraArea");
    frame->setStyleSheet(QString("QFrame#cameraArea { border: 1px solid %1; border-radius: 8px; } QLabel[role=\"mono\"] { font-size: 12px; }")
                             .arg(theme::kLine.name()));
    outer->addWidget(frame);
    auto* v = new QVBoxLayout(frame);
    v->setContentsMargins(14, 12, 14, 12);
    v->setSpacing(10);

    // which camera
    auto* top = new QHBoxLayout;
    top->setSpacing(8);
    auto* title = theme::section(role);
    title->setFixedWidth(250);   // (the two areas' boxes line up)
    top->addWidget(title);
    box_ = new QComboBox;
    box_->setEditable(true);
    box_->setInsertPolicy(QComboBox::NoInsert);
    box_->setMinimumWidth(320);
    box_->setMaximumWidth(620);
    box_->setAccessibleName(role);
    box_->lineEdit()->setPlaceholderText("Pick a camera, or type one as --camera names them (asi:1, sim-loop:FILE.ser)");
    box_->setToolTip("Every camera that is plugged in. A name can be typed too: asi, asi:1, qhy, playerone, touptek, mallincam, "
                     "sim:FILE.ser (a recording, replayed), sim-loop:FILE.ser (over and over)");
    top->addWidget(box_, 1);
    again_ = theme::button("");
    again_->setIcon(theme::refreshIcon());
    again_->setIconSize(QSize(18, 18));
    again_->setFixedWidth(40);
    again_->setAccessibleName("Refresh");
    again_->setToolTip("Refresh: list the cameras again, e.g. after plugging one in");
    top->addWidget(again_);
    connect_ = theme::button("Connect");
    connect_->setMinimumWidth(110);
    top->addWidget(connect_);
    top->addStretch(0);
    v->addLayout(top);
    message_ = theme::label("", "muted");
    message_->setWordWrap(true);
    message_->setStyleSheet("color: #ff6b6b;");
    message_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    message_->setVisible(false);
    v->addWidget(message_);
    connect(again_, &QPushButton::clicked, this, &CameraArea::lookAgainClicked);
    connect(connect_, &QPushButton::clicked, this, &CameraArea::connectClicked);
    connect(box_->lineEdit(), &QLineEdit::returnPressed, this, &CameraArea::connectClicked);   // (a typed name, then Enter)
    connect(box_, &QComboBox::activated, this, [this](int index) {
        if (box_->itemData(index).toString() != kReplay) {
            before_ = chosen();
            return;
        }
        choose(before_);   // (the line is a way to a file chooser, not a camera to stay in the box)
        emit replayChosen();
    });

    auto* body = new QHBoxLayout;
    body->setSpacing(24);
    // what the camera is (left) and what it is doing (right)
    facts_ = new FactsGrid;
    facts_->setMinimumWidth(560);
    facts_->setMaximumWidth(700);
    body->addWidget(facts_, 5, Qt::AlignTop);

    auto* settings = new QVBoxLayout;
    settings->setSpacing(8);
    settings->addWidget(theme::section("Settings"));
    controls_ = new ControlsGrid;
    settings->addWidget(controls_);
    settingsNote_ = theme::label("", "dim");
    settingsNote_->setWordWrap(true);
    settings->addWidget(settingsNote_);
    settings->addStretch(1);
    body->addLayout(settings, 6);
    // the sensor's temperature over time, in the room at the right
    graph_ = new TemperatureGraph;
    graph_->setFixedSize(300, 190);
    body->addWidget(graph_, 0, Qt::AlignTop);
    v->addLayout(body);
}

void CameraArea::setChoices(const std::vector<Choice>& choices) {
    const QString held = chosen().isEmpty() ? box_->currentText().trimmed() : chosen();
    const QSignalBlocker block(box_);
    box_->clear();
    auto* model = qobject_cast<QStandardItemModel*>(box_->model());
    for (const auto& c : choices) {
        box_->addItem(c.text, c.spec);
        if (model && (!c.selectable || c.spec.isEmpty())) model->item(box_->count() - 1)->setEnabled(false);
    }
    if (replay_) box_->addItem("Replay a recording…", kReplay);
    choose(held);
}

void CameraArea::choose(const QString& spec) {
    const QSignalBlocker block(box_);
    const QString key = cameraSpecKey(spec);
    int at = -1;
    for (int i = 0; i < box_->count() && at < 0; ++i) {
        const QString item = box_->itemData(i).toString();
        if (!key.isEmpty() && !item.isEmpty() && item != kReplay && cameraSpecKey(item) == key) at = i;
    }
    box_->setCurrentIndex(at);
    if (at < 0) box_->setEditText(spec.trimmed());
    before_ = spec.trimmed();
}

QString CameraArea::chosen() const {
    const QString text = box_->currentText().trimmed();
    for (int i = 0; i < box_->count(); ++i)
        if (box_->itemText(i) == text) return box_->itemData(i).toString() == kReplay ? QString() : box_->itemData(i).toString();
    return text;
}

void CameraArea::setConnected(bool connected, const QString& button) {
    box_->setEnabled(!connected);
    connect_->setText(!button.isEmpty() ? button : connected ? QString("Disconnect") : QString("Connect"));
}

void CameraArea::setMessage(const QString& text) {
    message_->setText(text);
    message_->setVisible(!text.isEmpty());
}

QString CameraArea::message() const { return message_->text(); }

void CameraArea::setFacts(const CameraFacts& facts) { facts_->setFacts(facts); }

QString CameraArea::fact(const QString& name) const { return facts_->fact(name); }

void CameraArea::setSettingsNote(const QString& text) {
    settingsNote_->setText(text);
    settingsNote_->setVisible(!text.isEmpty());
}

// ---------------------------------------------------------------- CamerasPage

CamerasPage::CamerasPage(QWidget* parent) : QWidget(parent) {
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    scroll_ = new QScrollArea;
    scroll_->setWidgetResizable(true);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll_->setFrameShape(QFrame::NoFrame);
    outer->addWidget(scroll_);
    auto* content = new QWidget;
    auto* v = new QVBoxLayout(content);
    v->setContentsMargins(16, 16, 16, 16);
    v->setSpacing(14);
    first_ = new CameraArea("Camera 1 · capture", true);
    second_ = new CameraArea("Camera 2 · binocular (optional)", false);
    v->addWidget(first_);
    v->addWidget(second_);
    v->addStretch(1);
    scroll_->setWidget(content);
}

}  // namespace slopcap::app
