// A fake of ZWO's focuser SDK (libEAFFocuser / EAF_focuser.dll), like the filter wheel's (fake_efw.hpp): the C
// functions src/devices/focuser_driver.cpp calls, defined in the test program, over scripted focusers that run toward
// their target at a finite speed as time passes.
#pragma once

#include <chrono>
#include <map>
#include <string>
#include <vector>

namespace fake {

struct EafDevice {
    std::string name = "EAF";
    double at = 30000;              ///< where it is (it runs toward `target` between looks)
    int target = 30000;
    double stepsPerSecond = 20000;
    int maxStep = 60000;            ///< its own maximum (EAFGetMaxStep / EAFSetMaxStep)
    int range = 120000;             ///< the highest maximum it takes (EAF_INFO::MaxStep, EAFStepRange)
    float temperature = 7.5f;
    bool temperatureOk = true;      ///< false: "temperature value is unusable" (moved by hand, no probe)
    bool reverse = false, beep = true;
    int backlash = 15;
    unsigned char firmware[3] = {2, 1, 7};
    bool open = false;
    bool heldElsewhere = false;     ///< another program has it: EAFOpen fails
    bool removed = false;           ///< unplugged
    bool errorState = false;
    bool byHand = false;            ///< its hand controller is moving it
    /// As the real one (firmware 3.3.8): EAFMove while it runs is refused with EAF_ERROR_MOVING. `refusals` counts them.
    bool refusesWhileMoving = true;
    int refusals = 0;
    int opens = 0, closes = 0, stops = 0;
    std::vector<int> movedTo;       ///< every EAFMove's target, in order
    std::chrono::steady_clock::time_point seen = std::chrono::steady_clock::now();
    /// Where it has got to by now.
    int position();
    bool moving() { return position() != target; }
};

struct Eaf {
    std::vector<EafDevice> devices{EafDevice{}};
    std::map<std::string, int> fail;   ///< SDK function name -> the error code it returns (until erased)
    EafDevice& dev(std::size_t i = 0) { return devices.at(i); }
    void reset() { *this = Eaf{}; }
};
Eaf& eaf();

}  // namespace fake
