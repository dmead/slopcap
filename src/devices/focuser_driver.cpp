#include "devices/focuser_driver.hpp"

#include "camera/open_camera.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <thread>

#ifdef SLOPCAP_HAVE_EAF
#include <libasi/EAF_focuser.h>

#include <cstring>
#endif

namespace slopcap {

namespace {

/// A focuser that runs at 4000 steps a second between 0 and 60000, with a probe that cools slowly from 12 °C.
class SimFocuser : public IFocuserDriver {
public:
    FocuserFacts facts() const override { return {"Simulated focuser", "Simulated", "sim", "", ""}; }
    int maxPosition() override { return kMax; }
    int position() override {
        settle();
        return static_cast<int>(std::lround(at_));
    }
    bool moving() override {
        settle();
        return at_ != target_;
    }
    void moveTo(int position) override {
        if (position < 0 || position > kMax) throw FocuserError(std::format("position {} is outside 0 to {}", position, kMax));
        settle();
        target_ = position;
    }
    void stop() override {
        settle();
        target_ = at_ = std::round(at_);
    }
    std::optional<double> temperature() override {
        const double minutes = std::chrono::duration<double>(Clock::now() - opened_).count() / 60;
        return 8 + 4 * std::exp(-minutes / 20);   // (a tube cooling toward the night's 8 °C)
    }

private:
    using Clock = std::chrono::steady_clock;
    static constexpr int kMax = 60000;
    static constexpr double kStepsPerSecond = 4000;
    /// Where it has got to by now.
    void settle() {
        const auto now = Clock::now();
        const double can = std::chrono::duration<double>(now - seen_).count() * kStepsPerSecond;
        seen_ = now;
        const double left = target_ - at_;
        at_ = std::abs(left) <= can ? target_ : at_ + (left > 0 ? can : -can);
    }
    double at_ = 30000, target_ = 30000;
    Clock::time_point opened_ = Clock::now(), seen_ = Clock::now();
};

[[maybe_unused]] int indexOf(std::string_view spec, std::string_view prefix) {
    if (spec.size() == prefix.size()) return 0;
    try {
        std::size_t used = 0;
        const std::string digits(spec.substr(prefix.size() + 1));
        const int n = std::stoi(digits, &used);
        if (spec[prefix.size()] == ':' && used == digits.size() && n >= 0) return n;
    } catch (const std::exception&) {
    }
    throw FocuserError(std::format("bad focuser spec '{}'", spec));
}

#ifdef SLOPCAP_HAVE_EAF
std::string eafError(EAF_ERROR_CODE code) {
    switch (code) {
        case EAF_SUCCESS: return "success";
        case EAF_ERROR_INVALID_INDEX: return "no such focuser";
        case EAF_ERROR_INVALID_ID: return "invalid focuser id";
        case EAF_ERROR_INVALID_VALUE: return "a value it doesn't take";
        case EAF_ERROR_REMOVED: return "focuser removed (unplugged?)";
        case EAF_ERROR_MOVING: return "the focuser is moving";
        case EAF_ERROR_ERROR_STATE: return "the focuser is in an error state (stalled? power?)";
        case EAF_ERROR_GENERAL_ERROR: return "general error (open in another program?)";
        case EAF_ERROR_NOT_SUPPORTED: return "not supported";
        case EAF_ERROR_CLOSED: return "focuser not open";
        default: return std::format("error {}", static_cast<int>(code));
    }
}

void check(EAF_ERROR_CODE code, std::string_view what) {
    if (code != EAF_SUCCESS) throw FocuserError(std::format("ZWO EAF {}: {}", what, eafError(code)));
}

class ZwoEaf : public IFocuserDriver {
public:
    explicit ZwoEaf(int index) {
        const int n = EAFGetNum();
        if (index < 0 || index >= n) throw FocuserError(std::format("no ZWO EAF at index {} ({} found)", index, n));
        check(EAFGetID(index, &id_), "id");
        check(EAFOpen(id_), "open");
        try {
            EAF_INFO info{};
            check(EAFGetProperty(id_, &info), "property");
            facts_.model = std::string(info.Name, strnlen(info.Name, sizeof info.Name));
            facts_.maker = "ZWO";
            limit_ = info.MaxStep;   // (the highest maximum it takes; its own maximum is a setting, below)
            check(EAFGetMaxStep(id_, &max_), "maximum step");
            EAF_SN sn{};
            if (EAFGetSerialNumber(id_, &sn) == EAF_SUCCESS)
                for (unsigned char b : sn.id) facts_.serial += std::format("{:02x}", b);
            if (facts_.serial.empty() || facts_.serial.find_first_not_of('0') == std::string::npos) facts_.serial = std::format("{}#{}", facts_.model, id_);
            unsigned char major = 0, minor = 0, build = 0;
            if (EAFGetFirmwareVersion(id_, &major, &minor, &build) == EAF_SUCCESS) facts_.firmware = std::format("{}.{}.{}", major, minor, build);
            if (const char* version = EAFGetSDKVersion()) facts_.sdk = std::string("ZWO EAF SDK ") + version;
        } catch (...) {
            EAFClose(id_);
            throw;
        }
    }
    ~ZwoEaf() override { EAFClose(id_); }

    FocuserFacts facts() const override { return facts_; }
    int maxPosition() override { return max_; }
    int position() override {
        int p = 0;
        check(EAFGetPosition(id_, &p), "position");
        return p;
    }
    bool moving() override {
        bool moving = false, byHand = false;   // (by hand: its hand controller's buttons; EAFStop doesn't stop that)
        check(EAFIsMoving(id_, &moving, &byHand), "state");
        return moving || byHand;
    }
    void moveTo(int position) override {
        if (position < 0 || position > max_) throw FocuserError(std::format("position {} is outside 0 to {}, the EAF's range", position, max_));
        // An EAF takes no new target while it runs ("the focuser is moving": seen on a real one, firmware 3.3.8, when
        // +100 was pressed twice in a row, which closed the focuser). So it is stopped first, and the move sent once it
        // has come to rest: a few tens of milliseconds, two seconds at the most.
        EAF_ERROR_CODE e = EAFMove(id_, position);
        if (e == EAF_ERROR_MOVING) {
            check(EAFStop(id_), "stop");
            for (int tries = 0; tries < 100 && e == EAF_ERROR_MOVING; ++tries) {
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
                e = EAFMove(id_, position);
            }
        }
        check(e, "move");
    }
    void stop() override { check(EAFStop(id_), "stop"); }
    std::optional<double> temperature() override {
        float t = -273;
        const auto e = EAFGetTemp(id_, &t);
        // "temperature value is unusable" (while it is moved by hand, or no probe): no reading, not a lost focuser
        if (e == EAF_ERROR_GENERAL_ERROR || (e == EAF_SUCCESS && t <= -273)) return std::nullopt;
        check(e, "temperature");
        return static_cast<double>(t);
    }
    std::optional<FocuserOwnSettings> ownSettings() override {
        FocuserOwnSettings s;
        check(EAFGetMaxStep(id_, &s.maxStep), "maximum step");
        max_ = s.maxStep;
        if (int range = 0; EAFStepRange(id_, &range) == EAF_SUCCESS && range > 0) limit_ = range;
        s.maxStepLimit = limit_;
        check(EAFGetReverse(id_, &s.reverse), "direction");
        check(EAFGetBeep(id_, &s.beep), "beep");
        check(EAFGetBacklash(id_, &s.backlash), "backlash");
        return s;
    }
    void setOwnSettings(const FocuserOwnSettings& want) override {
        const auto has = *ownSettings();
        if (want.maxStep != has.maxStep) {
            if (want.maxStep < 1 || (limit_ > 0 && want.maxStep > limit_))
                throw FocuserError(std::format("the EAF's maximum step is between 1 and {}", limit_));
            check(EAFSetMaxStep(id_, want.maxStep), "maximum step");
            max_ = want.maxStep;
        }
        if (want.reverse != has.reverse) check(EAFSetReverse(id_, want.reverse), "direction");
        if (want.beep != has.beep) check(EAFSetBeep(id_, want.beep), "beep");
        if (want.backlash != has.backlash) {
            if (want.backlash < 0 || want.backlash > 255) throw FocuserError("the EAF's own backlash is between 0 and 255 steps");
            check(EAFSetBacklash(id_, want.backlash), "backlash");
        }
    }

private:
    int id_ = -1, max_ = 0, limit_ = 0;
    FocuserFacts facts_;
};
#endif

}  // namespace

bool isSdkFocuserSpec(std::string_view spec) {
    return spec == "sim" || spec == "eaf" || spec.starts_with("eaf:");
}

std::unique_ptr<IFocuserDriver> openSdkFocuser(std::string_view spec) {
    if (spec == "sim") return std::make_unique<SimFocuser>();
    if (spec == "eaf" || spec.starts_with("eaf:")) {
#ifdef SLOPCAP_HAVE_EAF
        if (!sdkAvailable("EAF_focuser.dll")) throw FocuserError("ZWO focuser SDK not found (EAF_focuser.dll)");
        return std::make_unique<ZwoEaf>(indexOf(spec, "eaf"));
#else
        throw FocuserError("this build has no ZWO EAF support (SDK not found at build time)");
#endif
    }
    throw FocuserError(std::format("unknown focuser '{}' (eaf, eaf:N, myfp2:PORT, moonlite:PORT, qfocuser:PORT, sim; or indi, indi:HOST:PORT for one on an INDI server)", spec));
}

std::vector<std::string> listSdkFocusers() {
    std::vector<std::string> out;
#ifdef SLOPCAP_HAVE_EAF
    if (!sdkAvailable("EAF_focuser.dll")) {
        out.push_back("(ZWO focuser SDK not found: EAF_focuser.dll)");
    } else {
        const int n = EAFGetNum();
        for (int i = 0; i < n; ++i) {
            int id = -1;
            EAF_INFO info{};
            if (EAFGetID(i, &id) != EAF_SUCCESS) continue;
            const std::string name = EAFGetProperty(id, &info) == EAF_SUCCESS && info.Name[0] ? std::string(info.Name, strnlen(info.Name, sizeof info.Name)) : "EAF";
            out.push_back(i == 0 ? std::format("eaf      ZWO {}", name) : std::format("eaf:{}    ZWO {}", i, name));
        }
        if (n == 0) out.push_back("(no ZWO EAF found)");
    }
#else
    out.push_back("(no ZWO EAF support in this build)");
#endif
    out.push_back("sim      Simulated focuser");
    return out;
}

}  // namespace slopcap
