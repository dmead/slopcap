// Fake serial focusers for the built-in focuser drivers' tests (src/devices/serial_focusers.cpp): each speaks one
// maker's wire protocol, written from the same sources as its driver, over the in-memory link the fake mounts use
// (fake_mounts.hpp), on top of one model of a focuser that runs toward its target as time passes. A driver's test
// runs its real wire code end to end.
#pragma once

#include "fakes/fake_mounts.hpp"

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <vector>

namespace slopcap::test {

/// The focuser behind a fake protocol. The driver's thread and the test both use it: everything is locked or atomic.
struct FakeSerialFocuser {
    std::atomic<double> stepsPerSecond{5000};
    std::atomic<int> maxStep{60000};
    std::atomic<double> temperature{18.5};
    std::atomic<bool> probe{true};      ///< it has a temperature probe (asked once, on connecting)
    std::atomic<bool> silent{false};    ///< it answers nothing (switched off; or not this kind of focuser)
    std::atomic<int> halts{0};
    int position();                     ///< where it has got to by now
    bool moving() { return position() != targetNow(); }
    int targetNow();
    void moveTo(int position);          ///< (a protocol's go-to)
    void halt();
    void put(int position);             ///< (the test) it is here, at rest
    std::vector<int> movedTo();         ///< every go-to's target, in order

private:
    std::mutex m_;
    double at_ = 5000;
    int target_ = 5000;
    std::vector<int> movedTo_;
    std::chrono::steady_clock::time_point seen_ = std::chrono::steady_clock::now();
    int settle();   ///< (locked)
};

/// myFocuserPro2 (the Gemini EAF): ":NN...#" commands, letter-and-value replies; firmware 291.
Device fakeMyFocuserPro2(std::shared_ptr<FakeSerialFocuser> focuser);
/// MoonLite: ":XX...#" commands, hexadecimal replies; firmware 1.0. Positions above 65535 don't exist for it.
Device fakeMoonLite(std::shared_ptr<FakeSerialFocuser> focuser);
/// QHY Q-Focuser: {"cmd_id":N,...} commands, {"idx":N,...} replies.
Device fakeQFocuser(std::shared_ptr<FakeSerialFocuser> focuser);

}  // namespace slopcap::test
