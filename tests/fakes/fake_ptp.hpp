// What the fake PTP cameras share (fake_sony.*, fake_nikon.*). A fake camera answers PTP transactions (PtpCam) and sits
// behind the same seams a real one does: straight as a ptp::Transport, as a WPD device (the MTP-extension commands'
// contexts and chunks), as USB bulk pipes (containers, packets, empty packets).
#pragma once

#include "camera/ptp_usb.hpp"
#include "camera/ptp_wpd.hpp"

#include <chrono>
#include <deque>
#include <map>
#include <optional>
#include <set>

namespace fake {

namespace ptp = slopcap::ptp;

class PtpCam {
public:
    virtual ~PtpCam() = default;
    /// One PTP transaction, as the camera answers it (response code 0: no answer at all).
    virtual ptp::Response handle(uint16_t op, std::span<const uint32_t> params, ptp::Data phase, std::span<const uint8_t> out,
                                 std::vector<uint8_t>* in) = 0;
    virtual bool hasDataOut(uint16_t op) const = 0;        ///< an operation whose data goes to the camera
    virtual std::vector<uint32_t> vendorOps() const = 0;   ///< the vendor operations Windows' driver lets through
    /// The next event for the interrupt pipe (a whole PTP event container), if one waits; how many wait.
    virtual std::optional<std::vector<uint8_t>> takeEvent() = 0;
    virtual int eventsWaiting() const = 0;
    virtual void resetPtp() = 0;                           ///< PTP's Device Reset request: the session is gone
};

/// The camera straight as a transport.
std::unique_ptr<ptp::Transport> directTransport(PtpCam& cam);

/// The camera behind WPD's MTP-extension commands.
class WpdDevice final : public ptp::wpd::Device {
public:
    explicit WpdDevice(PtpCam& cam, uint32_t optimal = 64 * 1024) : cam_(cam), optimal_(optimal) {}
    ptp::wpd::Values send(ptp::wpd::Command c, const ptp::wpd::Values& in) override;
    std::map<ptp::wpd::Command, int32_t> hresult;   ///< a command -> the HRESULT its result carries
    std::set<ptp::wpd::Command> linkFail;           ///< commands whose SendCommand fails
    int shortBy = 0;                                ///< reads deliver this many bytes less than announced
    int openContexts() const { return static_cast<int>(contexts_.size()); }
    std::vector<ptp::wpd::Command> log;

private:
    struct Context {
        uint16_t op;
        std::vector<uint32_t> params;
        std::vector<uint8_t> data;
        std::size_t at = 0;
        bool write = false;
        ptp::Response response;
    };
    PtpCam& cam_;
    uint32_t optimal_;
    std::map<std::string, Context> contexts_;
    int next_ = 0;
};

/// The camera behind USB bulk pipes: PTP containers in packets.
class UsbPipe final : public ptp::UsbPipe {
public:
    explicit UsbPipe(PtpCam& cam, std::size_t packet = 512) : cam_(cam), packet_(packet) {}
    void write(std::span<const uint8_t> data) override;
    std::size_t read(std::span<uint8_t> buf, std::chrono::milliseconds timeout) override;
    std::size_t packetSize() const override { return packet_; }
    bool zlp = true;            ///< ends a container of whole packets with an empty one (false: runs on into the next)
    bool events = false;        ///< an event container before every response
    bool staleResponse = false; ///< one answer to an old transaction before the next response
    bool badContainer = false;  ///< the next answer is of an unknown container type
    bool interruptPipe = true;  ///< has an interrupt pipe, for the camera's events
    bool holdForEvents = false; ///< answers wait (up to half a second) while an event is unread, then never come
    int breakDownloads = 0;           ///< the next this many GetObject data phases break after breakAfter bytes, the rest still queued
    std::size_t breakAfter = 4096;
    bool honorCancel = true;          ///< a Cancel request drops what is queued (false: ignored, as an a6000's seemed to be)
    bool ignoreReset = false;         ///< a Device Reset leaves what is queued queued
    int busyStatus = 0;               ///< Get Device Status says busy this many times
    bool requestsFail = false;        ///< the class requests (cancel, status, reset) fail
    bool hasEvents() const override { return interruptPipe; }
    std::size_t readEvent(std::span<uint8_t> buf, std::chrono::milliseconds timeout) override;
    void cancel(uint32_t tid) override;
    uint16_t status() override;
    void reset() override;
    int writes = 0, emptyWrites = 0, resets = 0, cancels = 0;

private:
    void answer(uint16_t type, uint16_t code, uint32_t tid, std::span<const uint8_t> payload);
    PtpCam& cam_;
    std::size_t packet_;
    std::vector<uint8_t> pendingCommand_;   ///< a command whose data phase is still to come
    std::deque<std::vector<uint8_t>> out_;  ///< containers on their way to the host
    std::size_t outAt_ = 0;
    bool zlpDue_ = false;
};

}  // namespace fake
