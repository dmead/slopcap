#include "camera/camera.hpp"

#include <atomic>
#include <cstdio>

namespace slopcap {

namespace {

std::atomic<CameraLogSink> g_log{nullptr};

}  // namespace

void cameraLog(const std::string& line) {
    if (const CameraLogSink sink = g_log.load()) sink(line);
    else std::fprintf(stderr, "camera: %s\n", line.c_str());
}

void setCameraLog(CameraLogSink sink) { g_log = sink; }

const char* bayerName(Bayer b) {
    switch (b) {
        case Bayer::None: return "mono";
        case Bayer::RGGB: return "RGGB";
        case Bayer::GRBG: return "GRBG";
        case Bayer::GBRG: return "GBRG";
        case Bayer::BGGR: return "BGGR";
    }
    return "?";
}

std::size_t ICamera::frameBytes() const {
    const Roi r = roi();
    return static_cast<std::size_t>(r.width) * static_cast<std::size_t>(r.height) * (bitDepth() > 8 ? 2u : 1u);
}

}  // namespace slopcap
