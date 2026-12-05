// What the window needs to know of the sky to point a mount: where a body is now (for a goto and a sync), how high
// it stands (a goto below the horizon is refused), and how it moves against the stars (for a mount that can track at
// a rate of its own). One place for it, on analysis/ephemeris.hpp: the apparent place of date, from the site where it
// is known, for the Sun, the Moon and the planets.
#pragma once

#include <QString>
#include <QStringList>

#include <optional>

namespace slopcap::app::sky {

struct Place {
    QString name;                     ///< as the list has it ("Jupiter")
    double ra = 0;                    ///< hours, of date (what mounts report and take)
    double dec = 0;                   ///< degrees
    std::optional<double> altitude;   ///< degrees above the horizon, with a site
    /// Its own motion against the stars, arcseconds per second, as Mount::setRateOffsets() takes it to follow the body
    /// on top of the sidereal rate: RA as an angle (15" = 1 s of time), positive when its RA grows (the Moon: about
    /// +0.5), and Dec, positive northward.
    double raRate = 0, decRate = 0;
};

/// The bodies a mount can be sent to, in the order the list shows them.
QStringList bodies();

/// Where `name` is at `jdUtc` (any case); nullopt: no such body. The site (degrees, north and east positive) gives the
/// altitude.
std::optional<Place> place(const QString& name, double jdUtc, std::optional<double> latitude, std::optional<double> longitude);

/// Hours as "05h 12m 31s", degrees as "+20° 14′ 08″".
QString raText(double hours);
QString decText(double degrees);

}  // namespace slopcap::app::sky
