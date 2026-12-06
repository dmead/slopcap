#include "app/device_rail.hpp"

#include "app/theme.hpp"

#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace slopcap::app {

/// A rail entry: its name, and for a device the dot (the header pill's: green connected, grey not).
class DeviceRail::Entry : public QPushButton {
public:
    Entry(const QString& title, bool device) : QPushButton(title), device_(device) {
        setProperty("variant", "rail");
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
    }
    bool connected() const { return connected_; }
    void setConnected(bool on) {
        if (on == connected_) return;
        connected_ = on;
        update();
    }

protected:
    void paintEvent(QPaintEvent* e) override {
        QPushButton::paintEvent(e);
        if (!device_) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(connected_ ? theme::kGood : theme::kGrey);
        p.drawEllipse(QPointF(12.5, height() / 2.0), 3.5, 3.5);
    }

private:
    bool device_, connected_ = false;
};

DeviceRail::DeviceRail(QWidget* parent) : QFrame(parent) {
    setProperty("role", "panel");
    column_ = new QVBoxLayout(this);
    column_->setContentsMargins(4, 6, 4, 8);
    column_->setSpacing(2);
    setFixedWidth(124);   // (the longest name on one line; some sixteen entries have to fit a small laptop's height)
    panes_ = new QStackedWidget;
    panes_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    panes_->hide();
}

QWidget* DeviceRail::panes() const { return panes_; }

void DeviceRail::addPane(const QString& key, const QString& title, QWidget* pane, bool device) {
    auto* b = new Entry(title, device);
    b->setAccessibleName(QString(title).replace('\n', ' '));
    column_->addWidget(b);
    panes_->addWidget(pane);
    items_.push_back({key, b, pane});
    // a click on the open entry closes its pane
    connect(b, &QPushButton::clicked, this, [this, key](bool on) { setOpen(on ? key : QString()); });
}

QPushButton* DeviceRail::addTab(const QString& title) {
    auto* b = new Entry(title, false);
    b->setAccessibleName(title);
    column_->addWidget(b);
    return b;
}

void DeviceRail::addGroup(const QString& title) {
    auto* l = theme::label(title.toUpper(), "railGroup");
    l->setAccessibleName(title);
    column_->addWidget(l);
}

void DeviceRail::addStretch() { column_->addStretch(1); }

const DeviceRail::Item* DeviceRail::find(const QString& key) const {
    for (const auto& i : items_)
        if (i.key.compare(key, Qt::CaseInsensitive) == 0) return &i;
    return nullptr;
}

QStringList DeviceRail::keys() const {
    QStringList out;
    for (const auto& i : items_) out << i.key;
    return out;
}

QPushButton* DeviceRail::entry(const QString& key) const {
    const auto* i = find(key);
    return i ? i->button : nullptr;
}

QWidget* DeviceRail::pane(const QString& key) const {
    const auto* i = find(key);
    return i ? i->pane : nullptr;
}

void DeviceRail::setOpen(const QString& key) {
    const Item* item = find(key);
    if (!key.isEmpty() && !item) return;
    for (const auto& i : items_) i.button->setChecked(&i == item);
    const QString now = item ? item->key : QString();
    if (now != open_) {
        emit aboutToOpen(now);
        repaint();   // (now, before the page is laid out and drawn)
    }
    if (item) panes_->setCurrentWidget(item->pane);
    if (now == open_) return;
    open_ = now;
    emit openChanged(open_);
}

void DeviceRail::setConnected(const QString& key, bool on) {
    if (const auto* i = find(key)) i->button->setConnected(on);
}

bool DeviceRail::connected(const QString& key) const {
    const auto* i = find(key);
    return i && i->button->connected();
}

}  // namespace slopcap::app
