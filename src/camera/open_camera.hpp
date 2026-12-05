// Open any camera from a short spec, for tools and tests:
//   "sim:FILE.ser"  replay a recording in real time      "sim-fast:FILE.ser"  as fast as possible
//   "sim-loop:FILE.ser"  in real time, over and over (demos, long tests)
//   "asi" / "asi:N" ZWO camera N (default 0)            "qhy" / "qhy:N"       QHY camera N
//   "sony" / "sony:N" / "sony:NAME"  a Sony camera on USB in PC Remote mode (src/camera/sony_camera.hpp): the first,
//                    the N-th, or the first whose model contains NAME
//   "nikon" / "nikon:N" / "nikon:NAME"  a Nikon DSLR on USB, its live view as a video camera
//   "nikon-stills" / "nikon-stills:N" / "nikon-stills:NAME"  the same Nikon, test pictures as frames, like the Sony
//                    (src/camera/nikon_camera.hpp)
#pragma once

#include "camera/camera.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace slopcap {

std::unique_ptr<ICamera> openCamera(std::string_view spec);   ///< throws CameraError

/// Every connected real camera as "spec  model" lines (backends that weren't built are noted).
std::vector<std::string> listCameras();

/// Slow one-time camera set-up, best started off the GUI thread at launch (macOS: QHY firmware upload, a few
/// seconds). listCameras() and openCamera() wait for it if it is still running. Does nothing on other platforms.
void prepareCameras();

/// Windows: before calling into a camera SDK, its DLL must load (LoadLibrary), or the delay-loaded call crashes. The
/// tests' fake SDKs live in the test program itself, so they replace that check. nullptr restores it.
using SdkLoadCheck = bool (*)(const char* dll);
void setSdkLoadCheck(SdkLoadCheck check);
/// That check, for the other vendor SDKs (the filter wheel's): always true off Windows.
bool sdkAvailable(const char* dll);

}  // namespace slopcap
