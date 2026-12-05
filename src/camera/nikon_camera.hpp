// Nikon DSLRs on USB (src/camera/nikon_ptp.hpp; a D5100 first), as two cameras, so the application can treat each as
// what it is:
//   "nikon"         the live view, a video camera: frames are the live view's JPEGs, their luminance, 8-bit mono, as
//                   fast as the camera gives them (the ROI is a crop). They can be recorded, and a focus sweep takes
//                   several a step. "Zoom" picks one of the camera's live view magnifications (0: the whole frame; the
//                   highest should be about pixel for pixel, for focusing on a planet). Live view is on from opening to
//                   closing. When the camera ends it by itself (it does after a while, and when it gets warm) it is
//                   started again, with one line in the log; a camera that won't start it for a minute ends the stream.
//   "nikon-stills"  test pictures, a stills camera like the Sony one: every frame is a picture taken into the camera's
//                   memory (never onto its card), downloaded and decoded to its luminance, full resolution;
//                   CameraInfo::stills, FrameInfo::exposureStart, "Interval" seconds between pictures. A body that can
//                   only take pictures onto its card is refused: nothing on a card is ever written, deleted or changed.
// Both have "Exposure" (microseconds, set to the nearest shutter speed the camera has) and "ISO", settable when the
// camera says so (mode dial on M), and where the camera reports them "Aperture" (a lens that tells its f-number) and
// "Compensation" (exposure compensation in EV, which is what brightens or darkens the live view on bodies that don't
// show the exposure there). One Nikon can be open as one of the two at a time. Windows reaches the camera through its
// own driver (WPD) or WinUSB, Linux and macOS through libusb. Not yet run on a real camera.
#pragma once

#include "camera/camera.hpp"
#include "camera/nikon_ptp.hpp"
#include "camera/ptp_devices.hpp"

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

namespace slopcap {

/// Where Nikon cameras are found and opened: the system's (USB vendor 0x04B0, Still Image interfaces only), or a
/// test's fake.
ptp::DeviceSource& systemNikonDevices();
/// Tests: Nikon cameras from here (nullptr: the system's again).
void setNikonDeviceSource(ptp::DeviceSource* source);

class NikonCamera final : public ICamera {
public:
    enum class Mode { LiveView, Stills };
    static std::vector<ptp::DeviceSource::Entry> list();
    /// `which`: empty for the first camera, a number for that one in list(), else the first whose model or id
    /// contains it. Throws CameraError (none there, not a Nikon, already open, no live view / no picture without the
    /// card, live view prohibited and why).
    explicit NikonCamera(Mode mode, std::string_view which = "");
    ~NikonCamera() override;
    NikonCamera(const NikonCamera&) = delete;
    NikonCamera& operator=(const NikonCamera&) = delete;

    const CameraInfo& info() const override { return info_; }

    std::vector<ControlInfo> controls() const override;
    std::optional<double> control(std::string_view name) const override;
    void setControl(std::string_view name, double value) override;

    Roi roi() const override;
    void setRoi(const Roi& roi) override;
    int bitDepth() const override { return 8; }
    void setBitDepth(int bits) override;

    void startStream() override;
    void stopStream() override;
    bool streaming() const override { return streaming_; }
    ReadResult readFrame(std::span<std::byte> dst, FrameInfo& info, std::chrono::milliseconds timeout) override;
    uint64_t droppedFrames() const override;

    /// How often live view ended by itself and was started again.
    int liveViewRestarts() const { return restarts_; }
    /// How long a live view that won't start again is given (the camera cooling down) before the stream fails.
    void setRestartPatience(std::chrono::milliseconds t) { patienceMs_ = static_cast<int>(t.count()); }

private:
    /// One of the camera's settings shown as a control.
    enum class Kind { Exposure, Iso, Aperture, Compensation, Zoom };
    struct Setting {
        Kind kind;
        const char* name;
        uint16_t code = 0, type = 0;
        std::vector<int64_t> values;   ///< what the camera offers, lowest first as the control counts
        int64_t current = 0;
        bool writable = false;
    };
    /// This camera, marked as open in this program until it is closed.
    struct Claim {
        std::string id;
        void take(const std::string& device);   ///< throws CameraError when it is open already
        ~Claim();
    };
    static double shown(const Setting& s, int64_t raw);                    ///< the control's value for one of the camera's (NaN: none)
    static int64_t nearest(const Setting& s, double value);
    void loadSettings();                       ///< which settings the camera has, and what each offers (io_ held)
    void readSettings() const;                 ///< their values and whether they can be set, from the camera (io_ held)
    void refreshSettings() const;              ///< when stopped and stale: reads the camera (takes io_)
    const Setting* find(std::string_view name) const;   ///< (state_ held)
    std::chrono::milliseconds shotTimeout() const;
    void liveWorker();
    void stillsWorker();
    void fail(const std::string& why);
    /// luma_ (width x height), cropped to the ROI, as the next frame.
    void deliver(int width, int height, std::optional<std::chrono::steady_clock::time_point> exposureStart);

    Mode mode_;
    Claim claim_;
    std::unique_ptr<ptp::Transport> t_;
    std::unique_ptr<nikon::Session> s_;
    mutable std::mutex io_;                    ///< the camera: one transaction at a time
    std::atomic<int> waitingForIo_{0};         ///< callers queued for io_: the worker lets them in
    CameraInfo info_;
    std::string model_;                        ///< as the camera names itself (info_.model says which of the two it is)

    mutable std::mutex state_;                 ///< everything below
    mutable std::vector<Setting> settings_;
    mutable int64_t program_ = 0;              ///< the exposure mode (kExposureProgram)
    mutable std::chrono::steady_clock::time_point settingsAt_;
    std::optional<int64_t> zoomWanted_;        ///< the zoom to go back to when live view is started again
    Roi roi_;
    double interval_ = 0;
    std::condition_variable cv_;
    std::vector<uint8_t> frame_;
    FrameInfo frameInfo_;
    bool fresh_ = false;
    std::string error_;
    uint64_t sequence_ = 0, dropped_ = 0;

    std::vector<uint8_t> luma_;                ///< the worker's decoded picture
    std::thread thread_;
    std::atomic<bool> stop_{false}, streaming_{false};
    std::atomic<int> restarts_{0}, patienceMs_{60000};
    bool saidRestart_ = false;                 ///< (the worker's: the log line is written once)
};

}  // namespace slopcap
