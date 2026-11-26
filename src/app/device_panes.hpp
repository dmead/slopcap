// Two of the rail's panes (app/device_rail.hpp), where what used to be one settings dialog now lives by subject:
//   FocuserPane   the INDI server and Connect / Disconnect, connect at start, backlash, final approach, step size
//   OptionsPane   what belongs to no one device: the optics (focal ratio, focal length) and the site
// (which mount is the Mount pane's, app/mount_pane.hpp). A pane has no OK or Cancel: a change counts when it is made
// (a typed field when it's finished, so a half-typed server isn't connected to). The pane says edited(); the window
// reads its fields into its Settings with writeTo(), applies and saves them, and setFrom() shows what is in force.
#pragma once

#include "app/settings.hpp"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

namespace slopcap::app {

class FocusController;

class FocuserPane : public QWidget {
    Q_OBJECT
public:
    explicit FocuserPane(FocusController& fc, QWidget* parent = nullptr);
    void setFrom(const Settings& s);
    void writeTo(Settings& s) const;

signals:
    void edited();

private:
    void refresh();   ///< the connection's state and its button
    FocusController& fc_;
    QLabel* state_ = nullptr;
    QPushButton* connect_ = nullptr;
    QLineEdit* server_ = nullptr;
    QCheckBox* auto_ = nullptr;
    QSpinBox* backlash_ = nullptr;
    QComboBox* approach_ = nullptr;
    QDoubleSpinBox* umStep_ = nullptr;
};

class OptionsPane : public QWidget {
    Q_OBJECT
public:
    explicit OptionsPane(QWidget* parent = nullptr);
    void setFrom(const Settings& s);
    void writeTo(Settings& s) const;

signals:
    void edited();

private:
    QDoubleSpinBox* fRatio_ = nullptr;
    QDoubleSpinBox* focalLength_ = nullptr;
    QDoubleSpinBox* latitude_ = nullptr;
    QDoubleSpinBox* longitude_ = nullptr;
};

}  // namespace slopcap::app
