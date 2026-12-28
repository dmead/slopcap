// What a recording's sidecar (.txt) says about its target: where it stood, how big and how bright it was, which
// longitude faced the camera, and the image scale, from analysis/ephemeris. The window writes the lines as KEY=VALUE.
#pragma once

#include "analysis/ephemeris.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace slopcap::analysis {

/// Image scale, arcseconds per pixel: 206.265 · pixel size (µm) · binning / focal length (mm). None when the focal
/// length or the pixel size isn't known (0).
std::optional<double> imageScale(std::optional<double> focalLengthMm, double pixelUm, int binning);

/// Key / value lines about the body named `target` (bodyFromName(): "Jupiter", "moon", ...) at `jdUtc`, in this
/// order, each only when it is known and the body has it; none at all when `target` names no body.
///   Altitude     "41.32 deg"              as the air lifts it (apparent)                 with a site
///   Azimuth      "183.07 deg"             from north through east                        with a site
///   Airmass      "1.512"                                                                 with a site, above the horizon
///   Distance     "4.5364 AU"              the Moon: "384400 km"
///   Diameter     "43.46 arcsec"           equatorial (Saturn: the globe)
///   Magnitude    "-2.5"
///   Illuminated  "99.1 %"                 not for the Sun
///   CM1 CM2 CM3  "123.4 deg"              Jupiter: all three; Saturn: CM1 and CM3
///   CM           "123.4 deg"              Mars
///   RingTilt     "7.4 deg"                Saturn; + = the rings' north face
///   PoleAngle    "339.5 deg"              the north pole's position angle (north through east)
///   SubEarthLat  "-2.5 deg"               planetocentric latitude of the disc's centre; not for the Moon
///   LibrationLon, LibrationLat, Colongitude   "-4.21 deg" ...   the Moon
///   ImageScale   "0.0785 arcsec/px"       with a focal length and a pixel size
/// From the site when one is given (it matters for the Moon), else from the Earth's centre. Longitudes are west
/// (planetographic) on the planets and east on the Moon, as analysis/ephemeris.hpp explains.
/// The site itself is never a line: these files are passed around with the recordings, and it is where somebody lives.
std::vector<std::pair<std::string, std::string>> targetSidecarLines(std::string_view target, double jdUtc, const std::optional<Site>& site,
                                                                    std::optional<double> focalLengthMm, double pixelUm, int binning);

}  // namespace slopcap::analysis
