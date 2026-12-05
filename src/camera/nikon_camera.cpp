#include "camera/nikon_camera.hpp"

#include "camera/jpeg_luma.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <set>

namespace slopcap {

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

const double kNone = std::numeric_limits<double>::quiet_NaN();

ptp::DeviceSource* g_source = nullptr;

ptp::DeviceSource& source() { return g_source ? *g_source : systemNikonDevices(); }

std::mutex g_openMutex;
std::set<std::string> g_open;   ///< the cameras open in this program, by id

/// When the camera doesn't list its shutter speeds: the usual third-stop series (the camera refuses what it lacks).
std::vector<int64_t> standardShutter(uint16_t prop) {
    std::vector<int64_t> out;
    for (int d : {4000, 3200, 2500, 2000, 1600, 1250, 1000, 800, 640, 500, 400, 320, 250, 200, 160, 125, 100, 80, 60, 50, 40, 30, 25, 20,
                  15, 13, 10, 8, 6, 5, 4, 3})
        out.push_back(nikon::shutterValue(prop, 1, d));
    for (int s : {4, 5, 6, 8, 10, 13, 16, 20, 25, 30, 40, 50, 60, 80, 100, 130, 150, 200, 250, 300})
        out.push_back(nikon::shutterValue(prop, s, 10));
    return out;
}

std::vector<int64_t> standardIso() {
    return {100, 125, 160, 200, 250, 320, 400, 500, 640, 800, 1000, 1250, 1600, 2000, 2500, 3200, 4000, 5000, 6400};
}

}  // namespace

ptp::DeviceSource& systemNikonDevices() {
    // Still Image interfaces only: Nikon makes other USB devices (film scanners), and none of them is ever written to
    static ptp::SystemDevices s(nikon::kUsbVendor, false, "Nikon camera");
    return s;
}

void setNikonDeviceSource(ptp::DeviceSource* s) { g_source = s; }

std::vector<ptp::DeviceSource::Entry> NikonCamera::list() { return source().list(); }

void NikonCamera::Claim::take(const std::string& device) {
    std::lock_guard l(g_openMutex);
    if (!g_open.insert(device).second)
        throw CameraError("this Nikon is already open in SlopCap (as its live view or its test pictures): one of the two at a time");
    id = device;
}

NikonCamera::Claim::~Claim() {
    if (id.empty()) return;
    std::lock_guard l(g_openMutex);
    g_open.erase(id);
}

NikonCamera::NikonCamera(Mode mode, std::string_view which) : mode_(mode) {
    const auto all = list();
    const auto* e = ptp::pick(all, which);
    if (!e)
        throw CameraError(which.empty() ? "no Nikon camera found (connected by USB and switched on?)" : std::format("no Nikon camera {}", which));
    claim_.take(e->id);
    t_ = source().open(e->id);
    s_ = std::make_unique<nikon::Session>(*t_);
    const auto& dev = s_->connect();   // (a device that isn't a Nikon camera is left alone from here)
    model_ = dev.model.empty() ? e->model : dev.model;
    info_.vendor = "Nikon";
    info_.serial = dev.serial.empty() ? model_ : dev.serial;
    info_.bayer = Bayer::None;   // the luminance of the JPEG
    info_.bins = {1};
    info_.bitDepths = {8};
    jpeg::Size size;
    if (mode_ == Mode::LiveView) {
        if (!s_->canLiveView())
            throw CameraError(std::format("{} doesn't offer live view over USB (it lists no StartLiveView operation){}", model_,
                                          s_->canCaptureToMemory() ? ": its test pictures can still be used (nikon-stills)" : ""));
        s_->startLiveView();
        for (const auto& n : s_->notes()) cameraLog(model_ + ": " + n);
        loadSettings();
        // one frame for the size
        const auto t0 = Clock::now();
        for (;;) {
            const auto f = s_->liveView();
            if (f.status == nikon::LiveFrame::Status::Ok) {
                size = jpeg::size(f.jpeg());
                break;
            }
            if (f.status == nikon::LiveFrame::Status::Ended || Clock::now() - t0 > 10s) {
                const auto why = s_->prohibit();
                throw CameraError(std::format("{} gave no live view picture (camera answered {}{})", model_, nikon::responseText(f.response),
                                              why && *why ? "; " + nikon::prohibitText(*why) : ""));
            }
            std::this_thread::sleep_for(20ms);
        }
        info_.model = model_ + " live view";
        // (no pixel size: how much sky a live view pixel covers depends on the zoom, and isn't known for any of them)
    } else {
        if (!s_->canCaptureToMemory()) s_->shoot(1s);   // (sends nothing: it throws, saying why in the words every such refusal has)
        loadSettings();
        s_->dropHeld();   // (a picture some program before us left in the camera's memory would be taken for our first)
        // the size: as the camera's Image size setting has it; failing that, of one picture
        std::optional<std::pair<int, int>> wh;
        if (s_->hasProp(nikon::kImageSize)) {
            try {
                if (const auto d = s_->describe(nikon::kImageSize)) wh = nikon::parseImageSize(d->text);
            } catch (const ptp::LinkError&) {
                throw;
            } catch (const ptp::Error&) {   // (a description that doesn't parse: a picture tells)
            }
        }
        if (wh) {
            size = {wh->first, wh->second};
        } else {
            const auto shot = s_->shoot(shotTimeout());
            const auto* jpg = shot ? shot->jpeg() : nullptr;
            if (!jpg) throw CameraError(std::format("{} sent no JPEG: set its image quality to JPEG, or to NEF + JPEG (not NEF alone)", model_));
            size = jpeg::size(jpg->data);
        }
        info_.model = model_;
        info_.stills = true;
        if (const double mm = nikon::sensorWidthMm(model_); mm > 0) info_.pixelUm = mm * 1000 / size.width;
    }
    info_.sensorWidth = size.width;
    info_.sensorHeight = size.height;
    roi_ = {0, 0, size.width, size.height, 1};
}

NikonCamera::~NikonCamera() {
    try {
        stopStream();
        std::lock_guard io(io_);
        s_->restore();   // live view ended, and what starting it changed put back
    } catch (const std::exception&) {   // (unplugged: nothing to put back)
    }
}

// ---------------------------------------------------------------- settings

double NikonCamera::shown(const Setting& s, int64_t raw) {
    switch (s.kind) {
        case Kind::Exposure: {
            const auto t = nikon::shutterSeconds(s.code, raw);
            return t ? *t * 1e6 : kNone;
        }
        case Kind::Iso: return static_cast<double>(raw);
        case Kind::Aperture: return static_cast<double>(raw) / 100;
        case Kind::Compensation: return static_cast<double>(raw) / 1000;
        case Kind::Zoom: {   // the camera's levels, counted from 0 (what each magnifies by isn't known)
            const auto it = std::ranges::find(s.values, raw);
            return it == s.values.end() ? kNone : static_cast<double>(it - s.values.begin());
        }
    }
    return kNone;
}

int64_t NikonCamera::nearest(const Setting& s, double value) {
    const bool stops = s.kind == Kind::Exposure || s.kind == Kind::Iso;   // these two go by ratio
    return *std::ranges::min_element(s.values, {}, [&](int64_t raw) {
        const double v = shown(s, raw);
        return stops ? std::abs(std::log(v) - std::log(value)) : std::abs(v - value);
    });
}

void NikonCamera::loadSettings() {
    std::vector<Setting> found;
    auto add = [&](Kind kind, const char* name, uint16_t code) {
        if (!s_->hasProp(code)) return;
        std::optional<ptp::PropDesc> d;
        try {
            d = s_->describe(code);
        } catch (const ptp::LinkError&) {
            throw;
        } catch (const ptp::Error&) {   // a description that doesn't parse: the control is left out
        }
        if (!d || ptp::typeSize(d->type) == 0) return;
        if (kind == Kind::Aperture && d->current == 0) return;   // no lens that reports one (a telescope)
        Setting s{kind, name, code, d->type, {}, d->current, false};
        if (d->form == ptp::PropDesc::Form::Enum) {
            s.values = d->values;
        } else if (d->form == ptp::PropDesc::Form::Range && d->step > 0 && d->max >= d->min && (d->max - d->min) / d->step < 512) {
            for (int64_t v = d->min; v <= d->max; v += d->step) s.values.push_back(v);
        }
        if (kind == Kind::Zoom) {
            std::ranges::sort(s.values);
        } else {
            std::erase_if(s.values, [&](int64_t v) { return std::isnan(shown(s, v)); });   // (bulb, time: not an exposure to set)
            std::ranges::sort(s.values, {}, [&](int64_t v) { return shown(s, v); });
        }
        s.values.erase(std::unique(s.values.begin(), s.values.end()), s.values.end());
        if (s.values.empty()) {
            if (kind == Kind::Exposure) s.values = standardShutter(code);
            else if (kind == Kind::Iso) s.values = standardIso();
            else if (kind == Kind::Zoom) return;   // nothing to choose from
            else s.values = {d->current};
        }
        found.push_back(std::move(s));
    };
    // Nikon's own shutter speed property is exact; PTP's counts in 1/10000 s and can only round the short ones
    add(Kind::Exposure, "Exposure", s_->hasProp(nikon::kShutterSpeed) ? nikon::kShutterSpeed : nikon::kExposureTime);
    add(Kind::Iso, "ISO", nikon::kExposureIndex);
    add(Kind::Aperture, "Aperture", nikon::kFNumber);
    add(Kind::Compensation, "Compensation", nikon::kExposureBias);
    if (mode_ == Mode::LiveView) add(Kind::Zoom, "Zoom", nikon::kLiveViewZoom);
    {
        std::lock_guard l(state_);
        settings_ = std::move(found);
    }
    readSettings();
}

void NikonCamera::readSettings() const {
    std::vector<Setting> now;
    int64_t program;
    {
        std::lock_guard l(state_);
        now = settings_;
        program = program_;
    }
    auto describe = [&](uint16_t code) -> std::optional<ptp::PropDesc> {
        try {
            return s_->describe(code);
        } catch (const ptp::LinkError&) {
            throw;
        } catch (const ptp::Error&) {   // (the last value stands)
            return std::nullopt;
        }
    };
    for (auto& s : now)
        if (const auto d = describe(s.code)) {
            s.current = d->current;
            s.writable = d->settable() && s.values.size() > 1;   // (the camera says so: not with the mode dial off M, say)
        }
    if (s_->hasProp(nikon::kExposureProgram))
        if (const auto d = describe(nikon::kExposureProgram)) program = d->current;
    std::lock_guard l(state_);
    for (std::size_t i = 0; i < settings_.size() && i < now.size(); ++i) {
        settings_[i].current = now[i].current;
        settings_[i].writable = now[i].writable;
    }
    program_ = program;
    settingsAt_ = Clock::now();
}

void NikonCamera::refreshSettings() const {
    {
        std::lock_guard l(state_);
        if (streaming_ || Clock::now() - settingsAt_ < 1s) return;   // (while streaming the worker keeps them fresh)
    }
    std::lock_guard io(io_);
    try {
        readSettings();
    } catch (const std::exception&) {   // (the last values stand; the next frame says what is wrong)
    }
}

const NikonCamera::Setting* NikonCamera::find(std::string_view name) const {
    const auto it = std::ranges::find_if(settings_, [&](const Setting& s) { return name == s.name; });
    return it == settings_.end() ? nullptr : &*it;
}

std::chrono::milliseconds NikonCamera::shotTimeout() const {
    std::lock_guard l(state_);
    const auto* e = find("Exposure");
    const double us = e ? shown(*e, e->current) : kNone;
    const double s = std::isnan(us) ? 30 : us / 1e6;
    return std::chrono::milliseconds(static_cast<int64_t>((2 * s + 15) * 1000));   // (long-exposure noise reduction doubles it)
}

std::vector<ControlInfo> NikonCamera::controls() const {
    refreshSettings();
    std::lock_guard l(state_);
    std::vector<ControlInfo> out;
    for (const auto& s : settings_) {
        ControlInfo c{s.name, shown(s, s.values.front()), shown(s, s.values.back()), 0, std::nullopt, s.writable, false};
        if (s.kind == Kind::Zoom) c.step = 1, c.defaultValue = 0.0;
        out.push_back(std::move(c));
    }
    if (mode_ == Mode::Stills) out.push_back({"Interval", 0, 600, 1, 0.0, true, false});
    return out;
}

std::optional<double> NikonCamera::control(std::string_view name) const {
    if (name == "Interval" && mode_ == Mode::Stills) {
        std::lock_guard l(state_);
        return interval_;
    }
    {
        std::lock_guard l(state_);
        if (!find(name)) return std::nullopt;
    }
    refreshSettings();
    std::lock_guard l(state_);
    const auto* s = find(name);
    const double v = shown(*s, s->current);
    return std::isnan(v) ? std::nullopt : std::optional(v);   // (bulb: no number)
}

void NikonCamera::setControl(std::string_view name, double value) {
    if (name == "Interval" && mode_ == Mode::Stills) {
        if (!(value >= 0 && value <= 600)) throw CameraError("Interval out of range 0..600 s");
        std::lock_guard l(state_);
        interval_ = value;
        cv_.notify_all();   // a pause under way follows the new value
        return;
    }
    std::optional<Setting> mine;
    {
        std::lock_guard l(state_);
        if (const auto* f = find(name)) mine = *f;
    }
    if (!mine) throw CameraError(std::format("{} has no control {}", info_.model, name));
    const Setting& s = *mine;
    const bool stops = s.kind == Kind::Exposure || s.kind == Kind::Iso;
    if (!std::isfinite(value) || (stops && !(value > 0))) throw CameraError(std::format("{} must be more than 0", name));
    const int64_t target = nearest(s, value);
    ++waitingForIo_;   // the worker lets this in between two frames
    std::lock_guard io(io_);
    --waitingForIo_;
    const uint16_t r = s_->set(s.code, s.type, target);
    if (r != ptp::kOk) {
        std::string hint;
        if (s.kind == Kind::Exposure || s.kind == Kind::Aperture) {
            std::lock_guard l(state_);
            if (program_ != nikon::kManualExposure)
                hint = std::format(" (its mode dial is on {}: turn it to M)", nikon::formatValue(nikon::kExposureProgram, program_));
        }
        throw CameraError(std::format("{}: the camera answered {}{}", name, nikon::responseText(r), hint));
    }
    const int64_t got = s_->value(s.code, s.type).value_or(target);   // (the camera may have settled on a neighbour)
    std::lock_guard l(state_);
    for (auto& kept : settings_)
        if (kept.code == s.code) kept.current = got;
    if (s.kind == Kind::Zoom) zoomWanted_ = target;
}

Roi NikonCamera::roi() const {
    std::lock_guard l(state_);
    return roi_;
}

void NikonCamera::setRoi(const Roi& r) {
    if (streaming_) throw CameraError("stop the stream before changing the ROI");
    if (r.bin != 1) throw CameraError(std::format("bin {} not supported", r.bin));
    if (r.width <= 0 || r.height <= 0 || r.x < 0 || r.y < 0 || r.x + r.width > info_.sensorWidth || r.y + r.height > info_.sensorHeight)
        throw CameraError(std::format("ROI {}x{}+{}+{} outside the {}x{} picture", r.width, r.height, r.x, r.y, info_.sensorWidth,
                                      info_.sensorHeight));
    std::lock_guard l(state_);
    roi_ = r;
}

void NikonCamera::setBitDepth(int bits) {
    if (bits != 8) throw CameraError(std::format("{}-bit output not supported (the JPEG's luminance is 8-bit)", bits));
}

// ---------------------------------------------------------------- frames

void NikonCamera::startStream() {
    if (streaming_) return;
    {
        std::lock_guard l(state_);
        fresh_ = false;
        error_.clear();
        sequence_ = dropped_ = 0;
        streaming_ = true;
    }
    stop_ = false;
    thread_ = std::thread([this] { mode_ == Mode::LiveView ? liveWorker() : stillsWorker(); });
}

void NikonCamera::stopStream() {
    if (!streaming_) return;
    {
        std::lock_guard l(state_);
        stop_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
    std::lock_guard l(state_);
    streaming_ = false;
}

void NikonCamera::fail(const std::string& why) {
    {
        std::lock_guard l(state_);
        error_ = why;
    }
    cv_.notify_all();
}

void NikonCamera::liveWorker() {
    using Status = nikon::LiveFrame::Status;
    auto nap = [this](std::chrono::milliseconds t) {   // cut short by stopStream()
        std::unique_lock l(state_);
        cv_.wait_for(l, t, [this] { return stop_.load(); });
    };
    int failures = 0, fruitless = 0;   // errors in a row; live view started again with no frame since
    bool ended = false;
    std::optional<Clock::time_point> endedAt;
    auto lastFrame = Clock::now(), lastEvents = Clock::now(), lastRead = Clock::now();
    std::vector<uint8_t> last;   // the JPEG delivered last: asked sooner than it has a new one, a camera may send it again
    while (!stop_) {
        while (waitingForIo_ > 0 && !stop_) std::this_thread::sleep_for(2ms);
        if (stop_) break;
        nikon::LiveFrame f;
        try {
            std::lock_guard io(io_);
            if (ended) {
                // The camera left live view by itself: it does after a while, and when it gets warm. Started again,
                // tried for as long as the patience lasts when the camera won't yet (cooling down).
                if (!endedAt) endedAt = Clock::now();
                if (!saidRestart_) {
                    saidRestart_ = true;
                    cameraLog(std::format("{}: the camera ended live view by itself (it does after a while, or when it gets warm); "
                                          "starting it again",
                                          model_));
                }
                s_->startLiveView([this] { return stop_.load(); });
                std::optional<Setting> zoom;
                {
                    std::lock_guard l(state_);
                    if (const auto* z = find("Zoom"); z && zoomWanted_) zoom = *z;
                }
                if (zoom) s_->set(zoom->code, zoom->type, *zoomWanted_);   // (a fresh live view shows the whole frame)
                ended = false;
                endedAt.reset();
                ++restarts_;
                lastFrame = Clock::now();
                if (++fruitless > 5) return fail(std::format("{} keeps leaving live view as soon as it is started", model_));
                continue;
            }
            // The camera's events, a few times a second: its queue is short, and they say when a setting was changed
            // on the camera itself. The settings are read again then, and every few seconds anyway.
            if (Clock::now() - lastEvents > 250ms) {
                lastEvents = Clock::now();
                bool changed = false;
                for (const auto& e : s_->events()) changed = changed || e.code == ptp::kEventDevicePropChanged;
                if (changed || Clock::now() - lastRead > 3s) {
                    readSettings();
                    lastRead = Clock::now();
                }
            }
            f = s_->liveView();
            // (no frames for a while, and the camera says live view is off: ended, by another answer than the usual)
            if (f.status == Status::Ended || (f.status == Status::NotYet && Clock::now() - lastFrame > 3s && !s_->liveViewOn())) {
                ended = true;
                continue;
            }
        } catch (const ptp::LinkError& e) {   // the link itself: the camera is gone
            return fail(e.what());
        } catch (const std::exception& e) {
            if (ended) {
                if (Clock::now() - *endedAt > std::chrono::milliseconds(patienceMs_.load())) return fail(e.what());
                nap(std::chrono::milliseconds(std::clamp(patienceMs_.load() / 20, 5, 1000)));
            } else {
                if (++failures >= 10) return fail(e.what());
                nap(50ms);
            }
            continue;
        }
        if (f.status != Status::Ok) {
            if (Clock::now() - lastFrame > 10s)
                return fail(std::format("{} sends no live view pictures (camera answered {})", model_, nikon::responseText(f.response)));
            nap(5ms);
            continue;
        }
        // The same bytes as last time: most likely the same frame, sent again because nothing newer was ready. But a
        // dark sky can make every frame the same to the last byte, so one is let through ten times a second all the
        // same: a picture that doesn't change is not a camera that has stopped.
        const auto j = f.jpeg();
        if (j.size() == last.size() && std::equal(j.begin(), j.end(), last.begin()) && Clock::now() - lastFrame < 100ms) {
            nap(2ms);
            continue;
        }
        jpeg::Size size;
        try {
            size = jpeg::decodeLuma(j, luma_);
        } catch (const std::exception& e) {
            if (++failures >= 10) return fail(e.what());
            continue;
        }
        last.assign(j.begin(), j.end());
        failures = fruitless = 0;
        lastFrame = Clock::now();
        deliver(size.width, size.height, std::nullopt);
    }
}

void NikonCamera::stillsWorker() {
    int failures = 0;
    bool first = true;
    while (!stop_) {
        {   // the pause between pictures (a new interval set meanwhile counts from the same start)
            std::unique_lock l(state_);
            const auto from = Clock::now();
            while (!first && !stop_ && interval_ > 0) {
                const auto until = from + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(interval_));
                if (Clock::now() >= until) break;
                cv_.wait_until(l, until);
            }
        }
        first = false;
        while (waitingForIo_ > 0 && !stop_) std::this_thread::sleep_for(5ms);
        if (stop_) break;
        std::optional<nikon::Shot> shot;
        const auto timeout = shotTimeout();
        try {
            std::lock_guard io(io_);
            shot = s_->shoot(timeout, [this] { return stop_.load(); });
            if (shot) readSettings();
        } catch (const ptp::LinkError& e) {   // the link itself: the camera is gone
            return fail(e.what());
        } catch (const nikon::CardOnly& e) {   // it would be the card: never tried again
            return fail(e.what());
        } catch (const std::exception& e) {
            if (++failures >= 3) return fail(e.what());
            continue;
        }
        if (!shot) break;
        const auto* j = shot->jpeg();
        if (!j) return fail(std::format("{} sent no JPEG: set its image quality to JPEG, or to NEF + JPEG (not NEF alone)", model_));
        jpeg::Size size;
        try {
            size = jpeg::decodeLuma(j->data, luma_);
        } catch (const std::exception& e) {
            if (++failures >= 3) return fail(e.what());
            continue;
        }
        failures = 0;
        deliver(size.width, size.height, shot->triggered);
    }
}

void NikonCamera::deliver(int width, int height, std::optional<Clock::time_point> exposureStart) {
    std::unique_lock l(state_);
    const Roi r = roi_;
    // the ROI out of the picture (a picture of another size, the camera's settings changed: what overlaps)
    frame_.assign(static_cast<std::size_t>(r.width) * static_cast<std::size_t>(r.height), 0);
    for (int y = 0; y < r.height && r.y + y < height; ++y) {
        const int n = std::min(r.width, width - r.x);
        if (n > 0)
            std::memcpy(frame_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(r.width),
                        luma_.data() + static_cast<std::size_t>(r.y + y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(r.x),
                        static_cast<std::size_t>(n));
    }
    if (fresh_) ++dropped_;   // the last one was never read
    frameInfo_ = {};
    frameInfo_.sequence = sequence_++;
    frameInfo_.timestamp = std::chrono::system_clock::now();
    if (exposureStart) {   // a picture: the end of its exposure, counted from the trigger
        const auto* e = find("Exposure");
        const double us = e ? shown(*e, e->current) : kNone;
        frameInfo_.timestamp += std::chrono::duration_cast<std::chrono::system_clock::duration>(
            std::chrono::duration<double, std::micro>(std::isnan(us) ? 0 : us) - (Clock::now() - *exposureStart));
        frameInfo_.exposureStart = exposureStart;
    }
    frameInfo_.roi = r;
    frameInfo_.bitDepth = 8;
    frameInfo_.bytes = frame_.size();
    fresh_ = true;
    l.unlock();
    cv_.notify_all();
}

ReadResult NikonCamera::readFrame(std::span<std::byte> dst, FrameInfo& out, std::chrono::milliseconds timeout) {
    if (!streaming_) throw CameraError("stream not started");
    std::unique_lock l(state_);
    if (!cv_.wait_for(l, timeout, [this] { return fresh_ || !error_.empty(); })) return ReadResult::Timeout;
    if (!fresh_) throw CameraError(error_);
    if (dst.size() < frame_.size()) throw CameraError("destination buffer smaller than one frame");
    std::memcpy(dst.data(), frame_.data(), frame_.size());
    out = frameInfo_;
    fresh_ = false;
    return ReadResult::Ok;
}

uint64_t NikonCamera::droppedFrames() const {
    std::lock_guard l(state_);
    return dropped_;
}

}  // namespace slopcap
