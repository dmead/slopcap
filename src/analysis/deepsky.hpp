// The deep-sky objects a camera's frame can be put on, compiled into the program so that the list works with no
// network: the Messier and Caldwell objects and the galaxies, nebulae and clusters people know by name (287), with
// where each is, how big, at what angle and how bright. And the short list of them for a frame on a night: those that
// fit the frame without being a speck in it, and stand well up while it is dark. For the Framing page
// (app/framing_page.hpp), which draws the survey's picture of one with the frame on it.
//
// The table is made by tools/deepsky/make_deepsky.py (src/analysis/deepsky_data.inc) from OpenNGC (Mattia Verga,
// CC BY-SA 4.0); third_party/deepsky/README.md says what was taken and how. Places are J2000. A size is the outline
// the catalogue gives, its major and minor axes in arcminutes: a galaxy's to a faint isophote (the D25), a nebula's or
// a cluster's as someone measured it on a plate. Long exposures show more than that, faint arms and outer nebulosity,
// so the list is a guide to what fits, not a promise about the edges.
#pragma once

#include "analysis/ephemeris.hpp"
#include "analysis/framing.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace slopcap::analysis {

enum class DeepSkyKind : std::uint8_t {
    Galaxy,
    GalaxyGroup,        ///< a pair, a triplet, a compact group
    GlobularCluster,
    OpenCluster,
    StarCloud,          ///< an association or a star cloud (M 24), or the Double Cluster as one
    PlanetaryNebula,
    EmissionNebula,     ///< an HII region
    ReflectionNebula,
    Nebula,             ///< a nebula the catalogue says no more about
    ClusterNebula,      ///< a cluster in its nebula (M 16, M 42)
    SupernovaRemnant,
    DarkNebula,
    Other,
};
/// The three kinds a list is narrowed to.
enum class DeepSkyGroup : std::uint8_t { Galaxies, Nebulae, Clusters };

const char* kindName(DeepSkyKind k);   ///< "galaxy", "open cluster", "supernova remnant", ...
DeepSkyGroup groupOf(DeepSkyKind k);   ///< planetary nebulae and remnants are nebulae; star clouds clusters

inline constexpr float kNoAngle = -1.0f;       ///< a DeepSkyObject's angle when it is round or the catalogue has none
inline constexpr float kNoMagnitude = 99.0f;

struct DeepSkyObject {
    const char* designation = "";   ///< the catalogue's: "NGC 224", "IC 434", "B 33", "Mel 22", "Cr 399"
    const char* name = "";          ///< what people call it ("Andromeda Galaxy"), or ""
    DeepSkyKind kind = DeepSkyKind::Other;
    double ra = 0;                  ///< hours, J2000
    double dec = 0;                 ///< degrees
    float major = 0, minor = 0;     ///< arcminutes: the outline's axes (round: both the same)
    float angle = kNoAngle;         ///< the major axis's position angle, degrees from north through east; or kNoAngle
    float magnitude = kNoMagnitude; ///< visual, else blue; or kNoMagnitude
    std::uint8_t messier = 0, caldwell = 0;   ///< its number in either list, or 0
    const char* constellation = ""; ///< the IAU's three letters

    std::string label() const;      ///< what to call it: "M 31", else "C 11", else the designation
    std::string title() const;      ///< the label and the name: "M 31 Andromeda Galaxy", "NGC 7000 North America Nebula";
                                    ///< without a name, the designation: "M 37 (NGC 2099)"
};

/// Every object: Messier's in his order, then Caldwell's in his, then the rest by designation.
std::span<const DeepSkyObject> deepSkyObjects();

/// The object a text names, whatever its case and spacing: "M31", "m 31", "NGC224", "ngc 224", "C11", "Andromeda
/// Galaxy", or a title() ("M 31 Andromeda Galaxy"); nullptr for anything else.
const DeepSkyObject* findDeepSky(std::string_view text);

/// How much of the frame the object's outline takes, with the frame at its angle: the larger of the outline's extent
/// across the picture over the frame's width and its extent down the picture over the frame's height. Under 1 it is
/// inside; 1 touches two sides. An outline at no known angle counts as a disc as wide as its major axis.
double frameFill(const FrameGeometry& frame, const DeepSkyObject& o);
/// The camera's angle to turn to (as FrameGeometry has it, 0 to 180: the frame is the same turned half a turn) for the
/// outline to fit within `maxFill`, and how much of the frame it takes then: its long axis along the frame's long side
/// if it fits that way, as one frames a galaxy; else the angle, to half a degree, at which it takes the least (across
/// a corner). An outline at no known angle: the frame's own angle.
std::pair<double, double> bestFrameAngle(const FrameGeometry& frame, const DeepSkyObject& o, double maxFill = 0.9);

struct ShortListOptions {
    double minAltitudeDeg = 30;    ///< "up": above this (no refraction), out of the thickest air
    double minFill = 0.2;          ///< smaller than this much of the frame is a speck in it
    double maxFill = 0.9;          ///< more than this leaves no room around it
    double minHours = 1;           ///< up for at least this long in the dark
    std::size_t limit = 20;        ///< the list's length
    std::optional<DeepSkyGroup> group;   ///< only galaxies, or nebulae, or clusters
};

struct ShortListEntry {
    const DeepSkyObject* object = nullptr;
    double fill = 0;               ///< frameFill() at the frame's angle, or (turnTo) at that angle
    std::optional<double> turnTo;  ///< it fits only with the camera turned: to this angle (bestFrameAngle())
    double hours = 0;              ///< how long it is up in the dark
    double from = 0, to = 0;       ///< when it is first and last up in the dark (Julian dates, UTC)
    double highestDeg = 0;         ///< its highest in the dark (no refraction), and when
    double highestJd = 0;
    double moonDeg = 0;            ///< the Moon's distance from it then, degrees
    double score = 0;              ///< what the list is sorted by: hours, weighed by how well it fills the frame
};

struct ShortList {
    bool dark = false;             ///< false: no dark left this night (and nothing listed)
    bool nautical = false;         ///< it never gets astronomically dark: the dark of nautical twilight instead
    double from = 0, to = 0;       ///< the dark looked at: the night's astronomical darkness from the moment asked about on
                                   ///< (the next night's once this one's is over)
    double moonIlluminated = 0;    ///< the Moon's lit fraction in the middle of it
    std::size_t candidates = 0;    ///< how many fit and are up long enough: the list is the best `limit` of them
    std::vector<ShortListEntry> entries;   ///< the best first
};

/// The objects that suit `frame` in what is left of the dark around `jdUtc` at `site`: those that fit it (or would,
/// with the camera turned) and fill at least minFill of it, and are up for minHours or more. Sorted by the hours they
/// are up (to five: more is more than a night's work on one target), each weighed by how well it fills the frame: full
/// weight at 60 % of it, half at the minimum; then by the hours.
ShortList deepSkyShortList(double jdUtc, const Site& site, const FrameGeometry& frame, const ShortListOptions& options = {});

}  // namespace slopcap::analysis
