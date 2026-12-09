// Nikon DSLRs: PTP's property descriptions, Nikon's extension (ready and busy, events, live view with its header, a
// picture into the camera's memory), the two camera backends and the probe, against the fake camera in
// tests/fakes/fake_nikon.* (no real Nikon has run any of this yet). Every test also checks that nothing was sent that
// could change the camera's card.
#include "camera/jpeg_luma.hpp"
#include "camera/nikon_camera.hpp"
#include "camera/nikon_ptp.hpp"
#include "camera/open_camera.hpp"
#include "camera/ptp_devices.hpp"
#include "camera/ptp_usb.hpp"
#include "camera/ptp_wpd.hpp"
#include "fakes/fake_nikon.hpp"
#include "fakes/jpeg_writer.hpp"
#include "nikon_probe.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>

using namespace slopcap;
using namespace std::chrono_literals;
using Catch::Matchers::ContainsSubstring;
using Status = nikon::LiveFrame::Status;
using Via = fake::NikonSource::Via;

namespace {

std::string errorOf(auto&& fn) {
    try {
        fn();
    } catch (const std::exception& e) {
        return e.what();
    }
    return "(no error)";
}

/// Nothing that could change a card was sent (but for the `cardWrites` pictures a test expects of a body that stores
/// on its card whatever it is told), and nothing at all beyond what nikon::Session is meant to send.
void checkGentle(const fake::NikonCam& cam, int cardWrites = 0) {
    CHECK(cam.destructive.load() == 0);
    CHECK(cam.cardWrites.load() == cardWrites);
    static const std::set<uint16_t> allowed = {
        ptp::kOpenSession,       ptp::kCloseSession,       ptp::kGetDeviceInfo,       ptp::kGetObjectInfo,       ptp::kGetObject,
        ptp::kGetDevicePropDesc, ptp::kGetDevicePropValue, ptp::kSetDevicePropValue,  nikon::kInitiateCaptureRecInSdram,
        nikon::kChangeCameraMode, nikon::kDelImageSdram,   nikon::kGetEvent,          nikon::kDeviceReady,       nikon::kGetVendorPropCodes,
        nikon::kAfCaptureSdram,  nikon::kStartLiveView,    nikon::kEndLiveView,       nikon::kGetLiveViewImg,    nikon::kInitiateCaptureRecInMedia};
    for (uint16_t op : cam.ops())
        if (!allowed.contains(op)) FAIL_CHECK("operation " << std::format("0x{:04X}", op) << " was sent to the camera");
}

int count(const fake::NikonCam& cam, uint16_t op) {
    const auto ops = cam.ops();
    return static_cast<int>(std::ranges::count(ops, op));
}

/// The fakes for one test: openCamera("nikon") and ("nikon-stills") find `cam`, through `via`.
struct Fixture {
    fake::NikonCam cam;
    fake::NikonSource source;
    int cardWrites = 0;   ///< what this test expects the card to have gained
    explicit Fixture(Via via = Via::Direct) {
        source.cams = {&cam};
        source.via = via;
        setNikonDeviceSource(&source);
    }
    ~Fixture() {
        setNikonDeviceSource(nullptr);
        checkGentle(cam, cardWrites);
    }
    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;
};

/// What the camera backends wrote to the application's log.
std::mutex g_logMutex;
std::vector<std::string> g_log;

struct LogCapture {
    LogCapture() {
        {
            std::lock_guard l(g_logMutex);
            g_log.clear();
        }
        setCameraLog([](const std::string& line) {
            std::lock_guard l(g_logMutex);
            g_log.push_back(line);
        });
    }
    ~LogCapture() { setCameraLog(nullptr); }
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;
    static std::vector<std::string> lines() {
        std::lock_guard l(g_logMutex);
        return g_log;
    }
};

/// Text with every run of blanks as one: the probe's columns, whatever their widths.
std::string squeezed(const std::string& s) {
    std::string out;
    for (char c : s)
        if (c != ' ' || out.empty() || out.back() != ' ') out += c;
    return out;
}

ControlInfo named(const std::vector<ControlInfo>& all, std::string_view name) {
    const auto it = std::ranges::find(all, name, &ControlInfo::name);
    REQUIRE(it != all.end());
    return *it;
}

int64_t speed(int numerator, int denominator) { return nikon::shutterValue(nikon::kShutterSpeed, numerator, denominator); }

/// A session on the fake, straight, already connected.
struct Direct {
    fake::NikonCam cam;
    std::unique_ptr<ptp::Transport> t = fake::directTransport(cam);
    nikon::Session s{*t, 2};
    int cardWrites = 0;
    ~Direct() { checkGentle(cam, cardWrites); }
};

}  // namespace

// ---------------------------------------------------------------- PTP's property descriptions

TEST_CASE("ptp: property descriptions of every type and form", "[nikon][ptp]") {
    using F = ptp::PropDesc::Form;
    {   // a number with its list
        ptp::PropDesc p;
        p.code = 0x500F, p.type = ptp::kUint16, p.getSet = 1, p.factory = 100, p.current = 800, p.form = F::Enum, p.values = {100, 200, 800};
        const auto back = ptp::parsePropDesc(ptp::packPropDesc(p));
        CHECK(back.code == 0x500F);
        CHECK(back.type == ptp::kUint16);
        CHECK(back.settable());
        CHECK(back.factory == 100);
        CHECK(back.current == 800);
        CHECK(back.form == F::Enum);
        CHECK(back.values == std::vector<int64_t>{100, 200, 800});
    }
    {   // a signed one with a range
        ptp::PropDesc p;
        p.code = 0x5010, p.type = ptp::kInt16, p.current = -1000, p.form = F::Range, p.min = -5000, p.max = 5000, p.step = 333;
        const auto back = ptp::parsePropDesc(ptp::packPropDesc(p));
        CHECK_FALSE(back.settable());
        CHECK(back.current == -1000);
        CHECK(back.min == -5000);
        CHECK(back.max == 5000);
        CHECK(back.step == 333);
    }
    {   // a string, with the strings it can be
        ptp::PropDesc p;
        p.code = 0x5003, p.type = ptp::kString, p.getSet = 1, p.text = "4928x3264", p.form = F::Enum, p.texts = {"4928x3264", "3696x2448"};
        const auto back = ptp::parsePropDesc(ptp::packPropDesc(p));
        CHECK(back.text == "4928x3264");
        CHECK(back.current == 0);
        CHECK(back.texts == std::vector<std::string>{"4928x3264", "3696x2448"});
        CHECK(back.values.empty());
    }
    {   // an array and a 128-bit number are read past
        ptp::PropDesc a;
        a.code = 0xD1FE, a.type = 0x4004;
        CHECK(ptp::parsePropDesc(ptp::packPropDesc(a)).current == 0);
        ptp::Writer w;
        w.u16(0xD1FE).u16(0x4004).u8(0).u32(0).u32(2).u16(7).u16(9).u8(0);   // its value: two elements
        CHECK(ptp::parsePropDesc(w.data()).current == 2);
        ptp::PropDesc big;
        big.code = 0xD1FD, big.type = ptp::kUint128, big.current = 7, big.form = F::Range, big.max = 9, big.step = 1;
        const auto back = ptp::parsePropDesc(ptp::packPropDesc(big));
        CHECK(back.current == 7);
        CHECK(back.max == 9);
        ptp::Writer arr128;
        arr128.u16(0xD1FC).u16(0x400A).u8(0).u32(0).u32(1).u64(1).u64(2).u8(0);
        CHECK(ptp::parsePropDesc(arr128.data()).current == 1);
    }
    {   // a camera that leaves the form out; forms and types nobody knows; a dataset cut short
        ptp::Writer w;
        w.u16(0x5001).u16(ptp::kUint8).u8(0).u8(50).u8(80);
        const auto p = ptp::parsePropDesc(w.data());
        CHECK(p.current == 80);
        CHECK(p.form == F::None);
        w.u8(9);
        CHECK_THROWS_AS(ptp::parsePropDesc(w.data()), ptp::Error);
        ptp::Writer odd;
        odd.u16(0xD000).u16(0x4FFF).u8(0).u32(0);
        CHECK_THROWS_AS(ptp::parsePropDesc(odd.data()), ptp::Error);
        CHECK_THROWS_AS(ptp::parsePropDesc(std::vector<uint8_t>{1, 0x50, 4}), ptp::Error);
    }
}

// ---------------------------------------------------------------- Nikon's extension: names and datasets

TEST_CASE("nikon: names, values and datasets", "[nikon]") {
    CHECK(nikon::responseText(nikon::kNotLiveView) == "0xA00B not in live view");
    CHECK(nikon::responseText(ptp::kDeviceBusy) == "0x2019 device busy");
    CHECK(nikon::responseText(0xA0FF) == "0xA0FF");
    for (uint16_t c : {0xA001, 0xA002, 0xA003, 0xA004, 0xA005, 0xA006, 0xA007, 0xA008, 0xA009, 0xA00A, 0xA00C, 0xA00E, 0xA021, 0xA022, 0xA200,
                       0xA201, 0xA202, 0xA204, 0xA207, 0xA208})
        CHECK(nikon::responseText(static_cast<uint16_t>(c)).size() > 7);
    CHECK(std::string(nikon::operationName(nikon::kStartLiveView)) == "StartLiveView");
    CHECK(std::string(nikon::operationName(ptp::kGetDeviceInfo)) == "GetDeviceInfo");
    CHECK_FALSE(nikon::operationName(0x9FFF));
    CHECK(std::string(nikon::eventName(nikon::kObjectAddedInSdram)) == "ObjectAddedInSDRAM");
    CHECK_FALSE(nikon::eventName(0xCFFF));
    CHECK(std::string(nikon::propName(nikon::kShutterSpeed)) == "Shutter speed");
    CHECK_FALSE(nikon::propName(0xDFFF));

    // shutter speeds: Nikon's own property, and PTP's in 1/10000 s
    CHECK(nikon::shutterSeconds(nikon::kShutterSpeed, speed(1, 250)) == Catch::Approx(0.004));
    CHECK(nikon::shutterSeconds(nikon::kShutterSpeed, speed(13, 10)) == Catch::Approx(1.3));
    CHECK(nikon::shutterSeconds(nikon::kExposureTime, 40) == Catch::Approx(0.004));
    for (int64_t special : {int64_t{0xFFFFFFFF}, int64_t{0xFFFFFFFE}, int64_t{0xFFFFFFFD}, int64_t{0}}) {
        CHECK_FALSE(nikon::shutterSeconds(nikon::kShutterSpeed, special));
        CHECK_FALSE(nikon::shutterSeconds(nikon::kExposureTime, special));
    }
    CHECK_FALSE(nikon::shutterSeconds(nikon::kShutterSpeed, 5));   // no numerator
    CHECK(nikon::shutterValue(nikon::kShutterSpeed, 1, 60) == (int64_t{1} << 16 | 60));
    CHECK(nikon::shutterValue(nikon::kExposureTime, 1, 60) == 167);
    CHECK(nikon::shutterValue(nikon::kExposureTime, 1, 40000) == 1);   // (nothing shorter can be said in 1/10000 s)
    CHECK(nikon::formatValue(nikon::kShutterSpeed, speed(1, 250)) == "1/250");
    CHECK(nikon::formatValue(nikon::kShutterSpeed, speed(30, 1)) == "30\"");
    CHECK(nikon::formatValue(nikon::kShutterSpeed, speed(13, 10)) == "1.3\"");
    CHECK(nikon::formatValue(nikon::kShutterSpeed, speed(10, 13)) == "1/1.3");
    CHECK(nikon::formatValue(nikon::kShutterSpeed, 0xFFFFFFFF) == "bulb");
    CHECK(nikon::formatValue(nikon::kShutterSpeed, 0xFFFFFFFE) == "flash sync speed");
    CHECK(nikon::formatValue(nikon::kShutterSpeed, 0xFFFFFFFD) == "time");
    CHECK(nikon::formatValue(nikon::kShutterSpeed, 7) == "0x7");
    CHECK(nikon::formatValue(nikon::kExposureTime, 40) == "0.004 s");
    CHECK(nikon::formatValue(nikon::kExposureTime, 0xFFFFFFFF) == "bulb");
    CHECK(nikon::formatValue(nikon::kExposureIndex, 800) == "ISO 800");
    CHECK(nikon::formatValue(nikon::kFNumber, 560) == "f/5.6");
    CHECK_THAT(nikon::formatValue(nikon::kFNumber, 0), ContainsSubstring("no lens"));
    CHECK(nikon::formatValue(nikon::kExposureBias, -333) == "-0.3 EV");
    CHECK(nikon::formatValue(nikon::kBatteryLevel, 80) == "80 %");
    CHECK(nikon::formatValue(nikon::kExposureProgram, 1) == "M");
    for (int64_t v : {2, 3, 4, 0x8010, 0x8011, 0x8012, 0x8013, 0x8014, 0x8015, 0x8016, 0x8017, 0x8018, 0x8019, 0x8050, 0x8051, 0x77})
        CHECK_FALSE(nikon::formatValue(nikon::kExposureProgram, v).empty());
    CHECK(nikon::formatValue(nikon::kCompression, 2) == "JPEG fine");
    for (int64_t v : {0, 1, 4, 5, 6, 7, 9}) CHECK_FALSE(nikon::formatValue(nikon::kCompression, v).empty());
    for (int64_t v : {1, 2, 0x8010, 0x8011, 0x8012, 0x8013, 0x77}) CHECK_FALSE(nikon::formatValue(nikon::kFocusMode, v).empty());
    CHECK(nikon::formatValue(nikon::kRecordingMedia, nikon::kMediaCard) == "card");
    CHECK(nikon::formatValue(nikon::kRecordingMedia, nikon::kMediaMemory) == "camera's memory");
    CHECK(nikon::formatValue(nikon::kRecordingMedia, 2) == "0x2");
    CHECK(nikon::formatValue(nikon::kLiveViewStatus, 1) == "on");
    CHECK(nikon::formatValue(nikon::kAcPower, 0) == "off");
    CHECK(nikon::formatValue(nikon::kIsoAuto, 3) == "0x3");
    CHECK(nikon::formatValue(nikon::kLiveViewZoom, 0) == "whole frame");
    CHECK(nikon::formatValue(nikon::kLiveViewZoom, 5) == "level 5");
    CHECK(nikon::formatValue(nikon::kLiveViewProhibit, 0) == "nothing");
    CHECK_THAT(nikon::formatValue(nikon::kLiveViewProhibit, nikon::kProhibitTooHot), ContainsSubstring("0x20000 (the camera is too warm)"));
    CHECK(nikon::formatValue(0xD0FF, 5) == "5");
    CHECK(nikon::formatValue(0xD0FF, 300) == "300 (0x12C)");

    CHECK(nikon::prohibitText(0).empty());
    CHECK_THAT(nikon::prohibitText(nikon::kProhibitNoCard | 1u << 8), ContainsSubstring("the battery is exhausted; pictures are set to go to the card"));
    CHECK_THAT(nikon::prohibitText(1u << 30), ContainsSubstring("reason 30"));
    for (int b : {2, 4, 5, 9, 12, 15, 18, 19, 20, 21, 22, 24, 31}) CHECK(nikon::prohibitText(1u << b).find("reason") == std::string::npos);

    CHECK(nikon::parseImageSize("4928x3264") == std::pair{4928, 3264});
    for (const char* bad : {"", "4928", "x3264", "4928x", "49a8x3264", "4928x32 64", "0x0", "99999999999x1", "1x99999999999"})
        CHECK_FALSE(nikon::parseImageSize(bad));
    CHECK(nikon::sensorWidthMm("D5100") == 23.6);
    CHECK(nikon::sensorWidthMm("D5") == 35.9);
    CHECK(nikon::sensorWidthMm("D700") == 35.9);
    CHECK(nikon::sensorWidthMm("COOLPIX P7000") == 0);
    CHECK(nikon::sensorWidthMm("D") == 0);

    // events: a count, then a code and a parameter each; no more than the data holds
    const std::vector<ptp::Event> ev = {{0, nikon::kObjectAddedInSdram, {nikon::kSdramObject}}, {0, ptp::kEventCaptureComplete, {}}};
    auto data = nikon::packEvents(ev);
    const auto back = nikon::parseEvents(data);
    REQUIRE(back.size() == 2);
    CHECK(back[0].code == nikon::kObjectAddedInSdram);
    CHECK(back[0].params == std::vector<uint32_t>{nikon::kSdramObject});
    CHECK(back[1].params == std::vector<uint32_t>{0});
    data[0] = 9;   // a count the data doesn't bear out
    CHECK(nikon::parseEvents(data).size() == 2);
    data.resize(data.size() - 3);
    CHECK(nikon::parseEvents(data).size() == 1);
    CHECK(nikon::parseEvents(std::vector<uint8_t>{1}).empty());

    // the JPEG in a live view frame, wherever its header ends
    std::vector<uint8_t> px(64 * 48, 90);
    const auto jpg = fake::encodeJpeg(px.data(), 64, 48);
    for (std::size_t header : {std::size_t{0}, std::size_t{128}, std::size_t{384}}) {
        std::vector<uint8_t> blob(header, 0);
        blob.insert(blob.end(), jpg.begin(), jpg.end());
        CHECK(nikon::locateJpeg(blob) == std::pair{header, jpg.size()});
    }
    std::vector<uint8_t> decoy(384, 0);   // a start marker by chance in the header: passed over
    decoy[100] = 0xFF, decoy[101] = 0xD8, decoy[102] = 0xFF, decoy[103] = 0xE0, decoy[104] = 0, decoy[105] = 2;
    decoy.insert(decoy.end(), jpg.begin(), jpg.end());
    CHECK(nikon::locateJpeg(decoy) == std::pair{std::size_t{384}, jpg.size()});
    CHECK(nikon::locateJpeg(std::vector<uint8_t>(384, 0)) == std::pair{std::size_t{0}, std::size_t{0}});
    std::vector<uint8_t> noEnd(jpg.begin(), jpg.begin() + 20);
    CHECK(nikon::locateJpeg(noEnd).second == 0);
    std::vector<uint8_t> markers = {0xFF, 0xD8, 0xFF, 0xD9, 0xFF, 0xD8, 0xFF, 0xD9};   // start and end, and no picture between
    CHECK(nikon::locateJpeg(markers).second == 0);

    nikon::ShotObject o;
    o.info.format = ptp::kFormatUndefined;
    o.data = {'M', 'M', 0, 42};
    CHECK_FALSE(o.isJpeg());
    o.data = {0xFF, 0xD8, 0xFF, 0xE1};   // a JPEG by its bytes, whatever the camera calls it
    CHECK(o.isJpeg());
}

// ---------------------------------------------------------------- who it is

TEST_CASE("nikon: a Nikon or not, and what it lists", "[nikon]") {
    {
        Direct d;
        const auto& dev = d.s.connect();
        CHECK(dev.model == "D5100");
        CHECK(d.s.has(nikon::kStartLiveView));
        CHECK(d.s.hasProp(nikon::kExposureIndex));
        CHECK(d.s.hasProp(nikon::kShutterSpeed));   // from the vendor's own list
        CHECK_FALSE(d.s.hasProp(0xD0FF));
        CHECK(d.s.vendorProps().size() == d.cam.vendorProps.size());
        CHECK(d.s.props().size() == d.cam.stdProps.size() + d.cam.vendorProps.size());
        CHECK(d.s.canLiveView());
        CHECK(d.s.canCaptureToMemory());
        CHECK(d.s.notes().empty());
    }
    {   // speaking MTP it gives Microsoft's extension: the manufacturer says whose it is
        Direct d;
        d.cam.vendorExtension = nikon::kMicrosoftExtension;
        d.cam.manufacturer = "NIKON CORPORATION";
        CHECK_NOTHROW(d.s.connect());
    }
    {   // another maker's camera: said so, and nothing more asked of it
        Direct d;
        d.cam.vendorExtension = 0x0000000B;
        d.cam.manufacturer = "Canon Inc.";
        d.cam.model = "EOS 600D";
        CHECK_THAT(errorOf([&] { d.s.connect(); }), ContainsSubstring("Canon Inc. EOS 600D is not a Nikon camera"));
        CHECK(d.cam.ops() == std::vector<uint16_t>{ptp::kGetDeviceInfo});
        CHECK_FALSE(d.s.canLiveView());
        d.cam.manufacturer.clear();
        d.cam.model.clear();
        CHECK_THAT(errorOf([&] { d.s.connect(); }), ContainsSubstring("this device is not a Nikon camera"));
    }
    {   // a body without the vendor's list, or whose list can't be had: DeviceInfo's properties stand
        Direct d;
        std::erase(d.cam.operations, nikon::kGetVendorPropCodes);
        d.s.connect();
        CHECK(d.s.vendorProps().empty());
        CHECK_FALSE(d.s.hasProp(nikon::kShutterSpeed));
        Direct refusing;
        refusing.cam.fail[nikon::kGetVendorPropCodes] = ptp::kGeneralError;
        refusing.s.connect();
        CHECK(refusing.s.props().size() == refusing.cam.stdProps.size());
        Direct overlapping;   // a property in both lists counts once
        overlapping.cam.vendorProps.push_back(nikon::kExposureIndex);
        overlapping.s.connect();
        CHECK(overlapping.s.vendorProps().size() == overlapping.cam.vendorProps.size() - 1);
    }
    {   // DeviceInfo itself refused
        Direct d;
        d.cam.fail[ptp::kGetDeviceInfo] = ptp::kGeneralError;
        CHECK_THAT(errorOf([&] { d.s.connect(); }), ContainsSubstring("camera information: camera answered 0x2002 general error"));
    }
}

// ---------------------------------------------------------------- properties

TEST_CASE("nikon: properties described, read and set", "[nikon]") {
    for (auto via : {Via::Direct, Via::Wpd, Via::Usb}) {
        INFO("through seam " << static_cast<int>(via));
        fake::NikonCam cam;
        fake::NikonSource source;
        source.cams = {&cam};
        source.via = via;
        {
            auto t = source.open("fake-nikon:0");
            nikon::Session s(*t, 2);
            s.connect();
            uint16_t response = 0;
            std::vector<uint8_t> raw;
            const auto d = s.describe(nikon::kShutterSpeed, &response, &raw);
            REQUIRE(d);
            CHECK(response == ptp::kOk);
            CHECK_FALSE(raw.empty());
            CHECK(d->type == ptp::kUint32);
            CHECK(d->current == speed(1, 250));
            CHECK(d->values.size() == 15);
            CHECK(d->settable());
            CHECK(s.describe(nikon::kImageSize)->text == "320x212");
            CHECK(s.describe(nikon::kImageSize)->texts.size() == 3);
            CHECK(s.describe(0xD1FD)->current == 7);    // a 128-bit one
            CHECK(s.describe(0xD1FE)->current == 0);    // an array
            CHECK_FALSE(s.describe(0xD0FF, &response));
            CHECK(response == ptp::kDevicePropNotSupported);

            CHECK(s.value(nikon::kExposureIndex, ptp::kUint16) == 800);
            CHECK(s.value(nikon::kExposureBias, ptp::kInt16) == 0);
            CHECK_FALSE(s.value(0xD0FF, ptp::kUint8, &response));
            CHECK(response == ptp::kDevicePropNotSupported);
            CHECK_FALSE(s.value(nikon::kImageSize, ptp::kString));   // (not a number)
            CHECK_FALSE(s.value(nikon::kExposureIndex, ptp::kUint32));   // (fewer bytes than that type has)

            CHECK(s.set(nikon::kShutterSpeed, ptp::kUint32, speed(1, 60)) == ptp::kOk);
            CHECK(cam.prop(nikon::kShutterSpeed) == speed(1, 60));
            CHECK(s.set(nikon::kExposureBias, ptp::kInt16, -1000) == ptp::kOk);
            CHECK(s.value(nikon::kExposureBias, ptp::kInt16) == -1000);
            CHECK(s.set(nikon::kExposureIndex, ptp::kUint16, 123) == ptp::kInvalidDevicePropValue);   // not one it has
            cam.busyOnSet = 3;   // busy for a moment: tried again
            CHECK(s.set(nikon::kExposureIndex, ptp::kUint16, 400) == ptp::kOk);
            CHECK(cam.prop(nikon::kExposureIndex) == 400);
            cam.busyOnSet = 100000;   // busy for good: its answer, after a second
            CHECK(s.set(nikon::kExposureIndex, ptp::kUint16, 800) == ptp::kDeviceBusy);
            cam.busyOnSet = 0;
            cam.manual = false;   // the mode dial off M
            CHECK_FALSE(s.describe(nikon::kShutterSpeed)->settable());
            CHECK(s.set(nikon::kShutterSpeed, ptp::kUint32, speed(1, 125)) == ptp::kAccessDenied);
            CHECK(s.set(nikon::kLiveViewZoom, ptp::kUint8, 2) == nikon::kNotLiveView);
            // only the few properties SlopCap has any business setting, and only numbers
            CHECK_THAT(errorOf([&] { s.set(nikon::kCompression, ptp::kUint8, 4); }), ContainsSubstring("is not one SlopCap sets"));
            CHECK_THAT(errorOf([&] { s.set(0x501E, ptp::kString, 0); }), ContainsSubstring("is not one SlopCap sets"));
            CHECK_THAT(errorOf([&] { s.set(nikon::kExposureIndex, ptp::kString, 0); }), ContainsSubstring("not a number"));
            CHECK(cam.prop(nikon::kCompression) == 2);
        }
        checkGentle(cam);
    }
    // a description that doesn't parse: an error of its own, not a wrong value
    struct Garbled final : ptp::Transport {
        ptp::Response transact(uint16_t op, std::span<const uint32_t>, ptp::Data, std::span<const uint8_t>, std::vector<uint8_t>* in) override {
            if (in) *in = op == ptp::kGetDeviceInfo ? ptp::packDeviceInfo(info) : std::vector<uint8_t>{1, 2, 3};
            return {ptp::kOk, {}};
        }
        std::string kind() const override { return "garbled"; }
        ptp::DeviceInfo info;
    } garbled;
    garbled.info.vendorExtensionId = nikon::kVendorExtension;
    garbled.info.operations = {nikon::kGetVendorPropCodes, nikon::kGetEvent};
    nikon::Session s(garbled);
    CHECK_NOTHROW(s.connect());   // (its vendor list doesn't parse either: left out)
    CHECK_THROWS_AS(s.describe(nikon::kExposureIndex), ptp::Error);
    CHECK(s.events().empty());
}

// ---------------------------------------------------------------- ready, busy, events

TEST_CASE("nikon: ready and busy, and the camera's events", "[nikon]") {
    Direct d;
    d.s.connect();
    CHECK(d.s.deviceReady() == ptp::kOk);
    CHECK(d.s.events().empty());

    // busy while the mirror goes up: asked until it isn't
    d.cam.liveStartMs = 150;
    d.s.startLiveView();
    CHECK(d.s.deviceReady() == ptp::kOk);   // (startLiveView waited)
    CHECK(count(d.cam, nikon::kDeviceReady) > 3);
    d.s.endLiveView();
    // still busy when the time is up, or when told to stop: its last answer
    d.cam.liveStartMs = 2000;
    const ptp::Response started = d.cam.handle(nikon::kStartLiveView, {}, ptp::Data::None, {}, nullptr);
    CHECK(started.ok());
    auto t0 = std::chrono::steady_clock::now();
    CHECK(d.s.waitReady(60ms) == ptp::kDeviceBusy);
    CHECK(std::chrono::steady_clock::now() - t0 < 1s);
    int asked = 0;
    CHECK(d.s.waitReady(10s, [&] { return ++asked > 2; }) == ptp::kDeviceBusy);
    d.cam.handle(nikon::kEndLiveView, {}, ptp::Data::None, {}, nullptr);
    // other answers are passed on; "busy with a silent release" counts as ready
    d.cam.fail[nikon::kDeviceReady] = nikon::kHardwareError;
    CHECK(d.s.waitReady(1s) == nikon::kHardwareError);
    d.cam.fail[nikon::kDeviceReady] = nikon::kSilentReleaseBusy;
    CHECK(d.s.deviceReady() == ptp::kOk);
    d.cam.fail[nikon::kDeviceReady] = nikon::kBulbReleaseBusy;
    CHECK(d.s.waitReady(30ms) == nikon::kBulbReleaseBusy);
    d.cam.fail.clear();

    // events: what was set, and what was changed on the camera itself
    d.s.events();
    CHECK(d.s.set(nikon::kExposureIndex, ptp::kUint16, 1600) == ptp::kOk);
    d.cam.setProp(nikon::kExposureBias, 333);
    const auto ev = d.s.events();
    REQUIRE(ev.size() == 2);
    CHECK(ev[0].code == ptp::kEventDevicePropChanged);
    CHECK(ev[0].params == std::vector<uint32_t>{nikon::kExposureIndex});
    CHECK(ev[1].params == std::vector<uint32_t>{nikon::kExposureBias});
    CHECK(ev[1].atMs > 0);
    CHECK(d.s.events().empty());   // read once
    d.cam.setProp(nikon::kExposureBias, 0);
    d.cam.fail[nikon::kGetEvent] = ptp::kGeneralError;
    CHECK(d.s.events().empty());

    // a body with neither operation: always ready, never any news
    Direct bare;
    std::erase(bare.cam.operations, nikon::kDeviceReady);
    std::erase(bare.cam.operations, nikon::kGetEvent);
    bare.s.connect();
    CHECK(bare.s.deviceReady() == ptp::kOk);
    CHECK(bare.s.waitReady(1s) == ptp::kOk);
    bare.cam.setProp(nikon::kExposureBias, 333);
    CHECK(bare.s.events().empty());
    CHECK(count(bare.cam, nikon::kDeviceReady) == 0);
    CHECK(count(bare.cam, nikon::kGetEvent) == 0);
}

// ---------------------------------------------------------------- live view

TEST_CASE("nikon: live view, with a header before the JPEG", "[nikon]") {
    Direct d;
    auto& cam = d.cam;
    auto& s = d.s;

    SECTION("frames, whatever the header's size") {
        for (std::size_t header : {std::size_t{384}, std::size_t{128}, std::size_t{0}}) {
            INFO("header of " << header << " bytes");
            cam.liveHeader = header;
            s.connect();
            CHECK_FALSE(s.liveViewOn());
            s.startLiveView();
            CHECK(s.liveViewOn());
            CHECK(cam.liveView.load());
            const auto f = s.liveView();
            REQUIRE(f.status == Status::Ok);
            CHECK(f.response == ptp::kOk);
            CHECK(f.jpegOffset == header);
            CHECK(f.blob.size() == header + f.jpegSize);
            const auto size = jpeg::size(f.jpeg());
            CHECK(size.width == cam.liveWidth);
            CHECK(size.height == cam.liveHeight);
            CHECK(s.endLiveView() == ptp::kOk);
            CHECK_FALSE(cam.liveView.load());
        }
        CHECK(cam.liveStarts.load() == 3);
        CHECK(cam.liveEnds.load() == 3);
        CHECK(cam.prop(nikon::kRecordingMedia) == nikon::kMediaCard);   // left alone: a card is in
        CHECK_FALSE(cam.controlMode.load());
        CHECK(s.notes().empty());
    }
    SECTION("a start marker in the header by chance") {
        cam.decoyInHeader = true;
        s.connect();
        s.startLiveView();
        const auto f = s.liveView();
        REQUIRE(f.status == Status::Ok);
        CHECK(f.jpegOffset == 384);
        std::vector<uint8_t> luma;
        CHECK(jpeg::decodeLuma(f.jpeg(), luma).width == cam.liveWidth);
    }
    SECTION("not yet, then frames; then ended by the camera, and started again") {
        cam.liveNotYet = 3;
        cam.liveEndsAfter = 2;
        s.connect();
        s.startLiveView();
        for (int i = 0; i < 3; ++i) {
            const auto f = s.liveView();
            CHECK(f.status == Status::NotYet);
            CHECK(f.response == ptp::kDeviceBusy);
        }
        CHECK(s.liveView().status == Status::Ok);
        CHECK(s.liveView().status == Status::Ok);
        const auto over = s.liveView();
        CHECK(over.status == Status::Ended);
        CHECK(over.response == nikon::kNotLiveView);
        CHECK_FALSE(s.liveViewOn());
        cam.liveNotYet = 0;
        s.startLiveView();
        CHECK(s.liveView().status == Status::Ok);
        CHECK(cam.liveStarts.load() == 2);
    }
    SECTION("ended, by the answer some bodies give for a frame that isn't ready") {
        cam.liveEndsAfter = 1;
        cam.endsWithInvalidStatus = true;
        s.connect();
        s.startLiveView();
        CHECK(s.liveView().status == Status::Ok);
        const auto f = s.liveView();
        CHECK(f.status == Status::NotYet);   // (it can't be told from "not ready" by the answer alone)
        CHECK(f.response == nikon::kInvalidStatus);
        CHECK_FALSE(s.liveViewOn());         // (but the camera says live view is off)
    }
    SECTION("a header and nothing after it") {
        struct HeaderOnly final : ptp::Transport {
            ptp::Response transact(uint16_t op, std::span<const uint32_t>, ptp::Data, std::span<const uint8_t>, std::vector<uint8_t>* in) override {
                if (in && op == ptp::kGetDeviceInfo) *in = ptp::packDeviceInfo(info);
                if (in && op == nikon::kGetLiveViewImg) in->assign(384, 0);
                return {ptp::kOk, {}};
            }
            std::string kind() const override { return "header only"; }
            ptp::DeviceInfo info;
        } t;
        t.info.vendorExtensionId = nikon::kVendorExtension;
        t.info.operations = {nikon::kStartLiveView, nikon::kGetLiveViewImg};
        nikon::Session bare(t, 2);
        bare.connect();
        bare.startLiveView();
        CHECK_FALSE(bare.liveViewOn());   // (it has no such property)
        CHECK_FALSE(bare.prohibit());
        const auto f = bare.liveView();
        CHECK(f.status == Status::NotYet);
        CHECK(f.jpegSize == 0);
        CHECK(bare.endLiveView() == ptp::kOk);   // (and no operation to end it with)
    }
    SECTION("prohibited, and why") {
        s.connect();
        cam.prohibit = nikon::kProhibitTooHot;
        CHECK_THAT(errorOf([&] { s.startLiveView(); }), ContainsSubstring("D5100 can't start live view: the camera is too warm"));
        cam.prohibit = 1u << 8 | 1u << 31;
        CHECK_THAT(errorOf([&] { s.startLiveView(); }), ContainsSubstring("the battery is exhausted; the exposure mode is not P, S, A or M"));
        CHECK(cam.liveStarts.load() == 0);
        CHECK(s.prohibit() == (1u << 8 | 1u << 31));
        cam.prohibit = nikon::kProhibitLensRetracting;   // this one alone doesn't stop it
        CHECK_NOTHROW(s.startLiveView());
        CHECK(cam.liveStarts.load() == 1);
    }
    SECTION("no card: pictures sent to the camera's memory while connected, and back after") {
        cam.card = false;
        s.connect();
        CHECK(s.prohibit() == nikon::kProhibitNoCard);
        s.startLiveView();
        CHECK(cam.prop(nikon::kRecordingMedia) == nikon::kMediaMemory);
        REQUIRE(s.notes().size() == 1);
        CHECK_THAT(s.notes()[0], ContainsSubstring("the camera's memory, not the card"));
        CHECK(s.liveView().status == Status::Ok);
        s.restore();
        CHECK_FALSE(cam.liveView.load());
        CHECK(cam.prop(nikon::kRecordingMedia) == nikon::kMediaCard);
        s.restore();   // (again: nothing left to put back)
        CHECK(cam.liveEnds.load() == 1);
    }
    SECTION("no card, and a destination the camera won't have changed, or describes unreadably: said as it is") {
        cam.card = false;
        cam.props[nikon::kRecordingMedia].getSet = 0;
        s.connect();
        CHECK_THAT(errorOf([&] { s.startLiveView(); }),
                   ContainsSubstring("D5100 can't start live view: pictures are set to go to the card, and there is no card"));
        cam.props[nikon::kRecordingMedia].form = static_cast<ptp::PropDesc::Form>(9);
        CHECK_THAT(errorOf([&] { s.startLiveView(); }), ContainsSubstring("there is no card"));
        cam.props[nikon::kRecordingMedia].form = ptp::PropDesc::Form::None;
        cam.props[nikon::kRecordingMedia].type = ptp::kString;
        CHECK_THAT(errorOf([&] { s.startLiveView(); }), ContainsSubstring("there is no card"));
        CHECK(s.notes().empty());
        CHECK(cam.liveStarts.load() == 0);
    }
    SECTION("a body that wants pictures sent to its memory first, card or no card") {
        cam.liveNeedsMemory = true;
        s.connect();
        s.startLiveView();
        CHECK(count(cam, nikon::kStartLiveView) == 2);   // refused once
        CHECK(cam.prop(nikon::kRecordingMedia) == nikon::kMediaMemory);
        CHECK(s.notes().size() == 1);
    }
    SECTION("a body that wants PC control mode first") {
        cam.liveNeedsControlMode = true;
        s.connect();
        s.startLiveView();
        CHECK(cam.controlMode.load());
        CHECK(cam.prop(nikon::kRecordingMedia) == nikon::kMediaMemory);   // (that was tried first)
        REQUIRE(s.notes().size() == 2);
        CHECK_THAT(s.notes()[1], ContainsSubstring("PC control mode"));
        s.restore();
        CHECK_FALSE(cam.controlMode.load());
        CHECK(cam.prop(nikon::kRecordingMedia) == nikon::kMediaCard);
    }
    SECTION("refused for good, and the reason the camera gives") {
        cam.fail[nikon::kStartLiveView] = nikon::kInvalidStatus;
        s.connect();
        CHECK_THAT(errorOf([&] { s.startLiveView(); }), ContainsSubstring("D5100 didn't start live view: camera answered 0xA004 invalid status"));
        CHECK(count(cam, nikon::kStartLiveView) == 3);   // plain, to its memory, in control mode
        s.restore();
        CHECK(cam.prop(nikon::kRecordingMedia) == nikon::kMediaCard);
        CHECK_FALSE(cam.controlMode.load());
    }
    SECTION("a body without it, and one that answers a frame with an error") {
        std::erase(cam.operations, nikon::kGetLiveViewImg);
        s.connect();
        CHECK_FALSE(s.canLiveView());
        CHECK_THAT(errorOf([&] { s.startLiveView(); }), ContainsSubstring("D5100 doesn't offer live view over USB"));
        CHECK(cam.liveStarts.load() == 0);
        cam.operations = fake::NikonCam().operations;
        s.connect();
        s.startLiveView();
        cam.fail[nikon::kGetLiveViewImg] = nikon::kHardwareError;
        CHECK_THAT(errorOf([&] { s.liveView(); }), ContainsSubstring("live view frame: camera answered 0xA001 hardware error"));
    }
    SECTION("live view already on when we come: taken over, and ended when we go") {
        cam.liveView = true;
        {
            nikon::Session taking(*d.t, 2);
            taking.connect();
            taking.startLiveView();
            CHECK(cam.liveStarts.load() == 0);
            REQUIRE(taking.notes().size() == 1);
            CHECK_THAT(taking.notes()[0], ContainsSubstring("already on"));
            CHECK(taking.liveView().status == Status::Ok);
        }
        CHECK_FALSE(cam.liveView.load());   // (the session's end put the camera back)
        CHECK(cam.liveEnds.load() == 1);
    }
    SECTION("unplugged: the link's own error, and nothing thrown when the session goes") {
        s.connect();
        s.startLiveView();
        cam.setUnplugged(true);
        CHECK_THROWS_AS(s.liveView(), ptp::LinkError);
    }
}

// ---------------------------------------------------------------- pictures

TEST_CASE("nikon: a picture into the camera's memory", "[nikon]") {
    Direct d;
    auto& cam = d.cam;
    auto& s = d.s;

    SECTION("taken, fetched, and its copy in the camera let go of") {
        s.connect();
        const auto before = std::chrono::steady_clock::now();
        const auto shot = s.shoot(5s);
        REQUIRE(shot);
        CHECK(shot->op == nikon::kInitiateCaptureRecInMedia);
        CHECK(shot->triggered >= before);
        CHECK(shot->busyMs > 5);
        REQUIRE(shot->objects.size() == 1);
        const auto& o = shot->objects[0];
        CHECK(o.handle == nikon::kSdramObject);
        CHECK(o.info.filename == "DSC_0001.JPG");
        CHECK(o.info.imageWidth == 320);
        CHECK(o.isJpeg());
        CHECK_FALSE(o.stillHeld);   // the download had emptied the camera's memory already
        CHECK(o.freed == 0);        // so nothing was told to drop
        REQUIRE(shot->jpeg());
        std::vector<uint8_t> y;
        CHECK(jpeg::decodeLuma(shot->jpeg()->data, y).width == cam.width);
        CHECK(std::ranges::any_of(shot->events, [](const ptp::Event& e) { return e.code == nikon::kObjectAddedInSdram; }));
        CHECK(cam.inMemory() == 0);
        // the parameters: no autofocus, into the camera's memory
        CHECK(cam.shots.load() == 1);
        CHECK(s.shoot(5s)->objects[0].info.filename == "DSC_0002.JPG");
        CHECK(s.dropHeld() == 0);
    }
    SECTION("a body that keeps the picture until told to let go") {
        cam.keepsAfterDownload = true;
        s.connect();
        auto shot = s.shoot(5s);
        REQUIRE(shot);
        CHECK(shot->objects[0].stillHeld);
        CHECK(shot->objects[0].freed == ptp::kOk);
        CHECK(cam.inMemory() == 0);
        CHECK(s.shoot(5s));
        CHECK(cam.shots.load() == 2);
    }
    SECTION("the newer operation refused: the older one, and it is remembered") {
        cam.mediaParamRefused = true;
        s.connect();
        auto shot = s.shoot(5s);
        REQUIRE(shot);
        CHECK(shot->op == nikon::kInitiateCaptureRecInSdram);
        CHECK(s.shoot(5s)->op == nikon::kInitiateCaptureRecInSdram);
        CHECK(count(cam, nikon::kInitiateCaptureRecInMedia) == 1);   // not asked a second time
    }
    SECTION("only the one that focuses first") {
        std::erase(cam.operations, nikon::kInitiateCaptureRecInMedia);
        std::erase(cam.operations, nikon::kInitiateCaptureRecInSdram);
        s.connect();
        CHECK(s.shoot(5s)->op == nikon::kAfCaptureSdram);
    }
    SECTION("a body that can only store on its card: refused, nothing sent") {
        for (uint16_t op : {nikon::kInitiateCaptureRecInMedia, nikon::kInitiateCaptureRecInSdram, nikon::kAfCaptureSdram}) std::erase(cam.operations, op);
        s.connect();
        CHECK_FALSE(s.canCaptureToMemory());
        const auto before = cam.ops().size();
        CHECK_THROWS_AS(s.shoot(5s), nikon::CardOnly);
        CHECK_THAT(errorOf([&] { s.shoot(5s); }), ContainsSubstring("D5100 lists no way to take a picture into its own memory over USB, only onto its card"));
        CHECK(cam.ops().size() == before);
        CHECK(cam.shots.load() == 0);
    }
    SECTION("every way into its memory refused: no other is tried") {
        cam.mediaParamRefused = true;
        std::erase(cam.operations, nikon::kInitiateCaptureRecInSdram);
        std::erase(cam.operations, nikon::kAfCaptureSdram);
        s.connect();
        CHECK_THROWS_AS(s.shoot(5s), nikon::CardOnly);
        CHECK_THAT(errorOf([&] { s.shoot(5s); }), ContainsSubstring("refused to take a picture into its own memory"));
        CHECK(cam.shots.load() == 0);
    }
    SECTION("a body that stores on its card whatever it is told: one picture, left where it is, and no more") {
        cam.storesOnCard = true;
        d.cardWrites = 1;
        s.connect();
        CHECK_THAT(errorOf([&] { s.shoot(5s); }), ContainsSubstring("D5100 stored the picture on its card, not in its memory"));
        CHECK_FALSE(s.canCaptureToMemory());
        CHECK_THROWS_AS(s.shoot(5s), nikon::CardOnly);
        CHECK_THAT(errorOf([&] { s.shoot(5s); }), ContainsSubstring("stores its pictures on its card even when told to use its memory"));
        CHECK(cam.shots.load() == 1);
        CHECK(cam.cardWrites.load() == 1);
    }
    SECTION("raw and JPEG: both fetched; raw alone: no JPEG among them") {
        cam.quality = fake::NikonCam::Quality::RawPlusJpeg;
        s.connect();
        auto shot = s.shoot(5s);
        REQUIRE(shot);
        REQUIRE(shot->objects.size() == 2);
        CHECK(shot->objects[0].info.filename == "DSC_0001.NEF");
        CHECK_FALSE(shot->objects[0].isJpeg());
        REQUIRE(shot->jpeg());
        CHECK(shot->jpeg()->info.filename == "DSC_0001.JPG");
        CHECK(cam.inMemory() == 0);
        cam.quality = fake::NikonCam::Quality::RawOnly;
        shot = s.shoot(10s);
        REQUIRE(shot);
        CHECK(shot->objects.size() == 1);
        CHECK_FALSE(shot->jpeg());
    }
    SECTION("busy for a moment, out of focus, refused") {
        cam.busyOnTrigger = 4;
        s.connect();
        CHECK(s.shoot(5s));
        CHECK(count(cam, nikon::kInitiateCaptureRecInMedia) == 5);
        cam.outOfFocus = true;
        CHECK_THAT(errorOf([&] { s.shoot(5s); }), ContainsSubstring("D5100 couldn't focus: set its focus mode to manual"));
        cam.outOfFocus = false;
        cam.fail[nikon::kInitiateCaptureRecInMedia] = nikon::kHardwareError;
        CHECK_THAT(errorOf([&] { s.shoot(5s); }), ContainsSubstring("take a picture: camera answered 0xA001 hardware error"));
        cam.fail.clear();
        cam.fail[nikon::kDeviceReady] = nikon::kOutOfFocus;   // said only once the camera has tried
        CHECK_THAT(errorOf([&] { s.shoot(5s); }), ContainsSubstring("couldn't focus"));
        std::this_thread::sleep_for(60ms);   // (the fake made a picture all the same: dropped before the next)
        cam.fail[nikon::kDeviceReady] = nikon::kHardwareError;
        CHECK_THAT(errorOf([&] { s.shoot(5s); }), ContainsSubstring("the picture failed: camera answered 0xA001 hardware error"));
        std::this_thread::sleep_for(60ms);
        cam.fail.clear();
        CHECK(s.shoot(5s));
        CHECK(cam.inMemory() == 0);
    }
    SECTION("no picture comes; a shot abandoned, and its picture not taken for the next") {
        cam.noPicture = true;
        s.connect();
        CHECK_THAT(errorOf([&] { s.shoot(150ms); }), ContainsSubstring("no picture from the camera within 0 s"));
        cam.noPicture = false;
        cam.shotMs = 200;
        CHECK_FALSE(s.shoot(10s, [] { return true; }));   // abandoned while the camera works on it
        const int abandoned = cam.shots.load();
        cam.shotMs = 20;
        const auto shot = s.shoot(10s);
        REQUIRE(shot);
        REQUIRE(shot->jpeg());
        CHECK(shot->jpeg()->info.filename == std::format("DSC_{:04}.JPG", abandoned + 1));
        CHECK(cam.inMemory() == 0);
        // and stopping while waiting for that picture: nothing triggered
        cam.shotMs = 1000;
        CHECK_FALSE(s.shoot(10s, [] { return true; }));
        const int before = cam.shots.load();
        CHECK_FALSE(s.shoot(10s, [] { return true; }));
        CHECK(cam.shots.load() == before);
        cam.shotMs = 20;
        CHECK(s.shoot(10s));
    }
    SECTION("a download that fails: the picture dropped before the next") {
        s.connect();
        cam.failTimes[ptp::kGetObject] = 1;
        CHECK_THAT(errorOf([&] { s.shoot(2s); }), ContainsSubstring("picture download: camera answered 0x2002 general error"));
        CHECK(cam.inMemory() == 1);
        const auto shot = s.shoot(2s);
        REQUIRE(shot);
        CHECK(shot->objects.size() == 1);
        CHECK(shot->objects[0].info.filename == "DSC_0002.JPG");
    }
    SECTION("no event saying the picture is there, or no events at all: the fixed handle") {
        cam.silentEvents = true;
        s.connect();
        auto shot = s.shoot(10s);
        REQUIRE(shot);
        CHECK(shot->jpeg());
        CHECK(shot->events.empty());
        std::erase(cam.operations, nikon::kGetEvent);
        std::erase(cam.operations, nikon::kDelImageSdram);
        s.connect();
        shot = s.shoot(10s);
        REQUIRE(shot);
        CHECK(shot->jpeg());
        CHECK(shot->objects[0].freed == 0);   // (not asked: the body has no such operation)
        cam.silentEvents = false;
    }
    SECTION("no capture-complete event: the JPEG is enough; PTP's own event for a picture in memory") {
        cam.noCompleteEvent = true;
        s.connect();
        CHECK(s.shoot(5s)->jpeg());
        cam.noCompleteEvent = false;
        cam.plainAddedEvent = true;   // ObjectAdded, but with a handle in the camera's memory: not the card
        const auto shot = s.shoot(5s);
        REQUIRE(shot);
        CHECK(shot->jpeg());
        CHECK(std::ranges::any_of(shot->events, [](const ptp::Event& e) { return e.code == ptp::kEventObjectAdded; }));
        CHECK(s.canCaptureToMemory());
    }
    SECTION("what an earlier program left in the camera's memory is dropped, by name or by fetching it") {
        s.connect();
        cam.handle(nikon::kInitiateCaptureRecInSdram, {}, ptp::Data::None, {}, nullptr);   // (as that program did)
        std::this_thread::sleep_for(50ms);
        CHECK(cam.inMemory() == 1);
        CHECK(s.dropHeld() == 1);
        CHECK(cam.inMemory() == 0);
        std::erase(cam.operations, nikon::kDelImageSdram);
        s.connect();
        cam.handle(nikon::kInitiateCaptureRecInSdram, {}, ptp::Data::None, {}, nullptr);
        std::this_thread::sleep_for(50ms);
        CHECK(s.dropHeld() == 1);
        CHECK(cam.inMemory() == 0);
    }
}

// ---------------------------------------------------------------- the camera backends

TEST_CASE("nikon camera: finding and opening", "[nikon][camera]") {
    {
        fake::NikonSource none;
        setNikonDeviceSource(&none);
        CHECK_THAT(errorOf([] { openCamera("nikon"); }), ContainsSubstring("no Nikon camera found"));
        CHECK_THAT(errorOf([] { openCamera("nikon-stills"); }), ContainsSubstring("no Nikon camera found"));
        setNikonDeviceSource(nullptr);
    }
    for (auto via : {Via::Direct, Via::Wpd, Via::Usb}) {
        Fixture f(via);
        {
            auto cam = openCamera("nikon");
            const auto& i = cam->info();
            CHECK(i.vendor == "Nikon");
            CHECK(i.model == "D5100 live view");
            CHECK(i.serial == f.cam.serial);
            CHECK(i.sensorWidth == 160);
            CHECK(i.sensorHeight == 106);
            CHECK(i.pixelUm == 0);
            CHECK_FALSE(i.stills);
            CHECK(i.bayer == Bayer::None);
            CHECK(i.bitDepths == std::vector<int>{8});
            CHECK(f.cam.liveView.load());
        }
        CHECK_FALSE(f.cam.liveView.load());   // ended when the camera was closed
        {
            auto cam = openCamera("nikon-stills");
            const auto& i = cam->info();
            CHECK(i.model == "D5100");
            CHECK(i.sensorWidth == 320);
            CHECK(i.sensorHeight == 212);
            CHECK(i.pixelUm == Catch::Approx(23.6 * 1000 / 320));
            CHECK(i.stills);
            CHECK(f.cam.shots.load() == 0);   // the size came from the camera's Image size setting: no picture taken
            CHECK_FALSE(f.cam.liveView.load());
        }
    }
    Fixture f;   // (the camera list is in test_app_nikon.cpp: listing here would call the real vendor SDKs, which leak)
    CHECK(openCamera("nikon:0")->info().model == "D5100 live view");
    CHECK(openCamera("nikon:D51")->info().model == "D5100 live view");
    CHECK(openCamera("nikon-stills:0")->info().stills);
    CHECK(openCamera("nikon-stills:D5100")->info().stills);
    CHECK_THAT(errorOf([] { openCamera("nikon:3"); }), ContainsSubstring("no Nikon camera 3"));
    CHECK_THAT(errorOf([] { openCamera("nikon:D90"); }), ContainsSubstring("no Nikon camera D90"));
    CHECK_THAT(errorOf([] { openCamera("nikon:99999999999"); }), ContainsSubstring("no Nikon camera"));
    CHECK_THAT(errorOf([] { openCamera("nikonx"); }), ContainsSubstring("bad camera spec"));
    CHECK_THAT(errorOf([] { openCamera("nikon-stillsx"); }), ContainsSubstring("bad camera spec"));
    CHECK_THAT(errorOf([] { openCamera("pentax"); }), ContainsSubstring("nikon[:N], nikon-stills[:N]"));
    {   // one Nikon is one of the two at a time
        auto live = openCamera("nikon");
        CHECK_THAT(errorOf([] { openCamera("nikon-stills"); }), ContainsSubstring("already open in SlopCap"));
        CHECK_THAT(errorOf([] { openCamera("nikon"); }), ContainsSubstring("already open in SlopCap"));
    }
    CHECK_NOTHROW(openCamera("nikon-stills"));   // (closed again: free)

    // another maker's camera behind a Nikon's USB id: said so, and left alone
    f.cam.manufacturer = "Someone Else";
    f.cam.vendorExtension = 0x99;
    const auto before = f.cam.ops().size();
    CHECK_THAT(errorOf([] { openCamera("nikon"); }), ContainsSubstring("is not a Nikon camera"));
    CHECK(f.cam.ops().size() == before + 1);   // GetDeviceInfo, no more
    f.cam.manufacturer = "Nikon Corporation";
    f.cam.vendorExtension = nikon::kVendorExtension;

    // a body without live view over USB; one that can only store on its card; one with neither
    std::erase(f.cam.operations, nikon::kStartLiveView);
    CHECK_THAT(errorOf([] { openCamera("nikon"); }), ContainsSubstring("D5100 doesn't offer live view over USB (it lists no StartLiveView operation): its "
                                                                         "test pictures can still be used (nikon-stills)"));
    CHECK_NOTHROW(openCamera("nikon-stills"));
    for (uint16_t op : {nikon::kInitiateCaptureRecInMedia, nikon::kInitiateCaptureRecInSdram, nikon::kAfCaptureSdram}) std::erase(f.cam.operations, op);
    CHECK_THAT(errorOf([] { openCamera("nikon-stills"); }), ContainsSubstring("only onto its card, and SlopCap doesn't write to a camera's card"));
    CHECK_THAT(errorOf([] { openCamera("nikon"); }), !ContainsSubstring("nikon-stills"));
    CHECK(f.cam.shots.load() == 0);
    f.cam.operations = fake::NikonCam().operations;

    // live view prohibited: why; a camera that never sends a frame
    f.cam.prohibit = nikon::kProhibitTooHot;
    CHECK_THAT(errorOf([] { openCamera("nikon"); }), ContainsSubstring("the camera is too warm"));
    f.cam.prohibit = 0;
    f.cam.liveEndsAfter = -1;
    CHECK_THAT(errorOf([] { openCamera("nikon"); }), ContainsSubstring("D5100 gave no live view picture (camera answered 0xA00B not in live view"));
    f.cam.liveEndsAfter = 0;
    CHECK_FALSE(f.cam.liveView.load());

    // no Image size to read: one picture tells; and that picture has to be a JPEG
    std::erase(f.cam.stdProps, nikon::kImageSize);
    CHECK(openCamera("nikon-stills")->info().sensorWidth == 320);
    CHECK(f.cam.shots.load() == 1);
    f.cam.quality = fake::NikonCam::Quality::RawOnly;
    CHECK_THAT(errorOf([] { openCamera("nikon-stills"); }), ContainsSubstring("D5100 sent no JPEG: set its image quality to JPEG"));
    f.cam.quality = fake::NikonCam::Quality::Jpeg;
    f.cam.stdProps = fake::NikonCam().stdProps;
    f.cam.props[nikon::kImageSize].type = ptp::kUint8;   // an Image size that doesn't read as one: a picture again
    const int shots = f.cam.shots.load();
    CHECK(openCamera("nikon-stills")->info().sensorHeight == 212);
    CHECK(f.cam.shots.load() == shots + 1);
    f.cam.model = "Z 50";   // (a sensor size nobody put in the table)
    CHECK(openCamera("nikon-stills")->info().pixelUm == 0);

    // what starting live view needed is said in the log
    LogCapture log;
    f.cam.card = false;
    {
        auto cam = openCamera("nikon");
        const auto lines = LogCapture::lines();
        REQUIRE(lines.size() == 1);
        CHECK_THAT(lines[0], ContainsSubstring("Z 50: pictures were set to go to the camera's memory"));
        CHECK(f.cam.prop(nikon::kRecordingMedia) == nikon::kMediaMemory);
    }
    CHECK(f.cam.prop(nikon::kRecordingMedia) == nikon::kMediaCard);
}

TEST_CASE("nikon camera: controls", "[nikon][camera]") {
    Fixture f;
    {
        NikonCamera c(NikonCamera::Mode::LiveView);
        const auto ctl = c.controls();
        REQUIRE(ctl.size() == 4);   // (no Aperture: no lens that reports one)
        CHECK(ctl[0].name == "Exposure");
        CHECK(ctl[0].min == Catch::Approx(250));
        CHECK(ctl[0].max == Catch::Approx(30e6));   // bulb, time and the flash sync speed left out
        CHECK(ctl[0].writable);
        CHECK(ctl[1].name == "ISO");
        CHECK(ctl[1].min == 100);
        CHECK(ctl[1].max == 12800);
        CHECK(ctl[2].name == "Compensation");
        CHECK(ctl[2].min == -2);
        CHECK(ctl[2].max == 2);
        CHECK(ctl[3].name == "Zoom");
        CHECK(ctl[3].min == 0);
        CHECK(ctl[3].max == 5);
        CHECK(ctl[3].step == 1);
        CHECK(c.control("Exposure") == Catch::Approx(4000));
        CHECK(c.control("ISO") == 800);
        CHECK(c.control("Compensation") == 0);
        CHECK(c.control("Zoom") == 0);
        CHECK_FALSE(c.control("Gain"));
        CHECK_FALSE(c.control("Interval"));

        c.setControl("Exposure", 0.9e6);   // the nearest the camera has: 1"
        CHECK(f.cam.prop(nikon::kShutterSpeed) == speed(10, 10));
        CHECK(c.control("Exposure") == Catch::Approx(1e6));
        c.setControl("ISO", 700);
        CHECK(f.cam.prop(nikon::kExposureIndex) == 800);
        c.setControl("ISO", 2000);
        CHECK(f.cam.prop(nikon::kExposureIndex) == 1600);
        c.setControl("Compensation", 0.4);
        CHECK(f.cam.prop(nikon::kExposureBias) == 333);
        CHECK(c.control("Compensation") == Catch::Approx(0.333));
        c.setControl("Zoom", 3);
        CHECK(f.cam.prop(nikon::kLiveViewZoom) == 3);
        CHECK(c.control("Zoom") == 3);
        c.setControl("Zoom", 99);   // as far as it goes
        CHECK(f.cam.prop(nikon::kLiveViewZoom) == 5);
        CHECK_THAT(errorOf([&] { c.setControl("Exposure", 0); }), ContainsSubstring("Exposure must be more than 0"));
        CHECK_THAT(errorOf([&] { c.setControl("ISO", -5); }), ContainsSubstring("more than 0"));
        CHECK_THAT(errorOf([&] { c.setControl("Zoom", std::nan("")); }), ContainsSubstring("more than 0"));
        CHECK_THAT(errorOf([&] { c.setControl("Gain", 1); }), ContainsSubstring("D5100 live view has no control Gain"));
        CHECK_THAT(errorOf([&] { c.setControl("Interval", 1); }), ContainsSubstring("no control Interval"));
        CHECK_THAT(errorOf([&] { c.setRoi({0, 0, 400, 100, 1}); }), ContainsSubstring("outside"));
        CHECK_THAT(errorOf([&] { c.setRoi({0, 0, 100, 100, 2}); }), ContainsSubstring("bin 2"));
        CHECK_THAT(errorOf([&] { c.setBitDepth(16); }), ContainsSubstring("16-bit"));
        CHECK_NOTHROW(c.setBitDepth(8));
        CHECK(c.bitDepth() == 8);

        // changed on the camera itself while nothing streams: read again after a moment
        f.cam.setProp(nikon::kExposureIndex, 3200);
        std::this_thread::sleep_for(1100ms);
        CHECK(c.control("ISO") == 3200);
        // a camera that stopped answering leaves the last values
        f.cam.setUnplugged(true);
        std::this_thread::sleep_for(1100ms);
        CHECK(c.control("ISO") == 3200);
        f.cam.setUnplugged(false);
    }
    {   // the mode dial off M: the shutter speed can't be set, and the error says what to do
        f.cam.manual = false;
        NikonCamera c(NikonCamera::Mode::Stills);
        const auto ctl = c.controls();
        REQUIRE(ctl.size() == 4);   // Exposure, ISO, Compensation, Interval: no Zoom on test pictures
        CHECK_FALSE(ctl[0].writable);
        CHECK(ctl[1].writable);
        CHECK(ctl[3].name == "Interval");
        CHECK_THAT(errorOf([&] { c.setControl("Exposure", 1000); }),
                   ContainsSubstring("Exposure: the camera answered 0x200F access denied (its mode dial is on P: turn it to M)"));
        CHECK_NOTHROW(c.setControl("ISO", 200));
        c.setControl("Interval", 2);
        CHECK(c.control("Interval") == 2);
        CHECK_THAT(errorOf([&] { c.setControl("Interval", 601); }), ContainsSubstring("out of range"));
        CHECK_THAT(errorOf([&] { c.setControl("Interval", -1); }), ContainsSubstring("out of range"));
        f.cam.manual = true;
    }
    {   // a lens that reports its aperture; the shutter on bulb
        f.cam.attachLens();
        f.cam.setProp(nikon::kShutterSpeed, 0xFFFFFFFF, false);
        NikonCamera c(NikonCamera::Mode::Stills);
        const auto ctl = c.controls();
        REQUIRE(ctl.size() == 5);
        CHECK(ctl[2].name == "Aperture");
        CHECK(ctl[2].min == Catch::Approx(3.5));
        CHECK(ctl[2].max == Catch::Approx(22));
        CHECK(c.control("Aperture") == Catch::Approx(5.6));
        c.setControl("Aperture", 9);
        CHECK(f.cam.prop(nikon::kFNumber) == 800);
        CHECK_FALSE(c.control("Exposure"));   // bulb: no number
        c.setControl("Exposure", 1e6 / 60);
        CHECK(c.control("Exposure") == Catch::Approx(1e6 / 60));
    }
    {   // a body without Nikon's own shutter property: PTP's, in 1/10000 s; and one that lists no values
        std::erase(f.cam.vendorProps, nikon::kShutterSpeed);
        {
            NikonCamera c(NikonCamera::Mode::Stills);
            CHECK(c.controls()[0].min == Catch::Approx(200));    // 2 / 10000 s
            CHECK(c.controls()[0].max == Catch::Approx(30e6));   // (bulb left out)
            c.setControl("Exposure", 1e6 / 125);
            CHECK(f.cam.prop(nikon::kExposureTime) == 80);
        }
        f.cam.props[nikon::kExposureTime].form = ptp::PropDesc::Form::None;
        f.cam.props[nikon::kExposureIndex].form = ptp::PropDesc::Form::None;
        f.cam.props[nikon::kExposureBias].form = ptp::PropDesc::Form::Range;
        f.cam.props[nikon::kExposureBias].min = -3000, f.cam.props[nikon::kExposureBias].max = 3000, f.cam.props[nikon::kExposureBias].step = 500;
        f.cam.props[nikon::kExposureBias].values.clear();
        NikonCamera bare(NikonCamera::Mode::Stills);
        const auto ctl = bare.controls();
        CHECK(named(ctl, "Exposure").min == Catch::Approx(300));   // the usual series: 1/4000 s is 3 / 10000 s here
        CHECK(named(ctl, "ISO").max == 6400);
        CHECK(named(ctl, "Compensation").min == -3);            // a range counted out
        CHECK(named(ctl, "Compensation").max == 3);
        bare.setControl("Exposure", 1e6 / 250);
        CHECK(f.cam.prop(nikon::kExposureTime) == 40);
        bare.setControl("Compensation", 1.4);
        CHECK(f.cam.prop(nikon::kExposureBias) == 1500);
    }
    {   // a body with no zoom to choose from, a setting it describes badly, and none of the others
        f.cam.props[nikon::kLiveViewZoom].form = ptp::PropDesc::Form::None;
        f.cam.props[nikon::kLiveViewZoom].values.clear();
        f.cam.props[nikon::kExposureBias].type = ptp::kString;
        f.cam.stdProps = {nikon::kExposureBias};
        f.cam.vendorProps = {nikon::kLiveViewZoom};
        NikonCamera c(NikonCamera::Mode::LiveView);
        CHECK(c.controls().empty());
        CHECK_FALSE(c.control("Exposure"));
    }
}

TEST_CASE("nikon camera: live view as frames", "[nikon][camera]") {
    Fixture f;
    // a smooth ramp, brighter the further zoomed in; a corner (outside the ROI) that differs from frame to frame
    f.cam.setDraw([](uint8_t* px, int w, int h, int n, int zoom) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) px[y * w + x] = static_cast<uint8_t>(x < 8 && y < 8 ? n * 37 % 200 : 20 + x / 2 + y / 4 + 20 * zoom);
    });
    NikonCamera c(NikonCamera::Mode::LiveView);
    c.setRoi({40, 20, 64, 32, 1});
    CHECK(c.roi() == Roi{40, 20, 64, 32, 1});
    CHECK(c.frameBytes() == 64 * 32);
    std::vector<std::byte> buf(c.frameBytes());
    FrameInfo fi;
    CHECK_THROWS_AS(c.readFrame(buf, fi, 10ms), CameraError);   // not streaming
    c.startStream();
    c.startStream();   // (again: no effect)
    CHECK(c.streaming());
    CHECK_THROWS_AS(c.setRoi({0, 0, 64, 32, 1}), CameraError);
    REQUIRE(c.readFrame(buf, fi, 5s) == ReadResult::Ok);
    CHECK(fi.sequence == 0);
    CHECK(fi.roi == Roi{40, 20, 64, 32, 1});
    CHECK(fi.bitDepth == 8);
    CHECK(fi.bytes == 64 * 32);
    CHECK_FALSE(fi.exposureStart);   // video: no picture taken on purpose
    auto error = [&](int zoom) {
        double sum = 0;
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 64; ++x) sum += std::abs(static_cast<int>(buf[static_cast<std::size_t>(y * 64 + x)]) - (20 + (40 + x) / 2 + (20 + y) / 4 + 20 * zoom));
        return sum / (64 * 32);
    };
    CHECK(error(0) < 3);
    // as fast as the camera gives them: many a second from the fake
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 1; i <= 20; ++i) {
        REQUIRE(c.readFrame(buf, fi, 5s) == ReadResult::Ok);
        CHECK(fi.sequence >= static_cast<uint64_t>(i));
    }
    CHECK(std::chrono::steady_clock::now() - t0 < 5s);
    std::vector<std::byte> small(10);
    CHECK_THROWS_AS(c.readFrame(small, fi, 5s), CameraError);

    // zoomed in while streaming: the camera's next frames show it
    c.setControl("Zoom", 2);
    CHECK(f.cam.prop(nikon::kLiveViewZoom) == 2);
    bool zoomed = false;
    for (int i = 0; i < 50 && !zoomed; ++i) {
        REQUIRE(c.readFrame(buf, fi, 5s) == ReadResult::Ok);
        zoomed = error(2) < 3;
    }
    CHECK(zoomed);
    // a setting changed on the camera itself: its event has the control follow
    f.cam.setProp(nikon::kExposureIndex, 6400);
    // (by the clock: frames that come at once can outrun the events, which are read four times a second)
    bool followed = false;
    for (const auto until = std::chrono::steady_clock::now() + 10s; !followed && std::chrono::steady_clock::now() < until;) {
        c.readFrame(buf, fi, 100ms);
        followed = c.control("ISO") == 6400;
    }
    CHECK(followed);
    // frames nobody read count as dropped
    for (int i = 0; i < 200 && c.droppedFrames() == 0; ++i) std::this_thread::sleep_for(25ms);
    CHECK(c.droppedFrames() > 0);
    c.stopStream();
    c.stopStream();
    CHECK_FALSE(c.streaming());
    CHECK(f.cam.liveView.load());   // live view stays on between streams
    CHECK(c.liveViewRestarts() == 0);

    // asked sooner than it has a new frame, the camera sends the same one again: delivered once
    f.cam.liveFrameMs = 40;
    const int made = f.cam.liveFrames.load();
    c.startStream();
    uint64_t last = 0;
    for (int i = 0; i < 5; ++i) {
        REQUIRE(c.readFrame(buf, fi, 5s) == ReadResult::Ok);
        last = fi.sequence;
    }
    c.stopStream();
    CHECK(last == 4);
    CHECK(f.cam.liveFrames.load() - made >= 4);   // (the first may be the one it had before the stream began)
    CHECK(count(f.cam, nikon::kGetLiveViewImg) > f.cam.liveFrames.load() + 5);   // out of many more answers than frames
    f.cam.liveFrameMs = 0;

    // a frame of another size (should a zoom level change it): what overlaps, the rest black
    f.cam.liveWidth = 80;
    c.startStream();
    REQUIRE(c.readFrame(buf, fi, 5s) == ReadResult::Ok);
    CHECK(static_cast<int>(buf[0]) > 0);
    CHECK(static_cast<int>(buf[63]) == 0);
    c.stopStream();

    // a picture that doesn't change at all (a dark sky): the same bytes every time, and frames all the same,
    // ten a second
    f.cam.setDraw([](uint8_t* px, int w, int h, int, int) { std::fill_n(px, w * h, uint8_t{3}); });
    c.startStream();
    const auto dark0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 6; ++i) REQUIRE(c.readFrame(buf, fi, 5s) == ReadResult::Ok);
    const auto took = std::chrono::steady_clock::now() - dark0;
    CHECK(took > 350ms);
    CHECK(took < 5s);
    c.stopStream();
}

TEST_CASE("nikon camera: live view that ends by itself is started again", "[nikon][camera]") {
    LogCapture log;
    Fixture f;
    f.cam.liveEndsAfter = 4;   // (the real camera: after some minutes, or when warm)
    NikonCamera c(NikonCamera::Mode::LiveView);
    c.setControl("Zoom", 3);
    std::vector<std::byte> buf(c.frameBytes());
    FrameInfo fi;
    c.startStream();
    for (int i = 0; i < 30; ++i) REQUIRE(c.readFrame(buf, fi, 5s) == ReadResult::Ok);   // across many endings
    c.stopStream();
    CHECK(c.liveViewRestarts() >= 5);
    CHECK(f.cam.liveStarts.load() >= 6);
    CHECK(f.cam.prop(nikon::kLiveViewZoom) == 3);   // the zoom put back each time
    {   // said in the log, once
        const auto lines = LogCapture::lines();
        REQUIRE(lines.size() == 1);
        CHECK_THAT(lines[0], ContainsSubstring("D5100: the camera ended live view by itself"));
        CHECK_THAT(lines[0], ContainsSubstring("starting it again"));
    }

    // too warm to start again for a moment: the stream waits, then carries on
    c.setRestartPatience(20s);
    f.cam.liveEndsAfter = 3;
    f.cam.prohibit = nikon::kProhibitTooHot;
    c.startStream();
    int got = 0;
    while (c.readFrame(buf, fi, 300ms) == ReadResult::Ok) ++got;   // until the camera stops and can't be started
    CHECK(got <= 4);
    CHECK(c.readFrame(buf, fi, 200ms) == ReadResult::Timeout);     // waiting, not failed
    f.cam.prohibit = 0;                                            // cooled down
    REQUIRE(c.readFrame(buf, fi, 10s) == ReadResult::Ok);
    c.stopStream();

    // too warm for longer than the patience lasts: the stream ends, saying why
    c.setRestartPatience(150ms);
    f.cam.prohibit = nikon::kProhibitTooHot;
    c.startStream();
    CHECK_THAT(errorOf([&] {
                   for (int i = 0; i < 50; ++i) c.readFrame(buf, fi, 5s);
               }),
               ContainsSubstring("can't start live view: the camera is too warm"));
    c.stopStream();
    f.cam.prohibit = 0;

    // a camera that leaves live view as soon as it is started, every time: given up on
    f.cam.liveEndsAfter = -1;
    c.startStream();
    CHECK_THAT(errorOf([&] {
                   for (int i = 0; i < 50; ++i) c.readFrame(buf, fi, 5s);
               }),
               ContainsSubstring("D5100 keeps leaving live view as soon as it is started"));
    c.stopStream();
    f.cam.liveEndsAfter = 0;
    CHECK(LogCapture::lines().size() == 1);   // still the one line
}

TEST_CASE("nikon camera: live view that fails", "[nikon][camera]") {
    Fixture f;
    NikonCamera c(NikonCamera::Mode::LiveView);
    std::vector<std::byte> buf(c.frameBytes());
    FrameInfo fi;

    // a few bad answers in a row: carried on from; ten: the stream ends with the camera's answer
    f.cam.failTimes[nikon::kGetLiveViewImg] = 3;
    c.startStream();
    REQUIRE(c.readFrame(buf, fi, 5s) == ReadResult::Ok);
    c.stopStream();
    f.cam.fail[nikon::kGetLiveViewImg] = nikon::kHardwareError;
    c.startStream();
    CHECK_THAT(errorOf([&] { c.readFrame(buf, fi, 10s); }), ContainsSubstring("live view frame: camera answered 0xA001 hardware error"));
    c.stopStream();
    f.cam.fail.clear();
    // ended, by the answer that can't be told from "not ready": seen from the camera's own word after a while
    f.cam.endsWithInvalidStatus = true;
    f.cam.liveEndsAfter = 2;
    c.startStream();
    for (int i = 0; i < 3; ++i) REQUIRE(c.readFrame(buf, fi, 10s) == ReadResult::Ok);
    CHECK(c.liveViewRestarts() >= 1);
    c.stopStream();
    f.cam.endsWithInvalidStatus = false;
    f.cam.liveEndsAfter = 0;
    // stopping is prompt, also while the camera sends nothing
    f.cam.liveNotYet = 1000000;
    f.cam.handle(nikon::kEndLiveView, {}, ptp::Data::None, {}, nullptr);
    f.cam.handle(nikon::kStartLiveView, {}, ptp::Data::None, {}, nullptr);
    c.startStream();
    CHECK(c.readFrame(buf, fi, 100ms) == ReadResult::Timeout);
    const auto t0 = std::chrono::steady_clock::now();
    c.stopStream();
    CHECK(std::chrono::steady_clock::now() - t0 < 2s);
    f.cam.liveNotYet = 0;
    f.cam.handle(nikon::kEndLiveView, {}, ptp::Data::None, {}, nullptr);
    f.cam.handle(nikon::kStartLiveView, {}, ptp::Data::None, {}, nullptr);
    // unplugged: at once, and closing the camera then throws nothing
    c.startStream();
    REQUIRE(c.readFrame(buf, fi, 5s) == ReadResult::Ok);
    f.cam.setUnplugged(true);
    CHECK_THAT(errorOf([&] {
                   for (int i = 0; i < 10; ++i) c.readFrame(buf, fi, 5s);
               }),
               ContainsSubstring("gone"));
    c.stopStream();
}

TEST_CASE("nikon camera: test pictures as frames", "[nikon][camera]") {
    Fixture f;
    f.cam.setDraw([](uint8_t* px, int w, int h, int, int) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) px[y * w + x] = static_cast<uint8_t>(20 + x / 2 + y / 4);
    });
    auto camera = std::make_unique<NikonCamera>(NikonCamera::Mode::Stills);
    auto& c = *camera;
    c.setRoi({100, 50, 64, 32, 1});
    CHECK(c.frameBytes() == 64 * 32);
    std::vector<std::byte> buf(c.frameBytes());
    FrameInfo fi;
    CHECK_THROWS_AS(c.readFrame(buf, fi, 10ms), CameraError);   // not streaming
    const auto before = std::chrono::steady_clock::now();
    c.startStream();
    CHECK(c.streaming());
    REQUIRE(c.readFrame(buf, fi, 5s) == ReadResult::Ok);
    CHECK(fi.sequence == 0);
    CHECK(fi.roi == Roi{100, 50, 64, 32, 1});
    CHECK(fi.bytes == 64 * 32);
    REQUIRE(fi.exposureStart);
    CHECK(*fi.exposureStart >= before);
    double err = 0;
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 64; ++x) err += std::abs(static_cast<int>(buf[static_cast<std::size_t>(y * 64 + x)]) - (20 + (100 + x) / 2 + (50 + y) / 4));
    CHECK(err / (64 * 32) < 3);
    REQUIRE(c.readFrame(buf, fi, 5s) == ReadResult::Ok);
    CHECK(fi.sequence == 1);
    REQUIRE(c.readFrame(buf, fi, 5s) == ReadResult::Ok);

    // a pause between pictures; a frame nobody read counts as dropped
    c.setControl("Interval", 0.3);
    REQUIRE(c.readFrame(buf, fi, 5s) == ReadResult::Ok);   // the one on its way, or the next
    REQUIRE(c.readFrame(buf, fi, 5s) == ReadResult::Ok);   // after a pause
    CHECK(c.readFrame(buf, fi, 20ms) == ReadResult::Timeout);
    c.setControl("Interval", 0);
    for (int i = 0; i < 200 && c.droppedFrames() == 0; ++i) std::this_thread::sleep_for(25ms);
    CHECK(c.droppedFrames() > 0);
    c.setControl("Exposure", 1e6 / 125);   // while shooting: between two pictures
    c.stopStream();
    CHECK_FALSE(c.streaming());
    CHECK(f.cam.prop(nikon::kShutterSpeed) == speed(1, 125));
    CHECK(c.control("Exposure") == Catch::Approx(8000));
    CHECK_FALSE(f.cam.liveView.load());           // never live view for pictures
    CHECK(f.cam.liveStarts.load() == 0);

    // a picture of another size (the camera's Image size changed): what overlaps, the rest black
    f.cam.width = 120;
    c.startStream();
    REQUIRE(c.readFrame(buf, fi, 5s) == ReadResult::Ok);
    CHECK(static_cast<int>(buf[0]) > 0);
    CHECK(static_cast<int>(buf[63]) == 0);
    c.stopStream();
    camera.reset();   // a picture abandoned on its way when the stream stopped isn't left in the camera's memory
    CHECK(f.cam.inMemory() == 0);
}

TEST_CASE("nikon camera: test pictures that fail", "[nikon][camera]") {
    Fixture f;
    NikonCamera c(NikonCamera::Mode::Stills);
    std::vector<std::byte> buf(c.frameBytes());
    FrameInfo fi;

    // one failed download: the next picture carries on
    f.cam.failTimes[ptp::kGetObject] = 1;
    c.startStream();
    REQUIRE(c.readFrame(buf, fi, 10s) == ReadResult::Ok);
    c.stopStream();
    // three failures in a row: the stream ends with the camera's answer
    f.cam.fail[nikon::kInitiateCaptureRecInMedia] = nikon::kHardwareError;
    c.startStream();
    CHECK_THAT(errorOf([&] { c.readFrame(buf, fi, 10s); }), ContainsSubstring("take a picture: camera answered 0xA001 hardware error"));
    c.stopStream();
    CHECK(count(f.cam, nikon::kInitiateCaptureRecInMedia) >= 3);
    f.cam.fail.clear();
    // no JPEG among them
    f.cam.quality = fake::NikonCam::Quality::RawOnly;
    c.startStream();
    CHECK_THAT(errorOf([&] { c.readFrame(buf, fi, 10s); }), ContainsSubstring("D5100 sent no JPEG"));
    c.stopStream();
    f.cam.quality = fake::NikonCam::Quality::Jpeg;
    // stopping while the camera takes long over a picture
    f.cam.noPicture = true;
    c.startStream();
    std::this_thread::sleep_for(100ms);
    const auto t0 = std::chrono::steady_clock::now();
    c.stopStream();
    CHECK(std::chrono::steady_clock::now() - t0 < 2s);
    f.cam.noPicture = false;
    // unplugged: at once
    c.startStream();
    REQUIRE(c.readFrame(buf, fi, 10s) == ReadResult::Ok);
    f.cam.setUnplugged(true);
    CHECK_THAT(errorOf([&] {
                   for (int i = 0; i < 10; ++i) c.readFrame(buf, fi, 5s);
               }),
               ContainsSubstring("gone"));
    c.stopStream();
    f.cam.setUnplugged(false);
}

TEST_CASE("nikon camera: a body that stores on its card is given up at once", "[nikon][camera]") {
    Fixture f;
    f.cam.storesOnCard = true;
    f.cardWrites = 1;   // the one picture it took before anyone could know; it stays on the card
    NikonCamera c(NikonCamera::Mode::Stills);
    std::vector<std::byte> buf(c.frameBytes());
    FrameInfo fi;
    c.startStream();
    CHECK_THAT(errorOf([&] { c.readFrame(buf, fi, 10s); }), ContainsSubstring("D5100 stored the picture on its card, not in its memory: SlopCap won't fill"));
    c.stopStream();
    CHECK(f.cam.shots.load() == 1);
    c.startStream();   // and never again, however often it is asked
    CHECK_THAT(errorOf([&] { c.readFrame(buf, fi, 10s); }), ContainsSubstring("stores its pictures on its card"));
    c.stopStream();
    CHECK(f.cam.shots.load() == 1);
}

// ---------------------------------------------------------------- finding the system's cameras

TEST_CASE("ptp: one maker's cameras among the system's, and the camera log", "[nikon][usb]") {
    using Entry = ptp::DeviceSource::Entry;
    const std::vector<Entry> all = {{"usb:001:004", "NIKON DSC D5100", {}}, {"usb:001:009", "NIKON DSC D90", "no permission"}};
    REQUIRE(ptp::pick(all, ""));
    CHECK(ptp::pick(all, "")->model == "NIKON DSC D5100");
    CHECK(ptp::pick(all, "1")->model == "NIKON DSC D90");
    CHECK(ptp::pick(all, "D90")->model == "NIKON DSC D90");
    CHECK(ptp::pick(all, "001:009")->model == "NIKON DSC D90");
    CHECK_FALSE(ptp::pick(all, "2"));
    CHECK_FALSE(ptp::pick(all, "Z6"));
    CHECK_FALSE(ptp::pick(all, "12345678901234567890"));
    CHECK_FALSE(ptp::pick({}, ""));

    // this computer's (none in a container; whatever is plugged in elsewhere): listed, never opened here
    CHECK_NOTHROW(systemNikonDevices().list());
    CHECK_NOTHROW(NikonCamera::list());
#ifndef _WIN32
    CHECK_THROWS_AS(systemNikonDevices().open("usb:999:999"), CameraError);
    CHECK_THROWS_AS(ptp::openUsbCamera("usb:999:999", nikon::kUsbVendor, true), CameraError);
#else
    CHECK_THROWS_AS(ptp::openUsbCamera("winusb:\\\\?\\usb#vid_054c&pid_094e#1#{0}", nikon::kUsbVendor, true), CameraError);   // another maker's
#endif

    // the log: to stderr until someone says where
    CHECK_NOTHROW(cameraLog("a line for nobody"));
    LogCapture log;
    cameraLog("a line");
    CHECK(LogCapture::lines() == std::vector<std::string>{"a line"});
}

// ---------------------------------------------------------------- the probe

TEST_CASE("nikon probe: a report from the fake camera", "[nikon][probe]") {
    fake::NikonCam cam;
    cam.attachLens();
    auto t = fake::directTransport(cam);
    std::ostringstream log;
    std::vector<nikonprobe::File> files;
    nikonprobe::Options o;
    o.liveSeconds = 0.6;
    const auto report = nikonprobe::run(*t, o, log, files).dump();
    const auto text = squeezed(log.str());
    INFO(text);
    // who it is, without its serial number or its owner's name
    CHECK_THAT(report, ContainsSubstring("\"model\": \"D5100\""));
    CHECK_THAT(report, ContainsSubstring("(left out: 7 characters)"));
    CHECK_THAT(report, !ContainsSubstring(cam.serial));
    CHECK_THAT(report, !ContainsSubstring("Owner"));
    CHECK_THAT(text, !ContainsSubstring("Owner"));
    CHECK_THAT(report, ContainsSubstring("(text left out: 11 characters)"));
    CHECK_THAT(report, ContainsSubstring("\"currentText\": \"320x212\""));   // (the one text that is given)
    CHECK_THAT(report, ContainsSubstring("0x9201 StartLiveView"));
    CHECK_THAT(report, ContainsSubstring("0xD1A3 Live view zoom"));
    CHECK_THAT(text, ContainsSubstring("camera: Nikon Corporation D5100, firmware V1.01"));
    CHECK_THAT(text, ContainsSubstring("PTP vendor extension 0xA (Nikon)"));
    CHECK_THAT(text, ContainsSubstring("live view over USB: offered"));
    CHECK_THAT(text, ContainsSubstring("a picture into the camera's memory: offered (InitiateCaptureRecInMedia, InitiateCaptureRecInSdram, AfCaptureSDRAM)"));
    // every property, decoded and raw
    CHECK_THAT(text, ContainsSubstring("20 properties read"));
    CHECK_THAT(report, ContainsSubstring("\"1/4000\", \"1/1000\", \"1/500\""));
    CHECK_THAT(report, ContainsSubstring("\"raw\": \"00d10600"));
    CHECK_THAT(text, ContainsSubstring("Shutter speed 1/250 can be set"));
    CHECK_THAT(text, ContainsSubstring("Exposure mode M read-only now"));
    CHECK_THAT(text, ContainsSubstring("F-number f/5.6"));
    CHECK_THAT(text, ContainsSubstring("Live view exposure preview (not reported)"));
    // a notch along and back
    CHECK_THAT(text, ContainsSubstring("set Shutter speed: 1/250 -> 1/125: camera answered 0x2001 OK, it reads 1/125"));
    CHECK_THAT(text, ContainsSubstring("put back: 1/250"));
    CHECK_THAT(text, ContainsSubstring("set ISO: ISO 800 -> ISO 1600"));
    CHECK_THAT(report, ContainsSubstring("\"works\": true"));
    CHECK_THAT(report, ContainsSubstring("\"restored\": true"));
    // live view: the header, the frame, how fast, each zoom level
    CHECK_THAT(text, ContainsSubstring("live view frame: 160 x 106, a header of 384 bytes, then a JPEG of"));
    CHECK_THAT(report, ContainsSubstring("\"headerBytes\": 384"));
    CHECK_THAT(report, ContainsSubstring("\"framesPerSecond\": "));
    CHECK_THAT(report, ContainsSubstring("\"header\": \"00a0006a00"));
    CHECK_THAT(text, ContainsSubstring("live view zoom levels: 0 (160 x 106) 1 (160 x 106) 2 (160 x 106) 3 (160 x 106) 4 (160 x 106) 5 (160 x 106)"));
    CHECK_THAT(text, ContainsSubstring("live view ended: camera answered 0x2001 OK"));
    // one picture, into the camera's memory
    CHECK_THAT(text, ContainsSubstring("test picture: taken with InitiateCaptureRecInMedia"));
    CHECK_THAT(text, ContainsSubstring("the camera had let go of its copy with the download"));
    CHECK_THAT(report, ContainsSubstring("\"heldAfterDownload\": false"));
    CHECK_THAT(text, ContainsSubstring("focus score"));
    CHECK_THAT(report, ContainsSubstring("\"filename\": \"DSC_0001.JPG\""));
    CHECK_THAT(report, ContainsSubstring("0xC101 ObjectAddedInSDRAM"));
    CHECK_THAT(text, ContainsSubstring("the camera's settings are as they were"));
    CHECK_THAT(report, ContainsSubstring("\"trace\""));
    auto have = [&](const std::string& suffix) { return std::ranges::count(files, suffix, &nikonprobe::File::suffix); };
    CHECK(have("liveview.jpg") == 1);
    CHECK(have("liveview.bin") == 1);
    for (int z = 0; z <= 5; ++z) CHECK(have(std::format("liveview-zoom{}.jpg", z)) == 1);
    CHECK(have("shot1.jpg") == 1);
    // and the camera as it was found
    CHECK(cam.prop(nikon::kShutterSpeed) == speed(1, 250));
    CHECK(cam.prop(nikon::kExposureIndex) == 800);
    CHECK(cam.prop(nikon::kRecordingMedia) == nikon::kMediaCard);
    CHECK_FALSE(cam.liveView.load());
    CHECK(cam.shots.load() == 1);
    CHECK(cam.inMemory() == 0);
    checkGentle(cam);
}

TEST_CASE("nikon probe: bodies that can do less, and ones that misbehave", "[nikon][probe]") {
    nikonprobe::Options o;
    o.liveSeconds = 0.4;
    std::vector<nikonprobe::File> files;
    {   // not a Nikon: said, and nothing more asked
        fake::NikonCam cam;
        cam.manufacturer = "Canon Inc.";
        cam.vendorExtension = 0xB;
        auto t = fake::directTransport(cam);
        std::ostringstream log;
        const auto report = nikonprobe::run(*t, o, log, files).dump();
        CHECK_THAT(log.str(), ContainsSubstring("is not a Nikon camera"));
        CHECK_THAT(log.str(), ContainsSubstring("nothing more is asked of it"));
        CHECK(cam.ops() == std::vector<uint16_t>{ptp::kGetDeviceInfo, ptp::kGetDeviceInfo});
        CHECK(files.empty());
    }
    {   // DeviceInfo itself refused
        fake::NikonCam cam;
        cam.fail[ptp::kGetDeviceInfo] = ptp::kAccessDenied;
        auto t = fake::directTransport(cam);
        std::ostringstream log;
        const auto report = nikonprobe::run(*t, o, log, files).dump();
        CHECK_THAT(log.str(), ContainsSubstring("device info (GetDeviceInfo): FAILED"));
        CHECK_THAT(report, ContainsSubstring("\"steps\""));
    }
    {   // no live view, no picture without the card, the mode dial off M, a body speaking MTP, its serial asked for
        fake::NikonCam cam;
        cam.vendorExtension = nikon::kMicrosoftExtension;
        cam.manual = false;
        for (uint16_t op : {nikon::kStartLiveView, nikon::kInitiateCaptureRecInMedia, nikon::kInitiateCaptureRecInSdram, nikon::kAfCaptureSdram,
                            nikon::kGetVendorPropCodes})
            std::erase(cam.operations, op);
        cam.props[nikon::kExposureIndex].form = ptp::PropDesc::Form::None;   // no list to pick a neighbour from
        auto t = fake::directTransport(cam);
        std::ostringstream log;
        nikonprobe::Options keep = o;
        keep.keepSerial = true;
        const auto report = nikonprobe::run(*t, keep, log, files).dump();
        const auto text = squeezed(log.str());
        INFO(text);
        CHECK_THAT(report, ContainsSubstring(cam.serial));
        CHECK_THAT(text, ContainsSubstring("(Microsoft's: speaking MTP)"));
        CHECK_THAT(text, ContainsSubstring("0 more properties in its own list (GetVendorPropCodes: not offered)"));
        CHECK_THAT(text, ContainsSubstring("live view over USB: NOT offered"));
        CHECK_THAT(text, ContainsSubstring("a picture into the camera's memory: NOT offered"));
        CHECK_THAT(text, ContainsSubstring("Shutter speed (not reported)"));
        CHECK_THAT(text, ContainsSubstring("set Exposure time: 0.004 s -> 0.008 s: camera answered 0x200F access denied"));
        CHECK_THAT(text, ContainsSubstring("not taken (the camera says it can't be set now: mode dial on M?)"));
        CHECK_THAT(text, ContainsSubstring("set ISO: the camera lists no other value than ISO 800"));
        CHECK_THAT(text, ContainsSubstring("live view: not tried"));
        CHECK_THAT(text, ContainsSubstring("test picture: none taken"));
        CHECK(cam.shots.load() == 0);
        CHECK(files.empty());
        checkGentle(cam);
    }
    {   // live view prohibited; a property that can't be read and one that doesn't parse; raw and JPEG; a body that
        // keeps its picture until told
        fake::NikonCam cam;
        cam.prohibit = nikon::kProhibitTooHot;
        cam.quality = fake::NikonCam::Quality::RawPlusJpeg;
        cam.keepsAfterDownload = true;
        cam.stdProps.push_back(0x5FFF);                        // listed, but it won't describe it
        cam.props[nikon::kAcPower].form = static_cast<ptp::PropDesc::Form>(7);   // a form nobody knows
        std::erase(cam.stdProps, nikon::kExposureIndex);       // and no ISO at all
        cam.props.erase(nikon::kExposureIndex);
        auto t = fake::directTransport(cam);
        std::ostringstream log;
        nikonprobe::Options noZoom = o;
        noZoom.zoom = false;
        const auto report = nikonprobe::run(*t, noZoom, log, files).dump();
        const auto text = squeezed(log.str());
        INFO(text);
        CHECK_THAT(text, ContainsSubstring("2 not readable (see the report)"));
        CHECK_THAT(report, ContainsSubstring("\"answer\": \"0x200A device property not supported\""));
        CHECK_THAT(text, ContainsSubstring("Mains power (not readable)"));
        CHECK_THAT(text, ContainsSubstring("set ISO: the camera doesn't report it"));
        CHECK_THAT(text, ContainsSubstring("live view is prohibited now: the camera is too warm"));
        CHECK_THAT(text, ContainsSubstring("start live view (StartLiveView): FAILED: D5100 can't start live view: the camera is too warm"));
        CHECK_THAT(text, ContainsSubstring("live view ended: camera answered 0xA00B not in live view"));
        CHECK_THAT(text, ContainsSubstring("test picture: DSC_0001.NEF"));
        CHECK_THAT(text, ContainsSubstring("the camera still held it after the download: its copy in the camera's memory dropped (DelImageSDRAM): "
                                           "camera answered 0x2001 OK"));
        CHECK(std::ranges::count(files, std::string("shot1.nef"), &nikonprobe::File::suffix) == 1);
        CHECK(std::ranges::count(files, std::string("shot1-2.jpg"), &nikonprobe::File::suffix) == 1);
        CHECK(cam.inMemory() == 0);
        checkGentle(cam);
    }
    files.clear();
    {   // live view ending by itself while it is timed: when, and that it starts again; a body with no zoom list
        fake::NikonCam cam;
        cam.liveEndsAfter = 6;
        cam.liveHeader = 128;
        cam.props[nikon::kLiveViewZoom].form = ptp::PropDesc::Form::None;
        cam.props[nikon::kLiveViewZoom].values.clear();
        cam.quality = fake::NikonCam::Quality::RawOnly;
        auto t = fake::directTransport(cam);
        std::ostringstream log;
        nikonprobe::Options quick = o;
        quick.setTest = false;
        quick.liveSeconds = 0.3;
        const auto report = nikonprobe::run(*t, quick, log, files).dump();
        const auto text = log.str();
        INFO(text);
        CHECK_THAT(text, ContainsSubstring("a header of 128 bytes"));
        CHECK_THAT(text, ContainsSubstring("live view ended by itself after"));
        CHECK_THAT(report, ContainsSubstring("\"startedAgain\": true"));
        CHECK_THAT(text, ContainsSubstring("live view zoom levels:"));
        CHECK_THAT(report, ContainsSubstring("\"zoom\": ["));
        CHECK_THAT(text, ContainsSubstring("test picture: no JPEG among them"));
        checkGentle(cam);
    }
    {   // a camera that leaves live view every time: said; and one that won't take the picture; no checks asked for
        fake::NikonCam cam;
        cam.liveEndsAfter = -1;
        cam.fail[nikon::kInitiateCaptureRecInMedia] = nikon::kHardwareError;
        auto t = fake::directTransport(cam);
        std::ostringstream log;
        nikonprobe::Options quick = o;
        quick.setTest = false;
        const auto report = nikonprobe::run(*t, quick, log, files).dump();
        CHECK_THAT(log.str(), ContainsSubstring("FAILED: live view keeps ending"));
        CHECK_THAT(log.str(), ContainsSubstring("a picture into the camera's memory: FAILED: take a picture: camera answered 0xA001 hardware error"));
        fake::NikonCam idle;
        auto t2 = fake::directTransport(idle);
        std::ostringstream log2;
        nikonprobe::Options none;
        none.live = none.setTest = none.shot = false;
        const auto r2 = nikonprobe::run(*t2, none, log2, files).dump();
        CHECK_THAT(log2.str(), ContainsSubstring("the camera's settings are as they were"));
        CHECK(idle.liveStarts.load() == 0);
        CHECK(idle.sets.load() == 0);
        CHECK(idle.shots.load() == 0);
    }
    {   // a body that stores on its card whatever it is told: said plainly, the one picture left where it is
        fake::NikonCam cam;
        cam.storesOnCard = true;
        auto t = fake::directTransport(cam);
        std::ostringstream log;
        nikonprobe::Options only;
        only.live = only.setTest = false;
        nikonprobe::run(*t, only, log, files);
        CHECK_THAT(log.str(), ContainsSubstring("FAILED: D5100 stored the picture on its card, not in its memory"));
        checkGentle(cam, 1);
    }
    {   // over USB, the link breaking on a live view frame: recovered, and the rest carried on with
        fake::NikonCam cam;
        cam.linkFailTimes[nikon::kGetLiveViewImg] = 1;
        ptp::UsbTransport t(std::make_unique<fake::UsbPipe>(cam));
        std::ostringstream log;
        const auto report = nikonprobe::run(t, o, log, files).dump();
        const auto text = log.str();
        INFO(text);
        CHECK_THAT(text, ContainsSubstring("FAILED: fake: the link broke"));
        CHECK_THAT(text, ContainsSubstring("recovering (cancel, take in what's left, USB reset, new session): done"));
        CHECK_THAT(report, ContainsSubstring("\"recovered\": true"));
        CHECK_THAT(text, ContainsSubstring("test picture: taken with InitiateCaptureRecInMedia"));
        checkGentle(cam);
    }
}

TEST_CASE("nikon probe: what to do when Windows hides the camera", "[nikon][probe]") {
    using sonyprobe::UsbRow;
    const auto& nikonMaker = nikonprobe::maker();
    auto row = [](std::string service, std::string cls, std::string usbClass, unsigned problem) {
        return UsbRow{"VID_04B0&PID_0429", "D5100", std::move(cls), std::move(service), std::move(usbClass), problem, true};
    };
    CHECK_THAT(sonyprobe::advice(row("WUDFWpdMtp", "WPD", "Class_06&SubClass_01&Prot_01", 0), nikonMaker), ContainsSubstring("should see it. Close Nikon's own programs"));
    CHECK_THAT(sonyprobe::advice(row("WinUSB", "USBDevice", "Class_06", 0), nikonMaker), ContainsSubstring("through WinUSB"));
    CHECK_THAT(sonyprobe::advice(row("USBSTOR", "USB", "Class_08&SubClass_06&Prot_50", 0), nikonMaker), ContainsSubstring("MTP/PTP (not Mass Storage)"));
    CHECK_THAT(sonyprobe::advice(row("", "", "Class_06", 28), nikonMaker), ContainsSubstring("MTP USB Device"));
    // (Sony's advice has no line of its own for a camera that shows up as a disk)
    CHECK_THAT(sonyprobe::advice(row("USBSTOR", "USB", "Class_08", 0)), !ContainsSubstring("Mass Storage"));

    const auto none = sonyprobe::diagnose({}, "", "Professional, Windows 10 Pro, build 19045", nikonMaker);
    REQUIRE(none.size() == 1);
    CHECK_THAT(none[0], ContainsSubstring("Windows sees no Nikon USB device at all: check the camera is on"));
    const auto one = sonyprobe::diagnose({row("usbscan", "Image", "Class_06", 0)}, "", "Professional, Windows 10 Pro, build 19045", nikonMaker);
    REQUIRE(one.size() == 1);
    CHECK_THAT(one[0], ContainsSubstring("VID_04B0&PID_0429 D5100: on Windows' scanner and camera (WIA) driver"));
    CHECK(nikonMaker.usbVendor == nikon::kUsbVendor);
}
