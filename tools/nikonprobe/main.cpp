// slopcap-nikonprobe: what a Nikon DSLR does over USB, for SlopCap's Nikon support (a D5100 first): its operations,
// events and properties (raw and decoded, each property's value and what it can be), whether live view starts, the
// size of the header before a live view frame's JPEG, the frame's size and how many come a second, which zoom levels
// work, whether the shutter speed and ISO can be set from the computer (each moved one notch and put back), and one
// test picture taken into the camera's memory, with its timings. The report goes on screen and into two files,
// nikonprobe-<model>-<time>.txt and .json, with a live view frame (one for each zoom level) and the test picture beside
// them; the camera's serial number and any text it holds (the owner's name, a comment) are left out.
// It is safe on a camera with a card full of pictures: it deletes nothing, formats nothing and writes nothing to the
// card (it has no code that could: src/camera/nikon_ptp.hpp), and it only ever opens a Nikon camera.
// Without a camera it still writes the report: on Windows, what Windows made of each Nikon USB device and what to do.
//   slopcap-nikonprobe [--no-live] [--live-seconds N] [--no-zoom] [--no-set] [--no-shot] [--device N|TEXT] [--out DIR]
//                      [--keep-serial] [--list]
//                      [--all-usb]   (Windows: every USB device in the report, not only Nikon's and still-image ones)
// Windows: through Windows' own camera driver (no driver to install), or WinUSB if the camera has that. Linux, macOS:
// libusb.
#include "camera/nikon_ptp.hpp"
#include "camera/ptp_usb.hpp"
#include "console.hpp"
#include "diagnose.hpp"
#include "nikon_probe.hpp"
#ifdef _WIN32
#include "camera/ptp_wpd.hpp"

#include <windows.h>
#endif

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <sstream>

#ifndef SLOPCAP_GIT
#define SLOPCAP_GIT "unknown"
#endif

namespace ptp = slopcap::ptp;
namespace nikon = slopcap::nikon;
using sonyprobe::Json;
using sonyprobe::pauseIfOwnConsole;
using sonyprobe::safe;
using sonyprobe::stamp;
using sonyprobe::Tee;

namespace {

struct Device {
    std::string id, shown, name, manufacturer, problem;
    bool nikon = false;   ///< a Nikon with a Still Image (PTP) interface: the only kind that is ever opened
    bool usb = false;     ///< through PTP over USB (libusb; WinUSB on Windows), not Windows Portable Devices
};

std::vector<Device> devices(std::string& wpdProblem) {
    std::vector<Device> out;
#ifdef _WIN32
    const auto vid = std::format("vid_{:04x}", nikon::kUsbVendor);
    for (const auto& d : ptp::wpd::listDevices(&wpdProblem)) {
        const auto usb = ptp::wpd::usbIdsOf(d.id);
        out.push_back({d.id, usb.empty() ? "(not USB)" : usb, d.name.empty() ? d.description : d.name, d.manufacturer, {}, usb.starts_with(vid), false});
    }
    auto usb = ptp::listUsbCameras(nikon::kUsbVendor);   // Nikon's on WinUSB
#else
    (void)wpdProblem;
    auto usb = ptp::listUsbCameras();   // every still-image device
#endif
    for (const auto& d : usb) {
#ifdef _WIN32
        const std::string where = "winusb";   // (the id itself is the device path, which holds the serial number)
#else
        const std::string where = d.id;
#endif
        out.push_back({d.id, std::format("{} {:04x}:{:04x}{}", where, d.vendor, d.product, d.interfaceClass == 6 ? "" : " (not a camera's interface)"),
                       d.model, d.manufacturer, d.problem, d.vendor == nikon::kUsbVendor && d.interfaceClass == 6, true});
    }
    return out;
}

std::unique_ptr<ptp::Transport> open(const Device& d, Json& report) {
    if (d.usb) return std::make_unique<ptp::UsbTransport>(ptp::openUsbCamera(d.id, nikon::kUsbVendor, true));
#ifdef _WIN32
    auto t = std::make_unique<ptp::wpd::WpdTransport>(ptp::wpd::openDevice(d.id));
    try {
        Json ops = Json::array();
        for (auto op : t->vendorOpcodes()) ops.push(sonyprobe::hex4(op));
        report["wpdVendorOpcodes"] = std::move(ops);
    } catch (const std::exception& e) {
        report["wpdVendorOpcodes"] = std::string("error: ") + e.what();
    }
    return t;
#else
    (void)report;
    throw slopcap::CameraError("no such camera");
#endif
}

int usage() {
    std::cerr << "usage: slopcap-nikonprobe [--no-live] [--live-seconds N] [--no-zoom] [--no-set] [--no-shot] [--device N|TEXT] [--out DIR] "
                 "[--keep-serial] [--list] [--all-usb]\n";
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    nikonprobe::Options o;
    std::string which, outDir = ".";
    bool listOnly = false;
    [[maybe_unused]] bool allUsb = false;   // (Windows only)
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--no-live") o.live = false;
        else if (a == "--live-seconds") o.liveSeconds = std::clamp(std::atof(next().c_str()), 0.5, 7200.0);
        else if (a == "--no-zoom") o.zoom = false;
        else if (a == "--no-set") o.setTest = false;
        else if (a == "--no-shot") o.shot = false;
        else if (a == "--device") which = next();
        else if (a == "--out") outDir = next();
        else if (a == "--keep-serial") o.keepSerial = true;
        else if (a == "--list") listOnly = true;
        else if (a == "--all-usb") allUsb = true;
        else return usage();
    }

    Tee tee;
    std::ostream log(&tee);
    Json report = Json::object();
    report["tool"] = "slopcap-nikonprobe";
    report["version"] = SLOPCAP_GIT;
#ifdef _WIN32
    report["system"] = "Windows";
#elif defined(__APPLE__)
    report["system"] = "macOS";
#else
    report["system"] = "Linux";
#endif
    log << "SlopCap Nikon probe (" << SLOPCAP_GIT << ")" << std::endl;

    std::string wpdProblem;
    const auto all = devices(wpdProblem);
    Json devs = Json::array();
    log << (all.empty() ? "No camera-like USB devices found.\n" : "Devices:\n");
    for (const auto& d : all) {
        Json j = Json::object();
        j["id"] = d.shown;
        j["name"] = d.name;
        j["manufacturer"] = d.manufacturer;
        if (!d.problem.empty()) j["problem"] = d.problem;
        j["nikon"] = d.nikon;
        j["via"] = d.usb ? "USB" : "WPD";
        devs.push(std::move(j));
        log << std::format("  {} {:<22} {} {}{}\n", d.nikon ? "*" : " ", d.shown, d.manufacturer, d.name, d.problem.empty() ? "" : "  (" + d.problem + ")");
    }
    report["devices"] = std::move(devs);
    if (const auto p = ptp::libusbProblem(); !p.empty()) {
        report["libusb"] = p;
        log << "  " << p << "\n";
    }
#ifdef _WIN32
    // what Windows made of each Nikon USB device (and any still-image one), whether or not it found a camera
    const auto rows = sonyprobe::usbDevices(allUsb, nikonprobe::maker());
    const auto edition = sonyprobe::windowsEdition();
    {
        Json w = Json::object();
        w["edition"] = edition;
        if (!wpdProblem.empty()) w["portableDevices"] = wpdProblem;
        Json usb = Json::array();
        for (const auto& r : rows) {
            Json j = Json::object();
            j["ids"] = r.ids;
            j["name"] = r.name;
            j["class"] = r.setupClass;
            j["driver"] = r.service;
            j["usbClass"] = r.usbClass;
            j["problem"] = r.problem;
            j["nikon"] = r.ours;
            usb.push(std::move(j));
        }
        w["usbDevices"] = std::move(usb);
        report["windows"] = std::move(w);
    }
    log << "Windows " << edition << "\n";
    if (!wpdProblem.empty()) log << "  " << wpdProblem << "\n";
    for (const auto& r : rows)
        if (r.ours || allUsb)
            log << std::format("  USB {} {}: driver {}, class {}, {}{}\n", r.ids, r.name, r.service.empty() ? "none" : r.service,
                               r.setupClass.empty() ? "none" : r.setupClass, r.usbClass.empty() ? "USB class unknown" : r.usbClass,
                               r.problem ? std::format(", Device Manager problem {}", r.problem) : "");
#endif
    log.flush();

    std::vector<const Device*> nikons;
    for (const auto& d : all)
        if (d.nikon) nikons.push_back(&d);
    const Device* pick = nullptr;
    for (std::size_t i = 0; i < nikons.size() && !pick; ++i)
        if (which.empty() || which == std::to_string(i) || nikons[i]->name.find(which) != std::string::npos) pick = nikons[i];

    int rc = 0;
    std::vector<sonyprobe::File> files;
    if (!pick) {
        log << "\nNo Nikon camera found.\n";
        Json why = Json::array();
#ifdef _WIN32
        for (const auto& line : sonyprobe::diagnose(rows, wpdProblem, edition, nikonprobe::maker())) {
            log << "  " << line << "\n";
            why.push(line);
        }
#else
        for (const char* line :
             {"Connect the camera by USB and switch it on (an older body: its Setup menu > USB set to MTP/PTP, not Mass Storage).",
              "A Nikon listed with a problem: no permission (run the probe with sudo, or add a udev rule) or in use: the desktop's camera "
              "service (gvfs) often holds a camera, so unmount it in the file manager (or: gio mount -u gphoto2://*); close gphoto2, "
              "darktable and Entangle.",
              "In WSL: attach the camera from Windows first (PowerShell as administrator: usbipd list, then usbipd bind --busid <id> "
              "and usbipd attach --wsl --busid <id>), and run the probe with sudo."}) {
            log << "  " << line << "\n";
            why.push(line);
        }
#endif
        report["noCamera"] = std::move(why);
        rc = 1;
    } else if (!listOnly) {
        log << "\nProbing " << pick->name << " (" << pick->shown << "):\n";
        log.flush();
        Json cam = Json::object();
        try {
            auto t = open(*pick, report);
            cam = nikonprobe::run(*t, o, log, files);
        } catch (const std::exception& e) {
            cam["error"] = e.what();
            log << "  could not open the camera: " << e.what() << "\n";
            rc = 1;
        }
        report["camera"] = std::move(cam);
    }

    if (!listOnly) {   // the report, also when no camera was found: it says what the system made of it
        const std::string base = std::format("nikonprobe-{}-{}", pick ? safe(pick->name) : std::string("no-camera"), stamp());
        std::error_code ec;
        std::filesystem::create_directories(outDir, ec);
        for (const auto& f : files) {
            const auto path = std::filesystem::path(outDir) / (base + "-" + f.suffix);
            std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(f.data.data()), static_cast<std::streamsize>(f.data.size()));
        }
        const auto json = std::filesystem::path(outDir) / (base + ".json");
        const auto txt = std::filesystem::path(outDir) / (base + ".txt");
        log << "\nReport: " << std::filesystem::absolute(json).lexically_normal().string() << "\n        "
            << std::filesystem::absolute(txt).lexically_normal().string() << "\n";
        if (!files.empty()) log << "Pictures beside it (" << base << "-*).\n";
        log << "Please send the two report files back.\n";
        log.flush();
        std::ofstream(json) << report.dump() << "\n";
        std::ofstream(txt) << tee.text;
    }
    log.flush();
    pauseIfOwnConsole();
    return rc;
}
