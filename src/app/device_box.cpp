#include "app/device_box.hpp"

#include "app/theme.hpp"
#include "mounts/transport.hpp"

#include <QBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardItemModel>

namespace slopcap::app {

namespace {

constexpr int kOwnLine = Qt::UserRole + 1;   ///< a line the chosen device has because it is none of the list's
const QString kNetwork = QStringLiteral("net://");
const QString kLocal = QStringLiteral("local://");

}  // namespace

// ---------------------------------------------------------------- DeviceBox

DeviceBox::DeviceBox(const QString& placeholder, QWidget* parent) : QComboBox(parent) {
    setEditable(false);   // picked from, not typed into: a click anywhere on it opens the list
    setPlaceholderText(placeholder);
    setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);   // (a long line doesn't widen the page)
    setMinimumContentsLength(12);
    setCurrentIndex(-1);
}

int DeviceBox::find(const QString& spec) const {
    if (spec.isEmpty()) return -1;
    for (int i = 0; i < count(); ++i) {
        const QString item = itemData(i).toString();
        if (!item.isEmpty() && (item == spec || (same && same(item, spec)))) return i;
    }
    return -1;
}

void DeviceBox::dropOwnLine() {
    for (int i = count() - 1; i >= 0; --i)
        if (itemData(i, kOwnLine).toBool()) removeItem(i);
}

void DeviceBox::setChoices(const std::vector<Choice>& choices) {
    const QString held = chosen();
    const QSignalBlocker block(this);
    clear();
    auto* model = qobject_cast<QStandardItemModel*>(this->model());
    for (const auto& c : choices) {
        if (c.spec.isEmpty() && c.text.isEmpty()) {   // a rule: not the first line, and not two together
            if (count() > 0 && !itemData(count() - 1, Qt::AccessibleDescriptionRole).toString().contains("separator")) insertSeparator(count());
            continue;
        }
        addItem(c.text, c.spec);
        if (model && (!c.selectable || c.spec.isEmpty())) model->item(count() - 1)->setEnabled(false);
    }
    choose(held);
}

void DeviceBox::choose(const QString& spec) {
    const QSignalBlocker block(this);
    const QString s = spec.trimmed();
    dropOwnLine();
    int at = find(s);
    if (at < 0 && !s.isEmpty()) {
        insertItem(0, describe ? describe(s) : s, s);
        at = 0;
        setItemData(at, true, kOwnLine);
    }
    setCurrentIndex(at);
}

QString DeviceBox::chosen() const { return currentIndex() < 0 ? QString() : currentData().toString(); }

bool DeviceBox::listed(const QString& spec) const {
    const int at = find(spec.trimmed());
    return at >= 0 && !itemData(at, kOwnLine).toBool();
}

// ---------------------------------------------------------------- PortPicker

PortPicker::PortPicker(const QString& what, bool across, bool refreshButton, QWidget* parent) : QWidget(parent) {
    auto* l = new QBoxLayout(across ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom, this);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(8);
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    port_ = new QComboBox;
    port_->setEditable(false);
    port_->setPlaceholderText("Pick the port");
    port_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    port_->setMinimumContentsLength(10);
    port_->setAccessibleName(what + " port");
    port_->setToolTip("This computer's serial ports. SlopCap can't tell what is on a port without writing to it, which it "
                      "doesn't do before you connect: pick the one the " + what.toLower() + " is on.");
    row->addWidget(port_, 1);
    if (refreshButton) {
        again_ = theme::button("");
        again_->setIcon(theme::refreshIcon());
        again_->setIconSize(QSize(18, 18));
        again_->setFixedWidth(40);
        again_->setAccessibleName("Refresh");
        again_->setToolTip("Refresh: list the serial ports again, e.g. after plugging the " + what.toLower() + " in");
        row->addWidget(again_);
        connect(again_, &QPushButton::clicked, this, &PortPicker::refreshPorts);
    }
    l->addLayout(row, across ? 3 : 0);
    address_ = new QLineEdit;
    address_->setProperty("role", "mono");
    address_->setPlaceholderText("HOST or HOST:PORT");
    address_->setAccessibleName(what + " address");
    address_->setToolTip("The " + what.toLower() + "'s name or address on the network, with :PORT when it isn't the usual one");
    l->addWidget(address_, across ? 3 : 0);
    speed_ = new QComboBox;
    speed_->setEditable(false);
    speed_->setAccessibleName(what + " speed");
    speed_->setToolTip("The serial port's speed. Usual speed: the one this kind of " + what.toLower() + " has out of the box");
    speed_->addItem("Usual speed", 0);
    for (const int baud : {9600, 19200, 38400, 57600, 115200, 230400}) speed_->addItem(QString("%1 baud").arg(baud), baud);
    l->addWidget(speed_, across ? 2 : 0);
    connect(port_, &QComboBox::activated, this, [this] {
        showFields();
        emit edited();
    });
    connect(speed_, &QComboBox::activated, this, &PortPicker::edited);
    // (an address counts when it's finished, not letter by letter: a half-typed one would be connected to)
    connect(address_, &QLineEdit::editingFinished, this, &PortPicker::edited);
    fill({});
    showFields();
}

void PortPicker::fill(const QString& keep) {
    const QSignalBlocker block(port_);
    const QString held = port_->currentIndex() < 0 ? QString() : port_->currentData().toString();
    const QString want = !keep.isEmpty() ? keep : held;
    port_->clear();
    if (local_) port_->addItem("This computer", kLocal);
    bool found = false;
    for (const auto& p : mounts::listSerialPorts()) {
        const QString name = QString::fromStdString(p);
        port_->addItem(name, name);
        found = found || name == want;
    }
    // the port that was chosen stays chosen, also while it isn't there (its adapter unplugged)
    if (!found && !want.isEmpty() && want != kNetwork && want != kLocal) port_->addItem(want + "  (not found now)", want);
    if (!scheme_.isEmpty()) port_->addItem("Network address…", kNetwork);
    // never the first port found by itself: the one that was chosen, or none
    port_->setCurrentIndex(want.isEmpty() ? (local_ ? 0 : -1) : port_->findData(want));
}

void PortPicker::refreshPorts() {
    fill({});
    showFields();
}

void PortPicker::showFields() {
    const QString at = port_->currentIndex() < 0 ? QString() : port_->currentData().toString();
    address_->setVisible(at == kNetwork);
    speed_->setVisible(!at.isEmpty() && at != kNetwork && at != kLocal);
}

void PortPicker::setKind(const QString& scheme, bool local) {
    if (scheme == scheme_ && local == local_) return;
    QString keep = port_->currentIndex() < 0 ? QString() : port_->currentData().toString();
    if ((keep == kNetwork && scheme.isEmpty()) || (keep == kLocal && !local)) keep.clear();   // (no such line any more)
    scheme_ = scheme;
    local_ = local;
    {
        const QSignalBlocker block(port_);
        port_->setCurrentIndex(-1);
    }
    fill(keep);
    showFields();
}

void PortPicker::setWhere(const QString& where) {
    const QSignalBlocker b1(port_), b2(speed_), b3(address_);
    const QString w = where.trimmed();
    QString port;
    int baud = 0;
    address_->clear();
    if (const qsizetype sep = w.indexOf("://"); sep >= 0) {
        // (the scheme is the kind's: one device speaks one of them)
        address_->setText(w.mid(sep + 3));
        port = kNetwork;
    } else if (const qsizetype at = w.lastIndexOf('@'); at >= 0) {
        port = w.left(at);
        baud = w.mid(at + 1).toInt();
    } else {
        port = w;
    }
    port_->setCurrentIndex(-1);
    fill(port);
    int line = speed_->findData(baud);
    if (line < 0) {
        speed_->addItem(QString("%1 baud").arg(baud), baud);
        line = speed_->count() - 1;
    }
    speed_->setCurrentIndex(line);
    showFields();
}

QString PortPicker::where() const {
    const QString at = port_->currentIndex() < 0 ? QString() : port_->currentData().toString();
    if (at.isEmpty() || at == kLocal) return {};
    if (at == kNetwork) {
        const QString host = address_->text().trimmed();
        return host.isEmpty() ? QString() : scheme_ + "://" + host;
    }
    const int baud = speed_->currentData().toInt();
    return baud > 0 ? QString("%1@%2").arg(at).arg(baud) : at;
}

bool PortPicker::chosen() const {
    const QString at = port_->currentIndex() < 0 ? QString() : port_->currentData().toString();
    return at == kLocal || !where().isEmpty();
}

}  // namespace slopcap::app
