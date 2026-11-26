// Focusers SlopCap drives itself, without Qt: the small part every one shares (where it is, go there, stop, how warm
// its probe is), which each maker's backend implements, and the backends that need nothing but a maker's SDK:
//   "eaf" / "eaf:N"  ZWO EAF N (default 0), plugged into this computer, through ZWO's SDK (libEAFFocuser /
//                    EAF_focuser.dll, its header EAF_focuser.h): no INDI server and no ASCOM driver in between
//   "sim"            a simulated focuser that moves at a finite speed and reports a temperature (tests, trying the
//                    program without hardware)
// The ones on a serial port, and the way to open any of them by its spec, are devices/serial_focusers.hpp. Another
// maker is one more backend there or here, with a prefix of its own, a fake of its SDK or wire protocol in tests/fakes
// and its tests, as a camera maker is. A focuser on an INDI server ("indi", "indi:HOST:PORT") is devices::Focuser's
// own to reach: it needs the INDI client.
// Backlash and the final approach are devices::Focuser's, the same for every focuser; a driver only moves where it is
// told. A focuser's own settings (the EAF's: its maximum step, direction, beep and its internal backlash) are read
// and written here, and only written when asked.
#pragma once

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace slopcap {

struct FocuserError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

/// What a focuser says about itself, once, on opening. Empty: it doesn't say.
struct FocuserFacts {
    std::string model;      ///< "EAF"
    std::string maker;      ///< "ZWO", "Simulated"
    std::string serial;
    std::string firmware;   ///< "2.1.0"
    std::string sdk;        ///< "ZWO EAF SDK 1, 6, 0"
};

/// Settings kept in the focuser itself (an EAF's).
struct FocuserOwnSettings {
    int maxStep = 0;        ///< the highest position it goes to
    int maxStepLimit = 0;   ///< the highest maxStep it takes (0: not known)
    bool reverse = false;   ///< it runs the other way round
    bool beep = false;      ///< it beeps when it starts to move
    int backlash = 0;       ///< its own backlash compensation, steps (SlopCap's is apart from it: devices/focuser.hpp)
    friend bool operator==(const FocuserOwnSettings&, const FocuserOwnSettings&) = default;
};

/// An open focuser. Every call may throw FocuserError (unplugged, an error state): the caller closes it then.
class IFocuserDriver {
public:
    virtual ~IFocuserDriver() = default;
    virtual FocuserFacts facts() const = 0;
    virtual int maxPosition() = 0;                 ///< positions run from 0 to this
    virtual int position() = 0;
    virtual bool moving() = 0;
    virtual void moveTo(int position) = 0;         ///< starts the move and returns; outside 0..maxPosition(): throws
    virtual void stop() = 0;
    virtual std::optional<double> temperature() = 0;   ///< its probe, degrees C; nullopt: none, or no reading now
    virtual std::optional<FocuserOwnSettings> ownSettings() { return std::nullopt; }
    /// Write those that differ from what it has; throws FocuserError (a value it refuses, or it is moving).
    virtual void setOwnSettings(const FocuserOwnSettings&) { throw FocuserError("this focuser has no settings of its own"); }
};

/// The SDK backends' part of devices/serial_focusers.hpp's isFocuserDriverSpec(), openFocuserDriver() and
/// listFocusers(): "eaf", "eaf:1", "sim". The list has the simulated one last; a backend that wasn't built, or whose
/// SDK is missing, is noted in brackets.
bool isSdkFocuserSpec(std::string_view spec);
std::unique_ptr<IFocuserDriver> openSdkFocuser(std::string_view spec);   ///< throws FocuserError
std::vector<std::string> listSdkFocusers();

}  // namespace slopcap
