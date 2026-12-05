#include "app/sky.hpp"

#include "analysis/ephemeris.hpp"

#include <cmath>

namespace slopcap::app::sky {

namespace {

std::optional<analysis::Body> named(const QString& name) {
    for (const auto b : analysis::kBodies)
        if (name.compare(analysis::bodyName(b), Qt::CaseInsensitive) == 0) return b;
    return std::nullopt;
}

}  // namespace

QStringList bodies() {
    QStringList out;
    for (const auto b : analysis::kBodies) out << analysis::bodyName(b);
    return out;
}

std::optional<Place> place(const QString& name, double jdUtc, std::optional<double> latitude, std::optional<double> longitude) {
    const auto body = named(name.trimmed());
    if (!body) return std::nullopt;
    const auto now = analysis::bodyPosition(*body, jdUtc);
    Place p;
    p.name = analysis::bodyName(*body);
    p.ra = now.ra, p.dec = now.dec;
    if (latitude && longitude) p.altitude = analysis::altitudeDeg(now.ra, now.dec, jdUtc, *latitude, *longitude);
    // its motion: where it is a minute before and after
    constexpr double kHalf = 60.0;   // seconds
    const auto before = analysis::bodyPosition(*body, jdUtc - kHalf / 86400.0), after = analysis::bodyPosition(*body, jdUtc + kHalf / 86400.0);
    double dRa = after.ra - before.ra;   // hours
    if (dRa > 12) dRa -= 24;
    if (dRa < -12) dRa += 24;
    p.raRate = dRa * 15.0 * 3600.0 / (2 * kHalf);
    p.decRate = (after.dec - before.dec) * 3600.0 / (2 * kHalf);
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
