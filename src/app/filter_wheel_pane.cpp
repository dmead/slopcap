#include "app/filter_wheel_pane.hpp"

#include "app/theme.hpp"
#include "devices/filter_wheel.hpp"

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

    offline_ = new QWidget;
    auto* ol = new QVBoxLayout(offline_);
    ol->setContentsMargins(0, 0, 0, 0);
    ol->setSpacing(8);
    auto* top = new QHBoxLayout;
    top->setSpacing(8);
    offlineText_ = theme::label("Not connected", "muted");
    offlineText_->setWordWrap(true);
    auto* on = theme::button("Connect");
    on->setToolTip("Open the wheel (another program using it has to let go of it first)");
    top->addWidget(offlineText_, 1);
    top->addWidget(on, 0, Qt::AlignTop);
    ol->addLayout(top);
    ol->addWidget(theme::label("Wheel", "muted"));
    spec_ = new QLineEdit(QSettings().value("wheel/spec").toString());
    spec_->setProperty("role", "mono");
    spec_->setPlaceholderText("efw");
    spec_->setAccessibleName("Filter wheel");
    ol->addWidget(spec_);
    auto* specNote = theme::label("efw: the ZWO EFW; efw:1 the second one when two are plugged in; sim:5 a simulated wheel with five slots.", "dim");
    specNote->setWordWrap(true);
    ol->addWidget(specNote);
    v->addWidget(offline_);
    // (kept when the name is finished, so Connect and the next start open the same wheel)
    connect(spec_, &QLineEdit::editingFinished, this, [this] {
        const QString spec = spec_->text().trimmed();
        if (spec.isEmpty()) QSettings().remove("wheel/spec");
        else QSettings().setValue("wheel/spec", spec);
    });
    connect(on, &QPushButton::clicked, this, [this] {
        QSettings st;
        if (wheel_.open(st.value("wheel/spec", "efw").toString())) st.setValue("wheel/autoConnect", true);
    });

    online_ = new QWidget;
    auto* ov = new QVBoxLayout(online_);
    ov->setContentsMargins(0, 0, 0, 0);
    ov->setSpacing(10);
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    state_ = theme::label("", "muted");
    state_->setWordWrap(true);
    auto* off = theme::button("Disconnect");
    off->setToolTip("Let go of the wheel (so another program can use it); SlopCap won't connect it at the next start");
    row->addWidget(state_, 1);
    row->addWidget(off, 0, Qt::AlignTop);
    ov->addLayout(row);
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
    connect(off, &QPushButton::clicked, this, [this] {
        QSettings().setValue("wheel/autoConnect", false);
        wheel_.close();
    });

    connect(&wheel_, &devices::FilterWheel::readyChanged, this, &FilterWheelPane::rebuild);
    connect(&wheel_, &devices::FilterWheel::namesChanged, this, &FilterWheelPane::rename);
    connect(&wheel_, &devices::FilterWheel::positionChanged, this, &FilterWheelPane::refresh);
    connect(&wheel_, &devices::FilterWheel::arrived, this, [this](int slot) { emit message("Filter " + wheel_.name(slot)); });
    connect(&wheel_, &devices::FilterWheel::failed, this, [this](const QString& why) {
        offlineText_->setText(QTime::currentTime().toString("HH:mm") + "  " + why);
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
    if (const QString saved = QSettings().value("wheel/spec").toString(); spec_->text().trimmed() != saved) spec_->setText(saved);
    refresh();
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
    offline_->setVisible(!wheel_.ready());
    online_->setVisible(wheel_.ready());
    namesBox_->setVisible(wheel_.ready());
    if (!wheel_.ready()) return;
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
