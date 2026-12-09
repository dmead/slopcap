// The rail's Filter wheel pane (app/device_rail.hpp): which wheel and Connect / Disconnect, one button per slot (the
// one in the light path lit; a click turns the wheel there), and the slots' names, edited in place and kept per
// wheel. The header's Filter box follows the wheel and turns it too (MainWindow). Which wheel is a box as the Cameras
// and Focuser pages have (app/device_box.hpp): it lists the wheels found on this computer (looked for when the page
// opens and at the refresh button) and a simulated one, and is picked from, not typed into. Connect opens the one
// chosen (none: the first one found); once connected it connects again at the next start.
#pragma once

#include "app/device_box.hpp"

#include <QWidget>

#include <vector>

class QComboBox;
class QGridLayout;
class QLabel;
class QCheckBox;
class QLineEdit;
class QPushButton;

namespace slopcap::devices {
class FilterWheel;
}

namespace slopcap::app {

class FilterWheelPane : public QWidget {
    Q_OBJECT
public:
    explicit FilterWheelPane(devices::FilterWheel& wheel, QWidget* parent = nullptr);
    QCheckBox* oneWayBox() const { return oneWay_; }
    QPushButton* calibrateButton() const { return calibrate_; }
    QPushButton* slotButton(int slot) const { return slot >= 0 && slot < static_cast<int>(slots_.size()) ? slots_[slot] : nullptr; }
    QLineEdit* nameEdit(int slot) const { return slot >= 0 && slot < static_cast<int>(names_.size()) ? names_[slot] : nullptr; }
    void refreshList();                    ///< look for wheels again: what the box lists
    QString chosen() const;                ///< the wheel in the box, as --wheel takes it ("" none)
    void choose(const QString& spec);      ///< into the box: its line in the list, else a line of its own
    DeviceBox* box() const { return box_; }

signals:
    void message(const QString& text);   ///< for the status footer

private:
    void rebuild();     ///< the slot buttons and name fields, after the wheel comes or goes
    void rename();      ///< the names, into the buttons and fields that are there
    void refresh();
    void setChoices(bool look);            ///< the box's lines; `look`: ask the SDK what is plugged in
    devices::FilterWheel& wheel_;
    DeviceBox* box_ = nullptr;
    QPushButton* again_ = nullptr;
    QPushButton* connect_ = nullptr;
    QString why_;                          ///< what went wrong last, shown while no wheel is connected
    QWidget* online_ = nullptr;
    QWidget* namesBox_ = nullptr;   ///< the slots' names, beside the wheel
    QLabel* state_ = nullptr;
    QWidget* tuning_ = nullptr;     ///< the one-way setting and Calibrate, for a wheel that has them
    QCheckBox* oneWay_ = nullptr;
    QPushButton* calibrate_ = nullptr;
    QGridLayout* grid_ = nullptr;
    QGridLayout* nameGrid_ = nullptr;
    std::vector<QPushButton*> slots_;
    std::vector<QLineEdit*> names_;
    std::vector<QLabel*> numbers_;
};

}  // namespace slopcap::app
