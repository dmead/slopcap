// The rail down the window's left edge: one entry per kind of device (cameras, filter wheel, focuser, mount)
// and Options at the foot. An entry opens that device's pane: a page with the whole window to the right of the rail,
// with the device's connection and every setting it has in one place, so nothing is set in a dialog. The open entry
// closes it again (as picking one of the tabs at the top does), and one pane shows at a time.
// A device's entry carries a dot: green while it is connected. The rail is for connecting and setting up; what is
// used while observing (gain, exposure, the focuser's and the mount's buttons) stays in the tabs' own columns.
#pragma once

#include <QFrame>
#include <QStringList>

#include <vector>

class QPushButton;
class QStackedWidget;
class QVBoxLayout;

namespace slopcap::app {

class DeviceRail : public QFrame {
    Q_OBJECT
public:
    explicit DeviceRail(QWidget* parent = nullptr);

    /// An entry called `title` (a line break where the name wraps) that opens `pane`, a page. `key` names it for
    /// setOpen() and --pane. `device`: it has a connection, shown as a dot.
    void addPane(const QString& key, const QString& title, QWidget* pane, bool device = true);
    void addStretch();   ///< what is added after it sits at the foot
    /// The open pane, to go beside the rail in the place of everything else; hidden while none is open.
    QWidget* panes() const;

    QStringList keys() const;                       ///< top to bottom
    QPushButton* entry(const QString& key) const;   ///< nullptr: no such pane
    QWidget* pane(const QString& key) const;
    QString open() const { return open_; }          ///< empty: none
    void setOpen(const QString& key);               ///< empty: close the open one; a name it doesn't have: nothing
    void setConnected(const QString& key, bool on);
    bool connected(const QString& key) const;

signals:
    void openChanged(const QString& key);

private:
    class Entry;
    struct Item {
        QString key;
        Entry* button = nullptr;
        QWidget* pane = nullptr;
    };
    const Item* find(const QString& key) const;
    std::vector<Item> items_;
    QVBoxLayout* column_ = nullptr;
    QStackedWidget* panes_ = nullptr;
    QString open_;
};

}  // namespace slopcap::app
