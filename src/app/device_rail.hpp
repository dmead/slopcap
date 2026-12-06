// The rail down the window's left edge: the one menu, in the order of a night, under small headings: Plan (what is
// up tonight), Equipment (a page per kind of device), Set up (collimating, the ADC, focusing), Image (capturing, the
// live stack, sequences), Review (what was recorded), and Options at the foot.
// Its entries are of two kinds. A pane's entry (addPane) opens a page with the whole window to the right of the rail:
// a device's connection and every setting it has in one place, so nothing is set in a dialog; or a page of its own
// such as Tonight. The open entry closes it again, and one pane shows at a time. A tab's entry (addTab) is one of the
// window's own screens, the ones with the live picture between two columns: the rail only holds its button, and the
// window says what a click does (it closes the open pane and shows that screen).
// A device's entry carries a dot: green while it is connected. What is used while observing (gain, exposure, the
// focuser's and the mount's buttons) stays in the tabs' own columns.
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
    /// An entry for one of the window's own screens: checkable, lit by whoever owns it (the window's group of tabs).
    QPushButton* addTab(const QString& title);
    void addGroup(const QString& title);   ///< a small heading over the entries that follow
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
    /// A pane is about to open (or, empty, the one open to close): its entry is lit already, the pane not yet shown. The
    /// window lights its other entries to match here, and the rail is painted at once after it: a page that takes a
    /// moment to build doesn't leave two entries lit meanwhile.
    void aboutToOpen(const QString& key);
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
