// Capture sidebar, under the focuser: the mount, as in the design canvas's "Mount · LX200 (INDI)" panel.
// The same for every mount: RA / Dec and the mount's state, a nudge pad (N / E / Stop / W / S) that sends guide pulses
// of the chosen length or, with one of the mount's speeds picked, moves the mount while a button is held. What only
// some mounts have shows where the mount has it: Park, Unpark, Start tracking, the tracking rate.
// Through INDI the mount shares the focuser's server; with one of SlopCap's own drivers (the rail's Mount pane,
// app/mount_pane.hpp, which also has the mount's own settings and its log), Connect opens that. What goes wrong
// shows here in red, with a button to the log, until the log is looked at.
#pragma once

#include "devices/mount.hpp"

#include <QWidget>

#include <optional>

class QComboBox;
class QTimer;
class QLabel;
class QPushButton;

namespace slopcap::app {

class FocusController;

class MountSection : public QWidget {
    Q_OBJECT
public:
    MountSection(devices::Mount& mount, FocusController& fc, QWidget* parent = nullptr);
    int pulseMs() const;
    void setPulseMs(int ms);
    /// The pad's speed: "" for guide pulses (a tap nudges), else one of the mount's rates (press and hold to move).
    QString speed() const;
    void setSpeed(const QString& rate);
    void clearError();   ///< the log was looked at: what went wrong last goes from the panel

signals:
    void pulseLengthChanged(int ms);
    void message(const QString& text);   ///< for the status footer
    void logRequested();                 ///< the button beside what went wrong: the Mount pane's log

private:
    void refresh();
    void press(devices::Mount::Direction d);
    void release();
    devices::Mount& mount_;
    FocusController& fc_;
    QLabel* title_ = nullptr;
    QWidget* offline_ = nullptr;
    QLabel* offlineText_ = nullptr;
    QPushButton* connect_ = nullptr;
    QWidget* online_ = nullptr;
    QLabel* coords_ = nullptr;
    QLabel* state_ = nullptr;
    // what only some mounts have, shown where the mount has it (Mount::capabilities, trackRates)
    QPushButton* unpark_ = nullptr;
    QPushButton* park_ = nullptr;
    QPushButton* track_ = nullptr;
    QWidget* trackRow_ = nullptr;
    QComboBox* trackRate_ = nullptr;
    std::vector<mounts::TrackRate> trackRates_;          ///< as last put in trackRate_
    QWidget* pad_ = nullptr;
    QComboBox* pulse_ = nullptr;
    QWidget* pulseRow_ = nullptr;
    QComboBox* speed_ = nullptr;
    QStringList rates_;                                  ///< the mount's, as last put in speed_
    std::optional<devices::Mount::Direction> held_;      ///< a pad button held down, moving the mount
    QTimer* renew_ = nullptr;                            ///< keeps a held move going past the mount's 10 s deadman
    QLabel* lastError_ = nullptr;                        ///< the latest thing that went wrong, until the log is looked at
    QPushButton* log_ = nullptr;                         ///< beside it: to the Mount pane's log
};

}  // namespace slopcap::app
