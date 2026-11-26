// Fake serial focusers (see fake_focusers.hpp).
#include "fakes/fake_focusers.hpp"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <format>

namespace slopcap::test {

int FakeSerialFocuser::settle() {
    const auto now = std::chrono::steady_clock::now();
    const double can = std::chrono::duration<double>(now - seen_).count() * stepsPerSecond;
    seen_ = now;
    const double left = target_ - at_;
    at_ = std::abs(left) <= can ? target_ : at_ + (left > 0 ? can : -can);
    return static_cast<int>(std::lround(at_));
}

int FakeSerialFocuser::position() {
    const std::lock_guard lock(m_);
    return settle();
}

int FakeSerialFocuser::targetNow() {
    const std::lock_guard lock(m_);
    return target_;
}

void FakeSerialFocuser::moveTo(int position) {
    const std::lock_guard lock(m_);
    settle();
    target_ = position;
    movedTo_.push_back(position);
}

void FakeSerialFocuser::halt() {
    const std::lock_guard lock(m_);
    target_ = settle();
    at_ = target_;
    ++halts;
}

void FakeSerialFocuser::put(int position) {
    const std::lock_guard lock(m_);
    at_ = target_ = position;
}

std::vector<int> FakeSerialFocuser::movedTo() {
    const std::lock_guard lock(m_);
    return movedTo_;
}

namespace {

int numberIn(std::string_view text, int base = 10) {
    int v = 0;
    std::from_chars(text.data(), text.data() + text.size(), v, base);
    return v;
}

}  // namespace

Device fakeMyFocuserPro2(std::shared_ptr<FakeSerialFocuser> f) {
    return [f](std::string_view cmd) -> std::string {
        if (f->silent || cmd.size() < 4 || cmd.front() != ':' || cmd.back() != '#') return {};
        const std::string_view code = cmd.substr(1, 2), value = cmd.substr(3, cmd.size() - 4);
        if (code == "03") return "F291#";
        if (code == "00") return std::format("P{}#", f->position());
        if (code == "01") return std::format("I{}#", f->moving() ? 1 : 0);
        if (code == "08") return std::format("M{}#", f->maxStep.load());
        if (code == "06") return std::format("Z{:.2f}#", f->temperature.load());
        if (code == "83") return f->probe ? "c1#" : "c0#";
        if (code == "05") f->moveTo(numberIn(value));
        if (code == "27") f->halt();
        return {};   // (the commands that set something answer nothing)
    };
}

Device fakeMoonLite(std::shared_ptr<FakeSerialFocuser> f) {
    auto next = std::make_shared<int>(0);   // the new position, set with :SN, gone to with :FG
    return [f, next](std::string_view cmd) -> std::string {
        if (f->silent || cmd.size() < 3 || cmd.front() != ':' || cmd.back() != '#') return {};
        const std::string_view body = cmd.substr(1, cmd.size() - 2);
        if (body == "GV") return "10#";
        if (body == "GP") return std::format("{:04X}#", f->position());
        if (body == "GI") return f->moving() ? "01#" : "00#";
        if (body == "GT") return std::format("{:04X}#", static_cast<unsigned>(static_cast<int16_t>(std::lround(f->temperature * 2))) & 0xffffu);
        if (body.starts_with("SN")) *next = numberIn(body.substr(2), 16);
        if (body == "FG") f->moveTo(*next);
        if (body == "FQ") f->halt();
        return {};
    };
}

Device fakeQFocuser(std::shared_ptr<FakeSerialFocuser> f) {
    return [f](std::string_view cmd) -> std::string {
        const auto id = cmd.find("\"cmd_id\":");
        if (f->silent || id == std::string_view::npos) return {};
        const int n = numberIn(cmd.substr(id + 9));
        switch (n) {
            case 1: return R"({"idx":1,"id":"QF0042","version":20230915,"bv":3})";
            case 5: return std::format(R"({{"idx":5,"pos":{}}})", f->position());
            case 4:
                return std::format(R"({{"idx":4,"o_t":{},"c_t":31000,"c_r":121}})", static_cast<long>(std::lround(f->temperature * 1000)));
            case 6:
                if (const auto tar = cmd.find("\"tar\":"); tar != std::string_view::npos) f->moveTo(numberIn(cmd.substr(tar + 6)));
                return R"({"idx":6})";
            case 3:
                f->halt();
                return R"({"idx":3})";
            default: return std::format(R"({{"idx":{}}})", n);
        }
    };
}

}  // namespace slopcap::test
