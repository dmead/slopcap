// What the rail's device pages (Cameras, Filter wheel, Focuser, Mount) pick their hardware with, so that the four do
// it alike:
//   DeviceBox    a box that lists devices and is picked from, never typed into: a click anywhere on it opens its list.
//                Its lines are the devices that were found; under a rule across the list, the ways to a device
//                that can't be looked for (a focuser on a serial port, an INDI server's, a recording to replay, a
//                simulated one), worded as what they are and not as devices. The device that is chosen stays chosen
//                when the list is made again, and one that is none of the lines (named on the command line,
//                remembered from another night) has a line of its own, the first, while it is the one chosen.
//   PortPicker   for a device on a serial port: a box of this computer's serial ports, a box for the speed, and,
//                where the device can be reached over the network too, a line "Network address…" with a field for the
//                address. No port is picked for the user: SlopCap can't tell what is on a port without writing to it,
//                and other equipment may be on it.
// Both speak in the specs the command line takes ("eaf:1", "COM6@230400", "tcp://scope.lan:9999").
#pragma once

#include <QComboBox>
#include <QWidget>

#include <functional>
#include <vector>

class QLineEdit;
class QPushButton;

namespace slopcap::app {

class DeviceBox : public QComboBox {
    Q_OBJECT
public:
    struct Choice {
        QString spec;             ///< as the command line takes it; empty: a line that only says something
        QString text;             ///< empty, and the spec too: a rule across the list (what was found above it)
        bool selectable = true;   ///< false: listed, not to be picked (in use elsewhere)
    };

    /// `placeholder`: what the box says while nothing is chosen ("Pick a camera").
    explicit DeviceBox(const QString& placeholder, QWidget* parent = nullptr);

    void setChoices(const std::vector<Choice>& choices);   ///< the lines; what is chosen stays chosen
    void choose(const QString& spec);                      ///< its line; one of its own when it has none; "" nothing
    QString chosen() const;                                ///< the chosen line's spec ("" nothing)
    bool listed(const QString& spec) const;                ///< one of the lines given to setChoices() is this device

    /// Two specs that name one device ("eaf" and "eaf:0"). Unset: the same text.
    std::function<bool(const QString&, const QString&)> same;
    /// The text of the line a chosen device has when it is none of the lines. Unset: its spec.
    std::function<QString(const QString&)> describe;

private:
    int find(const QString& spec) const;
    void dropOwnLine();
};

class PortPicker : public QWidget {
    Q_OBJECT
public:
    /// `what`: whose port ("Mount", "Focuser"), for the fields' names: "Mount port", "Mount speed", "Mount address".
    /// `across`: the boxes side by side (a page's top rows) instead of one under the other (a column).
    PortPicker(const QString& what, bool across, bool refreshButton, QWidget* parent = nullptr);

    /// What the device can be reached by besides a serial port: `scheme` "tcp" or "udp" for a network address (""
    /// none), and `local`: on this computer with nothing to name (the SynScan app), which then is what an empty
    /// where() means and the first line.
    void setKind(const QString& scheme, bool local);
    void setWhere(const QString& where);   ///< "COM6", "COM6@230400", "tcp://scope.lan", "": into the boxes
    QString where() const;                 ///< ... and from them ("": nothing chosen, or this computer)
    bool chosen() const;                   ///< a port, an address or this computer is named
    void refreshPorts();                   ///< look at this computer's serial ports again

    QComboBox* portBox() const { return port_; }
    QComboBox* speedBox() const { return speed_; }
    QLineEdit* addressField() const { return address_; }

signals:
    void edited();   ///< the user picked a port or a speed, or finished an address

private:
    void fill(const QString& keep);        ///< the port box's lines, with `keep` (a port's name) among them
    void showFields();
    QComboBox* port_ = nullptr;
    QComboBox* speed_ = nullptr;
    QLineEdit* address_ = nullptr;
    QPushButton* again_ = nullptr;
    QString scheme_;
    bool local_ = false;
};

}  // namespace slopcap::app
