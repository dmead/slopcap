#include "analysis/framing.hpp"

#include <algorithm>
#include <cmath>

namespace slopcap::analysis {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180;
constexpr double kArcsec = kDeg / 3600;
}  // namespace

std::optional<SkyOffset> offsetOf(double ra, double dec, double ra0, double dec0) {
    const double a = ra * 15 * kDeg, d = dec * kDeg, a0 = ra0 * 15 * kDeg, d0 = dec0 * kDeg;
    const double cosc = std::sin(d0) * std::sin(d) + std::cos(d0) * std::cos(d) * std::cos(a - a0);
    if (cosc <= 1e-9) return std::nullopt;
    const double x = std::cos(d) * std::sin(a - a0) / cosc;
    const double y = (std::cos(d0) * std::sin(d) - std::sin(d0) * std::cos(d) * std::cos(a - a0)) / cosc;
    return SkyOffset{x / kArcsec, y / kArcsec};
}

void placeAt(const SkyOffset& off, double ra0, double dec0, double& ra, double& dec) {
    const double x = off.east * kArcsec, y = off.north * kArcsec, a0 = ra0 * 15 * kDeg, d0 = dec0 * kDeg;
    const double rho = std::hypot(x, y);
    if (rho == 0) {
        ra = ra0, dec = dec0;
        return;
    }
    const double c = std::atan(rho);
    const double d = std::asin(std::cos(c) * std::sin(d0) + y * std::sin(c) * std::cos(d0) / rho);
    const double a = a0 + std::atan2(x * std::sin(c), rho * std::cos(d0) * std::cos(c) - y * std::sin(d0) * std::sin(c));
    ra = std::fmod(a / kDeg / 15 + 48, 24);
    dec = d / kDeg;
}

std::array<SkyOffset, 4> frameCorners(const FrameGeometry& f, const SkyOffset& c) {
    // "up" on the picture as shown points at the position angle; its "right" is that turned as west is from north
    const double t = f.angle * kDeg;
    const double ue = std::sin(t), un = std::cos(t);    // up, in (east, north)
    const double re = -std::cos(t), rn = std::sin(t);   // right
    auto at = [&](double x, double y) { return SkyOffset{c.east + x * re + y * ue, c.north + x * rn + y * un}; };
    const double w = f.width / 2, h = f.height / 2;
    return {at(-w, h), at(w, h), at(w, -h), at(-w, -h)};
}

bool insideFrame(const FrameGeometry& f, const SkyOffset& c, const SkyOffset& p) {
    const double t = f.angle * kDeg;
    const double de = p.east - c.east, dn = p.north - c.north;
    const double x = de * -std::cos(t) + dn * std::sin(t), y = de * std::sin(t) + dn * std::cos(t);
    return std::abs(x) <= f.width / 2 && std::abs(y) <= f.height / 2;
}

std::optional<double> cameraAngle(double eastX, double eastY, double northX, double northY) {
    // A target moving east or north on the sky moves the picture the other way from how pulsing the mount east or
    // north does: the sky's east and north as directions in the picture
    const double le = std::hypot(eastX, eastY), ln = std::hypot(northX, northY);
    if (le < 1e-12 || ln < 1e-12) return std::nullopt;
    const double ex = -eastX / le, ey = -eastY / le, nx = -northX / ln, ny = -northY / ln;
    // the picture's up, (0, -1) in sensor pixels, as a mix of the two: solve up = a e + b n
    const double det = ex * ny - ey * nx;
    if (std::abs(det) < 0.2) return std::nullopt;   // (no two directions)
    const double a = (0 * ny - (-1) * nx) / det, b = (ex * (-1) - ey * 0) / det;
    double angle = std::atan2(a, b) / kDeg;
    if (angle < 0) angle += 360;
    return angle;
}

std::optional<MoonPoint> moonPointAt(const SkyOffset& off, const MoonView& m) {
    const double r = m.diameterArcsec / 2;
    if (r <= 0) return std::nullopt;
    // on the disc: x toward the Moon's east (celestial west, turned with its pole), y toward its north, in radii
    const double p = m.poleAngleDeg * kDeg;
    const double x = (off.east * -std::cos(p) + off.north * std::sin(p)) / r;
    const double y = (off.east * std::sin(p) + off.north * std::cos(p)) / r;
    const double rr = x * x + y * y;
    if (rr > 1) return std::nullopt;
    const double z = std::sqrt(1 - rr);
    // into the Moon's own frame (X to longitude 0, Y to 90 east, Z its north pole), the sub-observer point facing us
    const double l0 = m.librationLongitudeDeg * kDeg, b0 = m.librationLatitudeDeg * kDeg;
    const double ox = std::cos(b0) * std::cos(l0), oy = std::cos(b0) * std::sin(l0), oz = std::sin(b0);
    const double ex = -std::sin(l0), ey = std::cos(l0);
    const double nx = -std::sin(b0) * std::cos(l0), ny = -std::sin(b0) * std::sin(l0), nz = std::cos(b0);
    const double vx = x * ex + y * nx + z * ox, vy = x * ey + y * ny + z * oy, vz = y * nz + z * oz;
    MoonPoint out;
    out.latitudeDeg = std::asin(std::clamp(vz, -1.0, 1.0)) / kDeg;
    out.longitudeDeg = std::atan2(vy, vx) / kDeg;
    // the Sun overhead at the longitude 90 degrees east of the morning terminator (its latitude, a degree or so, left out)
    const double ls = (90 - m.colongitudeDeg) * kDeg;
    out.sunCos = vx * std::cos(ls) + vy * std::sin(ls);
    return out;
}

SkyOffset sunPictureAt(const SkyOffset& off, double diameterArcsec, double poleAngleDeg) {
    const double r = diameterArcsec / 2;
    if (r <= 0) return {};
    const double p = poleAngleDeg * kDeg;
    // the picture's right is solar west, its top solar north: celestial west and north turned by the pole's angle
    return {(off.east * -std::cos(p) + off.north * std::sin(p)) / r, (off.east * std::sin(p) + off.north * std::cos(p)) / r};
}

}  // namespace slopcap::analysis
