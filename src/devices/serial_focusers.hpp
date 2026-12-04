// Focusers on a serial port (USB serial adapters, Arduinos), each speaking its maker's own small protocol, and the
// one way to open any focuser SlopCap drives itself: by a spec with a prefix per maker, as the cameras' are.
//   "eaf" / "eaf:N"        ZWO EAF N, through ZWO's SDK                           (devices/focuser_driver.hpp)
//   "sim"                  the simulated focuser                                   (devices/focuser_driver.hpp)
//   "myfp2:PORT"           a myFocuserPro2 controller, which is what the Gemini EAF is ("gemini:PORT" is the same)
//   "moonlite:PORT"        a MoonLite focuser, or one of the many that speak its protocol
//   "qfocuser:PORT"        QHY's Q-Focuser
// PORT is a serial port as the mounts take it (mounts/transport.hpp): COM6, /dev/ttyUSB0, COM6@115200 for another
// speed. A serial focuser can't be looked for without writing to ports that may be something else's, so none is
// written to until it is named: listFocusers() only offers each maker on each port there is.
//
// The serial links block (a reply can take its timeout), so a serial focuser has a thread of its own: it asks the
// focuser where it is a few times a second and sends what is asked of it; the IFocuserDriver calls return what it
// last heard, and throw what went wrong on that thread. Opening one (the port, and one question to see who answers)
// happens on the caller's thread and takes as long as the handshake's timeout when nothing answers.
//
// Where each protocol is from is at its driver, in serial_focusers.cpp.
#pragma once

#include "devices/focuser_driver.hpp"
#include "mounts/mount_driver.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace slopcap {

/// True for a spec of one of SlopCap's own focuser drivers, the SDK ones and the serial ones ("eaf", "sim",
/// "myfp2:COM6", ...): not INDI's.
bool isFocuserDriverSpec(std::string_view spec);
bool isSerialFocuserSpec(std::string_view spec);

/// Open any of them; throws FocuserError (an unknown name, a port that can't be opened, nothing answering on it).
std::unique_ptr<IFocuserDriver> openFocuserDriver(std::string_view spec);
/// (tests) a serial one over a link made by `link` instead of the spec's port
std::unique_ptr<IFocuserDriver> openSerialFocuser(std::string_view spec, mounts::TransportFactory link);

/// The serial makers as "prefix  name" lines ("myfp2  myFocuserPro2 (Gemini EAF)"): the kinds a page offers, each to
/// be given its port.
std::vector<std::string> serialFocuserKinds();

/// Every choice as "spec  name" lines: the focusers the SDKs find, each serial maker on each serial port this
/// computer has, and the simulated one last (notes, such as a missing SDK, in brackets).
std::vector<std::string> listFocusers();

}  // namespace slopcap
