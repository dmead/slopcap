#include "app/sequence_panel.hpp"

#include "app/automation.hpp"
#include "app/focus_controller.hpp"
#include "app/main_window.hpp"
#include "app/theme.hpp"
#include "devices/filter_wheel.hpp"
#include "devices/focuser.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTime>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace slopcap::app {

namespace {

QSpinBox* spin(int lo, int hi, int value, const QString& name, const QString& suffix = {}) {
    auto* b = new QSpinBox;
    b->setRange(lo, hi);
    b->setValue(value);
    b->setSuffix(suffix);
    b->setKeyboardTracking(false);
    b->setProperty("role", "mono");
    b->setAccessibleName(name);
    return b;
}

/// A box that takes the room its row gives it: its own idea of its width (the longest text it could show) would push
/// the column wider than the window gives it, and the column's right part would be cut off.
template <typename W>
W* yielding(W* w) {
    w->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    w->setMinimumWidth(40);
    return w;
}

/// The automation's answers are for scripts too, so they begin in lower case: as a sentence on the page, a capital.
QString sentence(QString s) {
    if (!s.isEmpty()) s[0] = s[0].toUpper();
    return s;
}

QString thousands(qint64 v) { return QLocale(QLocale::English).toString(v); }

QString lengthText(double seconds) {
    if (seconds < 90) return QString("%1 s").arg(std::lround(seconds));
    if (seconds < 5400) return QString("%1 min").arg(seconds / 60, 0, 'f', seconds < 600 ? 1 : 0);
    return QString("%1 h").arg(seconds / 3600, 0, 'f', 1);
}

}  // namespace

SequencePanel::SequencePanel(MainWindow& window, QObject* parent) : QObject(parent), w_(window) {
    // ---- the plan
    left_ = new QWidget;
    auto* l = new QVBoxLayout(left_);
    l->setContentsMargins(16, 16, 16, 16);
    l->setSpacing(10);
    l->addWidget(theme::section("Sequence"));
    auto* what = theme::label("A recording per filter: the wheel turns, the target is centred, the exposure set and the focus found, then it "
                              "records. The whole list as often as asked, for colour sets a fixed time apart.",
                              "dim");
    what->setWordWrap(true);
    l->addWidget(what);

    l->addWidget(theme::section("Filters"));
    rowsBox_ = new QVBoxLayout;
    rowsBox_->setSpacing(6);
    l->addLayout(rowsBox_);
    auto* adders = new QHBoxLayout;
    adders->setSpacing(8);
    add_ = theme::button("Add a filter");
    perSlot_ = theme::button("One per slot");
    perSlot_->setToolTip("A row for each of the wheel's filters, each with the first row's amount");
    adders->addWidget(add_);
    adders->addWidget(perSlot_);
    adders->addStretch(1);
    l->addLayout(adders);

    l->addWidget(theme::section("Rounds"));
    auto* rounds = new QGridLayout;
    rounds->setHorizontalSpacing(8);
    rounds->setVerticalSpacing(6);
    rounds_ = yielding(spin(1, 10000, 1, "Rounds"));
    rounds_->setToolTip("How many times through the filters");
    every_ = yielding(spin(0, 86400, 0, "A round every", " s"));
    every_->setSpecialValueText("back to back");
    every_->setToolTip("From one round's start to the next's. Back to back: the next begins when the last has ended.");
    rounds->addWidget(theme::label("Times through", "muted"), 0, 0);
    rounds->addWidget(rounds_, 0, 1);
    rounds->addWidget(theme::label("A round every", "muted"), 1, 0);
    rounds->addWidget(every_, 1, 1);
    rounds->setColumnStretch(1, 1);
    l->addLayout(rounds);

    l->addWidget(theme::section("Before each recording"));
    auto* exposure = new QHBoxLayout;
    exposure->setSpacing(8);
    expose_ = new QCheckBox("Exposure to a peak of");
    expose_->setChecked(true);
    level_ = spin(5, 95, 80, "Exposure level", " %");
    level_->setMaximumWidth(80);
    exposure->addWidget(expose_, 1);
    exposure->addWidget(level_);
    l->addLayout(exposure);
    focus_ = new QCheckBox("Focus with a sweep");
    focus_->setChecked(true);
    focus_->setToolTip("A focus sweep around where the focuser is, before each recording (the Focus tab's way, with these numbers)");
    l->addWidget(focus_);
    auto* sweep = new QHBoxLayout;
    sweep->setSpacing(6);
    sweep->setContentsMargins(22, 0, 0, 0);
    range_ = yielding(spin(10, 20000, 150, "Sweep range"));
    range_->setPrefix("± ");
    range_->setToolTip("How far either side of where the focuser is, in steps");
    step_ = yielding(spin(1, 5000, 15, "Sweep step"));
    step_->setPrefix("by ");
    step_->setToolTip("Steps between the positions tried");
    frames_ = yielding(spin(1, 1000, 30, "Sweep frames", " fr"));
    frames_->setToolTip("Frames scored at each position");
    sweep->addWidget(range_);
    sweep->addWidget(step_);
    sweep->addWidget(frames_);
    l->addLayout(sweep);
    auto* centring = new QVBoxLayout;
    centring->setSpacing(4);
    centring->addWidget(theme::label("Centre the target", "muted"));
    centre_ = yielding(new QComboBox);
    centre_->setAccessibleName("Centre the target by");
    centre_->addItem("where the frame can move", "auto");
    centre_->addItem("by moving the frame", "roi");
    centre_->addItem("with the mount", "mount");
    centre_->addItem("not at all", "off");
    centring->addWidget(centre_);
    l->addLayout(centring);
    again_ = new QCheckBox("Exposure and focus anew each round");
    again_->setToolTip("Otherwise the first round's are put back for each filter, which takes a moment where finding them takes a minute");
    l->addWidget(again_);
    steady_ = new QCheckBox("Wait for steady air to record");
    steady_->setToolTip("Each recording starts once the target's sharpness is up to the share of the last minutes' best set beside "
                        "\"Record when steady\" on the Capture tab (it waits five minutes at most)");
    l->addWidget(steady_);

    l->addStretch(1);
    estimate_ = theme::label("", "muted");
    estimate_->setWordWrap(true);
    estimate_->setAccessibleName("Sequence estimate");
    l->addWidget(estimate_);
    run_ = theme::button("Run the sequence", "accent");
    l->addWidget(run_);
    message_ = theme::label("", "dim");
    message_->setWordWrap(true);
    message_->setAccessibleName("Sequence message");
    message_->hide();
    l->addWidget(message_);

    // ---- how it is going
    right_ = new QWidget;
    auto* r = new QVBoxLayout(right_);
    r->setContentsMargins(16, 16, 16, 16);
    r->setSpacing(10);
    r->addWidget(theme::section("This run"));
    now_ = theme::label("No sequence is running", "muted");
    now_->setWordWrap(true);
    now_->setAccessibleName("Sequence now");
    r->addWidget(now_);
    log_ = theme::label("", "monoDim");
    log_->setWordWrap(true);
    log_->setAccessibleName("Sequence log");
    log_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    r->addWidget(log_);
    r->addStretch(1);

    load();
    if (rows_.empty()) addRow("-", 5000, false);
    fillFilters();

    connect(add_, &QPushButton::clicked, this, [this] {
        const Row& last = rows_.back();
        addRow({}, static_cast<quint64>(last.amount->value()), last.unit->currentIndex() == 1);
        fillFilters();
        changed();
    });
    connect(perSlot_, &QPushButton::clicked, this, [this] {
        const quint64 amount = static_cast<quint64>(rows_.front().amount->value());
        const bool seconds = rows_.front().unit->currentIndex() == 1;
        QStringList spec;
        for (const QString& name : w_.filterWheel().names()) spec << QString("%1:%2%3").arg(name).arg(amount).arg(seconds ? "s" : "");
        if (!spec.isEmpty()) setFilters(spec.join(','));
    });
    for (auto* b : {rounds_, every_, level_, range_, step_, frames_}) connect(b, &QSpinBox::valueChanged, this, &SequencePanel::changed);
    for (auto* c : {expose_, focus_, again_, steady_}) connect(c, &QCheckBox::toggled, this, &SequencePanel::changed);
    connect(centre_, &QComboBox::currentIndexChanged, this, &SequencePanel::changed);
    connect(run_, &QPushButton::clicked, this, &SequencePanel::run);
    connect(&w_.automation(), &Automation::changed, this, &SequencePanel::follow);
    // each recording of a sequence, as it is saved: into the right column
    connect(&w_, &MainWindow::recordingEnded, this, [this](const QJsonObject& rec) {
        if (!running()) return;
        note(QString("%1  %2  %3 frames%4")
                 .arg(QTime::currentTime().toString("HH:mm:ss"), rec["file"].toString(), thousands(rec["frames"].toInteger()),
                      rec.contains("error") ? "  failed: " + rec["error"].toString() : QString()));
    });
    auto& wheel = w_.filterWheel();
    connect(&wheel, &devices::FilterWheel::readyChanged, this, [this] {
        fillFilters();
        count();
    });
    connect(&wheel, &devices::FilterWheel::namesChanged, this, &SequencePanel::fillFilters);
    changed();
    follow();
}

void SequencePanel::setActive(bool on) {
    active_ = on;
    if (!on) return;
    fillFilters();
    count();
}

bool SequencePanel::running() const { return w_.automation().progress().value("running").toString() == "sequence"; }

QString SequencePanel::message() const { return message_->isHidden() ? QString() : message_->text(); }
QString SequencePanel::estimate() const { return estimate_->text(); }
QStringList SequencePanel::log() const { return lines_; }

void SequencePanel::say(const QString& text, bool wrong) {
    message_->setText(text);
    message_->setVisible(!text.isEmpty());
    theme::setStyleIfChanged(message_, wrong ? QString("color: %1;").arg(theme::kRecText.name()) : QString());
}

void SequencePanel::note(const QString& line) {
    lines_ << line;
    while (lines_.size() > 200) lines_.removeFirst();
    // (the newest on top: the column is read from its head)
    QStringList shown;
    for (auto it = lines_.crbegin(); it != lines_.crend() && shown.size() < 40; ++it) shown << *it;
    log_->setText(shown.join("\n"));
}

void SequencePanel::addRow(const QString& filter, quint64 amount, bool seconds) {
    Row row;
    row.box = new QWidget;
    auto* h = new QHBoxLayout(row.box);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(6);
    row.filter = yielding(new QComboBox);
    row.filter->setAccessibleName("Sequence filter");
    row.filter->setProperty("wanted", filter);   // (kept until the wheel that has it is there)
    row.amount = yielding(spin(1, 10'000'000, static_cast<int>(std::min<quint64>(amount, 10'000'000)), "Sequence amount"));
    row.unit = yielding(new QComboBox);
    row.unit->setAccessibleName("Sequence unit");
    row.unit->addItem("frames");
    row.unit->addItem("seconds");
    row.unit->setToolTip("So many frames, or so many seconds");
    row.unit->setCurrentIndex(seconds ? 1 : 0);
    row.remove = theme::button("×");
    row.remove->setAccessibleName("Remove this filter");
    row.remove->setToolTip("Take this row out of the sequence");
    row.remove->setFixedWidth(30);
    h->addWidget(row.filter, 3);
    h->addWidget(row.amount, 3);
    h->addWidget(row.unit, 3);
    h->addWidget(row.remove);
    rowsBox_->addWidget(row.box);
    rows_.push_back(row);
    QWidget* box = row.box;
    connect(row.filter, &QComboBox::activated, this, [this, f = row.filter] {
        f->setProperty("wanted", f->currentData());
        changed();
    });
    connect(row.amount, &QSpinBox::valueChanged, this, &SequencePanel::changed);
    connect(row.unit, &QComboBox::currentIndexChanged, this, &SequencePanel::changed);
    connect(row.remove, &QPushButton::clicked, this, [this, box] { removeRow(box); });
}

void SequencePanel::removeRow(QWidget* box) {
    if (rows_.size() <= 1) return;   // (a sequence of nothing is none)
    const auto it = std::find_if(rows_.begin(), rows_.end(), [box](const Row& r) { return r.box == box; });
    if (it == rows_.end()) return;
    rowsBox_->removeWidget(box);
    box->setParent(nullptr);   // (out of the column now, not when the event loop next turns)
    box->deleteLater();
    rows_.erase(it);
    fillFilters();
    changed();
}

void SequencePanel::fillFilters() {
    auto& wheel = w_.filterWheel();
    const QStringList names = wheel.ready() ? wheel.names() : QStringList();
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        auto* box = rows_[i].filter;
        const QString wanted = box->property("wanted").toString();
        const QSignalBlocker block(box);
        box->clear();
        if (names.isEmpty()) {
            // no wheel: the one filter there is to name is the Filter box's, and the sequence leaves that alone
            box->addItem("Filter box", "-");
            box->setCurrentIndex(0);
            box->setToolTip("No filter wheel is connected: recordings are named after what the Filter box at the top says");
        } else {
            for (const QString& name : names) box->addItem(name, name);
            const int at = box->findData(wanted);
            // a filter the wheel doesn't have: its first for the first row, the next for the next, so that rows differ
            box->setCurrentIndex(at >= 0 ? at : static_cast<int>(i % static_cast<std::size_t>(names.size())));
            box->setToolTip({});
        }
        rows_[i].remove->setEnabled(rows_.size() > 1);
    }
    add_->setEnabled(!names.isEmpty());
    add_->setToolTip(names.isEmpty() ? "More than one filter needs a filter wheel (Filter wheel, in the rail)" : QString());
    perSlot_->setEnabled(!names.isEmpty());
}

QString SequencePanel::filters() const {
    QStringList parts;
    for (const Row& row : rows_)
        parts << QString("%1:%2%3").arg(row.filter->currentData().toString()).arg(row.amount->value()).arg(row.unit->currentIndex() == 1 ? "s" : "");
    return parts.join(',');
}

void SequencePanel::setFilters(const QString& spec) {
    for (const Row& row : rows_) {
        rowsBox_->removeWidget(row.box);
        row.box->setParent(nullptr);
        row.box->deleteLater();
    }
    rows_.clear();
    for (const QString& part : spec.split(',', Qt::SkipEmptyParts)) {
        const QString name = part.section(':', 0, 0).trimmed(), amount = part.section(':', 1).trimmed();
        const bool seconds = amount.endsWith('s', Qt::CaseInsensitive);
        bool ok = false;
        const quint64 n = (seconds ? amount.chopped(1) : amount).toULongLong(&ok);
        if (name.isEmpty() || !ok || n == 0) continue;
        addRow(name, n, seconds);
    }
    if (rows_.empty()) addRow("-", 5000, false);
    fillFilters();
    changed();
}

QJsonObject SequencePanel::request() const {
    return {{"filters", filters()},
            {"level", expose_->isChecked() ? level_->value() / 100.0 : 0.0},
            {"sweep", focus_->isChecked() ? QString("%1/%2/%3").arg(range_->value()).arg(step_->value()).arg(frames_->value()) : QString("off")},
            {"centre", centre_->currentData().toString()},
            {"rounds", rounds_->value()},
            {"every", every_->value()},
            {"again", again_->isChecked() ? "yes" : "no"},
            {"steady", steady_->isChecked() ? QSettings().value("seeing/level", 85).toInt() / 100.0 : 0.0}};
}

void SequencePanel::changed() {
    if (loading_) return;
    level_->setEnabled(expose_->isChecked());
    for (auto* b : {range_, step_, frames_}) b->setEnabled(focus_->isChecked());
    again_->setEnabled(rounds_->value() > 1 && (expose_->isChecked() || focus_->isChecked()));
    every_->setEnabled(rounds_->value() > 1);
    save();
    count();
}

void SequencePanel::count() {
    const QJsonObject status = w_.status();
    const QJsonObject cam = status["camera"].toObject();
    const double fps = status["fps"].toDouble(), frameBytes = cam["frameBytes"].toDouble();
    const int rounds = rounds_->value();
    double frames = 0, seconds = 0;
    bool byClock = false;
    for (const Row& row : rows_) {
        if (row.unit->currentIndex() == 1) {
            seconds += row.amount->value();
            frames += row.amount->value() * fps;
            byClock = true;
        } else {
            frames += row.amount->value();
            if (fps > 0) seconds += row.amount->value() / fps;
        }
    }
    QStringList parts{QString("%1 recording%2").arg(static_cast<qint64>(rows_.size()) * rounds).arg(rows_.size() * static_cast<std::size_t>(rounds) == 1 ? "" : "s")};
    if (cam.isEmpty()) {
        parts << "connect a camera to see what they come to";
    } else if (fps <= 0 && byClock) {
        parts << "their size shows once the camera runs";
    } else {
        const double gb = frames * rounds * frameBytes / 1e9;
        parts << QString("about %1 GB of %2 GB free").arg(gb, 0, 'f', gb < 10 ? 1 : 0).arg(status["freeGB"].toDouble(), 0, 'f', 0);
        if (seconds > 0) {
            const double recording = seconds * rounds, spaced = every_->value() > 0 ? static_cast<double>(every_->value()) * (rounds - 1) + seconds : 0;
            parts << (spaced > recording ? QString("%1 from first to last").arg(lengthText(spaced)) : QString("%1 of recording").arg(lengthText(recording)));
        }
    }
    estimate_->setText(parts.join(" · "));
}

void SequencePanel::run() {
    if (running()) {
        w_.automation().stop();
        return;
    }
    if (focus_->isChecked() && !w_.focusControl().focuser().ready()) return say("Connect the focuser, or untick Focus.", true);
    say({});
    lines_.clear();
    log_->clear();
    const int recordings = static_cast<int>(rows_.size()) * rounds_->value();
    w_.automation().sequence(request(), [this, recordings](const QJsonObject& r) {
        const QJsonArray filters = r["filters"].toArray();
        const int made = static_cast<int>(std::count_if(filters.begin(), filters.end(), [](const QJsonValue& v) { return v.toObject().contains("recording"); }));
        if (r["ok"].toBool()) return say(QString("Done: %1 recording%2.").arg(made).arg(made == 1 ? "" : "s"));
        const QString why = r["error"].toString(), at = r["at"].toString();
        say(why == "stopped" ? QString("Stopped%1, after %2 of %3 recordings.").arg(at.isEmpty() ? QString() : " at " + at).arg(made).arg(recordings)
                             : sentence(QString("%1%2").arg(at.isEmpty() ? QString() : at + ": ", why)),
            why != "stopped");
    });
    follow();
}

void SequencePanel::follow() {
    const bool on = running();
    run_->setText(on ? "Stop the sequence" : "Run the sequence");
    run_->setProperty("variant", on ? "stop" : "accent");
    theme::restyle(run_);
    now_->setText(on ? w_.automation().describe() : wasRunning_ || !lines_.isEmpty() ? QString("The sequence has ended") : QString("No sequence is running"));
    if (on && !wasRunning_) say({});
    wasRunning_ = on;
}

void SequencePanel::load() {
    loading_ = true;
    QSettings st;
    st.beginGroup("sequence");
    const QString spec = st.value("filters").toString();
    for (const QString& part : spec.split(',', Qt::SkipEmptyParts)) {
        const QString name = part.section(':', 0, 0).trimmed(), amount = part.section(':', 1).trimmed();
        const bool seconds = amount.endsWith('s', Qt::CaseInsensitive);
        bool ok = false;
        const quint64 n = (seconds ? amount.chopped(1) : amount).toULongLong(&ok);
        if (!name.isEmpty() && ok && n > 0) addRow(name, n, seconds);
    }
    rounds_->setValue(st.value("rounds", 1).toInt());
    every_->setValue(st.value("every", 0).toInt());
    expose_->setChecked(st.value("expose", true).toBool());
    level_->setValue(st.value("level", 80).toInt());
    focus_->setChecked(st.value("focus", true).toBool());
    range_->setValue(st.value("range", 150).toInt());
    step_->setValue(st.value("step", 15).toInt());
    frames_->setValue(st.value("frames", 30).toInt());
    if (const int at = centre_->findData(st.value("centre", "auto")); at >= 0) centre_->setCurrentIndex(at);
    again_->setChecked(st.value("again", false).toBool());
    steady_->setChecked(st.value("steady", false).toBool());
    loading_ = false;
}

void SequencePanel::save() const {
    QSettings st;
    st.beginGroup("sequence");
    // (the filters as the rows want them: a wheel that isn't connected just now doesn't make the plan forget its filters)
    QStringList parts;
    for (const Row& row : rows_) {
        const QString wanted = row.filter->property("wanted").toString();
        parts << QString("%1:%2%3").arg(wanted.isEmpty() ? row.filter->currentData().toString() : wanted).arg(row.amount->value()).arg(row.unit->currentIndex() == 1 ? "s" : "");
    }
    st.setValue("filters", parts.join(','));
    st.setValue("rounds", rounds_->value());
    st.setValue("every", every_->value());
    st.setValue("expose", expose_->isChecked());
    st.setValue("level", level_->value());
    st.setValue("focus", focus_->isChecked());
    st.setValue("range", range_->value());
    st.setValue("step", step_->value());
    st.setValue("frames", frames_->value());
    st.setValue("centre", centre_->currentData().toString());
    st.setValue("again", again_->isChecked());
    st.setValue("steady", steady_->isChecked());
}

}  // namespace slopcap::app
