#include "fakes/fake_nikon.hpp"

#include "fakes/jpeg_writer.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace fake {

namespace {

using F = ptp::PropDesc::Form;

ptp::PropDesc number(uint16_t code, uint16_t type, bool settable, int64_t current, std::vector<int64_t> values = {}) {
    ptp::PropDesc p;
    p.code = code;
    p.type = type;
    p.getSet = settable ? 1 : 0;
    p.factory = p.current = current;
    if (!values.empty()) {
        p.form = F::Enum;
        p.values = std::move(values);
    }
    return p;
}

/// A disc on dark sky, larger the further live view is zoomed in; a corner that differs from frame to frame, as a
/// sensor's noise makes every real frame differ from the last.
void drawDisc(uint8_t* px, int w, int h, int n, int zoom) {
    const double r = std::min(w, h) / 8.0 * (1 + zoom), cx = w / 2.0, cy = h / 2.0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const double v = std::clamp((r - std::hypot(x - cx, y - cy)) / 2 + 0.5, 0.0, 1.0);
            px[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)] = static_cast<uint8_t>(12 + 190 * v);
        }
    for (int y = 0; y < std::min(h, 8); ++y)
        for (int x = 0; x < std::min(w, 8); ++x) px[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)] = static_cast<uint8_t>(n * 37 % 200);
}

/// The operations that would change what the card holds.
bool changesCard(uint16_t op) {
    for (uint16_t c : {ptp::kDeleteObject, ptp::kSendObjectInfo, ptp::kSendObject, ptp::kInitiateCapture, ptp::kFormatStore,
                       ptp::kSetObjectProtection, ptp::kMoveObject, ptp::kCopyObject, ptp::kInitiateOpenCapture})
        if (op == c) return true;
    return false;
}

}  // namespace

NikonCam::NikonCam() {
    operations = {ptp::kGetDeviceInfo,     ptp::kOpenSession,       ptp::kCloseSession,      0x1004,                  0x1005,
                  0x1006,                  0x1007,                  ptp::kGetObjectInfo,     ptp::kGetObject,         0x100A,
                  ptp::kDeleteObject,      ptp::kSendObjectInfo,    ptp::kSendObject,        ptp::kInitiateCapture,   ptp::kFormatStore,
                  ptp::kGetDevicePropDesc, ptp::kGetDevicePropValue, ptp::kSetDevicePropValue, ptp::kGetPartialObject, nikon::kInitiateCaptureRecInSdram,
                  0x90C1,                  nikon::kChangeCameraMode, nikon::kDelImageSdram,  nikon::kGetEvent,        nikon::kDeviceReady,
                  nikon::kGetVendorPropCodes, nikon::kAfCaptureSdram, nikon::kStartLiveView, nikon::kEndLiveView,     nikon::kGetLiveViewImg,
                  0x9204,                  0x9205,                  nikon::kInitiateCaptureRecInMedia};
    stdProps = {nikon::kBatteryLevel, nikon::kImageSize, nikon::kCompression, 0x5005, nikon::kFNumber, nikon::kFocusMode, nikon::kExposureTime,
                nikon::kExposureProgram, nikon::kExposureIndex, nikon::kExposureBias, 0x501E};
    vendorProps = {nikon::kIsoAuto,        nikon::kShutterSpeed,  nikon::kAcPower,          nikon::kRecordingMedia, nikon::kLiveViewStatus,
                   nikon::kLiveViewZoom,   nikon::kLiveViewProhibit, 0xD1FD,                0xD1FE};

    auto add = [this](ptp::PropDesc p) { props[p.code] = std::move(p); };
    add(number(nikon::kBatteryLevel, ptp::kUint8, false, 80));
    props[nikon::kBatteryLevel].form = F::Range, props[nikon::kBatteryLevel].min = 0, props[nikon::kBatteryLevel].max = 100,
    props[nikon::kBatteryLevel].step = 1;
    {
        ptp::PropDesc size;   // a string, with the strings it can be
        size.code = nikon::kImageSize, size.type = ptp::kString, size.getSet = 1, size.form = F::Enum;
        size.texts = {"320x212", "240x160", "160x106"};
        add(size);
    }
    add(number(nikon::kCompression, ptp::kUint8, true, 2, {0, 1, 2, 4, 5, 6, 7}));
    add(number(0x5005, ptp::kUint16, true, 2, {2, 4, 5, 6, 7, 0x8010}));
    add(number(nikon::kFNumber, ptp::kUint16, false, 0));   // no lens that reports one
    add(number(nikon::kFocusMode, ptp::kUint16, false, 1));
    // PTP's exposure time, in 1/10000 s (the short ones rounded); bulb last
    add(number(nikon::kExposureTime, ptp::kUint32, true, 40, {2, 10, 20, 40, 80, 166, 666, 2500, 10000, 40000, 150000, 300000, 0xFFFFFFFF}));
    add(number(nikon::kExposureProgram, ptp::kUint16, false, 1, {1, 2, 3, 4, 0x8010}));
    add(number(nikon::kExposureIndex, ptp::kUint16, true, 800, {100, 200, 400, 800, 1600, 3200, 6400, 12800}));
    add(number(nikon::kExposureBias, ptp::kInt16, true, 0, {-2000, -1000, -333, 0, 333, 1000, 2000}));
    {
        ptp::PropDesc artist;   // the owner's name: not for any report
        artist.code = 0x501E, artist.type = ptp::kString, artist.getSet = 1, artist.text = "A. N. Owner";
        add(artist);
    }
    add(number(nikon::kIsoAuto, ptp::kUint8, true, 0, {0, 1}));
    {
        std::vector<int64_t> speeds;   // Nikon's own: numerator << 16 | denominator; then the ones that aren't times
        for (int d : {4000, 1000, 500, 250, 125, 60, 15, 4}) speeds.push_back(nikon::shutterValue(nikon::kShutterSpeed, 1, d));
        for (int n : {10, 40, 150, 300}) speeds.push_back(nikon::shutterValue(nikon::kShutterSpeed, n, 10));
        speeds.insert(speeds.end(), {0xFFFFFFFF, 0xFFFFFFFE, 0xFFFFFFFD});
        add(number(nikon::kShutterSpeed, ptp::kUint32, true, nikon::shutterValue(nikon::kShutterSpeed, 1, 250), speeds));
    }
    add(number(nikon::kAcPower, ptp::kUint8, false, 0));
    add(number(nikon::kRecordingMedia, ptp::kUint8, true, nikon::kMediaCard, {nikon::kMediaCard, nikon::kMediaMemory}));
    add(number(nikon::kLiveViewStatus, ptp::kUint8, false, 0));
    add(number(nikon::kLiveViewZoom, ptp::kUint8, true, 0, {0, 1, 2, 3, 4, 5}));
    add(number(nikon::kLiveViewProhibit, ptp::kUint32, false, 0));
    add(number(0xD1FD, ptp::kUint128, false, 7));   // types a parser must get past
    add(number(0xD1FE, 0x4004, false, 0));
}

void NikonCam::attachLens() {
    std::lock_guard l(m_);
    props[nikon::kFNumber] = number(nikon::kFNumber, ptp::kUint16, true, 560, {350, 400, 560, 800, 1100, 1600, 2200});
}

void NikonCam::setDraw(std::function<void(uint8_t*, int, int, int, int)> draw) {
    std::lock_guard l(m_);
    draw_ = std::move(draw);
}

void NikonCam::setUnplugged(bool gone) {
    std::lock_guard l(m_);
    unplugged_ = gone;
}

void NikonCam::setProp(uint16_t code, int64_t value, bool announce) {
    std::lock_guard l(m_);
    props.at(code).current = value;
    if (announce) events_.push_back({Clock::now(), ptp::kEventDevicePropChanged, code});
}

int64_t NikonCam::prop(uint16_t code) const {
    std::lock_guard l(m_);
    return props.at(code).current;
}

std::vector<uint16_t> NikonCam::ops() const {
    std::lock_guard l(m_);
    return ops_;
}

int NikonCam::inMemory() const {
    std::lock_guard l(m_);
    return static_cast<int>(objects_.size());
}

std::vector<uint32_t> NikonCam::vendorOps() const {
    std::vector<uint32_t> v;
    for (uint16_t op : operations)
        if (op >= 0x9000) v.push_back(op);
    return v;
}

void NikonCam::resetPtp() {
    std::lock_guard l(m_);
    sessionOpen = false;
    events_.clear();
}

std::vector<uint8_t> NikonCam::jpegOf(int w, int h, int n, int zoom) {
    std::vector<uint8_t> luma(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
    if (draw_) draw_(luma.data(), w, h, n, zoom);
    else drawDisc(luma.data(), w, h, n, zoom);
    JpegOptions o;
    o.quality = 90;
    o.yh = 2, o.yv = zoom || n == 0 ? 1 : 2;   // (4:2:2 and 4:2:0 both turn up)
    return encodeJpeg(luma.data(), w, h, o);
}

uint32_t NikonCam::prohibitNow() const {
    uint32_t bits = prohibit.load();
    if (!card && props.at(nikon::kRecordingMedia).current == nikon::kMediaCard) bits |= nikon::kProhibitNoCard;
    if (std::ranges::any_of(objects_, [](const Object& o) { return o.downloaded; })) bits |= 1u << 12;   // one not yet let go of
    return bits;
}

ptp::PropDesc NikonCam::described(uint16_t code) {
    ptp::PropDesc p = props.at(code);
    switch (code) {
        case nikon::kShutterSpeed:
        case nikon::kExposureTime: p.getSet = manual ? 1 : 0; break;
        case nikon::kExposureProgram: p.current = manual ? 1 : 2; break;
        case nikon::kLiveViewStatus: p.current = liveView ? 1 : 0; break;
        case nikon::kLiveViewProhibit: p.current = prohibitNow(); break;
        case nikon::kImageSize: p.text = std::format("{}x{}", width, height); break;
        default: break;
    }
    return p;
}

void NikonCam::announce(Clock::time_point at) {
    if (!objects_.empty()) events_.push_back({at, plainAddedEvent ? ptp::kEventObjectAdded : nikon::kObjectAddedInSdram, nikon::kSdramObject});
}

ptp::Response NikonCam::capture(bool toMemory) {
    if (busyOnTrigger > 0) {
        --busyOnTrigger;
        return {ptp::kDeviceBusy, {}};
    }
    if (outOfFocus) return {nikon::kOutOfFocus, {}};
    if (!objects_.empty()) return {ptp::kDeviceBusy, {}};   // its memory still holds a picture nobody let go of
    const int n = ++shots;
    const bool held = toMemory && !storesOnCard && !noPicture;
    // (the picture is made first: the time the camera is then busy is what the test asked for, however slow a
    // sanitizer makes the encoder)
    const std::vector<uint8_t> picture = held && quality != Quality::RawOnly ? jpegOf(width, height, n, 0) : std::vector<uint8_t>();
    const auto ready = Clock::now() + std::chrono::milliseconds(shotMs);
    busyUntil_ = ready;
    if (!toMemory || storesOnCard) {   // onto the card: a new file there
        ++cardWrites;
        events_.push_back({ready, ptp::kEventObjectAdded, 0x00010000u + static_cast<uint32_t>(n)});
        events_.push_back({ready, ptp::kEventCaptureComplete, 0});
        return {ptp::kOk, {}};
    }
    if (noPicture) return {ptp::kOk, {}};
    auto jpeg = [&] { objects_.push_back({ptp::kFormatJpeg, picture, width, height, ready, n}); };
    auto raw = [&] {
        std::vector<uint8_t> nef(48 * 1024, 0);
        nef[0] = 'M', nef[1] = 'M', nef[3] = 42;
        objects_.push_back({ptp::kFormatUndefined, std::move(nef), width, height, ready, n});   // (a NEF's format reads "undefined")
    };
    if (quality != Quality::Jpeg) raw();
    if (quality != Quality::RawOnly) jpeg();
    announce(ready);
    if (!noCompleteEvent) events_.push_back({ready, nikon::kCaptureCompleteRecInSdram, 0});
    return {ptp::kOk, {}};
}

ptp::Response NikonCam::handle(uint16_t op, std::span<const uint32_t> params, ptp::Data, std::span<const uint8_t> out,
                               std::vector<uint8_t>* in) {
    std::lock_guard l(m_);
    ops_.push_back(op);
    if (unplugged_) throw ptp::LinkError("fake: the camera is gone");
    if (auto it = linkFailTimes.find(op); it != linkFailTimes.end() && it->second > 0) {
        --it->second;
        throw ptp::LinkError("fake: the link broke");
    }
    if (changesCard(op)) {   // counted whatever comes of it: nothing of SlopCap's may ever send one
        ++destructive;
        if (op == ptp::kInitiateCapture || op == ptp::kInitiateOpenCapture) ++cardWrites;
    }
    if (auto it = fail.find(op); it != fail.end()) return {it->second, {}};
    if (auto it = failTimes.find(op); it != failTimes.end() && it->second > 0) {
        --it->second;
        return {ptp::kGeneralError, {}};
    }
    if (std::ranges::find(operations, op) == operations.end()) return {ptp::kOperationNotSupported, {}};
    auto data = [&](std::vector<uint8_t> d) {
        if (in) *in = std::move(d);
    };
    const uint32_t p0 = params.empty() ? 0 : params[0];
    const auto code = static_cast<uint16_t>(p0);
    const auto now = Clock::now();
    switch (op) {
        case ptp::kOpenSession:
            if (sessionOpen) return {ptp::kSessionAlreadyOpen, {}};
            sessionOpen = true;
            return {ptp::kOk, {}};
        case ptp::kCloseSession: sessionOpen = false; return {ptp::kOk, {}};
        case ptp::kGetDeviceInfo: {
            ptp::DeviceInfo d;
            d.standardVersion = 100;
            d.vendorExtensionId = vendorExtension;
            d.vendorExtensionVersion = 100;
            d.vendorExtensionDesc = vendorExtension == nikon::kVendorExtension ? "" : "microsoft.com: 1.0;";
            d.operations = operations;
            d.events = {ptp::kEventObjectAdded, ptp::kEventDevicePropChanged, ptp::kEventCaptureComplete, nikon::kObjectAddedInSdram,
                        nikon::kCaptureCompleteRecInSdram};
            d.properties = stdProps;
            d.captureFormats = {ptp::kFormatJpeg};
            d.imageFormats = {ptp::kFormatJpeg, ptp::kFormatUndefined};
            d.manufacturer = manufacturer, d.model = model, d.deviceVersion = firmware, d.serial = serial;
            data(ptp::packDeviceInfo(d));
            return {ptp::kOk, {}};
        }
        case nikon::kGetVendorPropCodes: {
            ptp::Writer w;
            w.u16array(vendorProps);
            data(w.take());
            return {ptp::kOk, {}};
        }
        case ptp::kGetDevicePropDesc:
            if (!props.contains(code)) return {ptp::kDevicePropNotSupported, {}};
            data(ptp::packPropDesc(described(code)));
            return {ptp::kOk, {}};
        case ptp::kGetDevicePropValue: {
            if (!props.contains(code)) return {ptp::kDevicePropNotSupported, {}};
            const auto p = described(code);
            ptp::Writer w;
            if (p.type == ptp::kString) w.str(p.text);
            else if (p.type == ptp::kUint128) w.u64(static_cast<uint64_t>(p.current)).u64(0);
            else if (p.type & 0x4000) w.u32(0);
            else w.value(p.type, p.current);
            data(w.take());
            return {ptp::kOk, {}};
        }
        case ptp::kSetDevicePropValue: {
            if (busyOnSet > 0) {
                --busyOnSet;
                return {ptp::kDeviceBusy, {}};
            }
            if (!props.contains(code)) return {ptp::kDevicePropNotSupported, {}};
            const auto p = described(code);
            if (!p.settable()) return {ptp::kAccessDenied, {}};
            if (ptp::typeSize(p.type) == 0 || out.size() != ptp::typeSize(p.type)) return {0x201B, {}};   // invalid format
            const int64_t v = ptp::Reader(out).value(p.type);
            if (p.form == F::Enum && std::ranges::find(p.values, v) == p.values.end()) return {ptp::kInvalidDevicePropValue, {}};
            if (code == nikon::kLiveViewZoom && !liveView) return {nikon::kNotLiveView, {}};
            props[code].current = v;
            ++sets;
            events_.push_back({now, ptp::kEventDevicePropChanged, code});
            return {ptp::kOk, {}};
        }
        case nikon::kDeviceReady: return {now < busyUntil_ ? ptp::kDeviceBusy : ptp::kOk, {}};
        case nikon::kGetEvent: {
            std::vector<ptp::Event> due;
            if (!silentEvents)
                for (auto it = events_.begin(); it != events_.end();) {
                    if (it->at > now) {
                        ++it;
                        continue;
                    }
                    due.push_back({0, it->code, {it->param}});
                    it = events_.erase(it);
                }
            data(nikon::packEvents(due));
            return {ptp::kOk, {}};
        }
        case nikon::kChangeCameraMode: controlMode = p0 == 1; return {ptp::kOk, {}};
        case nikon::kStartLiveView: {
            const uint32_t blocked = prohibitNow() & ~nikon::kProhibitLensRetracting;
            const bool toMemory = props.at(nikon::kRecordingMedia).current == nikon::kMediaMemory;
            if (blocked || (liveNeedsMemory && !toMemory) || (liveNeedsControlMode && !controlMode)) return {nikon::kInvalidStatus, {}};
            liveView = true;
            ++liveStarts;
            busyUntil_ = now + std::chrono::milliseconds(liveStartMs);
            framesSinceStart_ = 0;
            notYetLeft_ = liveNotYet;
            props[nikon::kLiveViewZoom].current = 0;   // a fresh live view shows the whole frame
            lastBlob_.clear();
            return {ptp::kOk, {}};
        }
        case nikon::kEndLiveView:
            if (!liveView) return {nikon::kNotLiveView, {}};
            liveView = false;
            ++liveEnds;
            return {ptp::kOk, {}};
        case nikon::kGetLiveViewImg: {
            const uint16_t over = endsWithInvalidStatus ? nikon::kInvalidStatus : nikon::kNotLiveView;
            if (!liveView) return {over, {}};
            if (now < busyUntil_) return {ptp::kDeviceBusy, {}};
            if (notYetLeft_ > 0) {
                --notYetLeft_;
                return {ptp::kDeviceBusy, {}};
            }
            if (const int ends = liveEndsAfter.load(); ends != 0 && framesSinceStart_ >= std::max(ends, 0)) {   // by itself: a timer, or warmth
                liveView = false;
                return {over, {}};
            }
            if (liveFrameMs > 0 && !lastBlob_.empty() && now - lastFrameAt_ < std::chrono::milliseconds(liveFrameMs)) {
                data(lastBlob_);   // nothing new yet: the same frame again
                return {ptp::kOk, {}};
            }
            const int n = ++liveFrames;
            ++framesSinceStart_;
            // the header: the frame's size as big-endian words at its start (as public notes on it have them), the
            // rest of no meaning here; then the JPEG
            std::vector<uint8_t> blob(liveHeader, 0);
            const uint8_t start[] = {static_cast<uint8_t>(liveWidth >> 8), static_cast<uint8_t>(liveWidth), static_cast<uint8_t>(liveHeight >> 8),
                                     static_cast<uint8_t>(liveHeight)};
            std::copy_n(start, std::min(sizeof start, blob.size()), blob.begin());
            if (decoyInHeader && blob.size() >= 48) {
                const uint8_t decoy[] = {0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x02, 0xFF, 0xD9};
                std::copy(std::begin(decoy), std::end(decoy), blob.begin() + 32);
            }
            const auto jpeg = jpegOf(liveWidth, liveHeight, n, static_cast<int>(props.at(nikon::kLiveViewZoom).current));
            blob.insert(blob.end(), jpeg.begin(), jpeg.end());
            lastBlob_ = blob;
            lastFrameAt_ = now;
            data(std::move(blob));
            return {ptp::kOk, {}};
        }
        case nikon::kInitiateCaptureRecInMedia:
            if (mediaParamRefused) return {ptp::kParameterNotSupported, {}};
            return capture(params.size() > 1 && params[1] == nikon::kToMemory);
        case nikon::kInitiateCaptureRecInSdram:
        case nikon::kAfCaptureSdram: return capture(true);
        case ptp::kGetObjectInfo:
        case ptp::kGetObject: {
            if (p0 != nikon::kSdramObject || objects_.empty() || objects_.front().readyAt > now) return {ptp::kInvalidObjectHandle, {}};
            auto& o = objects_.front();
            if (op == ptp::kGetObjectInfo) {
                ptp::ObjectInfo info;
                info.storageId = 0;   // (not on a store: in the camera's memory)
                info.format = o.format;
                info.compressedSize = static_cast<uint32_t>(o.data.size());
                info.imageWidth = static_cast<uint32_t>(o.w), info.imageHeight = static_cast<uint32_t>(o.h);
                info.imageBitDepth = o.format == ptp::kFormatJpeg ? 24 : 14;
                info.filename = std::format("DSC_{:04}.{}", o.shot, o.format == ptp::kFormatJpeg ? "JPG" : "NEF");
                data(ptp::packObjectInfo(info));
                return {ptp::kOk, {}};
            }
            data(o.data);
            if (keepsAfterDownload) {
                o.downloaded = true;   // held until it is told to let go
            } else {
                objects_.pop_front();
                announce(now);   // the JPEG after the raw file
            }
            return {ptp::kOk, {}};
        }
        case nikon::kDelImageSdram:
            if (p0 != nikon::kSdramObject || objects_.empty()) return {ptp::kInvalidObjectHandle, {}};
            objects_.pop_front();
            announce(now);
            return {ptp::kOk, {}};
        default: return {changesCard(op) ? ptp::kOk : ptp::kOperationNotSupported, {}};
    }
}

// ---------------------------------------------------------------- source

std::vector<ptp::DeviceSource::Entry> NikonSource::list() {
    std::vector<Entry> out;
    for (std::size_t i = 0; i < cams.size(); ++i) out.push_back({std::format("fake-nikon:{}", i), cams[i]->model, problem});
    return out;
}

std::unique_ptr<ptp::Transport> NikonSource::open(const std::string& id) {
    auto& cam = *cams.at(std::stoul(id.substr(11)));
    switch (via) {
        case Via::Wpd: return std::make_unique<ptp::wpd::WpdTransport>(std::make_unique<WpdDevice>(cam));
        case Via::Usb: return std::make_unique<ptp::UsbTransport>(std::make_unique<UsbPipe>(cam));
        default: return directTransport(cam);
    }
}

}  // namespace fake
