// Where one maker's PTP cameras are found and opened, for the backends that speak PTP themselves (Sony's, Nikon's):
// the system's devices of that maker's USB vendor id (Windows: on Windows' own portable-device driver, or on WinUSB;
// Linux and macOS: through libusb), or a test's fakes behind the same interface.
#pragma once

#include "camera/ptp.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace slopcap::ptp {

class DeviceSource {
public:
    struct Entry {
        std::string id, model;
        std::string problem;   ///< why it can't be opened, if known (permissions)
    };
    virtual ~DeviceSource() = default;
    virtual std::vector<Entry> list() = 0;
    virtual std::unique_ptr<Transport> open(const std::string& id) = 0;   ///< throws CameraError
};

/// The system's cameras of one USB vendor.
class SystemDevices final : public DeviceSource {
public:
    /// `vendorInterfaces`: also a device whose interface is vendor-specific but has a pair of bulk pipes (a Sony in PC
    /// Remote mode may describe itself so). Without it only Still Image (PTP) interfaces count, and nothing else of
    /// that maker's is ever opened or written to. `unnamed`: what to call a camera that gives no name.
    SystemDevices(uint16_t usbVendor, bool vendorInterfaces, std::string unnamed);
    std::vector<Entry> list() override;
    std::unique_ptr<Transport> open(const std::string& id) override;

private:
    uint16_t vendor_;
    bool vendorInterfaces_;
    std::string unnamed_;
};

/// The entry a camera spec's tail names: empty for the first, a number for that one in the list, else the first whose
/// model or id contains it. nullptr when there is none.
const DeviceSource::Entry* pick(const std::vector<DeviceSource::Entry>& all, std::string_view which);

}  // namespace slopcap::ptp
