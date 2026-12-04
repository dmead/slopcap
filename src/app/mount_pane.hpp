// The rail's Mount pane (app/device_rail.hpp): everything about the mount that isn't driving it, in three columns
// across the page.
//   Connection   which mount: a Driver box (INDI's on the focuser's server, or one of SlopCap's own kinds) and, for
//                SlopCap's own, where it is (app/device_box.hpp's PortPicker: this computer's serial ports, the
//                speed, or a network address; no port is picked for the user); connect at start, Connect / Disconnect
//   Settings     the mount's own settings (OnStep: site and time, tracking, limits, meridian flips, guide and goto
//                speeds, backlash, home and park, as its web server has them), read from the mount and written only
//                when Apply (or an action's button) is pressed: they change the mount itself, not SlopCap
//   Log          every command and reply of SlopCap's own drivers, and every error, fault and note (mounts::MountLog),
//                newest last, kept whatever the log level
// The pad, the speeds, park and tracking are the Capture tab's (app/mount_section.hpp).
#pragma once

#include "app/device_box.hpp"
#include "app/settings.hpp"
#include "devices/mount.hpp"

#include <QWidget>

#include <cstdint>
#include <map>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QScrollArea;
class QTimer;

namespace slopcap::app {

class FocusController;

class MountPane : public QWidget {
    Q_OBJECT
public:
    MountPane(devices::Mount& mount, FocusController& fc, QWidget* parent = nullptr);
    void setFrom(const Settings& s);      ///< which mount and connect at start, into the fields
    void writeTo(Settings& s) const;      ///< ... and from them
    void showLog();                       ///< its newest lines in view (what went wrong last is among them)
    QString spec() const;                 ///< the mount the boxes name, as --mount takes it ("" INDI's)
    void refreshPorts();                  ///< look for serial ports again: what the Port box lists
    /// The pane was opened: read the mount's settings again (they may have been changed at the mount).
    void opened();
    /// (tests) the value a setting's widget holds now, and setting it as a user would
    QString valueOf(const QString& key) const;
    void edit(const QString& key, const QString& value);
    void applyOwn();                      ///< write the mount's own settings whose widgets differ from the mount's
    void act(const QString& key);         ///< an action, without asking
    QString logText() const;

signals:
    void edited();                        ///< which mount, or connect at start, was changed
    void logShown();                      ///< the page shows, and its log with it: what went wrong has been seen

protected:
    void showEvent(QShowEvent* e) override;
    void hideEvent(QHideEvent* e) override;

private:
    void refresh();                       ///< the connection's state and its button
    void rebuild();
    void showRead();                      ///< the settings as last read, into the page
    void say(const QString& text);        ///< the Settings part's status line (empty: none)
    void pullLog();
    void showSpec(const QString& spec);   ///< a spec into the Driver and Port boxes
    void showPort();                      ///< where it is, for the drivers that have a port
    bool needsPort() const;               ///< the driver picked is one of SlopCap's own that is somewhere (not the simulated one)
    devices::Mount& mount_;
    FocusController& fc_;
    QLabel* state_ = nullptr;
    QPushButton* connect_ = nullptr;
    QComboBox* driver_ = nullptr;
    PortPicker* ports_ = nullptr;
    QLabel* portLabel_ = nullptr;
    QLabel* need_ = nullptr;              ///< what is missing before it can connect (its port)
    QCheckBox* auto_ = nullptr;
    bool asking_ = false;                 ///< an action's question is open: its button mustn't be rebuilt away under it
    bool stale_ = false;                  ///< a read came in meanwhile
    bool hasOwn_ = false, wasReady_ = false;   ///< the mount at the last refresh(): had settings of its own, was connected
    QScrollArea* scroll_ = nullptr;
    QLabel* status_ = nullptr;
    QWidget* ownButtons_ = nullptr;       ///< Read from the mount, Apply changes: while the mount has settings
    std::vector<mounts::MountSetting> read_;
    std::map<std::string, QWidget*> editors_;
    QPlainTextEdit* log_ = nullptr;
    QCheckBox* hidePolls_ = nullptr;
    QCheckBox* errorsOnly_ = nullptr;
    std::uint64_t logSeq_ = 0;
    QTimer* logTimer_ = nullptr;          ///< runs while the pane shows
};

}  // namespace slopcap::app
