#include "analysis/deepsky.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iterator>

namespace slopcap::analysis {

namespace {

#include "analysis/deepsky_data.inc"

constexpr double kPi = 3.14159265358979323846;
constexpr double kRad = kPi / 180;
constexpr double kFullNight = 5;   ///< hours up that count toward a score: more is more than a night's work on one target

/// The text without its spaces, in lower case (ASCII): "M 31" and "m31" alike.
std::string squeezed(std::string_view text) {
    std::string s;
    for (const char c : text)
        if (!std::isspace(static_cast<unsigned char>(c))) s += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

/// What is left of the night's dark from `jdUtc` on, by the darkest twilight it reaches; false: none.
bool darkOf(const Night& n, double jdUtc, double& from, double& to, bool& nautical) {
    nautical = false;
    if (n.astronomicalDusk && n.astronomicalDawn) {
        from = *n.astronomicalDusk, to = *n.astronomicalDawn;
    } else if (n.nauticalDusk && n.nauticalDawn) {
        from = *n.nauticalDusk, to = *n.nauticalDawn;
        nautical = true;
    } else if (!n.sunset && !n.sunrise && !n.nauticalDusk && n.sunAltitudeDeg < -18) {
        from = jdUtc, to = jdUtc + 1;   // the polar night: dark all day
    } else {
        return false;
    }
    from = std::max(from, jdUtc);
    return to > from;
}

}  // namespace

const char* kindName(DeepSkyKind k) {
    switch (k) {
    case DeepSkyKind::Galaxy: return "galaxy";
    case DeepSkyKind::GalaxyGroup: return "group of galaxies";
    case DeepSkyKind::GlobularCluster: return "globular cluster";
    case DeepSkyKind::OpenCluster: return "open cluster";
    case DeepSkyKind::StarCloud: return "star cloud";
    case DeepSkyKind::PlanetaryNebula: return "planetary nebula";
    case DeepSkyKind::EmissionNebula: return "emission nebula";
    case DeepSkyKind::ReflectionNebula: return "reflection nebula";
    case DeepSkyKind::Nebula: return "nebula";
    case DeepSkyKind::ClusterNebula: return "cluster and nebula";
    case DeepSkyKind::SupernovaRemnant: return "supernova remnant";
    case DeepSkyKind::DarkNebula: return "dark nebula";
    case DeepSkyKind::Other: break;
    }
    return "object";
}

DeepSkyGroup groupOf(DeepSkyKind k) {
    switch (k) {
    case DeepSkyKind::Galaxy:
    case DeepSkyKind::GalaxyGroup: return DeepSkyGroup::Galaxies;
    case DeepSkyKind::GlobularCluster:
    case DeepSkyKind::OpenCluster:
    case DeepSkyKind::StarCloud: return DeepSkyGroup::Clusters;
    default: return DeepSkyGroup::Nebulae;
    }
}

std::string DeepSkyObject::label() const {
    if (messier) return "M " + std::to_string(messier);
    if (caldwell) return "C " + std::to_string(caldwell);
    return designation;
}

std::string DeepSkyObject::title() const {
    const std::string l = label();
    if (*name) return l + " " + name;
    return l == designation ? l : l + " (" + designation + ")";
}

std::span<const DeepSkyObject> deepSkyObjects() { return kDeepSky; }

const DeepSkyObject* findDeepSky(std::string_view text) {
    std::string t = squeezed(text);
    if (t.empty()) return nullptr;
    for (const auto& [word, letter] : {std::pair<std::string_view, std::string_view>{"messier", "m"}, {"caldwell", "c"}})
        if (t.starts_with(word) && t.size() > word.size() && std::isdigit(static_cast<unsigned char>(t[word.size()])))
            t = std::string(letter) + t.substr(word.size());
    for (const auto& o : kDeepSky) {
        if (squeezed(o.label()) == t || squeezed(o.designation) == t || squeezed(o.title()) == t) return &o;
        if (o.messier && t == "m" + std::to_string(o.messier)) return &o;
        if (o.caldwell && t == "c" + std::to_string(o.caldwell)) return &o;
    }
    for (const auto& o : kDeepSky)   // (names after numbers: "M 1" is never someone's "M1 something")
        if (*o.name && squeezed(o.name) == t) return &o;
    return nullptr;
}

double frameFill(const FrameGeometry& frame, const DeepSkyObject& o) {
    if (frame.width <= 0 || frame.height <= 0) return 0;
    const double a = o.major * 30.0;   // half the axes, arcseconds
    const double b = o.angle == kNoAngle ? a : o.minor * 30.0;
    const double th = o.angle == kNoAngle ? 0 : (o.angle - frame.angle) * kRad;   // the major axis from the picture's up
    const double c = std::cos(th), s = std::sin(th);
    const double down = std::sqrt(a * a * c * c + b * b * s * s);
    const double across = std::sqrt(a * a * s * s + b * b * c * c);
    return std::max(2 * across / frame.width, 2 * down / frame.height);
}

std::pair<double, double> bestFrameAngle(const FrameGeometry& frame, const DeepSkyObject& o, double maxFill) {
    if (o.angle == kNoAngle) return {frame.angle, frameFill(frame, o)};
    // along the long side: the frame's top square to the long axis when the frame is wider than it is high
    const FrameGeometry along{frame.width, frame.height, std::fmod(o.angle + (frame.width >= frame.height ? 90.0 : 0.0), 180.0)};
    if (const double f = frameFill(along, o); f <= maxFill) return {along.angle, f};
    double best = frame.angle, least = frameFill(frame, o);
    for (int i = 0; i < 360; ++i) {
        const FrameGeometry turned{frame.width, frame.height, i * 0.5};
        if (const double f = frameFill(turned, o); f < least - 1e-9) least = f, best = turned.angle;
    }
    return {best, least};
}

ShortList deepSkyShortList(double jdUtc, const Site& site, const FrameGeometry& frame, const ShortListOptions& opt) {
    ShortList list;
    Night n = night(jdUtc, site);
    if (!darkOf(n, jdUtc, list.from, list.to, list.nautical) && n.sunrise) {
        // the dark of this night is over (dawn has come, the Sun not yet up): the next night's
        n = night(*n.sunrise + 0.01, site);
        if (!darkOf(n, jdUtc, list.from, list.to, list.nautical)) return list;
    } else if (list.to <= list.from) {
        return list;
    }
    list.dark = true;
    list.moonIlluminated = bodyState(Body::Moon, (list.from + list.to) / 2, site).illuminated;
    if (frame.width <= 0 || frame.height <= 0) return list;

    // the sky every ten minutes through the dark
    const int samples = std::max(2, static_cast<int>(std::ceil((list.to - list.from) * 144)) + 1);
    const double step = (list.to - list.from) / (samples - 1);
    std::vector<SkyFrame> frames;
    frames.reserve(static_cast<std::size_t>(samples));
    for (int i = 0; i < samples; ++i) frames.push_back(skyFrame(list.from + i * step, site));

    std::vector<ShortListEntry> found;
    for (const auto& o : kDeepSky) {
        if (opt.group && groupOf(o.kind) != *opt.group) continue;
        ShortListEntry e;
        e.object = &o;
        e.fill = frameFill(frame, o);
        if (e.fill > opt.maxFill) {
            const auto [angle, fill] = bestFrameAngle(frame, o, opt.maxFill);
            if (fill > opt.maxFill) continue;
            e.turnTo = angle, e.fill = fill;
        }
        if (e.fill < opt.minFill) continue;
        const Direction d = directionOf(o.ra, o.dec);
        bool wasUp = false;
        double highest = -90;
        for (int i = 0; i < samples; ++i) {
            const double alt = altitudeOf(frames[static_cast<std::size_t>(i)].starOverHorizon(d));
            const bool up = alt >= opt.minAltitudeDeg;
            if (i > 0 && (up || wasUp)) e.hours += step * 24 * (up && wasUp ? 1.0 : 0.5);
            if (up) {
                if (e.from == 0) e.from = list.from + i * step;
                e.to = list.from + i * step;
                if (alt > highest) highest = alt, e.highestJd = list.from + i * step;
            }
            wasUp = up;
        }
        if (e.from == 0 || e.hours < opt.minHours) continue;
        e.highestDeg = highest;
        const double weight = 1 - 0.5 * std::min(1.0, std::abs(e.fill - 0.6) / std::max(0.05, 0.6 - opt.minFill));
        e.score = std::min(e.hours, kFullNight) * weight;
        found.push_back(e);
    }
    std::sort(found.begin(), found.end(), [](const ShortListEntry& a, const ShortListEntry& b) {
        if (a.score != b.score) return a.score > b.score;
        if (a.hours != b.hours) return a.hours > b.hours;
        return a.object < b.object;   // (the table's order: Messier's first)
    });
    list.candidates = found.size();
    if (found.size() > opt.limit) found.resize(opt.limit);
    for (auto& e : found) {
        const auto moon = bodyState(Body::Moon, e.highestJd, site);
        e.moonDeg = separationDeg(moon.raJ2000, moon.decJ2000, e.object->ra, e.object->dec);
    }
    list.entries = std::move(found);
    return list;
}

}  // namespace slopcap::analysis
