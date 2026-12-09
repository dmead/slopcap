#include "app/filter_wheel_pane.hpp"

#include "app/device_box.hpp"
#include "app/theme.hpp"
#include "devices/filter_wheel.hpp"
#include "devices/wheel.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QTime>
#include <QVBoxLayout>

namespace slopcap::app {

FilterWheelPane::FilterWheelPane(devices::FilterWheel& wheel, QWidget* parent) : QWidget(parent), wheel_(wheel) {
    // The page has the window's width: the wheel and its slots in one column, the slots' names in the next, each of a
    // comfortable width, and the rest stays empty.
    auto* h = new QHBoxLayout(this);
    h->setContentsMargins(16, 16, 16, 16);
    h->setSpacing(40);
    auto* left = new QWidget;
    left->setMinimumWidth(280);
    left->setMaximumWidth(380);
    auto* v = new QVBoxLayout(left);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(12);
    v->addWidget(theme::section("Filter wheel"));
    h->addWidget(left, 1);

    // which wheel, as the Cameras and Focuser pages say which camera and focuser: a box listing the ones found, a
    // refresh, and one button that connects or lets go
    auto* pickRow = new QHBoxLayout;
    pickRow->setSpacing(8);
    box_ = new DeviceBox("Pick a filter wheel");
    box_->setAccessibleName("Filter wheel");
    box_->setToolTip("The filter wheels found on this computer's USB (a ZWO EFW), and a simulated one for trying SlopCap out");
    box_->same = [](const QString& a, const QString& b) {
        auto key = [](const QString& s) { return s == "efw:0" ? QString("efw") : s; };
        return key(a) == key(b);
    };
    // (the wheel that is open has a line of its own while the list isn't looked at: what it is, beside its name)
    box_->describe = [this](const QString& spec) { return wheel_.ready() ? spec + "  " + wheel_.model() : spec; };
    pickRow->addWidget(box_, 1);
    again_ = theme::button("");
    again_->setIcon(theme::refreshIcon());
    again_->setIconSize(QSize(18, 18));
    again_->setFixedWidth(40);
    again_->setAccessibleName("Refresh");
    again_->setToolTip("Refresh: list the filter wheels again, e.g. after plugging one in");
    pickRow->addWidget(again_);
    v->addLayout(pickRow);
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    state_ = theme::label("Not connected", "muted");
    state_->setWordWrap(true);
    connect_ = theme::button("Connect");
    connect_->setMinimumWidth(110);
    row->addWidget(state_, 1);
    row->addWidget(connect_, 0, Qt::AlignTop);
    v->addLayout(row);
    // (kept when it is picked, so Connect and the next start open the same wheel)
    connect(box_, &QComboBox::activated, this, [this] {
        why_.clear();
        if (const QString spec = chosen(); !spec.isEmpty()) QSettings().setValue("wheel/spec", spec);
        refresh();
    });
    connect(again_, &QPushButton::clicked, this, &FilterWheelPane::refreshList);
    connect(connect_, &QPushButton::clicked, this, [this] {
        QSettings st;
        if (wheel_.ready()) {
            st.setValue("wheel/autoConnect", false);
            wheel_.close();
            return;
        }
        if (chosen().isEmpty()) {   // none picked: the one that is plugged in, when there is one (never the simulated one)
            setChoices(true);
            for (int i = 0; i < box_->count(); ++i)
                if (const QString s = box_->itemData(i).toString(); !s.isEmpty() && !s.startsWith("sim")) {
                    box_->setCurrentIndex(i);
                    break;
                }
        }
        const QString spec = chosen();
        if (spec.isEmpty()) {
            why_ = "No filter wheel found. Plug one in and press refresh.";
            refresh();
            return;
        }
        st.setValue("wheel/spec", spec);
        why_.clear();
        if (wheel_.open(spec)) st.setValue("wheel/autoConnect", true);
    });

    online_ = new QWidget;
    auto* ov = new QVBoxLayout(online_);
    ov->setContentsMargins(0, 0, 0, 0);
    ov->setSpacing(10);
    grid_ = new QGridLayout;
    grid_->setSpacing(6);
    ov->addLayout(grid_);
    // what a ZWO EFW also has, as N.I.N.A.'s native driver offers it: the one-way setting, and a calibration run
    tuning_ = new QWidget;
    auto* tv = new QVBoxLayout(tuning_);
    tv->setContentsMargins(0, 8, 0, 0);
    tv->setSpacing(8);
    oneWay_ = new QCheckBox("Turn one way only (unidirectional)");
    oneWay_->setToolTip("Every move turns the wheel the same way round, so each filter lines up the same whichever slot it "
                        "came from (no slack between them; flats match the lights). Moves can take longer. Kept for this wheel and set each time it connects.");
    tv->addWidget(oneWay_);
    calibrate_ = theme::button("Calibrate");
    calibrate_->setToolTip("The wheel turns to find its slots again, then goes back to the filter it was on: when it skips "
                           "or misses slots, or a filter sits off-centre");
    tv->addWidget(calibrate_, 0, Qt::AlignLeft);
    auto* tuneNote = theme::label("If filters skip or sit off-centre: tick one way only, then Calibrate (and take flats after).", "dim");
    tuneNote->setWordWrap(true);
    tv->addWidget(tuneNote);
    ov->addWidget(tuning_);
    v->addWidget(online_);
    connect(oneWay_, &QCheckBox::toggled, this, [this](bool on) {
        wheel_.setUnidirectional(on);
        emit message(on ? "Filter wheel: turns one way only" : "Filter wheel: turns either way (the shorter)");
    });
    connect(calibrate_, &QPushButton::clicked, this, [this] {
        wheel_.calibrate();
        emit message("Filter wheel: calibrating");
        refresh();
    });
    v->addStretch(1);

    namesBox_ = new QWidget;
    namesBox_->setMinimumWidth(280);
    namesBox_->setMaximumWidth(380);
    auto* nv = new QVBoxLayout(namesBox_);
    nv->setContentsMargins(0, 0, 0, 0);
    nv->setSpacing(12);
    nv->addWidget(theme::section("Slot names"));
    nameGrid_ = new QGridLayout;
    nameGrid_->setHorizontalSpacing(10);
    nameGrid_->setVerticalSpacing(6);
    nameGrid_->setColumnStretch(1, 1);
    nv->addLayout(nameGrid_);
    auto* namesNote = theme::label("L, R, G, B, IR, ...: the names go into file names, and the Filter box at the top picks by them. "
                                   "Kept for this wheel; a slot left empty has its number.", "dim");
    namesNote->setWordWrap(true);
    nv->addWidget(namesNote);
    nv->addStretch(1);
    h->addWidget(namesBox_, 1);
    h->addStretch(1);
    connect(&wheel_, &devices::FilterWheel::readyChanged, this, &FilterWheelPane::rebuild);
    connect(&wheel_, &devices::FilterWheel::namesChanged, this, &FilterWheelPane::rename);
    connect(&wheel_, &devices::FilterWheel::positionChanged, this, &FilterWheelPane::refresh);
    connect(&wheel_, &devices::FilterWheel::arrived, this, [this](int slot) { emit message("Filter " + wheel_.name(slot)); });
    connect(&wheel_, &devices::FilterWheel::settingsChanged, this, &FilterWheelPane::refresh);
    connect(&wheel_, &devices::FilterWheel::calibrated, this, [this](bool ok) {
        if (ok) emit message("Filter wheel: calibrated");
        refresh();
    });
    connect(&wheel_, &devices::FilterWheel::failed, this, [this](const QString& why) {
        why_ = QTime::currentTime().toString("HH:mm") + "  " + why;
        emit message("Filter wheel: " + why);
        refresh();
    });
    rebuild();
}

void FilterWheelPane::rebuild() {
    for (auto* b : slots_) b->deleteLater();
    for (auto* e : names_) e->deleteLater();
    for (auto* l : numbers_) l->deleteLater();
    slots_.clear();
    names_.clear();
    numbers_.clear();
    if (wheel_.ready()) {
        const int n = wheel_.slotCount(), cols = n <= 5 ? n : (n + 1) / 2;
        for (int i = 0; i < n; ++i) {
            auto* b = theme::button(wheel_.name(i), "mono");
            b->setCheckable(true);
            b->setToolTip(QString("Slot %1").arg(i + 1));
            connect(b, &QPushButton::clicked, this, [this, i] { wheel_.goTo(i); refresh(); });
            grid_->addWidget(b, i / cols, i % cols);
            slots_.push_back(b);

            auto* number = theme::label(QString::number(i + 1), "monoMuted");
            auto* name = new QLineEdit(wheel_.name(i));
            name->setProperty("role", "mono");
            name->setAccessibleName(QString("Name of slot %1").arg(i + 1));
            // taken when one is finished: every letter would rename the files and the Filter box as it's typed
            connect(name, &QLineEdit::editingFinished, this, [this] {
                QStringList all;
                for (auto* e : names_) all << e->text();
                wheel_.setNames(all);
                rename();   // (one left empty: its number again)
            });
            nameGrid_->addWidget(number, i, 0);
            nameGrid_->addWidget(name, i, 1);
            numbers_.push_back(number);
            names_.push_back(name);
        }
    }
    // the wheel named last, also when --wheel named it; the list afresh once a wheel was let go of
    if (!wheel_.ready() && isVisible()) setChoices(true);
    choose(QSettings().value("wheel/spec").toString());
    refresh();
}

void FilterWheelPane::setChoices(bool look) {
    // Only what was found: the wheels the SDK reports as plugged in (asked when the list is looked at, and not while
    // one is open), and the simulated one, which says what it is. The wheel chosen before stays chosen.
    std::vector<DeviceBox::Choice> lines;
    if (look && !wheel_.ready())
        for (const auto& l : listWheels()) {
            const QString line = QString::fromStdString(l);
            const QString spec = line.section(' ', 0, 0, QString::SectionSkipEmpty);
            if (spec.startsWith("(") || spec.startsWith("sim")) continue;   // "(no ZWO filter wheel found)": not a device
            lines.push_back({spec, line.simplified(), true});
        }
    lines.push_back({});   // (a rule: the wheels found above it)
    lines.push_back({"sim:5", "Simulated wheel (5 slots)", true});
    box_->setChoices(lines);
}

void FilterWheelPane::refreshList() { setChoices(true); }

void FilterWheelPane::choose(const QString& spec) { box_->choose(spec); }

QString FilterWheelPane::chosen() const { return box_->chosen(); }

void FilterWheelPane::rename() {
    // into the widgets that are there, never new ones: a click from one name's field to the next finishes the first,
    // and mustn't take the second away from under the click
    for (int i = 0; i < static_cast<int>(slots_.size()) && i < wheel_.slotCount(); ++i) {
        slots_[static_cast<std::size_t>(i)]->setText(wheel_.name(i));
        auto* e = names_[static_cast<std::size_t>(i)];
        if (e->text() != wheel_.name(i)) {
            const QSignalBlocker block(e);
            e->setText(wheel_.name(i));
        }
    }
    refresh();
}

void FilterWheelPane::refresh() {
    online_->setVisible(wheel_.ready());
    namesBox_->setVisible(wheel_.ready());
    box_->setEnabled(!wheel_.ready());
    again_->setEnabled(!wheel_.ready());
    connect_->setText(wheel_.ready() ? "Disconnect" : "Connect");
    connect_->setToolTip(wheel_.ready() ? "Let go of the wheel (so another program can use it); SlopCap won't connect it at the next start"
                                        : "Open the wheel (another program using it has to let go of it first)");
    if (!wheel_.ready()) {
        state_->setText(why_.isEmpty() ? QString("Not connected") : why_);
        return;
    }
    why_.clear();
    const int at = wheel_.position(), to = wheel_.target();
    for (int i = 0; i < static_cast<int>(slots_.size()); ++i) {
        slots_[static_cast<std::size_t>(i)]->setChecked(i == (at >= 0 ? at : to));
        slots_[static_cast<std::size_t>(i)]->setEnabled(at >= 0);
    }
    const auto oneWay = wheel_.unidirectional();
    tuning_->setVisible(oneWay.has_value() || wheel_.canCalibrate());
    oneWay_->setVisible(oneWay.has_value());
    if (oneWay && oneWay_->isChecked() != *oneWay) {
        const QSignalBlocker block(oneWay_);
        oneWay_->setChecked(*oneWay);
    }
    oneWay_->setEnabled(at >= 0);
    calibrate_->setVisible(wheel_.canCalibrate());
    calibrate_->setEnabled(at >= 0 && !wheel_.calibrating());
    calibrate_->setText(wheel_.calibrating() ? "Calibrating…" : "Calibrate");
    if (wheel_.calibrating()) state_->setText(wheel_.model() + " · calibrating: finding its slots…");
    else if (at < 0 && to >= 0) state_->setText(wheel_.model() + " · turning to " + wheel_.name(to) + "…");
    else if (at < 0) state_->setText(wheel_.model() + " · turning…");
    else state_->setText(wheel_.model() + " · " + wheel_.name(at) + " in place");
}

}  // namespace slopcap::app
