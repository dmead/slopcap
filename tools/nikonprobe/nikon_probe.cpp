#include "nikon_probe.hpp"

#include "analysis/focus.hpp"
#include "camera/jpeg_luma.hpp"
#include "camera/nikon_ptp.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <format>
#include <map>
#include <memory>
#include <optional>
#include <thread>

namespace nikonprobe {

namespace ptp = slopcap::ptp;
namespace nikon = slopcap::nikon;
using sonyprobe::hex4;
using sonyprobe::hexBytes;
using sonyprobe::kb;

const sonyprobe::Maker& maker() {
    static const sonyprobe::Maker m{
        "Nikon", nikon::kUsbVendor, "Close Nikon's own programs (Camera Control Pro, NX Studio, Nikon Transfer) and the Photos app's import",
        "the camera is on (an older body: its Setup menu > USB set to MTP/PTP, not Mass Storage)",
        "shows up as a disk, which the probe can't use: on the camera, Setup menu > USB > MTP/PTP (not Mass Storage), then plug it in again."};
    return m;
}

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

double msSince(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

/// "0x9201 StartLiveView", or the code alone where it has no name here.
std::string named(uint16_t code, const char* (*name)(uint16_t)) {
    const char* n = name(code);
    return n ? hex4(code) + " " + n : hex4(code);
}

Json namedList(const std::vector<uint16_t>& v, const char* (*name)(uint16_t)) {
    Json a = Json::array();
    for (auto c : v) a.push(named(c, name));
    return a;
}

std::string label(uint16_t prop) {
    const char* n = nikon::propName(prop);
    return n ? n : hex4(prop);
}

/// Whether a string property's text may go into the report. A camera's strings hold its owner's name, a comment, a
/// network's name: only the one that is known to be none of those.
bool textAllowed(uint16_t prop) { return prop == nikon::kImageSize; }

const char* formName(ptp::PropDesc::Form f) {
    switch (f) {
        case ptp::PropDesc::Form::Range: return "range";
        case ptp::PropDesc::Form::Enum: return "enum";
        default: return "none";
    }
}

/// GetDeviceInfo's dataset up to its last string, the serial number.
std::vector<uint8_t> withoutSerial(const std::vector<uint8_t>& raw) {
    try {
        ptp::Reader r(raw);
        r.u16(), r.u32(), r.u16(), r.str(), r.u16();
        for (int i = 0; i < 5; ++i) r.u16array();
        for (int i = 0; i < 3; ++i) r.str();
        return {raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(r.pos())};
    } catch (const ptp::Error&) {
        return {};
    }
}

Json propJson(const ptp::PropDesc& p, const std::vector<uint8_t>& raw) {
    Json j = Json::object();
    j["code"] = hex4(p.code);
    j["name"] = label(p.code);
    j["type"] = hex4(p.type);
    j["getSet"] = p.getSet;
    j["form"] = formName(p.form);
    if (p.type == ptp::kString) {
        if (textAllowed(p.code)) {
            j["currentText"] = p.text;
            Json v = Json::array();
            for (const auto& s : p.texts) v.push(s);
            if (!p.texts.empty()) j["valuesText"] = std::move(v);
        } else {
            j["currentText"] = std::format("(text left out: {} characters)", p.text.size());
        }
        return j;   // (and not its bytes, which are the text)
    }
    j["current"] = p.current;
    j["currentText"] = nikon::formatValue(p.code, p.current);
    j["factory"] = p.factory;
    if (p.form == ptp::PropDesc::Form::Range) {
        j["min"] = p.min;
        j["max"] = p.max;
        j["step"] = p.step;
    }
    if (p.form == ptp::PropDesc::Form::Enum) {
        Json v = Json::array(), vt = Json::array();
        for (auto x : p.values) v.push(x), vt.push(nikon::formatValue(p.code, x));
        j["values"] = std::move(v);
        j["valuesText"] = std::move(vt);
    }
    j["raw"] = hexBytes(raw);
    return j;
}

Json eventJson(const ptp::Event& e) {
    Json j = Json::object();
    j["atMs"] = e.atMs;
    j["code"] = named(e.code, nikon::eventName);
    Json p = Json::array();
    for (auto x : e.params) p.push(std::format("0x{:X}", x));
    j["params"] = std::move(p);
    return j;
}

/// What a property can be set to: its list, or its range counted out (a short one), in the camera's order.
std::vector<int64_t> choices(const ptp::PropDesc& d) {
    if (d.form == ptp::PropDesc::Form::Enum) return d.values;
    std::vector<int64_t> v;
    if (d.form == ptp::PropDesc::Form::Range && d.step > 0 && d.max >= d.min && (d.max - d.min) / d.step < 64)
        for (int64_t x = d.min; x <= d.max; x += d.step) v.push_back(x);
    return v;
}

}  // namespace

Json run(ptp::Transport& raw, const Options& o, std::ostream& log, std::vector<File>& files) {
    sonyprobe::Tracer t(raw);
    Json cam = Json::object();
    Json steps = Json::array();
    Json polled = Json::array();   // the camera's own event queue, as it was read along the way
    auto s = std::make_unique<nikon::Session>(t);
    bool nikonConnected = false;
    auto poll = [&] {
        auto ev = s->events();
        for (const auto& e : ev) polled.push(eventJson(e));
        return ev;
    };
    // After a transaction got stuck: the transport's recovery (over USB: cancel, take in what is left, PTP's own
    // reset, a new session), a new Nikon session on it; then the next check.
    auto recover = [&](Json& rec) {
        log << "  recovering (cancel, take in what's left, USB reset, new session): ";
        std::string how;
        bool ok = t.recover(&how);
        if (!how.empty()) rec["recovery"] = how;
        if (ok && nikonConnected) {
            try {
                s = std::make_unique<nikon::Session>(t);
                s->connect();
            } catch (const std::exception& e) {
                ok = false;
                rec["recoverError"] = e.what();
            }
        }
        rec["recovered"] = ok;
        log << (ok ? "done\n" : "failed\n");
        if (!how.empty()) log << "    (" << how << ")\n";
        return ok;
    };
    auto step = [&](const std::string& what, auto&& fn) {
        const auto t0 = Clock::now();
        Json rec = Json::object();
        rec["step"] = what;
        bool ok = true, stuck = false;
        try {
            fn(rec);
        } catch (const ptp::LinkError& e) {
            ok = false, stuck = true;
            rec["error"] = e.what();
            log << "  " << what << ": FAILED: " << e.what() << "\n";
        } catch (const std::exception& e) {
            ok = false;
            rec["error"] = e.what();
            log << "  " << what << ": FAILED: " << e.what() << "\n";
        }
        rec["ok"] = ok;
        rec["ms"] = msSince(t0);
        if (stuck) recover(rec);
        steps.push(std::move(rec));
        return ok;
    };
    auto finish = [&] {
        Json ev = Json::array();
        for (const auto& e : t.events()) ev.push(eventJson(e));
        cam["events"] = std::move(ev);   // those the transport read (the interrupt pipe, over USB)
        cam["polledEvents"] = std::move(polled);
        cam["steps"] = std::move(steps);
        cam["trace"] = t.take();
    };
    cam["transport"] = t.kind();

    // ---- who it is
    ptp::DeviceInfo di;
    if (!step("device info (GetDeviceInfo)", [&](Json&) {
            const auto data = ptp::receive(t, ptp::kGetDeviceInfo, {}, "GetDeviceInfo");
            di = ptp::parseDeviceInfo(data);
            Json d = Json::object();
            d["manufacturer"] = di.manufacturer;
            d["model"] = di.model;
            d["firmware"] = di.deviceVersion;
            d["serial"] = o.keepSerial ? di.serial : std::format("(left out: {} characters)", di.serial.size());
            d["standardVersion"] = di.standardVersion;
            d["vendorExtensionId"] = std::format("0x{:08X}", di.vendorExtensionId);
            d["vendorExtensionVersion"] = di.vendorExtensionVersion;
            d["vendorExtensionDesc"] = di.vendorExtensionDesc;
            d["functionalMode"] = di.functionalMode;
            d["operations"] = namedList(di.operations, nikon::operationName);
            d["events"] = namedList(di.events, nikon::eventName);
            d["properties"] = namedList(di.properties, nikon::propName);
            d["captureFormats"] = sonyprobe::codes(di.captureFormats);
            d["imageFormats"] = sonyprobe::codes(di.imageFormats);
            d["raw"] = hexBytes(o.keepSerial ? data : withoutSerial(data));
            cam["deviceInfo"] = std::move(d);
            log << std::format("  camera: {} {}, firmware {}\n", di.manufacturer, di.model, di.deviceVersion);
            log << std::format("  PTP vendor extension 0x{:X}{}; {} operations, {} events, {} properties listed\n", di.vendorExtensionId,
                               di.vendorExtensionId == nikon::kVendorExtension ? " (Nikon)"
                               : di.vendorExtensionId == nikon::kMicrosoftExtension ? " (Microsoft's: speaking MTP)" : "",
                               di.operations.size(), di.events.size(), di.properties.size());
        })) {
        finish();
        return cam;
    }

    // ---- a Nikon? (nothing but GetDeviceInfo has been sent until this says so)
    if (!step("a Nikon, and its own property list (GetVendorPropCodes)", [&](Json& r) {
            s->connect();
            nikonConnected = true;
            r["vendorProperties"] = namedList(s->vendorProps(), nikon::propName);
        })) {
        log << "  nothing more is asked of it.\n";
        finish();
        return cam;
    }
    {
        Json can = Json::object();
        can["liveView"] = s->canLiveView();
        can["pictureIntoMemory"] = s->canCaptureToMemory();
        Json how = Json::array();
        std::string ways;
        for (uint16_t op : {nikon::kInitiateCaptureRecInMedia, nikon::kInitiateCaptureRecInSdram, nikon::kAfCaptureSdram})
            if (s->has(op)) how.push(named(op, nikon::operationName)), ways += std::string(ways.empty() ? "" : ", ") + nikon::operationName(op);
        can["pictureOperations"] = std::move(how);
        can["polledEvents"] = s->has(nikon::kGetEvent);
        can["deviceReady"] = s->has(nikon::kDeviceReady);
        can["dropFromMemory"] = s->has(nikon::kDelImageSdram);
        can["controlMode"] = s->has(nikon::kChangeCameraMode);
        cam["can"] = std::move(can);
        log << std::format("  {} more properties in its own list (GetVendorPropCodes{})\n", s->vendorProps().size(),
                           s->has(nikon::kGetVendorPropCodes) ? "" : ": not offered");
        log << std::format("  live view over USB: {}\n", s->canLiveView() ? "offered (StartLiveView, GetLiveViewImg)" : "NOT offered");
        log << std::format("  a picture into the camera's memory: {}\n",
                           ways.empty() ? "NOT offered (only onto the card: SlopCap won't take pictures with this body)" : "offered (" + ways + ")");
        log << std::format("  events by asking (GetEvent): {}; DeviceReady: {}; DelImageSDRAM: {}\n", s->has(nikon::kGetEvent) ? "yes" : "no",
                           s->has(nikon::kDeviceReady) ? "yes" : "no", s->has(nikon::kDelImageSdram) ? "yes" : "no");
    }

    // ---- every property: what it is now, what it can be
    std::map<uint16_t, ptp::PropDesc> descs;
    step("every property (GetDevicePropDesc)", [&](Json& r) {
        Json props = Json::array();
        int failed = 0;
        const auto t0 = Clock::now();
        for (uint16_t code : s->props()) {
            Json j;
            try {
                uint16_t response = 0;
                std::vector<uint8_t> bytes;
                if (const auto d = s->describe(code, &response, &bytes)) {
                    j = propJson(*d, bytes);
                    descs[code] = *d;
                } else {
                    j = Json::object();
                    j["code"] = hex4(code);
                    j["name"] = label(code);
                    j["answer"] = nikon::responseText(response);
                    ++failed;
                }
            } catch (const ptp::LinkError&) {
                throw;
            } catch (const std::exception& e) {   // one that doesn't parse: said, and on to the next
                j = Json::object();
                j["code"] = hex4(code);
                j["name"] = label(code);
                j["error"] = e.what();
                ++failed;
            }
            props.push(std::move(j));
        }
        cam["properties"] = std::move(props);
        r["read"] = descs.size();
        r["failed"] = failed;
        log << std::format("  {} properties read in {:.0f} ms{}\n", descs.size(), msSince(t0),
                           failed ? std::format("; {} not readable (see the report)", failed) : "");
    });
    auto show = [&](uint16_t code) {
        const auto it = descs.find(code);
        if (it == descs.end()) {
            if (s->hasProp(code)) log << std::format("    {:<28} (not readable)\n", label(code));
            else log << std::format("    {:<28} (not reported)\n", label(code));
            return;
        }
        const auto& p = it->second;
        const std::string value = p.type == ptp::kString ? (textAllowed(code) ? p.text : "(text)") : nikon::formatValue(code, p.current);
        log << std::format("    {:<28} {:<22} {}\n", label(code), value, p.settable() ? "can be set" : "read-only now");
    };
    for (uint16_t c : {nikon::kExposureProgram, nikon::kShutterSpeed, nikon::kExposureTime, nikon::kExposureIndex, nikon::kIsoAuto, nikon::kFNumber,
                       nikon::kExposureBias, nikon::kCompression, nikon::kImageSize, nikon::kFocusMode, nikon::kRecordingMedia, nikon::kLiveViewStatus,
                       nikon::kLiveViewProhibit, nikon::kLiveViewZoom, nikon::kLiveViewExposurePreview, nikon::kBatteryLevel, nikon::kAcPower})
        show(c);

    // ---- ready? and what it has to report
    step("ready, and its events (DeviceReady, GetEvent)", [&](Json& r) {
        const uint16_t ready = s->deviceReady();
        r["deviceReady"] = nikon::responseText(ready);
        const auto ev = poll();
        r["events"] = ev.size();
        log << std::format("  DeviceReady: {}; {} event(s) waiting\n", nikon::responseText(ready), ev.size());
    });

    // ---- the shutter speed and the ISO one notch along, and back
    const uint16_t shutterProp = s->hasProp(nikon::kShutterSpeed) ? nikon::kShutterSpeed : nikon::kExposureTime;
    if (o.setTest) {
        Json tests = Json::array();
        auto test = [&](uint16_t code) {
            Json j = Json::object();
            j["property"] = label(code);
            step(std::format("set {}", label(code)), [&](Json&) {
                const auto d = s->describe(code);
                if (!d) {
                    j["result"] = "not reported";
                    log << std::format("  set {}: the camera doesn't report it\n", label(code));
                    return;
                }
                const int64_t from = d->current;
                j["from"] = nikon::formatValue(code, from);
                j["getSet"] = d->getSet;
                // the next value in the camera's own list (the one before, at its end); for the shutter, a time
                auto usable = [&](int64_t v) { return v != from && (code != shutterProp || nikon::shutterSeconds(code, v)); };
                const auto list = choices(*d);
                const auto at = std::ranges::find(list, from);
                std::optional<int64_t> to;
                for (auto it = at == list.end() ? list.begin() : at + 1; it != list.end() && !to; ++it)
                    if (usable(*it)) to = *it;
                for (auto it = at; it != list.begin() && !to;)
                    if (usable(*--it)) to = *it;
                if (!to) {
                    j["result"] = "the camera lists no other value";
                    log << std::format("  set {}: the camera lists no other value than {}\n", label(code), nikon::formatValue(code, from));
                    return;
                }
                j["to"] = nikon::formatValue(code, *to);
                const auto t0 = Clock::now();
                const uint16_t r = s->set(code, d->type, *to);
                j["answer"] = nikon::responseText(r);
                j["ms"] = msSince(t0);
                const auto got = s->value(code, d->type);
                j["got"] = got ? nikon::formatValue(code, *got) : "(not readable)";
                // back, whatever came of it
                const uint16_t rb = s->set(code, d->type, from);
                const auto back = s->value(code, d->type);
                j["answerBack"] = nikon::responseText(rb);
                j["restored"] = back && *back == from;
                const bool moved = r == ptp::kOk && got && *got == *to;
                j["works"] = moved;
                log << std::format("  set {}: {} -> {}: camera answered {}, it reads {} ({:.0f} ms){}; put back: {}\n", label(code),
                                   nikon::formatValue(code, from), nikon::formatValue(code, *to), nikon::responseText(r),
                                   got ? nikon::formatValue(code, *got) : "nothing", msSince(t0),
                                   moved ? "" : d->settable() ? " - NOT taken" : " - not taken (the camera says it can't be set now: mode dial on M?)",
                                   back ? nikon::formatValue(code, *back) : "not readable");
            });
            tests.push(std::move(j));
        };
        test(shutterProp);
        test(nikon::kExposureIndex);
        cam["setTests"] = std::move(tests);
    }

    // ---- live view
    if (o.live) {
        Json lv = Json::object();
        lv["offered"] = s->canLiveView();
        if (!s->canLiveView()) {
            log << "  live view: not tried (the camera lists no StartLiveView / GetLiveViewImg)\n";
        } else {
            bool started = false;
            step("start live view (StartLiveView)", [&](Json& r) {
                lv["statusBefore"] = s->liveViewOn();
                if (const auto p = s->prohibit()) {
                    lv["prohibitedBefore"] = nikon::formatValue(nikon::kLiveViewProhibit, *p);
                    if (*p) log << std::format("  live view is prohibited now: {}\n", nikon::prohibitText(*p));
                }
                const auto t0 = Clock::now();
                s->startLiveView();
                started = true;
                r["startMs"] = msSince(t0);
                lv["startMs"] = msSince(t0);
                Json notes = Json::array();
                for (const auto& n : s->notes()) notes.push(n), log << "  note: " << n << "\n";
                lv["neededBesides"] = std::move(notes);
                lv["statusAfterStart"] = s->liveViewOn();
                log << std::format("  live view started in {:.0f} ms\n", msSince(t0));
            });
            int frames = 0;
            if (started)
                step(std::format("live view frames for {:g} s (GetLiveViewImg)", o.liveSeconds), [&](Json&) {
                    const auto t0 = Clock::now();
                    int requests = 0, distinct = 0, notYet = 0, restarts = 0;
                    double requestMs = 0;
                    std::map<uint16_t, int> answers;
                    std::vector<uint8_t> last;
                    auto lastPoll = t0;
                    while (msSince(t0) < o.liveSeconds * 1000) {
                        if (Clock::now() - lastPoll > 500ms) lastPoll = Clock::now(), poll();
                        const auto f0 = Clock::now();
                        const auto f = s->liveView();
                        requestMs += msSince(f0);
                        ++requests;
                        ++answers[f.response];
                        if (f.status == nikon::LiveFrame::Status::Ended) {
                            // by itself: after a time, or warm. When, and whether it starts again.
                            if (restarts == 0) {
                                lv["endedByItselfAfterS"] = msSince(t0) / 1000;
                                log << std::format("  live view ended by itself after {:.1f} s (camera answered {})\n", msSince(t0) / 1000,
                                                   nikon::responseText(f.response));
                            }
                            if (++restarts > 3) throw slopcap::CameraError("live view keeps ending");
                            s->startLiveView();
                            lv["startedAgain"] = true;
                            continue;
                        }
                        if (f.status != nikon::LiveFrame::Status::Ok) {
                            ++notYet;
                            std::this_thread::sleep_for(5ms);
                            continue;
                        }
                        const auto j = f.jpeg();
                        if (frames++ == 0) {
                            lv["firstFrameMs"] = msSince(t0);
                            lv["blobBytes"] = f.blob.size();
                            lv["headerBytes"] = f.jpegOffset;
                            lv["jpegBytes"] = f.jpegSize;
                            lv["bytesAfterJpeg"] = f.blob.size() - f.jpegOffset - f.jpegSize;
                            lv["header"] = hexBytes({f.blob.begin(), f.blob.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(f.jpegOffset, 1024))});
                            const auto sz = slopcap::jpeg::size(j);
                            lv["width"] = sz.width, lv["height"] = sz.height;
                            std::vector<uint8_t> luma;
                            const auto d0 = Clock::now();
                            slopcap::jpeg::decodeLuma(j, luma);
                            lv["decodeMs"] = msSince(d0);
                            files.push_back({"liveview.jpg", {j.begin(), j.end()}});
                            files.push_back({"liveview.bin", f.blob});
                            log << std::format("  live view frame: {} x {}, a header of {} bytes, then a JPEG of {}{}\n", sz.width, sz.height,
                                               f.jpegOffset, kb(f.jpegSize),
                                               f.blob.size() > f.jpegOffset + f.jpegSize ? std::format(", then {} more bytes", f.blob.size() - f.jpegOffset - f.jpegSize) : "");
                        }
                        if (j.size() != last.size() || !std::equal(j.begin(), j.end(), last.begin())) {
                            ++distinct;
                            last.assign(j.begin(), j.end());
                        }
                    }
                    const double secs = msSince(t0) / 1000;
                    lv["seconds"] = secs;
                    lv["requests"] = requests;
                    lv["frames"] = frames;
                    lv["differentFrames"] = distinct;
                    lv["notYet"] = notYet;
                    lv["framesPerSecond"] = secs > 0 ? distinct / secs : 0.0;
                    lv["msPerRequest"] = requests ? requestMs / requests : 0.0;
                    Json a = Json::object();
                    for (const auto& [code, n] : answers) a[nikon::responseText(code)] = n;
                    lv["answers"] = std::move(a);
                    if (frames)
                        log << std::format("  live view: {} answers in {:.1f} s, {} frames of which {} different: {:.1f} a second ({:.0f} ms a request)\n",
                                           requests, secs, frames, distinct, distinct / secs, requestMs / requests);
                    else
                        log << std::format("  live view: NO frame in {:.1f} s ({} requests)\n", secs, requests);
                });
            // ---- each zoom level: what the camera answers, and the frame it then sends
            if (started && frames && o.zoom && s->hasProp(nikon::kLiveViewZoom))
                step("live view zoom levels", [&](Json&) {
                    const auto d = s->describe(nikon::kLiveViewZoom);
                    if (!d) return;
                    auto levels = choices(*d);
                    if (levels.empty())
                        for (int64_t v = 0; v <= 7; ++v) levels.push_back(v);   // no list given: what the sources know of
                    Json zoom = Json::array();
                    std::string summary;
                    for (int64_t v : levels) {
                        Json z = Json::object();
                        z["value"] = v;
                        const uint16_t r = s->set(nikon::kLiveViewZoom, d->type, v);
                        z["answer"] = nikon::responseText(r);
                        const auto got = s->value(nikon::kLiveViewZoom, d->type);
                        if (got) z["reads"] = *got;
                        const bool taken = r == ptp::kOk && got && *got == v;
                        z["works"] = taken;
                        if (taken) {
                            std::this_thread::sleep_for(300ms);   // the camera's display catches up
                            const auto t0 = Clock::now();
                            while (msSince(t0) < 2000) {
                                const auto f = s->liveView();
                                if (f.status == nikon::LiveFrame::Status::Ended) break;
                                if (f.status != nikon::LiveFrame::Status::Ok) {
                                    std::this_thread::sleep_for(10ms);
                                    continue;
                                }
                                const auto j = f.jpeg();
                                const auto sz = slopcap::jpeg::size(j);
                                z["width"] = sz.width, z["height"] = sz.height;
                                z["jpegBytes"] = j.size();
                                z["headerBytes"] = f.jpegOffset;
                                z["header"] = hexBytes({f.blob.begin(), f.blob.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(f.jpegOffset, 64))});
                                files.push_back({std::format("liveview-zoom{}.jpg", v), {j.begin(), j.end()}});
                                summary += std::format(" {} ({} x {})", v, sz.width, sz.height);
                                break;
                            }
                        } else {
                            summary += std::format(" {} refused", v);
                        }
                        zoom.push(std::move(z));
                    }
                    const uint16_t back = s->set(nikon::kLiveViewZoom, d->type, d->current);
                    lv["zoomRestored"] = back == ptp::kOk;
                    lv["zoom"] = std::move(zoom);
                    log << "  live view zoom levels:" << summary << " (a picture of each beside the report)\n";
                });
            step("end live view (EndLiveView)", [&](Json& r) {
                const uint16_t end = s->endLiveView();
                r["answer"] = nikon::responseText(end);
                s->restore();   // what starting it changed, put back
                lv["statusAfterEnd"] = s->liveViewOn();
                if (const auto p = s->prohibit()) lv["prohibitedAfter"] = nikon::formatValue(nikon::kLiveViewProhibit, *p);
                poll();
                log << std::format("  live view ended: camera answered {}\n", nikon::responseText(end));
            });
        }
        cam["liveView"] = std::move(lv);
    }

    // ---- one picture, into the camera's memory, never onto its card
    if (o.shot) {
        Json pic = Json::object();
        pic["offered"] = s->canCaptureToMemory();
        if (!s->canCaptureToMemory()) {
            log << "  test picture: none taken (the camera lists no operation that takes one into its memory, and the card is left alone)\n";
        } else {
            step("a picture into the camera's memory", [&](Json&) {
                double secs = 30;
                if (const auto d = s->describe(shutterProp)) secs = nikon::shutterSeconds(shutterProp, d->current).value_or(30);
                const auto shot = s->shoot(std::chrono::milliseconds(static_cast<int64_t>((2 * secs + 15) * 1000)));
                if (!shot) throw slopcap::CameraError("no picture");
                pic["operation"] = named(shot->op, nikon::operationName);
                pic["triggerMs"] = shot->triggerMs;
                pic["busyMs"] = shot->busyMs;
                Json ev = Json::array();
                for (const auto& e : shot->events) ev.push(eventJson(e)), polled.push(eventJson(e));
                pic["events"] = std::move(ev);
                log << std::format("  test picture: taken with {}; the camera was busy for {:.2f} s\n", nikon::operationName(shot->op), shot->busyMs / 1000);
                Json objs = Json::array();
                int k = 0;
                for (const auto& ob : shot->objects) {
                    const bool isJpeg = ob.isJpeg();
                    Json x = Json::object();
                    x["handle"] = std::format("0x{:08X}", ob.handle);
                    x["format"] = isJpeg ? "JPEG" : ptp::formatName(ob.info.format);
                    x["bytes"] = ob.data.size();
                    x["infoSize"] = ob.info.compressedSize;
                    x["width"] = ob.info.imageWidth;
                    x["height"] = ob.info.imageHeight;
                    x["storageId"] = std::format("0x{:08X}", ob.info.storageId);
                    x["filename"] = ob.info.filename;
                    x["readyMs"] = ob.readyMs;
                    x["downloadMs"] = ob.downloadMs;
                    x["heldAfterDownload"] = ob.stillHeld;
                    x["droppedFromMemory"] = ob.freed ? nikon::responseText(ob.freed) : "not asked";
                    objs.push(std::move(x));
                    log << std::format("  test picture: {} {}, in the camera's memory {:.2f} s after the trigger, downloaded in {:.2f} s\n",
                                       isJpeg ? "JPEG" : ob.info.filename, kb(ob.data.size()), ob.readyMs / 1000, ob.downloadMs / 1000);
                    if (ob.stillHeld)
                        log << std::format("    the camera still held it after the download: its copy in the camera's memory dropped "
                                           "(DelImageSDRAM): camera answered {}\n",
                                           nikon::responseText(ob.freed));
                    else if (s->has(nikon::kDelImageSdram))
                        log << "    the camera had let go of its copy with the download\n";
                    const auto dot = ob.info.filename.rfind('.');
                    std::string ext = isJpeg ? "jpg" : dot == std::string::npos ? "bin" : ob.info.filename.substr(dot + 1);
                    std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    files.push_back({std::format("shot1{}.{}", k++ ? std::format("-{}", k) : "", ext), ob.data});
                }
                pic["objects"] = std::move(objs);
                if (const auto* jp = shot->jpeg()) {
                    std::vector<uint8_t> luma;
                    const auto d0 = Clock::now();
                    const auto sz = slopcap::jpeg::decodeLuma(jp->data, luma);
                    const double dms = msSince(d0);
                    const auto score = slopcap::analysis::scoreFrame(std::as_bytes(std::span(luma)), sz.width, sz.height, 8, slopcap::Bayer::None);
                    pic["decodeMs"] = dms;
                    pic["lumaWidth"] = sz.width;
                    pic["lumaHeight"] = sz.height;
                    pic["sharpness"] = score.channels ? score.ch[0].sharpness : 0.0;
                    log << std::format("  test picture: luminance {} x {} decoded in {:.2f} s; focus score {:.4g}\n", sz.width, sz.height, dms / 1000,
                                       score.channels ? score.ch[0].sharpness : 0.0);
                } else {
                    log << "  test picture: no JPEG among them (image quality set to NEF alone?)\n";
                }
            });
            step("what the camera's memory still holds", [&](Json& r) {
                if (const auto p = s->prohibit()) r["prohibited"] = nikon::formatValue(nikon::kLiveViewProhibit, *p);
                const int left = s->dropHeld();
                r["dropped"] = left;
                pic["leftInMemory"] = left;
                if (left) log << std::format("  {} more picture(s) were left in the camera's memory: dropped from it\n", left);
            });
        }
        cam["picture"] = std::move(pic);
    }

    // ---- as it was?
    step("the settings at the end", [&](Json& r) {
        Json end = Json::array();
        bool same = true;
        std::string changed;
        for (uint16_t code : {shutterProp, nikon::kExposureIndex, nikon::kRecordingMedia, nikon::kLiveViewStatus, nikon::kCompression}) {
            const auto before = descs.find(code);
            if (before == descs.end() || before->second.type == ptp::kString) continue;
            const auto now = s->describe(code);
            if (!now) continue;
            Json j = Json::object();
            j["name"] = label(code);
            j["before"] = nikon::formatValue(code, before->second.current);
            j["after"] = nikon::formatValue(code, now->current);
            end.push(std::move(j));
            if (now->current != before->second.current) same = false, changed += " " + label(code);
        }
        cam["atEnd"] = std::move(end);
        r["asBefore"] = same;
        poll();
        log << (same ? "  the camera's settings are as they were\n" : "  NOT as they were:" + changed + "\n");
    });
    finish();
    return cam;
}

}  // namespace nikonprobe
