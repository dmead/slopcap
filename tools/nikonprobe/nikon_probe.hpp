// slopcap-nikonprobe's checks on one camera, apart from its command line (main.cpp) so the tests can run them against
// the fake camera. Each check is timed and recorded, and carries on past what fails where it can. Everything goes
// through nikon::Session, which sends only its own short list of operations: nothing here can delete, format or
// write to the camera's card.
#pragma once

#include "camera/ptp.hpp"
#include "diagnose.hpp"   // the Sony probe's (tools/sonyprobe): what Windows made of a camera
#include "probe.hpp"      // and its JSON value, files to write and transaction trace

#include <ostream>
#include <vector>

namespace nikonprobe {

using sonyprobe::File;
using sonyprobe::Json;

struct Options {
    bool live = true;         ///< start live view and time its frames
    double liveSeconds = 4;   ///< for this long (a long run shows when the camera ends live view by itself)
    bool zoom = true;         ///< try each live view zoom level
    bool setTest = true;      ///< change the shutter speed and ISO one notch and back
    bool shot = true;         ///< take one picture into the camera's memory
    bool keepSerial = false;  ///< the camera's serial number in the report
};

/// Every check on the camera behind `t`: progress lines to `log` as they happen, files (pictures) into `files`.
/// Returns the report's "camera" object.
Json run(slopcap::ptp::Transport& t, const Options& o, std::ostream& log, std::vector<File>& files);

/// Nikon, for the account of what Windows made of the camera.
const sonyprobe::Maker& maker();

}  // namespace nikonprobe
