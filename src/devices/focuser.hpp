// The focuser, with backlash-aware moves: every move ends with an approach from the same direction (by default
// outward), overshooting by the backlash first unless the gears are known to be loaded that way already, so a position
// always means the same optical focus. That, the position, the temperature probe and the signals are the same
// whichever way the focuser is reached:
//   INDI          the first device on the server whose DRIVER_INTERFACE includes FOCUSER_INTERFACE (or a named one),
//                 skipping mounts that also say FOCUSER (an LX200's focuser port); connected if it isn't already,
//                 and connected again if its serial port goes away underneath the driver. Its temperature probe is
//                 INDI's FOCUS_TEMPERATURE, where the driver has one.
//   SlopCap's own drivers (devices/focuser_driver.hpp and serial_focusers.hpp: a ZWO EAF on this computer's USB
//                 through ZWO's SDK, serial focusers by their makers' protocols, a simulator), opened by a spec such
//                 as "eaf" or "myfp2:COM6". INDI's focuser is left alone meanwhile. The driver is asked where it is
//                 on a timer, on this object's thread, as the filter wheel is: an SDK's calls are short USB
//                 exchanges, a few a second (ten while it moves), and a serial focuser answers from what its own
//                 thread last heard. One that fails (unplugged, an error state) closes the focuser, with failed()
//                 saying why.
#pragma once

#include "devices/serial_focusers.hpp"
#include "devices/indi_client.hpp"

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <deque>
#include <functional>
#include <memory>
#include <optional>

namespace slopcap::devices {

class Focuser : public QObject {
    Q_OBJECT
public:
    explicit Focuser(IndiClient& client, QObject* parent = nullptr);
    ~Focuser() override;

    /// Open one of SlopCap's own drivers ("eaf", "eaf:1", "sim"); false, and failed() with the reason, when it can't.
    bool open(const QString& spec);
    /// (tests) a driver made by `make` instead of from the spec
    bool openWith(const QString& spec, const std::function<std::unique_ptr<IFocuserDriver>()>& make);
    void close();                          ///< let go of it (stopping a move); INDI's focuser, if there is one, is back
    bool builtIn() const { return driver_ != nullptr; }
    QString spec() const { return spec_; } ///< of the driver that is open; empty: none (INDI, or nothing)
    FocuserFacts facts() const;            ///< what it says it is (INDI: the device and its driver)
    /// Settings kept in the focuser itself (an EAF's), as last read; nullopt: it has none.
    std::optional<FocuserOwnSettings> ownSettings() const { return own_; }
    /// Write them to the focuser and read them back (ownSettingsChanged(); failed() if it refuses one).
    void setOwnSettings(const FocuserOwnSettings& s);

    void setPreferredDevice(const QString& name) { preferred_ = name; }
    QString device() const;                ///< INDI's device, or what one of SlopCap's own says it is
    bool ready() const;                    ///< connected and reporting a position
    int position() const { return position_; }
    int maxPosition() const { return max_; }
    bool moving() const { return moving_; }
    int target() const { return target_; }
    /// The focuser's own temperature probe, degrees C; nullopt: the driver reports none (or isn't connected).
    std::optional<double> temperature() const;

    void setBacklash(int steps) { backlash_ = std::max(0, steps); }
    int backlash() const { return backlash_; }
    void setApproachOutward(bool outward) {
        if (outward != outward_) takenUp_ = 0;
        outward_ = outward;
    }
    bool approachOutward() const { return outward_; }

    void goTo(int position);               ///< backlash-aware absolute move
    void moveBy(int steps);                ///< relative to the current target (so repeated clicks add up)
    void abort();

signals:
    void readyChanged(bool ready);
    void positionChanged(int position);
    void movingChanged(bool moving);
    void arrived(int position);            ///< the whole (possibly two-leg) move finished
    void failed(const QString& why);
    void temperatureChanged();             ///< the driver said the probe's temperature (again)
    void ownSettingsChanged();             ///< the focuser's own settings were read (again)

private:
    void onDefined(const QString& dev, const QString& name);
    void onUpdated(const QString& dev, const QString& name);
    void onMessage(const QString& dev, const QString& text);
    void ensureConnected();
    void relink();
    void sendLeg();
    void finishMove();
    void setMoving(bool m);
    void poll();                           ///< a driver of SlopCap's own: where it is, whether it moves, its probe
    void lost(const QString& why);         ///< ... it stopped answering: closed, and said
    void seen(int position);               ///< a position report, from either kind
    void legProgress(bool busy);           ///< ... and whether it still moves: the move's legs, one after the other

    IndiClient& client_;
    QString preferred_, device_;
    int position_ = 0, max_ = 0, target_ = 0;
    int backlash_ = 600;
    bool outward_ = true;
    bool moving_ = false, legSeenBusy_ = false;
    // Steps run in the approach direction since the focuser last ran the other way, up to the backlash: at the
    // backlash, the gears are loaded on the approach side. 0 when unknown (just connected, after a lost link).
    int takenUp_ = 0;
    std::deque<int> legs_;
    QTimer legTimeout_;
    QTimer reconnect_;          // the next try after a failed connect
    QElapsedTimer lastRelink_;  // the driver repeats a dead port's error on every poll: reconnect once per 10 s
    // one of SlopCap's own drivers
    std::unique_ptr<IFocuserDriver> driver_;
    QString spec_;
    FocuserFacts facts_;
    std::optional<FocuserOwnSettings> own_;
    std::optional<double> probe_;
    QTimer poll_;
    static constexpr int kIdlePollMs = 1000, kMovePollMs = 100;
};

}  // namespace slopcap::devices
