// The geometry behind the Framing page (app/framing_page.hpp): where a point of the sky near a target falls on the
// Moon's surface or on a picture of the Sun, where the camera's frame lies at its angle, and how sky offsets and
// right ascension and declination turn into each other.
//
// Places near a target are OFFSETS on the sky, in arcseconds east and north of a centre (the target's), as a mount
// moves and as mosaics count them (analysis/mosaic.hpp). Across the few degrees of a framing picture the tangent
// plane (the gnomonic projection, the one sky surveys' TAN images use) is exact for straight lines and close enough
// for everything else.
//
// The Moon is drawn from a map of its surface: an equirectangular (latitude-longitude) picture, longitude -180 at the
// left edge to +180 at the right (east positive, toward Mare Crisium), latitude +90 at the top. A point of the sky on
// the disc is a point of the sphere turned so that the sub-observer point (the libration) faces us and the Moon's
// north pole stands at its position angle; the Sun's selenographic colongitude says where it is day.
// The Sun is drawn from a picture of it with solar north up and solar east to the left, as the Solar Dynamics
// Observatory's are: turned by the solar north pole's position angle, and scaled to its size tonight.
#pragma once

#include <array>
#include <optional>

namespace slopcap::analysis {

struct SkyOffset {
    double east = 0, north = 0;   ///< arcseconds on the sky
};

/// The offset of (ra, dec) from (ra0, dec0) in the tangent plane at the latter; hours and degrees, of one equinox.
/// None for a place 90 degrees or more away.
std::optional<SkyOffset> offsetOf(double ra, double dec, double ra0, double dec0);
/// ... and back: the place (hours, degrees) at an offset from (ra0, dec0).
void placeAt(const SkyOffset& off, double ra0, double dec0, double& ra, double& dec);

/// The camera's frame on the sky: its size, and its angle: the position angle of its "up" (the top of the picture as
/// shown) from north through east, degrees.
struct FrameGeometry {
    double width = 0, height = 0;   ///< arcseconds: along the picture's rows, and its columns
    double angle = 0;
};
/// The frame's corners (top left, top right, bottom right, bottom left of the picture as shown) when its centre is at
/// `centre`. The picture as shown is the sky as seen with north up and east to the left, turned by the angle.
std::array<SkyOffset, 4> frameCorners(const FrameGeometry& frame, const SkyOffset& centre);
/// Is `p` inside the frame centred at `centre`?
bool insideFrame(const FrameGeometry& frame, const SkyOffset& centre, const SkyOffset& p);

/// The camera's angle (as FrameGeometry has it) from how the picture moves when the mount is pulsed east and north:
/// `east*` and `north*` in sensor pixels (x to the right, y down), as the automation's calibration has them. None when
/// they are no directions.
std::optional<double> cameraAngle(double eastX, double eastY, double northX, double northY);

/// How the Moon is seen at a moment: from analysis::BodyState.
struct MoonView {
    double diameterArcsec = 0;
    double poleAngleDeg = 0;                         ///< its north pole's position angle
    double librationLongitudeDeg = 0, librationLatitudeDeg = 0;   ///< the sub-observer point, east positive
    double colongitudeDeg = 0;                       ///< the Sun's selenographic colongitude
};
struct MoonPoint {
    double longitudeDeg = 0, latitudeDeg = 0;   ///< selenographic, east positive
    double sunCos = 0;                          ///< the cosine of the Sun's distance from the zenith there: > 0 is day
};
/// The point of the Moon's surface at `off` from the disc's centre; none off the disc.
std::optional<MoonPoint> moonPointAt(const SkyOffset& off, const MoonView& moon);

/// Where `off` from the Sun's centre falls on a picture of the Sun with solar north up and solar east to the left:
/// x toward the picture's right, y toward its top, in solar radii (inside the disc within 1). `poleAngleDeg`: the
/// solar north pole's position angle.
SkyOffset sunPictureAt(const SkyOffset& off, double diameterArcsec, double poleAngleDeg);

}  // namespace slopcap::analysis
