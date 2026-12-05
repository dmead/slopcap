// The observing site, as Options keeps it: sites saved under a name to switch between (the garden, the dark-sky
// field, a remote observatory), and a latitude and longitude read out of whatever a map gives. Nobody knows their
// coordinates by heart, and a map knows them for every spot: right-clicking a place in Google Maps copies
// "40.71280, -74.00600", and the address of a map page carries the place too. coordinatesIn() takes either, and the
// forms people write coordinates in by hand. SlopCap itself never asks a map or the network where it is: it opens
// the map in the user's browser when a button is pressed, and reads what the user brings back.
#pragma once

#include <QList>
#include <QString>
#include <QUrl>

#include <optional>

namespace slopcap::app {

/// A site kept under a name. Degrees, north and east positive.
struct SavedSite {
    QString name;
    double latitude = 0, longitude = 0;
    bool operator==(const SavedSite&) const = default;
};

struct Coordinates {
    double latitude = 0, longitude = 0;   ///< degrees, north and east positive
    bool operator==(const Coordinates&) const = default;
};

/// The latitude and longitude in a piece of text, or why there are none (`why`, for the user; empty for text that
/// just isn't coordinates). Taken:
///   decimal degrees       "40.7128, -74.0060"   "(40.7128, -74.0060)"   "40.7128° N 74.0060° W"   "N40.7128 W74.0060"
///                         "lat 40.7128 lon -74.0060"; with letters, the longitude may come first ("74.006W 40.7128N")
///   degrees and minutes   "40°42.767'N 74°0.360'W"   "40 42.767 N, 74 0.36 W"
///   ... and seconds       "40°42'46.1\"N 74°00'21.6\"W"   "40 42 46.1 N 74 0 21.6 W"
///   a map page's address  Google Maps (the pin's "!3d..!4d..", else "?q=", "query=", "ll=", else the view's
///                         "@lat,lon,zoom"), OpenStreetMap ("mlat=&mlon=", "#map=zoom/lat/lon"), Bing ("cp=lat~lon"),
///                         Apple Maps ("ll="), and "geo:lat,lon"
/// Not taken: a short link (maps.app.goo.gl/...), which says nothing until a browser has opened it (`why` says what
/// to do instead); anything out of range; and text with other words in it, so that whatever happens to be on the
/// clipboard is not mistaken for a place.
std::optional<Coordinates> coordinatesIn(const QString& text, QString* why = nullptr);

/// "40.7128° N, 74.0060° W": for a line that says where a site is.
QString coordinatesText(double latitude, double longitude);

/// The map to find a place on (nothing of the user's in it), and the same map at a place, for checking a site.
QUrl mapUrl();
QUrl mapUrl(double latitude, double longitude);

/// The site of that name in a list (any case, spaces around it ignored); -1: none.
int siteNamed(const QList<SavedSite>& sites, const QString& name);
/// The site at those coordinates (to the fifth decimal, about a metre); -1: none.
int siteAt(const QList<SavedSite>& sites, double latitude, double longitude);

}  // namespace slopcap::app
