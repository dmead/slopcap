// What the device panes set (app/device_panes.hpp) and the window keeps between runs: the focuser's connection and
// behaviour, the optics (critical focus zone, image scale), the site (which targets are up, for the automatic target)
// and which mount.
#pragma once

#include <QString>

#include <optional>

namespace slopcap::app {

struct Settings {
    QString focuserSpec = "indi";   ///< which focuser: "indi" (the server below), or one of SlopCap's own ("eaf", "eaf:1", "sim")
    QString indiServer = "localhost:7624";
    bool focuserAutoConnect = true;
    int backlash = 600;
    bool approachOutward = true;
    double focalRatio = 0;       ///< 0 = unknown
    double micronsPerStep = 0;   ///< 0 = unknown
    double focalLengthMm = 0;    ///< effective (with any Barlow); 0 = unknown
    std::optional<double> latitude, longitude;   ///< the site (east positive), for what is above the horizon
    QString mountSpec;           ///< one of SlopCap's own mount drivers (src/mounts/open_mount.hpp); empty = INDI's mount
    bool mountAutoConnect = false;

    bool operator==(const Settings&) const = default;
};

}  // namespace slopcap::app
