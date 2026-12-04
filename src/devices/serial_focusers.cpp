#include "devices/serial_focusers.hpp"

#include "mounts/transport.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <format>
#include <mutex>
#include <thread>
#include <utility>

namespace slopcap {

namespace {

using Clock = std::chrono::steady_clock;

/// One focuser's protocol, blocking, for its thread. Everything throws (mounts::MountError from the link,
/// FocuserError for an answer that makes no sense).
class Wire {
public:
    virtual ~Wire() = default;
    virtual FocuserFacts hello() = 0;                  ///< who is on the port: throws when nothing of this kind answers
    virtual int maxPosition() = 0;
    virtual int position() = 0;
    virtual bool moving(int position) = 0;
    virtual void moveTo(int position) = 0;
    virtual void stop() = 0;
    virtual std::optional<double> temperature() = 0;
};

/// A command and its reply over the link: the reply up to `term` (left out), or nullopt after `ms` without it.
class Exchange {
public:
    explicit Exchange(std::unique_ptr<mounts::ITransport> link) : link_(std::move(link)) {}
    void send(std::string_view command) {
        link_->drain();
        link_->write(command);
    }
    std::optional<std::string> ask(std::string_view command, char term, int ms) {
        send(command);
        std::string got;
        const auto until = Clock::now() + std::chrono::milliseconds(ms);
        for (;;) {
            if (const auto at = got.find(term); at != std::string::npos) return got.substr(0, at);
            const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - Clock::now()).count();
            if (left <= 0) return std::nullopt;
            got += link_->read(static_cast<int>(std::min<long long>(left, 100)));
        }
    }
    /// ... which has to come: no reply is a focuser that is gone.
    std::string must(std::string_view command, char term, int ms = 1500) {
        if (auto reply = ask(command, term, ms)) return *reply;
        throw FocuserError(std::format("no answer from the focuser on {} (unplugged, or switched off?)", link_->name()));
    }
    std::string where() const { return link_->name(); }

private:
    std::unique_ptr<mounts::ITransport> link_;
};

std::optional<long> number(std::string_view text, int base = 10) {
    long v = 0;
    while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
    const auto r = std::from_chars(text.data(), text.data() + text.size(), v, base);
    return r.ec == std::errc() ? std::optional(v) : std::nullopt;
}

// ---------------------------------------------------------------- myFocuserPro2 (the Gemini EAF)
//
// The protocol: myFocuserPro2's serial commands (Robert Brown's open firmware; its "Serial Command Protocol"
// document), as INDI's MyFocuserPro2 driver uses them (indi/drivers/focuser/myfocuserpro2.cpp was the reference for
// the wire format; none of its code is here). Commands are ":NN...#", replies a letter, the value and "#":
//   :03#  firmware            F291#          :00#  position      P12345#
//   :01#  moving              I0# / I1#      :05N# go to N       (no reply)
//   :27#  halt                (no reply)     :08#  maximum step  M60000#
//   :06#  temperature, °C     Z18.25#        :83#  has a probe   c0# / c1# (older firmware: no answer)
// 9600 baud unless the spec says another (the firmware's speed is a setting of its own).
class MyFocuserPro2 : public Wire {
public:
    explicit MyFocuserPro2(std::unique_ptr<mounts::ITransport> link) : x_(std::move(link)) {}
    FocuserFacts hello() override {
        // An Arduino may still be starting (some boards reset when their port opens): asked up to three times
        std::optional<std::string> firmware;
        for (int tries = 0; tries < 3 && !(firmware && firmware->starts_with('F')); ++tries) firmware = x_.ask(":03#", '#', 1000);
        if (!firmware || !firmware->starts_with('F'))
            throw FocuserError(std::format("no myFocuserPro2 focuser answered on {} (the wrong port, or another speed: PORT@BAUD?)", x_.where()));
        if (const auto probe = x_.ask(":83#", '#', 400); probe && *probe == "c0") probe_ = false;
        return {"myFocuserPro2", "myFocuserPro2", "", firmware->substr(1), ""};
    }
    int maxPosition() override { return static_cast<int>(value(":08#", 'M')); }
    int position() override { return static_cast<int>(value(":00#", 'P')); }
    bool moving(int) override { return value(":01#", 'I') != 0; }
    void moveTo(int position) override { x_.send(std::format(":05{}#", position)); }
    void stop() override { x_.send(":27#"); }
    std::optional<double> temperature() override {
        if (!probe_) return std::nullopt;
        const auto reply = x_.must(":06#", '#');
        try {
            if (reply.starts_with('Z')) return std::stod(reply.substr(1));
        } catch (const std::exception&) {
        }
        return std::nullopt;
    }

private:
    long value(std::string_view command, char letter) {
        const auto reply = x_.must(command, '#');
        if (const auto v = reply.starts_with(letter) ? number(std::string_view(reply).substr(1)) : std::nullopt) return *v;
        throw FocuserError(std::format("the focuser answered {} with '{}'", command, reply));
    }
    Exchange x_;
    bool probe_ = true;
};

// ---------------------------------------------------------------- MoonLite and compatibles
//
// The protocol: MoonLite's serial commands, as INDI's MoonLite driver uses them (indi/drivers/focuser/moonlite.cpp
// was the reference for the wire format; none of its code is here). Values are hexadecimal:
//   :GV#  firmware   10#             :GP#  position        0FA0#
//   :GI#  moving     00# / 01#       :SN0FA0# then :FG#    go to 0x0FA0 (no replies)
//   :FQ#  halt       (no reply)      :C# then :GT#         temperature: a signed 16-bit value, half degrees C
// It has no command for its range: four hexadecimal digits, 0 to 65535. 9600 baud unless the spec says another.
class MoonLite : public Wire {
public:
    explicit MoonLite(std::unique_ptr<mounts::ITransport> link) : x_(std::move(link)) {}
    FocuserFacts hello() override {
        std::optional<std::string> version;
        for (int tries = 0; tries < 3 && !ok(version); ++tries) version = x_.ask(":GV#", '#', 1000);
        if (!ok(version))
            throw FocuserError(std::format("no MoonLite focuser answered on {} (the wrong port, or another speed: PORT@BAUD?)", x_.where()));
        return {"MoonLite", "MoonLite (or compatible)", "", std::format("{}.{}", (*version)[0], (*version)[1]), ""};
    }
    int maxPosition() override { return 65535; }
    int position() override { return static_cast<int>(hex(":GP#")); }
    bool moving(int) override { return x_.must(":GI#", '#').ends_with('1'); }
    void moveTo(int position) override {
        x_.send(std::format(":SN{:04X}#", position));
        x_.send(":FG#");
    }
    void stop() override { x_.send(":FQ#"); }
    std::optional<double> temperature() override {
        x_.send(":C#");   // (start a reading)
        const auto v = number(x_.must(":GT#", '#'), 16);
        if (!v) return std::nullopt;
        return static_cast<int16_t>(*v & 0xffff) / 2.0;
    }

private:
    static bool ok(const std::optional<std::string>& version) { return version && version->size() == 2; }
    long hex(std::string_view command) {
        const auto reply = x_.must(command, '#');
        if (const auto v = number(reply, 16)) return *v;
        throw FocuserError(std::format("the focuser answered {} with '{}'", command, reply));
    }
    Exchange x_;
};

// ---------------------------------------------------------------- QHY Q-Focuser
//
// The protocol: the Q-Focuser's JSON commands over its USB serial port, as INDI's driver for it uses them
// (indi-3rdparty/indi-qhy/qhy_focuser.cpp was the reference for the wire format; none of its code is here). A command
// is {"cmd_id":N,...}; the reply is one JSON object, read up to its closing brace, with "idx": N and that command's
// values:
//   1  who are you      "id", "version" (and "bv", the board's)      5  position    "pos"
//   6  go to "tar"                                                     3  halt
//   4  temperatures     "o_t" (the probe) and "c_t" (the chip), thousandths of a degree C
// It has no command for whether it moves: it has arrived when its position is the target. Nor one for its range:
// SlopCap uses 0 to 64000, the positive half of the range INDI's driver starts with (the Q-Focuser itself also goes
// below zero).
class QFocuser : public Wire {
public:
    explicit QFocuser(std::unique_ptr<mounts::ITransport> link) : x_(std::move(link)) {}
    FocuserFacts hello() override {
        std::optional<std::string> who;
        for (int tries = 0; tries < 2 && !(who && text(*who, "version")); ++tries) who = x_.ask(R"({"cmd_id":1})", '}', 1500);
        if (!who || !text(*who, "version") || field(*who, "idx") != 1)
            throw FocuserError(std::format("no QHY Q-Focuser answered on {} (the wrong port?)", x_.where()));
        FocuserFacts f{"Q-Focuser", "QHY", text(*who, "id").value_or(""), *text(*who, "version"), ""};
        if (const auto board = text(*who, "bv")) f.firmware += std::format(" (board {})", *board);
        return f;
    }
    int maxPosition() override { return 64000; }
    int position() override {
        const auto reply = x_.must(R"({"cmd_id":5})", '}', 3000);
        if (const auto p = field(reply, "pos")) return static_cast<int>(*p);
        throw FocuserError(std::format("the Q-Focuser answered its position with '{}}}'", reply));
    }
    bool moving(int position) override {
        if (target_ && *target_ == position) target_.reset();
        return target_.has_value();
    }
    void moveTo(int position) override {
        x_.must(std::format(R"({{"cmd_id":6,"tar":{}}})", position), '}', 3000);
        target_ = position;
    }
    void stop() override {
        x_.must(R"({"cmd_id":3})", '}', 3000);
        target_.reset();
    }
    std::optional<double> temperature() override {
        const auto reply = x_.must(R"({"cmd_id":4})", '}', 3000);
        if (const auto t = field(reply, "o_t")) return static_cast<double>(*t) / 1000.0;
        return std::nullopt;
    }

private:
    /// A whole-number field of a flat JSON object ("key": 123), which is all its replies' values this driver reads.
    static std::optional<long> field(std::string_view object, std::string_view key) {
        const auto at = object.find(std::format("\"{}\"", key));
        if (at == std::string_view::npos) return std::nullopt;
        auto rest = object.substr(at + key.size() + 2);
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == ':' || rest.front() == '"')) rest.remove_prefix(1);
        return number(rest);
    }
    /// A field's value as it is written (a number, or a string without its quotes).
    static std::optional<std::string> text(std::string_view object, std::string_view key) {
        const auto at = object.find(std::format("\"{}\"", key));
        if (at == std::string_view::npos) return std::nullopt;
        auto rest = object.substr(at + key.size() + 2);
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == ':' || rest.front() == '"')) rest.remove_prefix(1);
        const auto end = rest.find_first_of("\",}");
        return std::string(rest.substr(0, end));
    }
    Exchange x_;
    std::optional<int> target_;
};

// ---------------------------------------------------------------- the thread

/// A serial focuser as an IFocuserDriver: its Wire runs on a thread of this object's, which asks it where it is a
/// few times a second and sends the moves and stops asked for here; the calls return what was last heard.
class SerialFocuser : public IFocuserDriver {
public:
    explicit SerialFocuser(std::unique_ptr<Wire> wire) : wire_(std::move(wire)) {
        guarded([&] {
            facts_ = wire_->hello();
            max_ = wire_->maxPosition();
            position_ = wire_->position();
            moving_ = wire_->moving(position_);
            probe_ = wire_->temperature();
        });
        thread_ = std::thread([this] { run(); });
    }
    ~SerialFocuser() override {
        {
            const std::lock_guard lock(m_);
            quit_ = true;
        }
        wake_.notify_all();
        thread_.join();
    }

    FocuserFacts facts() const override { return facts_; }
    int maxPosition() override { return max_; }
    int position() override { return heard().position; }
    bool moving() override { return heard().moving; }
    std::optional<double> temperature() override { return heard().probe; }
    void moveTo(int position) override {
        if (position < 0 || position > max_) throw FocuserError(std::format("position {} is outside 0 to {}, the focuser's range", position, max_));
        {
            const std::lock_guard lock(m_);
            if (!error_.empty()) throw FocuserError(error_);
            goTo_ = position;
            halt_ = false;
            moving_ = true;   // (from now: the thread sends it in a moment)
        }
        wake_.notify_all();
    }
    void stop() override {
        {
            const std::lock_guard lock(m_);
            if (!error_.empty()) throw FocuserError(error_);
            goTo_.reset();
            halt_ = true;
        }
        wake_.notify_all();
    }

private:
    struct Heard {
        int position;
        bool moving;
        std::optional<double> probe;
    };
    /// What the thread last heard, or what went wrong on it, thrown.
    Heard heard() {
        const std::lock_guard lock(m_);
        if (!error_.empty()) throw FocuserError(error_);
        return {position_, moving_, probe_};
    }
    template <typename F>
    static void guarded(F&& f) {
        try {
            f();
        } catch (const mounts::MountError& e) {   // (the link's own: the port went away)
            throw FocuserError(e.what());
        }
    }
    void run() {
        auto nextProbe = Clock::now();
        for (;;) {
            std::optional<int> goTo;
            bool halt = false;
            {
                std::unique_lock lock(m_);
                wake_.wait_for(lock, std::chrono::milliseconds(moving_ ? 120 : 400), [&] { return quit_ || goTo_ || halt_; });
                if (quit_) return;
                goTo = std::exchange(goTo_, std::nullopt);
                halt = std::exchange(halt_, false);
            }
            try {
                guarded([&] {
                    if (halt) wire_->stop();
                    if (goTo) wire_->moveTo(*goTo);
                    const int position = wire_->position();
                    const bool moving = wire_->moving(position);
                    std::optional<double> probe;
                    const bool readProbe = Clock::now() >= nextProbe;
                    if (readProbe) {
                        probe = wire_->temperature();
                        nextProbe = Clock::now() + std::chrono::seconds(2);
                    }
                    const std::lock_guard lock(m_);
                    position_ = position;
                    moving_ = moving || goTo_.has_value();
                    if (readProbe) probe_ = probe;
                });
            } catch (const FocuserError& e) {
                const std::lock_guard lock(m_);
                error_ = e.what();
                return;
            }
        }
    }

    std::unique_ptr<Wire> wire_;
    FocuserFacts facts_;
    int max_ = 0;
    std::mutex m_;
    std::condition_variable wake_;
    int position_ = 0;
    bool moving_ = false;
    std::optional<double> probe_;
    std::optional<int> goTo_;
    bool halt_ = false, quit_ = false;
    std::string error_;
    std::thread thread_;   // last: it uses everything above
};

struct Maker {
    const char* prefix;
    const char* name;
    int baud, tcpPort;
};
const Maker kMakers[] = {
    {"myfp2", "myFocuserPro2 (Gemini EAF)", 9600, 2020},
    {"moonlite", "MoonLite or compatible", 9600, 0},
    {"qfocuser", "QHY Q-Focuser", 9600, 0},
};

/// The maker a spec names and the port after it; nullptr: not a serial focuser's spec.
const Maker* makerOf(std::string_view spec, std::string* where = nullptr) {
    const auto colon = spec.find(':');
    if (colon == std::string_view::npos || colon + 1 >= spec.size()) return nullptr;
    std::string_view prefix = spec.substr(0, colon);
    if (prefix == "gemini") prefix = "myfp2";   // (the Gemini EAF is a myFocuserPro2 controller)
    for (const auto& m : kMakers)
        if (prefix == m.prefix) {
            if (where) *where = std::string(spec.substr(colon + 1));
            return &m;
        }
    return nullptr;
}

std::unique_ptr<Wire> wireFor(const Maker& maker, std::unique_ptr<mounts::ITransport> link) {
    const std::string_view prefix = maker.prefix;
    if (prefix == "myfp2") return std::make_unique<MyFocuserPro2>(std::move(link));
    if (prefix == "moonlite") return std::make_unique<MoonLite>(std::move(link));
    return std::make_unique<QFocuser>(std::move(link));
}

}  // namespace

bool isSerialFocuserSpec(std::string_view spec) { return makerOf(spec) != nullptr; }

bool isFocuserDriverSpec(std::string_view spec) { return isSdkFocuserSpec(spec) || isSerialFocuserSpec(spec); }

std::unique_ptr<IFocuserDriver> openSerialFocuser(std::string_view spec, mounts::TransportFactory link) {
    std::string where;
    const Maker* maker = makerOf(spec, &where);
    if (!maker) throw FocuserError(std::format("'{}' names no serial focuser (myfp2:PORT, moonlite:PORT, qfocuser:PORT)", spec));
    try {
        auto transport = link ? link() : mounts::openTransport(where, maker->baud, maker->tcpPort);
        return std::make_unique<SerialFocuser>(wireFor(*maker, std::move(transport)));
    } catch (const mounts::MountError& e) {   // (the port didn't open)
        throw FocuserError(e.what());
    }
}

std::unique_ptr<IFocuserDriver> openFocuserDriver(std::string_view spec) {
    if (isSerialFocuserSpec(spec)) return openSerialFocuser(spec, {});
    for (const auto& m : kMakers)   // a maker named without its port
        if (spec == m.prefix || spec == "gemini") throw FocuserError(std::format("{} needs its serial port: {}:PORT (COM6, /dev/ttyUSB0)", spec, spec));
    return openSdkFocuser(spec);
}

std::vector<std::string> serialFocuserKinds() {
    std::vector<std::string> out;
    for (const auto& m : kMakers) out.push_back(std::format("{}  {}", m.prefix, m.name));
    return out;
}

std::vector<std::string> listFocusers() {
    auto out = listSdkFocusers();
    const std::string sim = out.back();   // (the simulated one stays last)
    out.pop_back();
    const auto ports = mounts::listSerialPorts();
    for (const auto& port : ports)
        for (const auto& m : kMakers) out.push_back(std::format("{}:{}  {} on {}", m.prefix, port, m.name, port));
    if (ports.empty()) out.push_back("(no serial port found: myfp2:PORT, moonlite:PORT and qfocuser:PORT take one)");
    out.push_back(sim);
    return out;
}

}  // namespace slopcap
