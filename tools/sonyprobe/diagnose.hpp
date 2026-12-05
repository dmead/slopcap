// Why the probe finds no camera, in words its owner can act on: what Windows made of each of the maker's USB devices
// (its driver, USB class and Device Manager problem, gathered by windevices.cpp), whether Windows Portable Devices
// works at all, and the Windows edition. The rules are here, apart from Windows, so the tests check them everywhere.
// Sony's cameras by default; tools/nikonprobe passes Nikon's Maker.
#pragma once

#include <string>
#include <vector>

namespace sonyprobe {

/// A present USB device as Device Manager has it.
struct UsbRow {
    std::string ids;          ///< "VID_054C&PID_094E" (and "&MI_00" for one interface of a composite device); no serial
    std::string name;         ///< friendly name or description
    std::string setupClass;   ///< "WPD", "Image", "USBDevice", "libusbK USB Devices", ... (empty: none)
    std::string service;      ///< the driver: "WUDFWpdMtp", "WinUSB", "usbscan", "usbccgp", ... (empty: none)
    std::string usbClass;     ///< from its compatible ids: "Class_06&SubClass_01&Prot_01" (still image), "Class_ff", ...
    unsigned problem = 0;     ///< Device Manager's problem code (28: no driver, 10: can't start, ...), 0: none
    bool ours = false;        ///< one of the maker's the probe looks for
};

/// Whose cameras a probe looks for, and what to tell their owner.
struct Maker {
    const char* name;          ///< "Sony"
    unsigned usbVendor;        ///< 0x054C
    const char* closeFirst;    ///< what may have taken the camera over: "Close Imaging Edge and ..."
    const char* noDevice;      ///< what to check when Windows sees none of its USB devices: "the camera is on and ..."
    const char* massStorage;   ///< what to do with one that shows up as a disk (nullptr: no advice of its own)
};
const Maker& sonyMaker();

/// What this device's driver means for the probe: one line, an instruction where one helps.
std::string advice(const UsbRow& r, const Maker& maker = sonyMaker());
/// Everything to say when none of the maker's cameras was found: Portable Devices' trouble (`wpdProblem`), each of its
/// devices, the edition (an N edition lacks Portable Devices without the Media Feature Pack).
std::vector<std::string> diagnose(const std::vector<UsbRow>& rows, const std::string& wpdProblem, const std::string& edition,
                                  const Maker& maker = sonyMaker());

/// Windows only (windevices.cpp): the present USB devices that are the maker's or of the still-image class (`all`:
/// every one), and the edition ("Professional, Windows 10 Pro, build 19045"; EditionID first: "ProfessionalN" is an N
/// edition).
std::vector<UsbRow> usbDevices(bool all = false, const Maker& maker = sonyMaker());
std::string windowsEdition();

}  // namespace sonyprobe
