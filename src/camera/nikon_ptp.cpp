#include "camera/nikon_ptp.hpp"

#include "camera/jpeg_luma.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <thread>

namespace slopcap::nikon {

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

double msSince(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

std::string hex(int64_t v) { return std::format("0x{:X}", v); }

/// Every operation a Session may send. Nothing that changes the card is among them: no DeleteObject, FormatStore,
/// SendObject, MoveObject, CopyObject or SetObjectProtection, and no plain InitiateCapture, which stores on the card.
constexpr uint16_t kAllowed[] = {ptp::kGetDeviceInfo,     ptp::kGetObjectInfo,      ptp::kGetObject,   ptp::kGetDevicePropDesc,
                                 ptp::kGetDevicePropValue, ptp::kSetDevicePropValue, kInitiateCaptureRecInSdram, kChangeCameraMode,
                                 kDelImageSdram,          kGetEvent,                kDeviceReady,      kGetVendorPropCodes,
                                 kAfCaptureSdram,         kStartLiveView,           kEndLiveView,      kGetLiveViewImg,
                                 kInitiateCaptureRecInMedia};
/// Every property a Session may set: the exposure, the live view's zoom, and where pictures go.
constexpr uint16_t kSettable[] = {kShutterSpeed, kExposureTime, kExposureIndex, kFNumber, kExposureBias, kLiveViewZoom, kRecordingMedia};

bool busy(uint16_t response) { return response == ptp::kDeviceBusy || response == kBulbReleaseBusy; }

/// A handle of a picture in the camera's memory: 0xFFFF0001, and (a burst's pictures have handles of their own, by
/// libgphoto2's notes on a D700) the others in that range.
bool inMemory(uint32_t handle) { return handle >> 16 == kSdramObject >> 16; }

std::string couldNotFocus(const std::string& model) {
    return std::format("{} couldn't focus: set its focus mode to manual (the switch on the lens, or the camera's menu)", model);
}

bool isNikon(const ptp::DeviceInfo& d) {
    if (d.vendorExtensionId == kVendorExtension) return true;
    std::string m = d.manufacturer;
    std::ranges::transform(m, m.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return m.find("nikon") != std::string::npos;   // (speaking MTP it gives Microsoft's extension id)
}

struct Name {
    uint16_t code;
    const char* name;
};

const char* find(std::span<const Name> names, uint16_t code) {
    const auto it = std::ranges::find(names, code, &Name::code);
    return it == names.end() ? nullptr : it->name;
}

constexpr Name kResponses[] = {
    {kHardwareError, "hardware error"},
    {kOutOfFocus, "out of focus"},
    {kChangeCameraModeFailed, "change of camera mode failed"},
    {kInvalidStatus, "invalid status"},
    {kSetPropertyNotSupported, "this property can't be set"},
    {0xA006, "white balance reset error"},
    {0xA007, "dust reference error"},
    {kShutterSpeedBulb, "shutter speed is bulb"},
    {kMirrorUpSequence, "mirror-up sequence under way"},
    {0xA00A, "the f-number can't be set in this mode"},
    {kNotLiveView, "not in live view"},
    {0xA00C, "focus drive at its end"},
    {0xA00E, "focus drive step too small"},
    {0xA021, "card error"},
    {0xA022, "card not formatted"},
    {kBulbReleaseBusy, "busy with a bulb exposure"},
    {kSilentReleaseBusy, "busy with a silent release"},
    {0xA202, "busy with a movie frame"},
    {0xA204, "shutter speed is time"},
    {kWaiting2ndRelease, "waiting for the second release"},
    {0xA208, "mirror-up capture already started"},
};

constexpr Name kOperations[] = {
    {ptp::kGetDeviceInfo, "GetDeviceInfo"},
    {ptp::kOpenSession, "OpenSession"},
    {ptp::kCloseSession, "CloseSession"},
    {0x1004, "GetStorageIDs"},
    {0x1005, "GetStorageInfo"},
    {0x1006, "GetNumObjects"},
    {0x1007, "GetObjectHandles"},
    {ptp::kGetObjectInfo, "GetObjectInfo"},
    {ptp::kGetObject, "GetObject"},
    {0x100A, "GetThumb"},
    {ptp::kDeleteObject, "DeleteObject"},
    {ptp::kSendObjectInfo, "SendObjectInfo"},
    {ptp::kSendObject, "SendObject"},
    {ptp::kInitiateCapture, "InitiateCapture"},
    {ptp::kFormatStore, "FormatStore"},
    {0x1010, "ResetDevice"},
    {0x1011, "SelfTest"},
    {ptp::kSetObjectProtection, "SetObjectProtection"},
    {0x1013, "PowerDown"},
    {ptp::kGetDevicePropDesc, "GetDevicePropDesc"},
    {ptp::kGetDevicePropValue, "GetDevicePropValue"},
    {ptp::kSetDevicePropValue, "SetDevicePropValue"},
    {0x1017, "ResetDevicePropValue"},
    {0x1018, "TerminateOpenCapture"},
    {ptp::kMoveObject, "MoveObject"},
    {ptp::kCopyObject, "CopyObject"},
    {ptp::kGetPartialObject, "GetPartialObject"},
    {ptp::kInitiateOpenCapture, "InitiateOpenCapture"},
    {0x9006, "GetProfileAllData"},
    {0x9007, "SendProfileData"},
    {0x9008, "DeleteProfile"},
    {0x9009, "SetProfileData"},
    {0x9010, "AdvancedTransfer"},
    {0x9011, "GetFileInfoInBlock"},
    {kInitiateCaptureRecInSdram, "InitiateCaptureRecInSdram"},
    {0x90C1, "AfDrive"},
    {kChangeCameraMode, "ChangeCameraMode"},
    {kDelImageSdram, "DelImageSDRAM"},
    {0x90C4, "GetLargeThumb"},
    {0x90C5, "CurveDownload"},
    {0x90C6, "CurveUpload"},
    {kGetEvent, "GetEvent"},
    {kDeviceReady, "DeviceReady"},
    {0x90C9, "SetPreWBData"},
    {kGetVendorPropCodes, "GetVendorPropCodes"},
    {kAfCaptureSdram, "AfCaptureSDRAM"},
    {0x90CC, "GetPictCtrlData"},
    {0x90CD, "SetPictCtrlData"},
    {0x90CE, "DelCstPicCtrl"},
    {0x90CF, "GetPicCtrlCapability"},
    {0x90E0, "GetDevicePTPIPInfo"},
    {0x9200, "GetPreviewImg"},
    {kStartLiveView, "StartLiveView"},
    {kEndLiveView, "EndLiveView"},
    {kGetLiveViewImg, "GetLiveViewImg"},
    {0x9204, "MfDrive"},
    {0x9205, "ChangeAfArea"},
    {0x9206, "AfDriveCancel"},
    {kInitiateCaptureRecInMedia, "InitiateCaptureRecInMedia"},
    {0x9209, "GetVendorStorageIDs"},
    {0x920A, "StartMovieRecInCard"},
    {0x920B, "EndMovieRec"},
    {0x920C, "TerminateCapture"},
    {0x941C, "GetEventEx"},
};

constexpr Name kEvents[] = {
    {0x4001, "CancelTransaction"},
    {ptp::kEventObjectAdded, "ObjectAdded"},
    {0x4003, "ObjectRemoved"},
    {0x4004, "StoreAdded"},
    {0x4005, "StoreRemoved"},
    {ptp::kEventDevicePropChanged, "DevicePropChanged"},
    {0x4007, "ObjectInfoChanged"},
    {0x4008, "DeviceInfoChanged"},
    {0x4009, "RequestObjectTransfer"},
    {ptp::kEventStoreFull, "StoreFull"},
    {0x400B, "DeviceReset"},
    {0x400C, "StorageInfoChanged"},
    {ptp::kEventCaptureComplete, "CaptureComplete"},
    {0x400E, "UnreportedStatus"},
    {kObjectAddedInSdram, "ObjectAddedInSDRAM"},
    {kCaptureCompleteRecInSdram, "CaptureCompleteRecInSdram"},
    {0xC103, "AdvancedTransfer"},
    {0xC104, "PreviewImageAdded"},
    {0xC105, "MovieRecordInterrupted"},
    {0xC106, "1stCaptureComplete"},
    {0xC107, "MirrorUpCancelComplete"},
    {0xC108, "MovieRecordComplete"},
    {0xC10A, "MovieRecordStarted"},
    {0xC10B, "PictureControlAdjustChanged"},
    {0xC10C, "LiveViewStateChanged"},
};

constexpr Name kProps[] = {
    {kBatteryLevel, "Battery level"},
    {0x5002, "Functional mode"},
    {kImageSize, "Image size"},
    {kCompression, "Image quality"},
    {0x5005, "White balance"},
    {0x5006, "RGB gain"},
    {kFNumber, "F-number"},
    {0x5008, "Focal length"},
    {0x5009, "Focus distance"},
    {kFocusMode, "Focus mode"},
    {0x500B, "Metering mode"},
    {0x500C, "Flash mode"},
    {kExposureTime, "Exposure time"},
    {kExposureProgram, "Exposure mode"},
    {kExposureIndex, "ISO"},
    {kExposureBias, "Exposure compensation"},
    {0x5011, "Date and time"},
    {0x5012, "Capture delay"},
    {0x5013, "Release mode"},
    {0x5014, "Contrast"},
    {0x5015, "Sharpness"},
    {0x5016, "Digital zoom"},
    {0x5017, "Effect mode"},
    {0x5018, "Burst number"},
    {0x5019, "Burst interval"},
    {0x501A, "Timelapse number"},
    {0x501B, "Timelapse interval"},
    {0x501C, "Focus metering mode"},
    {0x501D, "Upload URL"},
    {0x501E, "Artist"},
    {0x501F, "Copyright"},
    {kIsoAuto, "ISO auto"},
    {0xD05D, "Live view AF area"},
    {0xD061, "Live view AF mode"},
    {0xD06A, "Exposure delay mode"},
    {0xD06B, "Long exposure noise reduction"},
    {0xD070, "High ISO noise reduction"},
    {0xD08A, "Release without a card"},
    {0xD0E0, "Lens id"},
    {0xD0E1, "Lens sort"},
    {0xD0E2, "Lens type"},
    {0xD0E3, "Shortest focal length"},
    {0xD0E4, "Longest focal length"},
    {0xD0E5, "Widest aperture at the shortest focal length"},
    {0xD0E6, "Widest aperture at the longest focal length"},
    {kShutterSpeed, "Shutter speed"},
    {kAcPower, "Mains power"},
    {0xD102, "Warning status"},
    {0xD104, "AF lock"},
    {0xD105, "AE lock"},
    {kRecordingMedia, "Pictures go to"},
    {0xD10E, "Camera orientation"},
    {0xD161, "Autofocus mode"},
    {0xD16A, "ISO auto (2)"},
    {0xD183, "ISO auto upper limit"},
    {0xD1A0, "Live view mode"},
    {0xD1A1, "Live view drive mode"},
    {kLiveViewStatus, "Live view"},
    {kLiveViewZoom, "Live view zoom"},
    {kLiveViewProhibit, "Live view prohibited by"},
    {kLiveViewExposurePreview, "Live view exposure preview"},
    {0xD1F0, "Application mode"},
};

struct Bit {
    int bit;
    const char* what;
};

/// kLiveViewProhibit's bits, as libgphoto2's driver names them (Nikon's own list isn't public).
constexpr Bit kProhibit[] = {
    {2, "sequence error"},
    {4, "the shutter button is fully pressed"},
    {5, "the lens isn't on its smallest aperture"},
    {8, "the battery is exhausted"},
    {9, "TTL error"},
    {12, "a picture in the camera's memory hasn't been fetched"},
    {14, "pictures are set to go to the card, and there is no card (or it is protected)"},
    {15, "the camera is still working on a picture"},
    {17, "the camera is too warm"},
    {18, "the card is protected"},
    {19, "card error"},
    {20, "the card isn't formatted"},
    {21, "bulb warning"},
    {22, "mirror-up under way"},
    {24, "the lens is retracting"},
    {31, "the exposure mode is not P, S, A or M"},
};

}  // namespace

std::string responseText(uint16_t code) {
    const char* n = find(kResponses, code);
    return n ? std::format("0x{:04X} {}", code, n) : ptp::responseText(code);
}

const char* operationName(uint16_t code) { return find(kOperations, code); }
const char* eventName(uint16_t code) { return find(kEvents, code); }
const char* propName(uint16_t code) { return find(kProps, code); }

std::string prohibitText(uint32_t bits) {
    std::string out;
    for (int b = 0; b < 32; ++b) {
        if (!(bits >> b & 1)) continue;
        const auto it = std::ranges::find(kProhibit, b, &Bit::bit);
        out += (out.empty() ? "" : "; ") + (it == std::end(kProhibit) ? std::format("reason {} (not known here)", b) : std::string(it->what));
    }
    return out;
}

std::optional<double> shutterSeconds(uint16_t prop, int64_t v) {
    const auto u = static_cast<uint32_t>(v);
    if (u >= 0xFFFFFFF0u || u == 0) return std::nullopt;   // bulb (..FF), the flash sync speed (..FE), time (..FD)
    if (prop == kShutterSpeed) {
        const double num = u >> 16, den = u & 0xFFFF;
        if (num == 0 || den == 0) return std::nullopt;
        return num / den;
    }
    return u / 10000.0;
}

int64_t shutterValue(uint16_t prop, int numerator, int denominator) {
    if (prop == kShutterSpeed) return static_cast<int64_t>(numerator) << 16 | denominator;
    return std::max<int64_t>(1, std::llround(10000.0 * numerator / denominator));
}

std::string formatValue(uint16_t code, int64_t v) {
    switch (code) {
        case kShutterSpeed:
        case kExposureTime: {
            const auto u = static_cast<uint32_t>(v);
            if (u == 0xFFFFFFFFu) return "bulb";
            if (u == 0xFFFFFFFEu && code == kShutterSpeed) return "flash sync speed";
            if (u == 0xFFFFFFFDu) return "time";
            const auto s = shutterSeconds(code, v);
            if (!s) return hex(v);
            if (code == kExposureTime) return std::format("{:g} s", *s);
            const uint32_t num = u >> 16, den = u & 0xFFFF;
            if (den == 1) return std::format("{}\"", num);
            if (num == 1) return std::format("1/{}", den);
            return num < den ? std::format("1/{:g}", static_cast<double>(den) / num) : std::format("{:g}\"", *s);
        }
        case kExposureIndex: return std::format("ISO {}", v);
        case kFNumber: return v ? std::format("f/{:g}", static_cast<double>(v) / 100) : "none (no lens that reports one)";
        case kExposureBias: return std::format("{:+.1f} EV", static_cast<double>(v) / 1000);
        case kBatteryLevel: return std::format("{} %", v);
        case kExposureProgram:
            switch (v) {
                case 1: return "M";
                case 2: return "P";
                case 3: return "A";
                case 4: return "S";
                case 0x8010: return "Auto";
                case 0x8011: return "Portrait";
                case 0x8012: return "Landscape";
                case 0x8013: return "Close up";
                case 0x8014: return "Sports";
                case 0x8015: return "Night portrait";
                // (the sources differ on the next three from body to body: flash off, child, scene, night landscape)
                case 0x8016: return "Scene or auto (0x8016)";
                case 0x8017: return "Scene (0x8017)";
                case 0x8018: return "Scene (0x8018)";
                case 0x8019: return "Effects";
                case 0x8050: return "U1";
                case 0x8051: return "U2";
                default: return hex(v);
            }
        case kCompression:   // (as on the D90 to D7000 generation; the D40 and the D850 number them otherwise)
            switch (v) {
                case 0: return "JPEG basic";
                case 1: return "JPEG normal";
                case 2: return "JPEG fine";
                case 4: return "NEF (raw)";
                case 5: return "NEF + JPEG basic";
                case 6: return "NEF + JPEG normal";
                case 7: return "NEF + JPEG fine";
                default: return hex(v);
            }
        case kFocusMode:
            switch (v) {
                case 1: return "manual";
                case 2: return "automatic";
                case 0x8010: return "AF-S";
                case 0x8011: return "AF-C";
                case 0x8012: return "AF-A";
                case 0x8013: return "MF or AF-F (0x8013)";   // (the sources differ)
                default: return hex(v);
            }
        case kRecordingMedia: return v == kMediaCard ? "card" : v == kMediaMemory ? "camera's memory" : hex(v);
        case kLiveViewStatus:
        case kAcPower:
        case kIsoAuto: return v == 0 ? "off" : v == 1 ? "on" : hex(v);
        case kLiveViewZoom: return v == 0 ? "whole frame" : std::format("level {}", v);
        case kLiveViewProhibit: return v == 0 ? "nothing" : std::format("{} ({})", hex(v), prohibitText(static_cast<uint32_t>(v)));
        default: return v > 9 || v < 0 ? std::format("{} ({})", v, hex(v)) : std::to_string(v);
    }
}

std::optional<std::pair<int, int>> parseImageSize(std::string_view text) {
    const auto x = text.find_first_of("xX");
    if (x == std::string_view::npos || x == 0 || x + 1 >= text.size()) return std::nullopt;
    int w = 0, h = 0;
    for (char c : text.substr(0, x)) {
        if (c < '0' || c > '9' || w > 100000) return std::nullopt;
        w = w * 10 + (c - '0');
    }
    for (char c : text.substr(x + 1)) {
        if (c < '0' || c > '9' || h > 100000) return std::nullopt;
        h = h * 10 + (c - '0');
    }
    if (w <= 0 || h <= 0) return std::nullopt;
    return std::pair{w, h};
}

double sensorWidthMm(std::string_view model) {
    for (std::string_view fx : {"D3", "D3S", "D3X", "D4", "D4S", "D5", "D6", "D600", "D610", "D700", "D750", "D780", "D800", "D800E", "D810",
                                "D810A", "D850", "Df"})
        if (model == fx) return 35.9;
    if (model.size() >= 2 && model[0] == 'D' && std::ranges::all_of(model.substr(1), [](char c) { return c >= '0' && c <= '9'; })) return 23.6;
    return 0;
}

std::vector<ptp::Event> parseEvents(std::span<const uint8_t> data) {
    std::vector<ptp::Event> out;
    if (data.size() < 2) return out;
    ptp::Reader r(data);
    const uint16_t n = r.u16();
    for (uint16_t i = 0; i < n && r.left() >= 6; ++i) {   // (no more than the data holds, whatever the count says)
        ptp::Event e;
        e.code = r.u16();
        e.params.push_back(r.u32());
        out.push_back(std::move(e));
    }
    return out;
}

std::vector<uint8_t> packEvents(const std::vector<ptp::Event>& events) {
    ptp::Writer w;
    w.u16(static_cast<uint16_t>(events.size()));
    for (const auto& e : events) w.u16(e.code).u32(e.params.empty() ? 0 : e.params[0]);
    return w.take();
}

std::pair<std::size_t, std::size_t> locateJpeg(std::span<const uint8_t> blob) {
    std::size_t from = 0;
    for (int tries = 0; tries < 16 && from < blob.size(); ++tries) {
        const auto j = jpeg::findIn(blob.subspan(from));
        if (j.empty()) break;
        const auto at = static_cast<std::size_t>(j.data() - blob.data());
        try {
            jpeg::size(j);
            return {at, j.size()};
        } catch (const CameraError&) {
            from = at + 2;   // (a marker by chance, in the header: look further on)
        }
    }
    return {0, 0};
}

bool ShotObject::isJpeg() const {
    return info.format == ptp::kFormatJpeg || (data.size() > 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF);
}

const ShotObject* Shot::jpeg() const {
    for (const auto& o : objects)
        if (o.isJpeg()) return &o;
    return nullptr;
}

// ---------------------------------------------------------------- Session

Session::Session(ptp::Transport& t, int pollMs) : t_(t), pollMs_(pollMs) {}

Session::~Session() {
    try {
        restore();
    } catch (const std::exception&) {   // (unplugged: nothing to put back)
    }
}

ptp::Response Session::transact(uint16_t op, std::span<const uint32_t> params, ptp::Data phase, std::span<const uint8_t> out,
                                std::vector<uint8_t>* in) {
    if (std::ranges::find(kAllowed, op) == std::end(kAllowed))
        throw ptp::Error(std::format("operation 0x{:04X} is not one SlopCap sends to a Nikon", op));
    // the two that take or drop a picture, only ever in the camera's memory
    if (op == kInitiateCaptureRecInMedia && (params.size() != 2 || params[1] != kToMemory))
        throw ptp::Error("a picture is only ever taken into the camera's memory");
    if (op == kDelImageSdram && (params.size() != 1 || params[0] == 0))
        throw ptp::Error("only one named picture is ever dropped from the camera's memory");
    return t_.transact(op, params, phase, out, in);
}

ptp::Response Session::transact(uint16_t op, std::initializer_list<uint32_t> params, ptp::Data phase, std::span<const uint8_t> out,
                                std::vector<uint8_t>* in) {
    return transact(op, std::span(params.begin(), params.size()), phase, out, in);
}

std::vector<uint8_t> Session::receive(uint16_t op, std::initializer_list<uint32_t> params, std::string_view what) {
    std::vector<uint8_t> in;
    const auto r = transact(op, params, ptp::Data::In, {}, &in);
    if (!r.ok()) throw CameraError(std::format("{}: camera answered {}", what, responseText(r.code)));
    return in;
}

void Session::note(std::string what) { notes_.push_back(std::move(what)); }

const ptp::DeviceInfo& Session::connect() {
    t0_ = Clock::now();
    dev_ = ptp::parseDeviceInfo(receive(ptp::kGetDeviceInfo, {}, "camera information"));
    if (!isNikon(dev_)) {
        const std::string who = dev_.manufacturer.empty() ? dev_.model : dev_.manufacturer + " " + dev_.model;
        dev_ = {};   // (nothing more is asked of it)
        throw CameraError(std::format("{} is not a Nikon camera", who.empty() ? "this device" : who));
    }
    props_ = dev_.properties;
    vendorProps_.clear();
    if (has(kGetVendorPropCodes)) {   // the body's own properties (0xD...) are listed here, not in DeviceInfo
        std::vector<uint8_t> d;
        if (transact(kGetVendorPropCodes, {}, ptp::Data::In, {}, &d).ok()) {
            try {
                for (uint16_t c : ptp::Reader(d).u16array())
                    if (std::ranges::find(props_, c) == props_.end()) {
                        props_.push_back(c);
                        vendorProps_.push_back(c);
                    }
            } catch (const ptp::Error&) {   // a list that doesn't parse: DeviceInfo's stands
            }
        }
    }
    return dev_;
}

bool Session::hasProp(uint16_t code) const { return std::ranges::find(props_, code) != props_.end(); }

uint16_t Session::deviceReady() {
    if (!has(kDeviceReady)) return ptp::kOk;
    const uint16_t r = transact(kDeviceReady, {}).code;
    return r == kSilentReleaseBusy ? ptp::kOk : r;   // (nothing to wait for, as libgphoto2 reads it)
}

uint16_t Session::waitReady(std::chrono::milliseconds max, const std::function<bool()>& stop) {
    const auto t0 = Clock::now();
    for (;;) {
        const uint16_t r = deviceReady();
        if (!busy(r) || (stop && stop()) || Clock::now() - t0 > max) return r;
        std::this_thread::sleep_for(std::chrono::milliseconds(pollMs_));
    }
}

std::optional<ptp::PropDesc> Session::describe(uint16_t code, uint16_t* response, std::vector<uint8_t>* raw) {
    std::vector<uint8_t> d;
    const auto r = transact(ptp::kGetDevicePropDesc, {code}, ptp::Data::In, {}, &d);
    if (response) *response = r.code;
    if (!r.ok()) return std::nullopt;
    auto p = ptp::parsePropDesc(d);
    if (raw) *raw = std::move(d);
    return p;
}

std::optional<int64_t> Session::value(uint16_t code, uint16_t type, uint16_t* response) {
    std::vector<uint8_t> d;
    const auto r = transact(ptp::kGetDevicePropValue, {code}, ptp::Data::In, {}, &d);
    if (response) *response = r.code;
    if (!r.ok() || ptp::typeSize(type) == 0 || d.size() < ptp::typeSize(type)) return std::nullopt;
    return ptp::Reader(d).value(type);
}

uint16_t Session::set(uint16_t code, uint16_t type, int64_t v) {
    if (std::ranges::find(kSettable, code) == std::end(kSettable))
        throw ptp::Error(std::format("property 0x{:04X} is not one SlopCap sets on a Nikon", code));
    if (ptp::typeSize(type) == 0) throw ptp::Error(std::format("property 0x{:04X}: not a number (data type 0x{:04X})", code, type));
    ptp::Writer w;
    w.value(type, v);
    const auto t0 = Clock::now();
    for (;;) {
        const uint16_t r = transact(ptp::kSetDevicePropValue, {code}, ptp::Data::Out, w.data()).code;
        if (!busy(r) || Clock::now() - t0 > 1s) return r;
        std::this_thread::sleep_for(std::chrono::milliseconds(pollMs_));
    }
}

std::vector<ptp::Event> Session::events() {
    if (!has(kGetEvent)) return {};
    std::vector<uint8_t> d;
    if (!transact(kGetEvent, {}, ptp::Data::In, {}, &d).ok()) return {};
    auto out = parseEvents(d);
    for (auto& e : out) e.atMs = msSince(t0_);
    return out;
}

// ---------------------------------------------------------------- live view

std::optional<uint32_t> Session::prohibit() {
    if (!hasProp(kLiveViewProhibit)) return std::nullopt;
    const auto v = value(kLiveViewProhibit, ptp::kUint32);
    return v ? std::optional(static_cast<uint32_t>(*v)) : std::nullopt;
}

bool Session::liveViewOn() {
    if (!hasProp(kLiveViewStatus)) return false;
    return value(kLiveViewStatus, ptp::kUint8).value_or(0) != 0;
}

void Session::startLiveView(const std::function<bool()>& stop) {
    if (!canLiveView()) throw CameraError(std::format("{} doesn't offer live view over USB", dev_.model));
    // Pictures sent to the camera's memory instead of the card: libgphoto2 does this before every live view; here
    // only when the camera gives a reason to, so that with a card in, the shutter button goes on storing on it.
    auto toMemory = [&] {
        if (mediaWas_ || !hasProp(kRecordingMedia)) return false;
        std::optional<ptp::PropDesc> d;
        try {
            d = describe(kRecordingMedia);
        } catch (const ptp::LinkError&) {
            throw;
        } catch (const ptp::Error&) {   // (described in a way that can't be read: left alone)
        }
        if (!d || ptp::typeSize(d->type) == 0 || d->current == kMediaMemory || set(kRecordingMedia, d->type, kMediaMemory) != ptp::kOk)
            return false;
        mediaWas_ = d->current;
        mediaType_ = d->type;
        note("pictures were set to go to the camera's memory, not the card, while connected: live view wouldn't start otherwise");
        return true;
    };
    // PC control mode (the camera's own controls locked): libgphoto2 enters it before live view, digiCamControl doesn't.
    auto controlMode = [&] {
        if (controlMode_ || !has(kChangeCameraMode) || !transact(kChangeCameraMode, {1}).ok()) return false;
        controlMode_ = true;
        note("the camera was put in PC control mode while connected (its own controls locked): live view wouldn't start otherwise");
        return true;
    };
    waitReady(2s, stop);
    if (!liveStarted_ && liveViewOn()) {   // left on by whoever had the camera before: taken over as it is
        liveStarted_ = true;
        note("live view was already on");
        return;
    }
    auto blocked = prohibit();
    if (blocked && (*blocked & kProhibitNoCard) && toMemory()) blocked = prohibit();
    if (blocked && (*blocked & ~kProhibitLensRetracting))
        throw CameraError(std::format("{} can't start live view: {}", dev_.model, prohibitText(*blocked)));
    auto start = [&] {
        const uint16_t r = transact(kStartLiveView, {}).code;
        return busy(r) ? ptp::kOk : r;   // (busy: on its way; the wait below sees it through)
    };
    uint16_t r = start();
    if (r != ptp::kOk && toMemory()) r = start();
    if (r != ptp::kOk && controlMode()) r = start();
    if (r != ptp::kOk) {
        const auto why = prohibit();
        throw CameraError(std::format("{} didn't start live view: camera answered {}{}", dev_.model, responseText(r),
                                      why && *why ? " (" + prohibitText(*why) + ")" : ""));
    }
    liveStarted_ = true;
    waitReady(5s, stop);   // the mirror goes up, the sensor starts (what it answers then, the first frame tells)
}

uint16_t Session::endLiveView() {
    liveStarted_ = false;
    if (!has(kEndLiveView)) return ptp::kOk;
    waitReady(1s);
    const uint16_t r = transact(kEndLiveView, {}).code;
    waitReady(2s);
    return r;
}

LiveFrame Session::liveView() {
    LiveFrame f;
    const auto r = transact(kGetLiveViewImg, {}, ptp::Data::In, {}, &f.blob);
    f.response = r.code;
    if (r.code == kNotLiveView) {
        f.status = LiveFrame::Status::Ended;
        return f;
    }
    // (a Nikon 1 is said to answer "invalid status" for a frame that isn't ready; should a body mean by it that live
    // view is over, the caller sees that from kLiveViewStatus when no frame comes for a while)
    if (busy(r.code) || r.code == kInvalidStatus) return f;
    if (!r.ok()) throw CameraError(std::format("live view frame: camera answered {}", responseText(r.code)));
    const auto [at, n] = locateJpeg(f.blob);
    if (n == 0) return f;   // a header alone: no picture yet
    f.jpegOffset = at;
    f.jpegSize = n;
    f.status = LiveFrame::Status::Ok;
    return f;
}

void Session::restore() {
    auto quietly = [](auto&& fn) {
        try {
            fn();
        } catch (const std::exception&) {   // (unplugged, or the camera refuses: the other things are still put back)
        }
    };
    if (liveStarted_) quietly([&] { endLiveView(); });
    if (owed_) {   // a picture abandoned on its way: not left in the camera's memory (a long exposure isn't waited out)
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(*owed_ - Clock::now());
        owed_.reset();
        quietly([&] {
            if (!busy(waitReady(std::clamp(left, 0ms, 5000ms)))) dropHeld();
        });
    }
    if (mediaWas_) {
        const int64_t was = *mediaWas_;
        mediaWas_.reset();
        quietly([&] { set(kRecordingMedia, mediaType_, was); });
    }
    if (controlMode_) {
        controlMode_ = false;
        quietly([&] { transact(kChangeCameraMode, {0}); });
    }
}

// ---------------------------------------------------------------- pictures

bool Session::holdsPicture() {
    std::vector<uint8_t> d;
    return transact(ptp::kGetObjectInfo, {kSdramObject}, ptp::Data::In, {}, &d).ok();
}

int Session::dropHeld() {
    int n = 0;
    for (; n < 4 && holdsPicture(); ++n) {
        // dropped by name where the body can; else by fetching it, which empties the camera's memory too
        if (has(kDelImageSdram) && transact(kDelImageSdram, {kSdramObject}).ok()) continue;
        std::vector<uint8_t> d;
        if (!transact(ptp::kGetObject, {kSdramObject}, ptp::Data::In, {}, &d).ok()) break;
    }
    return n;
}

void Session::fetchInto(Shot& s, uint32_t handle) {
    ShotObject o;
    o.handle = handle;
    o.readyMs = msSince(s.triggered);
    const auto t0 = Clock::now();
    o.info = ptp::parseObjectInfo(receive(ptp::kGetObjectInfo, {handle}, "picture information"));
    o.data = receive(ptp::kGetObject, {handle}, "picture download");
    o.downloadMs = msSince(t0);
    // Its copy in the camera's memory: most bodies let go of it with the download (a D90 does, by libgphoto2's
    // notes). One that still holds it would refuse the next picture, so it is told to drop it; but only that very
    // file, by its name and size: whatever else is at the handle by then (the JPEG after the raw file) is the next
    // one to fetch.
    if (has(kDelImageSdram)) {
        std::vector<uint8_t> d;
        if (transact(ptp::kGetObjectInfo, {handle}, ptp::Data::In, {}, &d).ok()) {
            try {
                const auto there = ptp::parseObjectInfo(d);
                o.stillHeld =
                    there.filename == o.info.filename && there.compressedSize == o.info.compressedSize && there.format == o.info.format;
            } catch (const ptp::Error&) {   // (not to be read: left alone)
            }
        }
        if (o.stillHeld) o.freed = transact(kDelImageSdram, {handle}).code;
    }
    s.objects.push_back(std::move(o));
}

uint16_t Session::trigger() {
    struct Way {
        uint16_t op;
        uint32_t params[2];
        std::size_t count;
    };
    // The newer operation names where the picture goes; the older two can only mean the camera's memory.
    // AfCaptureSDRAM focuses first, so it comes last: on a telescope there is nothing to focus with.
    const Way ways[] = {{kInitiateCaptureRecInMedia, {kNoAutofocus, kToMemory}, 2},
                        {kInitiateCaptureRecInSdram, {kNoAutofocus, 0}, 1},
                        {kAfCaptureSdram, {0, 0}, 0}};
    auto usable = [&](const Way& w) { return has(w.op) && std::ranges::find(refused_, w.op) == refused_.end(); };
    uint16_t last = 0;
    for (int pass = 0; pass < 2; ++pass)   // the one that worked last time first
        for (const auto& w : ways) {
            if (!usable(w) || (pass == 0) != (w.op == captureOp_)) continue;
            const auto t0 = Clock::now();
            uint16_t r;
            for (;;) {   // "invalid status" and 0xA207 too are passing states, by libgphoto2's notes
                r = transact(w.op, std::span(w.params, w.count)).code;
                if ((!busy(r) && r != kInvalidStatus && r != kWaiting2ndRelease) || Clock::now() - t0 > 3s) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(pollMs_));
            }
            if (r == ptp::kOk) return captureOp_ = w.op;
            last = r;
            if (r == kOutOfFocus) throw CameraError(couldNotFocus(dev_.model));
            // (a D3X is said to take InitiateCaptureRecInMedia with one parameter only: where that picture would
            // go isn't known, so it isn't tried)
            if (r == ptp::kParameterNotSupported || r == ptp::kOperationNotSupported) {
                refused_.push_back(w.op);
                continue;
            }
            throw CameraError(std::format("take a picture: camera answered {}", responseText(r)));
        }
    throw CardOnly(std::format("{} refused to take a picture into its own memory{}, and SlopCap doesn't write to a camera's card: use its "
                               "live view (nikon) instead",
                               dev_.model, last ? std::format(" (camera answered {})", responseText(last)) : ""));
}

std::optional<Shot> Session::shoot(std::chrono::milliseconds timeout, const std::function<bool()>& stop) {
    if (wroteToCard_)
        throw CardOnly(std::format("{} stores its pictures on its card even when told to use its memory, and SlopCap won't fill a "
                                   "camera's card: use its live view (nikon) instead",
                                   dev_.model));
    if (!canCaptureToMemory())
        throw CardOnly(std::format("{} lists no way to take a picture into its own memory over USB, only onto its card, and SlopCap "
                                   "doesn't write to a camera's card: use its live view (nikon) instead",
                                   dev_.model));
    // A picture still to come from a shot abandoned before (a stream stopped while the camera worked on it), or one
    // still in the camera's memory (its download failed), would be taken for this one: let the camera finish, and
    // drop what it holds.
    if (owed_) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(*owed_ - Clock::now());
        if (left.count() > 0 && busy(waitReady(left, stop)) && stop && stop()) return std::nullopt;
        owed_.reset();
        std::this_thread::sleep_for(std::chrono::milliseconds(pollMs_));
    }
    dropHeld();
    events();   // (old news)
    Shot s;
    const auto t0 = Clock::now();
    s.op = trigger();
    s.triggered = Clock::now();
    s.triggerMs = msSince(t0);
    owed_ = s.triggered + timeout;   // until we hold it
    const bool polled = has(kGetEvent);
    bool ready = false, complete = false;
    auto readyAt = s.triggered, lastNews = s.triggered, lastLook = s.triggered;
    for (;;) {
        if (stop && stop()) return std::nullopt;
        if (Clock::now() - s.triggered > timeout)
            throw CameraError(std::format("no picture from the camera within {:.0f} s", std::chrono::duration<double>(timeout).count()));
        if (!ready) {
            const uint16_t r = deviceReady();
            if (r == ptp::kOk) {
                ready = true;
                s.busyMs = msSince(s.triggered);
                readyAt = lastNews = Clock::now();
            } else if (r == kOutOfFocus) {
                owed_.reset();
                throw CameraError(couldNotFocus(dev_.model));
            } else if (!busy(r)) {
                owed_.reset();
                throw CameraError(std::format("the picture failed: camera answered {}", responseText(r)));
            }
        }
        for (auto& e : events()) {
            const uint32_t handle = e.params.empty() ? 0 : e.params[0];
            const uint16_t code = e.code;
            s.events.push_back(std::move(e));
            if (code == kObjectAddedInSdram || (code == ptp::kEventObjectAdded && inMemory(handle))) {
                fetchInto(s, handle ? handle : kSdramObject);
            } else if (code == ptp::kEventObjectAdded) {
                // A new object that isn't in the camera's memory: the picture went onto the card after all (or the
                // camera's own shutter button was pressed just now, which can't be told apart: refusing is the safe
                // way to be wrong). It stays there: nothing on the card is ours to remove. No further picture is
                // taken with this camera.
                owed_.reset();
                wroteToCard_ = true;
                throw CardOnly(std::format("{} stored the picture on its card, not in its memory: SlopCap won't fill a camera's card "
                                           "(that one picture is still on it). Use its live view (nikon) instead",
                                           dev_.model));
            } else if (code == kCaptureCompleteRecInSdram || code == ptp::kEventCaptureComplete) {
                complete = true;
            }
            lastNews = Clock::now();
        }
        // A camera that reports no events (or not this one): once it is ready, the picture is at the fixed handle.
        if (ready && s.objects.empty() && Clock::now() - lastLook > 100ms && (!polled || Clock::now() - readyAt > 1s)) {
            lastLook = Clock::now();
            if (holdsPicture()) {
                fetchInto(s, kSdramObject);
                lastNews = Clock::now();
            }
        }
        if (!s.objects.empty()) {
            const auto quiet = Clock::now() - lastNews;
            // the JPEG is what we came for; a raw file alone may be followed by one (set to both), so that waits longer
            if (s.jpeg() ? complete || quiet > 300ms : quiet > 3s) break;
            if (s.objects.size() >= 4) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(pollMs_));
    }
    owed_.reset();
    return s;
}

}  // namespace slopcap::nikon
