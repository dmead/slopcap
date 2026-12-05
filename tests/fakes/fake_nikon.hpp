// A fake Nikon DSLR at the PTP level, a D5100 as far as public descriptions of one go: device info, the vendor's
// property list, properties described and set one at a time, DeviceReady (busy for a while after live view starts and
// after the shutter), live view frames with a header before the JPEG (from tests/fakes/jpeg_writer), live view that
// ends by itself, events for a polled operation, pictures taken into its memory and fetched from the fixed handle.
// Tests set it up and can make it fail; it records what it was asked, and counts anything that would have changed its
// card (cardWrites, destructive: no test of SlopCap's own code may leave either above zero, but for the one body that
// stores on its card whatever it is told). It sits behind the same seams the real camera does (fake_ptp.hpp), and is
// a ptp::DeviceSource for openCamera("nikon") and openCamera("nikon-stills").
#pragma once

#include "camera/nikon_camera.hpp"
#include "camera/nikon_ptp.hpp"
#include "fakes/fake_ptp.hpp"

#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>

namespace fake {

namespace nikon = slopcap::nikon;

class NikonCam final : public PtpCam {
public:
    NikonCam();

    // ---- set up by the tests (change them while no stream runs, except the atomic ones and through the setters)
    std::string manufacturer = "Nikon Corporation", model = "D5100", firmware = "V1.01", serial = "6012345";
    uint32_t vendorExtension = nikon::kVendorExtension;   ///< (a body speaking MTP gives Microsoft's, 6)
    std::vector<uint16_t> operations;              ///< DeviceInfo's
    std::vector<uint16_t> stdProps, vendorProps;   ///< DeviceInfo's properties; GetVendorPropCodes' list
    std::map<uint16_t, ptp::PropDesc> props;       ///< every property it has, its value in `current`
    bool manual = true;                 ///< mode dial on M: the shutter speed can be set
    int width = 320, height = 212;      ///< picture size
    // live view
    int liveWidth = 160, liveHeight = 106;
    std::size_t liveHeader = 384;       ///< bytes before the JPEG
    bool decoyInHeader = false;         ///< a JPEG start marker in the header, by chance
    int liveStartMs = 20;               ///< busy this long after StartLiveView (the mirror going up)
    int liveNotYet = 0;                 ///< the first this many requests after a start: busy
    std::atomic<int> liveEndsAfter{0};  ///< live view ends by itself after this many frames, each time (0: never; -1: at once)
    bool endsWithInvalidStatus = false; ///< ...and answers "invalid status" from then on, not "not in live view"
    int liveFrameMs = 0;                ///< a new frame only this often (asked sooner: the same one again)
    std::atomic<uint32_t> prohibit{0};  ///< kLiveViewProhibit's bits, besides those its state gives
    bool card = true;                   ///< a card is in (without one, no live view while pictures go to the card)
    bool liveNeedsMemory = false;       ///< StartLiveView refused unless pictures go to the camera's memory
    bool liveNeedsControlMode = false;  ///< ...unless in PC control mode
    // pictures
    enum class Quality { Jpeg, RawOnly, RawPlusJpeg } quality = Quality::Jpeg;   ///< RawPlusJpeg: the raw file first
    int shotMs = 20;                    ///< busy this long after the trigger; then it holds the picture
    bool noPicture = false;             ///< the shutter fires but no picture ever comes
    bool mediaParamRefused = false;     ///< InitiateCaptureRecInMedia answers "parameter not supported"
    bool storesOnCard = false;          ///< told to use its memory, it stores on its card all the same
    bool outOfFocus = false;            ///< the trigger answers "out of focus"
    bool keepsAfterDownload = false;    ///< a downloaded picture stays until DelImageSDRAM, and blocks the next
    bool noCompleteEvent = false;       ///< no capture-complete event
    bool plainAddedEvent = false;       ///< a picture in its memory announced with PTP's own ObjectAdded event
    bool silentEvents = false;          ///< GetEvent never reports anything
    int busyOnSet = 0;                  ///< SetDevicePropValue answers busy this many times
    int busyOnTrigger = 0;              ///< the trigger answers busy this many times
    std::map<uint16_t, uint16_t> fail;      ///< operation -> response code it answers
    std::map<uint16_t, int> failTimes;      ///< operation -> how many more times it answers General Error
    std::map<uint16_t, int> linkFailTimes;  ///< operation -> how many more times the link breaks on it

    /// A lens that reports its aperture (f/5.6 of f/3.5 .. f/22). Without one the F-number reads 0.
    void attachLens();
    /// The scene (luminance, width, height, picture number, live view zoom level; 0 for a picture). Default: a disc
    /// that grows with the zoom.
    void setDraw(std::function<void(uint8_t*, int, int, int, int)> draw);
    void setUnplugged(bool gone);       ///< every transaction from now on fails as if the cable were pulled
    void setProp(uint16_t code, int64_t value, bool announce = true);   ///< as from the camera's own controls
    int64_t prop(uint16_t code) const;

    // ---- what happened
    std::atomic<int> shots{0}, liveStarts{0}, liveEnds{0}, liveFrames{0}, sets{0};
    std::atomic<int> cardWrites{0};     ///< pictures stored on the card
    std::atomic<int> destructive{0};    ///< operations that would have changed the card (delete, format, send, ...)
    std::vector<uint16_t> ops() const;  ///< the operations asked for, in order
    bool sessionOpen = false;
    std::atomic<bool> liveView{false}, controlMode{false};
    int inMemory() const;               ///< pictures its memory holds

    ptp::Response handle(uint16_t op, std::span<const uint32_t> params, ptp::Data phase, std::span<const uint8_t> out,
                         std::vector<uint8_t>* in) override;
    bool hasDataOut(uint16_t op) const override { return op == ptp::kSetDevicePropValue; }
    std::vector<uint32_t> vendorOps() const override;
    std::optional<std::vector<uint8_t>> takeEvent() override { return std::nullopt; }   // (its events are polled for)
    int eventsWaiting() const override { return 0; }
    void resetPtp() override;
    std::vector<uint8_t> jpegOf(int w, int h, int n, int zoom);   ///< a picture as it would send it

private:
    using Clock = std::chrono::steady_clock;
    struct Object {
        uint16_t format;
        std::vector<uint8_t> data;
        int w, h;
        Clock::time_point readyAt;
        int shot;
        bool downloaded = false;
    };
    struct Due {
        Clock::time_point at;
        uint16_t code;
        uint32_t param;
    };
    ptp::PropDesc described(uint16_t code);   ///< as it stands now (m_ held)
    uint32_t prohibitNow() const;             ///< (m_ held)
    ptp::Response capture(bool toMemory);     ///< (m_ held)
    void announce(Clock::time_point at);      ///< the next picture in memory, as an event (m_ held)
    mutable std::mutex m_;
    std::function<void(uint8_t*, int, int, int, int)> draw_;
    bool unplugged_ = false;
    std::vector<uint16_t> ops_;
    std::deque<Object> objects_;
    std::deque<Due> events_;
    Clock::time_point busyUntil_{};
    int framesSinceStart_ = 0, notYetLeft_ = 0;
    std::vector<uint8_t> lastBlob_;
    Clock::time_point lastFrameAt_{};
};

/// Nikon cameras for openCamera("nikon") and ("nikon-stills"): these fakes, through one of the seams.
class NikonSource final : public ptp::DeviceSource {
public:
    enum class Via { Direct, Wpd, Usb };
    std::vector<NikonCam*> cams;
    Via via = Via::Direct;
    std::string problem;   ///< reported for every camera
    std::vector<Entry> list() override;
    std::unique_ptr<ptp::Transport> open(const std::string& id) override;
};

}  // namespace fake
