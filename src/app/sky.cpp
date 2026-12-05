#include "app/sky.hpp"

#include "analysis/ephemeris.hpp"

#include <cmath>

namespace slopcap::app::sky {

QStringList bodies() {
    QStringList out;
    for (const auto b : analysis::kAllBodies) out << analysis::bodyName(b);
    return out;
}

std::optional<Place> place(const QString& name, double jdUtc, std::optional<double> latitude, std::optional<double> longitude) {
    const auto body = analysis::bodyFromName(name.toStdString());
    if (!body) return std::nullopt;
    // from the site where it is known: the Moon stands up to a degree from where the Earth's centre would see it
    std::optional<analysis::Site> site;
    if (latitude && longitude) site = analysis::Site{*latitude, *longitude};
    const auto s = analysis::bodyState(*body, jdUtc, site);
    Place p;
    p.name = analysis::bodyName(*body);
    p.ra = s.ra, p.dec = s.dec;
    if (s.sky) p.altitude = s.sky->altitudeDeg;
    p.raRate = s.mountRaOffset, p.decRate = s.mountDecOffset;
    return p;
}

QString raText(double hours) {
    hours = std::fmod(hours, 24.0);
    if (hours < 0) hours += 24;
    const long total = std::lround(hours * 3600.0) % 86400;
    return QString("%1h %2m %3s").arg(total / 3600, 2, 10, QChar('0')).arg(total / 60 % 60, 2, 10, QChar('0')).arg(total % 60, 2, 10, QChar('0'));
}

QString decText(double degrees) {
    const long total = std::lround(std::abs(degrees) * 3600.0);
    return QString("%1%2\u00b0 %3\u2032 %4\u2033")
        .arg(degrees < 0 ? "-" : "+")
        .arg(total / 3600, 2, 10, QChar('0'))
        .arg(total / 60 % 60, 2, 10, QChar('0'))
        .arg(total % 60, 2, 10, QChar('0'));
}

}  // namespace slopcap::app::sky
