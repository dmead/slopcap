// Filter wheels, without Qt: the small part every wheel shares (how many slots, where it is, go to a slot) and a way
// to open one from a short spec, for the app (devices/filter_wheel.hpp) and the tools:
//   "efw" / "efw:N"  ZWO EFW N (default 0), through ZWO's SDK (libEFWFilter / EFW_filter.dll)
//   "sim:N"          a simulated wheel with N slots that takes a moment to turn (tests, demos)
#pragma once

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace slopcap {

struct WheelError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

class IFilterWheel {
public:
    virtual ~IFilterWheel() = default;
    virtual std::string model() const = 0;     ///< e.g. "EFW (7 slots)"
    virtual std::string serial() const = 0;    ///< stable per wheel (slot names are kept per wheel)
    virtual int slotCount() const = 0;
    /// The slot in the light path, 0-based; -1 while the wheel turns. Throws WheelError (removed, error state).
    virtual int position() = 0;
    virtual void setPosition(int slot) = 0;    ///< starts the move and returns; throws WheelError

    // What a ZWO EFW also has (N.I.N.A.'s native driver offers both): none, for a wheel without them.
    /// Turning one way round only: every move in the same direction, so the slots line up the same way whichever slot
    /// the wheel came from (no slack between them), at the cost of longer moves. An EFW forgets it once closed: the
    /// app keeps it (devices/filter_wheel.hpp) and sets it again each time.
    virtual std::optional<bool> unidirectional() { return std::nullopt; }
    virtual void setUnidirectional(bool) { throw WheelError("this wheel has no one-way setting"); }
    /// A calibration run: the wheel turns to find its slots again (after it has lost count, or skips or misses
    /// slots). Starts it and returns; position() is -1 until it has finished.
    virtual bool canCalibrate() const { return false; }
    virtual void calibrate() { throw WheelError("this wheel can't calibrate"); }
};

std::unique_ptr<IFilterWheel> openWheel(std::string_view spec);   ///< throws WheelError

/// Every connected wheel as "spec  model" lines (backends that weren't built are noted).
std::vector<std::string> listWheels();

}  // namespace slopcap
