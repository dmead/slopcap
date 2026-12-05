#include "camera/ptp_devices.hpp"

#include "camera/ptp_usb.hpp"
#ifdef _WIN32
#include "camera/ptp_wpd.hpp"
#endif

#include <algorithm>
#include <format>

namespace slopcap::ptp {

SystemDevices::SystemDevices(uint16_t usbVendor, bool vendorInterfaces, std::string unnamed)
    : vendor_(usbVendor), vendorInterfaces_(vendorInterfaces), unnamed_(std::move(unnamed)) {}

std::vector<DeviceSource::Entry> SystemDevices::list() {
    std::vector<Entry> out;
#ifdef _WIN32   // on Windows' own portable-device driver (which binds to PTP and MTP devices only); or on WinUSB (below)
    for (const auto& d : wpd::listDevices())
        if (wpd::usbIdsOf(d.id).starts_with(std::format("vid_{:04x}", vendor_)))
            out.push_back({d.id, !d.name.empty() ? d.name : d.description, {}});
#endif
    for (const auto& u : listUsbCameras(vendor_)) {
        if (!vendorInterfaces_ && u.interfaceClass != 6) continue;   // (a scanner, a dongle: not a camera)
        out.push_back({u.id, u.model.empty() ? unnamed_ : u.model, u.problem});
    }
    return out;
}

std::unique_ptr<Transport> SystemDevices::open(const std::string& id) {
#ifdef _WIN32
    if (!id.starts_with("winusb:")) return std::make_unique<wpd::WpdTransport>(wpd::openDevice(id));
#endif
    return std::make_unique<UsbTransport>(openUsbCamera(id, vendor_, !vendorInterfaces_));
}

const DeviceSource::Entry* pick(const std::vector<DeviceSource::Entry>& all, std::string_view which) {
    int index = -1;
    if (!which.empty() && std::ranges::all_of(which, [](char c) { return c >= '0' && c <= '9'; })) {
        if (which.size() > 6) return nullptr;   // (no list is that long; and it must fit an int)
        index = std::stoi(std::string(which));
    }
    for (std::size_t i = 0; i < all.size(); ++i)
        if (which.empty() || static_cast<int>(i) == index ||
            (index < 0 && (all[i].model.find(which) != std::string::npos || all[i].id.find(which) != std::string::npos)))
            return &all[i];
    return nullptr;
}

}  // namespace slopcap::ptp
