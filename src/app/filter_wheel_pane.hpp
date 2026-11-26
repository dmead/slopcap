// The rail's Filter wheel pane (app/device_rail.hpp): which wheel and Connect / Disconnect, one button per slot (the
// one in the light path lit; a click turns the wheel there), and the slots' names, edited in place and kept per
// wheel. The header's Filter box follows the wheel and turns it too (MainWindow). Connect opens the wheel named (the
// first ZWO EFW unless another is); once connected it connects again at the next start.
#pragma once

#include <QWidget>

#include <vector>

class QGridLayout;
class QLabel;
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
    QPushButton* slotButton(int slot) const { return slot >= 0 && slot < static_cast<int>(slots_.size()) ? slots_[slot] : nullptr; }
    QLineEdit* nameEdit(int slot) const { return slot >= 0 && slot < static_cast<int>(names_.size()) ? names_[slot] : nullptr; }

signals:
    void message(const QString& text);   ///< for the status footer

private:
    void rebuild();     ///< the slot buttons and name fields, after the wheel comes or goes
    void rename();      ///< the names, into the buttons and fields that are there
    void refresh();
    devices::FilterWheel& wheel_;
    QWidget* offline_ = nullptr;
    QLabel* offlineText_ = nullptr;
    QLineEdit* spec_ = nullptr;
    QWidget* online_ = nullptr;
    QWidget* namesBox_ = nullptr;   ///< the slots' names, beside the wheel
    QLabel* state_ = nullptr;
    QGridLayout* grid_ = nullptr;
    QGridLayout* nameGrid_ = nullptr;
    std::vector<QPushButton*> slots_;
    std::vector<QLineEdit*> names_;
    std::vector<QLabel*> numbers_;
};

}  // namespace slopcap::app
