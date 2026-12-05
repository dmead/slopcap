// Nikon's PTP extension, as its DSLRs speak it over USB (a D5100 first): whether the camera is ready (DeviceReady, asked
// again and again while it works), live view (StartLiveView, GetLiveViewImg: a header whose size differs from body to
// body, then a JPEG; EndLiveView), the camera's events, which bodies of this time queue up for a polled operation
// (GetEvent) rather than only send on the interrupt pipe, a picture taken into the camera's memory instead of onto its
// card (InitiateCaptureRecInMedia, or the older InitiateCaptureRecInSdram / AfCaptureSDRAM) and fetched from there, and
// the settings as PTP's own device properties (GetDevicePropDesc, Get/SetDevicePropValue).
//
// What a body can do is read from the operations and properties it lists (DeviceInfo, and the vendor's property list),
// never from its model name, so other Nikon DSLRs work as far as they share them. Some low-end bodies (the D3000
// series) are said to have operations they don't list: those are not tried.
//
// The card is never changed: Session sends only the operations in its own short list (kAllowed in the .cpp), which has
// no DeleteObject, FormatStore, SendObject or plain InitiateCapture (that one stores on the card), and sets only the
// properties in kSettable. All it ever removes is a picture in the camera's memory (DelImageSDRAM): the copy of its
// own test picture, where the camera still holds it after the download, and one left there by a shot that was
// abandoned or by whoever had the camera before.
//
// Codes, layouts and the order of things follow public sources: the PTP standard's tables, and the constant tables and
// observed behaviour in libgphoto2's ptp2 driver and digiCamControl's Nikon classes; none of their code is used here.
// Where they disagree, or leave open what a D5100 does, a comment says so and the code goes by what the camera
// answers. None of it has run on a real camera yet: tools/nikonprobe is how to find out.
#pragma once

#include "camera/ptp.hpp"

#include <chrono>
#include <functional>
#include <optional>

namespace slopcap::nikon {

inline constexpr uint16_t kUsbVendor = 0x04B0;
/// DeviceInfo's vendor extension id: Nikon's. A camera speaking MTP gives Microsoft's instead; its manufacturer string
/// then says whose it is.
inline constexpr uint32_t kVendorExtension = 0x0000000A, kMicrosoftExtension = 0x00000006;

// operations
inline constexpr uint16_t kInitiateCaptureRecInSdram = 0x90C0, kChangeCameraMode = 0x90C2, kDelImageSdram = 0x90C3, kGetEvent = 0x90C7,
                          kDeviceReady = 0x90C8, kGetVendorPropCodes = 0x90CA, kAfCaptureSdram = 0x90CB, kStartLiveView = 0x9201,
                          kEndLiveView = 0x9202, kGetLiveViewImg = 0x9203, kInitiateCaptureRecInMedia = 0x9207;
// responses
inline constexpr uint16_t kHardwareError = 0xA001, kOutOfFocus = 0xA002, kChangeCameraModeFailed = 0xA003, kInvalidStatus = 0xA004,
                          kSetPropertyNotSupported = 0xA005, kShutterSpeedBulb = 0xA008, kMirrorUpSequence = 0xA009, kNotLiveView = 0xA00B,
                          kBulbReleaseBusy = 0xA200, kSilentReleaseBusy = 0xA201, kWaiting2ndRelease = 0xA207;
// events (PTP's own are in ptp.hpp)
inline constexpr uint16_t kObjectAddedInSdram = 0xC101, kCaptureCompleteRecInSdram = 0xC102;
// properties: PTP's own, as Nikon uses them
inline constexpr uint16_t kBatteryLevel = 0x5001, kImageSize = 0x5003, kCompression = 0x5004, kFNumber = 0x5007, kFocusMode = 0x500A,
                          kExposureProgram = 0x500E, kExposureTime = 0x500D, kExposureIndex = 0x500F, kExposureBias = 0x5010;
// properties: Nikon's
inline constexpr uint16_t kIsoAuto = 0xD054, kShutterSpeed = 0xD100, kAcPower = 0xD101, kRecordingMedia = 0xD10B, kLiveViewStatus = 0xD1A2,
                          kLiveViewZoom = 0xD1A3, kLiveViewProhibit = 0xD1A4, kLiveViewExposurePreview = 0xD1A5;
inline constexpr int64_t kManualExposure = 0x0001;         ///< kExposureProgram: M
inline constexpr int64_t kMediaCard = 0, kMediaMemory = 1; ///< kRecordingMedia
/// InitiateCaptureRecInMedia's parameters: no autofocus first (0xFFFFFFFE: focus first), and where the picture goes
/// (0 would be the card, and is never sent).
inline constexpr uint32_t kNoAutofocus = 0xFFFFFFFF, kToMemory = 1;
/// The handle of a picture in the camera's memory, when an event doesn't name one.
inline constexpr uint32_t kSdramObject = 0xFFFF0001;
// kLiveViewProhibit's bits that the code acts on (prohibitText() names them all)
inline constexpr uint32_t kProhibitNoCard = 1u << 14, kProhibitTooHot = 1u << 17, kProhibitLensRetracting = 1u << 24;

/// The camera can't, or didn't, take a picture into its own memory: it would go onto the card. Trying again is no use.
struct CardOnly : CameraError {
    using CameraError::CameraError;
};

/// "0xA00B not in live view": Nikon's response codes by name, PTP's own as ptp::responseText has them.
std::string responseText(uint16_t code);
/// A short name for the operations, events and properties we know, else nullptr.
const char* operationName(uint16_t code);
const char* eventName(uint16_t code);
const char* propName(uint16_t code);
/// A value as the camera means it: "1/250", "ISO 800", "M", "f/5.6", "card", ... (else the number).
std::string formatValue(uint16_t code, int64_t v);
/// Why live view can't start, from kLiveViewProhibit's bits: "the camera is too warm; no card ...". Empty for 0.
std::string prohibitText(uint32_t bits);

/// The exposure time a shutter speed value stands for. Nikon's own property (kShutterSpeed) holds numerator << 16 |
/// denominator in seconds, PTP's (kExposureTime) the time in 1/10000 s, which can only round the short ones. nullopt:
/// bulb, time, or the flash sync speed.
std::optional<double> shutterSeconds(uint16_t prop, int64_t v);
int64_t shutterValue(uint16_t prop, int numerator, int denominator);
/// "4928x3264", as kImageSize reads: the picture's size.
std::optional<std::pair<int, int>> parseImageSize(std::string_view text);
/// The width of the model's sensor in millimetres, for the pixel size (0 if unknown): the full-frame bodies by name,
/// any other "D" and a number as DX.
double sensorWidthMm(std::string_view model);

/// GetEvent's dataset: a count, then a code and one parameter each.
std::vector<ptp::Event> parseEvents(std::span<const uint8_t> data);
std::vector<uint8_t> packEvents(const std::vector<ptp::Event>& events);   ///< for fakes and tests

/// The JPEG in a live view frame: the header before it is not the same size on every body (128 and 384 bytes are
/// reported), so the JPEG is found by its start marker, and a marker that turns up inside the header by chance is
/// passed over (what follows it has to read as a JPEG's frame). Its offset and size; {0, 0} when there is none.
std::pair<std::size_t, std::size_t> locateJpeg(std::span<const uint8_t> blob);

struct LiveFrame {
    enum class Status { Ok, NotYet, Ended };   ///< Ended: the camera is no longer in live view
    Status status = Status::NotYet;
    uint16_t response = 0;
    std::vector<uint8_t> blob;                 ///< as the camera sent it: its header, then the JPEG
    std::size_t jpegOffset = 0, jpegSize = 0;  ///< the JPEG in it (its offset is the header's size)
    std::span<const uint8_t> jpeg() const { return std::span<const uint8_t>(blob).subspan(jpegOffset, jpegSize); }
};

struct ShotObject {
    uint32_t handle = 0;
    ptp::ObjectInfo info;
    std::vector<uint8_t> data;
    double readyMs = 0;      ///< from the trigger to the camera saying it holds this object
    double downloadMs = 0;   ///< GetObjectInfo and GetObject
    bool stillHeld = false;  ///< the camera still held it after the download (most bodies let go of it then)
    uint16_t freed = 0;      ///< if so, its answer to DelImageSDRAM (0: not asked)
    bool isJpeg() const;     ///< by its format, or by how its data starts (a raw file is of format "undefined")
};

struct Shot {
    std::chrono::steady_clock::time_point triggered;   ///< the camera took the command: the exposure starts
    uint16_t op = 0;                                   ///< the operation that took it
    double triggerMs = 0;                              ///< that transaction (with its tries while the camera was busy)
    double busyMs = 0;                                 ///< from the trigger until the camera said it was ready again
    std::vector<ptp::Event> events;                    ///< what the camera reported meanwhile
    std::vector<ShotObject> objects;                   ///< the picture (JPEG, and the raw file too when set to both)
    const ShotObject* jpeg() const;
};

/// The extension on one PTP transport. Not thread-safe.
class Session {
public:
    explicit Session(ptp::Transport& t, int pollMs = 20);
    ~Session();   ///< restore(), whatever it throws swallowed
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    /// Reads DeviceInfo and checks it is a Nikon's (nothing else has been sent to the camera by then), then adds the
    /// vendor's own property list to DeviceInfo's. Throws CameraError.
    const ptp::DeviceInfo& connect();
    const ptp::DeviceInfo& device() const { return dev_; }
    bool has(uint16_t operation) const { return dev_.supports(operation); }
    bool hasProp(uint16_t code) const;
    const std::vector<uint16_t>& props() const { return props_; }             ///< DeviceInfo's and the vendor's
    const std::vector<uint16_t>& vendorProps() const { return vendorProps_; } ///< those GetVendorPropCodes added
    bool canLiveView() const { return has(kStartLiveView) && has(kGetLiveViewImg); }
    /// Whether the body lists a way to take a picture into its own memory (and hasn't put one on its card instead).
    bool canCaptureToMemory() const {
        return !wroteToCard_ && (has(kInitiateCaptureRecInMedia) || has(kInitiateCaptureRecInSdram) || has(kAfCaptureSdram));
    }

    /// DeviceReady's answer once (OK where the body has no such operation).
    uint16_t deviceReady();
    /// Asks until the camera is no longer busy, for up to `max`: its last answer (OK: ready).
    uint16_t waitReady(std::chrono::milliseconds max, const std::function<bool()>& stop = {});

    /// GetDevicePropDesc: nullopt when the camera refuses (`*response` says how). Throws ptp::Error for a dataset
    /// that doesn't parse.
    std::optional<ptp::PropDesc> describe(uint16_t code, uint16_t* response = nullptr, std::vector<uint8_t>* raw = nullptr);
    /// GetDevicePropValue of a number.
    std::optional<int64_t> value(uint16_t code, uint16_t type, uint16_t* response = nullptr);
    /// SetDevicePropValue, tried again for a second while the camera says it is busy: its answer. Only for the
    /// properties in kSettable (ptp::Error otherwise).
    uint16_t set(uint16_t code, uint16_t type, int64_t value);

    /// The camera's queued events (GetEvent); none where the body has no such operation. `atMs` counts from connect().
    std::vector<ptp::Event> events();

    /// kLiveViewProhibit's bits, where the body has the property.
    std::optional<uint32_t> prohibit();
    bool liveViewOn();   ///< kLiveViewStatus (false where the body doesn't say)
    /// Starts live view and waits for the camera to be ready. If the camera refuses, what other programs are known to
    /// do first is tried in turn, each noted in notes(): the recording destination set to the camera's memory (a body
    /// with no card refuses otherwise), then PC control mode. Throws CameraError with the camera's reason in words.
    void startLiveView(const std::function<bool()>& stop = {});
    uint16_t endLiveView();   ///< the camera's answer (OK also where there is nothing to end)
    /// One live view frame. NotYet: none this time (busy, or a header alone); Ended: the camera has left live view
    /// by itself. Throws CameraError for any other refusal.
    LiveFrame liveView();

    /// Takes a picture into the camera's memory and downloads it; `stop` is asked while waiting: true abandons the
    /// shot (nullopt; its picture is dropped before the next). Throws CardOnly when there is no way to do it without
    /// the card (nothing is sent then) or the camera wrote to its card all the same (no further picture is taken),
    /// CameraError when it couldn't focus or no picture came in `timeout`.
    std::optional<Shot> shoot(std::chrono::milliseconds timeout, const std::function<bool()>& stop = {});
    /// Drops what the camera's memory still holds (a picture from an abandoned shot). How many.
    int dropHeld();

    /// Puts back what was changed to get live view going (the recording destination, PC control mode), and ends a
    /// live view this session started.
    void restore();
    /// What had to be done beyond the plain commands, in words, for the log and the probe.
    const std::vector<std::string>& notes() const { return notes_; }

private:
    /// Every transaction goes through here, and only an operation from this file's own short list gets past.
    ptp::Response transact(uint16_t op, std::span<const uint32_t> params, ptp::Data phase = ptp::Data::None,
                           std::span<const uint8_t> out = {}, std::vector<uint8_t>* in = nullptr);
    ptp::Response transact(uint16_t op, std::initializer_list<uint32_t> params, ptp::Data phase = ptp::Data::None,
                           std::span<const uint8_t> out = {}, std::vector<uint8_t>* in = nullptr);
    std::vector<uint8_t> receive(uint16_t op, std::initializer_list<uint32_t> params, std::string_view what);
    uint16_t trigger();
    void fetchInto(Shot& s, uint32_t handle);
    bool holdsPicture();
    void note(std::string what);

    ptp::Transport& t_;
    int pollMs_;
    std::chrono::steady_clock::time_point t0_ = std::chrono::steady_clock::now();
    ptp::DeviceInfo dev_;
    std::vector<uint16_t> props_, vendorProps_;
    std::vector<std::string> notes_;
    std::optional<int64_t> mediaWas_;   ///< the recording destination before we changed it
    uint16_t mediaType_ = ptp::kUint8;  ///< and that property's data type
    bool controlMode_ = false;          ///< we put the camera in PC control mode
    bool liveStarted_ = false;          ///< we started live view
    bool wroteToCard_ = false;          ///< told to use its memory, it stored a picture on its card: no more pictures
    uint16_t captureOp_ = 0;            ///< the capture operation the camera took last time
    std::vector<uint16_t> refused_;     ///< capture operations it listed but wouldn't take
    std::optional<std::chrono::steady_clock::time_point> owed_;   ///< a picture still to come, until then
};

}  // namespace slopcap::nikon
