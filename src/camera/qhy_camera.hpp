// QHY cameras through QHY's SDK (libqhyccd / qhyccd.dll), in live (video) mode.
// Differences from ZWO that shape this class:
// - read mode and stream mode must be set before InitQHYCCD, so changing the read mode re-initialises the camera;
// - live frames are polled (GetQHYCCDLiveFrame returns "not ready" until one arrives);
// - the SDK writes into a buffer of GetQHYCCDMemLength() bytes (sized for the full sensor), so frames are staged
//   there and copied once into the caller's buffer;
// - the stream can freeze: no frames, no error, for ever, and stopping and starting it again doesn't help (a QHY533M,
//   11 times in the night of 2026-12-20, each time in a stream that was not the first since opening). Closing the
//   camera and opening it again does, so readFrame() does that when frames stay away too long;
// - the SDK reports no dropped-frame count; droppedFrames() is always 0 (gaps show up in timestamps instead).
#pragma once

#include "camera/camera.hpp"

#include <atomic>
#include <chrono>
#include <map>
#include <shared_mutex>
#include <vector>

namespace slopcap {

struct QhyParam;   // one QHY control: our name, the SDK's CONTROL_ID, writability (defined in qhy_camera.cpp)

struct QhyCameraEntry {
    int index = 0;
    std::string id;      ///< SDK id, e.g. "QHY533M-9f8e7d6c5b4a39281"
    std::string model;
};

class QhyCamera final : public ICamera {
public:
    /// macOS: most QHY cameras power up without firmware. The SDK uploads it (it is built into libqhyccd there) and
    /// the camera then reappears on USB, which takes a few seconds. Done once per process, here; list() and opening
    /// wait for it. Elsewhere (udev / the Windows driver load the firmware) it does nothing.
    static void prepare();
    static std::vector<QhyCameraEntry> list();
    explicit QhyCamera(int index = 0);   ///< opens, selects live mode, initialises; throws CameraError
    ~QhyCamera() override;
    QhyCamera(const QhyCamera&) = delete;
    QhyCamera& operator=(const QhyCamera&) = delete;

    const CameraInfo& info() const override { return info_; }

    std::vector<ControlInfo> controls() const override;
    std::optional<double> control(std::string_view name) const override;
    void setControl(std::string_view name, double value) override;

    std::vector<ReadoutMode> readoutModes() const override { return modes_; }
    int readoutMode() const override { return mode_; }
    void setReadoutMode(int index) override;
    std::vector<GainLandmark> gainLandmarks() const override;

    Roi roi() const override { return roi_; }
    void setRoi(const Roi& roi) override;
    int bitDepth() const override { return bits_; }
    void setBitDepth(int bits) override;

    void startStream() override;
    void stopStream() override;
    bool streaming() const override { return streaming_; }
    /// A frozen camera is closed and opened again in here, which takes a few seconds (Timeout then, and frames after
    /// it); throws CameraError when that doesn't bring the frames back.
    ReadResult readFrame(std::span<std::byte> dst, FrameInfo& info, std::chrono::milliseconds timeout) override;
    uint64_t recoveries() const override { return recoveries_; }

    /// When the camera counts as frozen: no frame for `quiet` and twice the exposure. `retry`: between attempts to
    /// open it again. (The tests shorten both.)
    struct Patience {
        std::chrono::milliseconds quiet{4000}, retry{2000};
    };
    void setPatience(Patience p) { patience_ = p; }

private:
    using Clock = std::chrono::steady_clock;
    const QhyParam* param(std::string_view name) const;   ///< null if the camera lacks it
    void initialise();     ///< stream mode + InitQHYCCD + format; used at open and after a read-mode change
    void applyFormat();
    void selectModes();    ///< read mode, live mode, InitQHYCCD: the start of every (re)initialisation
    void close();          ///< the handle and this camera's use of the SDK; h_ is null then
    void reopen();         ///< close(), then open the same camera with the same settings; throws CameraError (h_ null)
    void recoverIfFrozen();
    void beginLive();

    void* h_ = nullptr;    ///< null only after a reopen() that failed
    bool sdk_ = false;     ///< this camera holds the SDK
    /// Held alone while the handle changes (on the capture thread), shared by control(), which the window's thread
    /// calls while the camera streams: it then says "not known" rather than wait for the camera.
    mutable std::shared_mutex handle_;
    std::map<std::string, double, std::less<>> set_;   ///< every control set since opening: reopen() sets them again
    Patience patience_;
    Clock::time_point lastFrame_;   ///< or when the stream began
    Clock::time_point nextTry_;
    double exposureUs_ = 0, longestUs_ = 0;   ///< now, and the longest that may still be under way
    int framesSinceSet_ = 0;
    int fruitless_ = 0;             ///< attempts since the last frame
    std::atomic<uint64_t> recoveries_{0};
    CameraInfo info_;
    std::vector<ReadoutMode> modes_;
    int mode_ = 0;
    Roi roi_;
    int bits_ = 8;
    bool streaming_ = false;
    uint64_t sequence_ = 0;
    std::vector<std::byte> staging_;
};

}  // namespace slopcap
