#include "app/filter_wheel_pane.hpp"

#include "app/theme.hpp"
#include "devices/filter_wheel.hpp"
#include "devices/wheel.hpp"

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
    box_ = new QComboBox;
    box_->setEditable(true);
    box_->setInsertPolicy(QComboBox::NoInsert);
    box_->setAccessibleName("Filter wheel");
    box_->lineEdit()->setAccessibleName("Filter wheel");
    box_->lineEdit()->setPlaceholderText("Pick a wheel, or type one: sim:5");
    box_->setToolTip("The list has the filter wheels found on this computer's USB (a ZWO EFW). sim:5 can be typed: a simulated "
                     "wheel with five slots");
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
    // (kept when the name is finished or picked, so Connect and the next start open the same wheel)
    auto keep = [this] {
        const QString spec = chosen();
        if (spec.isEmpty()) QSettings().remove("wheel/spec");
        else QSettings().setValue("wheel/spec", spec);
    };
    connect(box_->lineEdit(), &QLineEdit::editingFinished, this, keep);
    connect(box_, &QComboBox::activated, this, keep);
    connect(again_, &QPushButton::clicked, this, &FilterWheelPane::refreshList);
    connect(connect_, &QPushButton::clicked, this, [this] {
        QSettings st;
        if (wheel_.ready()) {
            st.setValue("wheel/autoConnect", false);
            wheel_.close();
            return;
        }
        if (chosen().isEmpty()) {   // none named: the one that is plugged in, when there is one
            setChoices(true);
            if (box_->count() > 0) box_->setCurrentIndex(0);
        }
        const QString spec = chosen();
        if (spec.isEmpty()) {
            why_ = "No filter wheel found. Plug one in and refresh, or type one.";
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
    v->addWidget(online_);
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
    // the wheel named last, also when --wheel named it
    if (const QString saved = QSettings().value("wheel/spec").toString(); chosen() != saved) choose(saved);
    refresh();
}

void FilterWheelPane::setChoices(bool look) {
    const QString held = chosen();
    const QSignalBlocker block(box_);
    box_->clear();
    // Only what was found: the wheels the SDK reports as plugged in (asked when the list is looked at, and not while
    // one is open). A simulated one is typed. The one named before stays in the box as its text.
    if (look && !wheel_.ready())
        for (const auto& l : listWheels()) {
            const QString line = QString::fromStdString(l);
            const QString spec = line.section(' ', 0, 0, QString::SectionSkipEmpty);
            if (spec.startsWith("(") || spec.startsWith("sim")) continue;   // "(no ZWO filter wheel found)": not a device
            box_->addItem(line.simplified(), spec);
        }
    choose(held);
}

void FilterWheelPane::refreshList() { setChoices(true); }

void FilterWheelPane::choose(const QString& spec) {
    const QSignalBlocker block(box_);
    const QString s = spec.trimmed();
    int at = -1;
    for (int i = 0; i < box_->count() && at < 0; ++i)
        if (const QString item = box_->itemData(i).toString(); item == s || (item == "efw" && s == "efw:0")) at = i;
    box_->setCurrentIndex(at);
    if (at < 0) box_->setEditText(s);
}

QString FilterWheelPane::chosen() const {
    const QString text = box_->currentText().trimmed();
    for (int i = 0; i < box_->count(); ++i)
        if (box_->itemText(i) == text) return box_->itemData(i).toString();
    return text;
}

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
    if (at < 0 && to >= 0) state_->setText(wheel_.model() + " · turning to " + wheel_.name(to) + "…");
    else if (at < 0) state_->setText(wheel_.model() + " · turning…");
    else state_->setText(wheel_.model() + " · " + wheel_.name(at) + " in place");
}

}  // namespace slopcap::app
