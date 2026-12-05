#include "analysis/sidecar.hpp"

#include <algorithm>
#include <format>

namespace slopcap::analysis {

std::optional<double> imageScale(std::optional<double> focalLengthMm, double pixelUm, int binning) {
    if (!focalLengthMm || !(*focalLengthMm > 0) || !(pixelUm > 0)) return std::nullopt;
    return 206.265 * pixelUm * std::max(1, binning) / *focalLengthMm;
}

std::vector<std::pair<std::string, std::string>> targetSidecarLines(std::string_view target, double jdUtc, const std::optional<Site>& site,
                                                                    std::optional<double> focalLengthMm, double pixelUm, int binning) {
    std::vector<std::pair<std::string, std::string>> out;
    const auto body = bodyFromName(target);
    if (!body) return out;
    const BodyState s = bodyState(*body, jdUtc, site);
    auto add = [&out](const char* key, std::string value) { out.emplace_back(key, std::move(value)); };
    auto degrees = [&add](const char* key, const std::optional<double>& v, int decimals) {
        if (v) add(key, std::format("{:.{}f} deg", *v, decimals));
    };

    if (site) add("Site", std::format("{:.4f}, {:.4f} deg", site->latitude, site->longitude));
    if (s.sky) {
        degrees("Altitude", s.sky->apparentAltitudeDeg, 2);
        degrees("Azimuth", s.sky->azimuthDeg, 2);
        if (s.sky->airmass) add("Airmass", std::format("{:.3f}", *s.sky->airmass));
    }
    if (*body == Body::Moon) add("Distance", std::format("{:.0f} km", s.distanceAu * 149597870.7));
    else add("Distance", std::format("{:.4f} AU", s.distanceAu));
    add("Diameter", std::format("{:.2f} arcsec", s.diameterArcsec));
    add("Magnitude", std::format("{:.1f}", s.magnitude));
    if (*body != Body::Sun) add("Illuminated", std::format("{:.1f} %", s.illuminated * 100.0));
    degrees("CM1", s.cm1, 1);
    degrees("CM2", s.cm2, 1);
    degrees("CM3", s.cm3, 1);
    degrees("CM", s.cm, 1);
    if (*body == Body::Saturn) degrees("RingTilt", s.ringTiltDeg, 1);
    degrees("PoleAngle", s.poleAngleDeg, 1);
    if (*body != Body::Moon) degrees("SubEarthLat", s.subEarthLatitudeDeg, 1);
    degrees("LibrationLon", s.librationLongitudeDeg, 2);
    degrees("LibrationLat", s.librationLatitudeDeg, 2);
    degrees("Colongitude", s.colongitudeDeg, 2);
    if (const auto scale = imageScale(focalLengthMm, pixelUm, binning)) add("ImageScale", std::format("{:.4f} arcsec/px", *scale));
    return out;
}

}  // namespace slopcap::analysis
