// Plate solving: where on the sky a picture of stars points, its scale and its angle, from the stars in it alone (the
// stars found by analysis/star_detect.hpp, matched with an index of a catalogue's: analysis/solve_index.hpp).
//
// How (astrometry.net's way, Lang et al. 2010):
//   1. Quads from the picture's brightest stars, the brightest first: every four that include the newest of the
//      first n, for n = 4, 5, 6, ..., so the brightest stars are tried together before any faint one.
//   2. Each quad's code (solve_index.hpp says what that is), and the codes near it in each band of the index whose
//      quad sizes the picture's scale allows; and the same for the picture seen in a mirror (through a diagonal).
//   3. Each near code is a guess: those four stars of the catalogue are these four of the picture. The guess gives
//      where the picture is, its scale and angle (a fit of the four), and the guess is kept only if the catalogue's
//      other bright stars in that field fall on the picture's other stars, many more of them than chance would put
//      there (the odds against it by chance at least ten thousand million to one).
//   4. A kept guess is refined: the fit made again from every star that matched, then matched again, twice.
// The quads are tried on several threads, and the first guess kept ends the search. Told roughly where the picture
// is (the mount's coordinates) and its scale, a guess far off is dropped before it is checked, and the bands that
// can't hold its quads are never looked in, which makes a solve take milliseconds; without, it is a "blind" solve,
// which takes longer, up to the time it is given.
//
// The picture's coordinates are its pixels, x to the right and y down, as findStars() gives them. A picture is
// "mirrored" when it is the sky as seen in a mirror (with north up, east is to the right), as through a star
// diagonal or with a camera's rows read the other way.
#pragma once

#include "analysis/solve_index.hpp"
#include "analysis/star_detect.hpp"

#include <atomic>
#include <chrono>
#include <optional>
#include <span>
#include <string>

namespace slopcap::analysis {

/// Pixels and the sky, for a solved picture: the plane touching the sky at `centre` (TAN), and how the pixels lie on
/// it: (xi, eta) = cd · (x - cx, y - cy), radians, xi east and eta north.
struct Wcs {
    Vec3 centre;
    double cx = 0, cy = 0;
    double cd[2][2] = {{0, 0}, {0, 0}};

    /// The one with this scale (arcsec per pixel), angle (degrees: the position angle of the picture's up, from north
    /// through east) and mirroring, with `centre` at the pixel (cx, cy).
    static Wcs make(const Vec3& centre, double cx, double cy, double arcsecPerPixel, double angleDeg, bool mirrored);

    Vec3 sky(double x, double y) const;
    bool pixel(const Vec3& d, double& x, double& y) const;   ///< false for a direction 90° or more from the centre
    double scale() const;      ///< arcsec per pixel
    double angle() const;      ///< degrees, 0..360: the position angle of the picture's up, from north through east
    bool mirrored() const;
};

struct SolveRequest {
    double width = 0, height = 0;          ///< the picture's, in its pixels
    double scaleLow = 0, scaleHigh = 0;    ///< arcsec per pixel it may be; 0, 0: anything from 0.1 (a long-focus telescope's) to 300
    std::optional<Vec3> near;              ///< where it should be (J2000), and
    double nearRadiusDeg = 15;             ///< how far from there it may be
    enum class Parity { Either, Normal, Mirrored } parity = Parity::Either;
    std::chrono::milliseconds limit{20'000};
    int most = 50;                         ///< stars to make quads from (the brightest)
    const std::atomic<bool>* cancel = nullptr;
};

struct Solution {
    bool solved = false;
    Wcs wcs;
    double raDeg = 0, decDeg = 0;   ///< the picture's centre, J2000
    double scale = 0;               ///< arcsec per pixel
    double angle = 0;               ///< degrees: the position angle of the picture's up, from north through east
    bool mirrored = false;
    double widthDeg = 0, heightDeg = 0;
    int matched = 0, compared = 0;  ///< the picture's stars that fell on a catalogue star, of those compared
    double rmsArcsec = 0;           ///< how far, on average, the matched stars are from their catalogue places
    long long quads = 0;            ///< the quads tried
    double seconds = 0;
    std::string why;                ///< when not solved, why
};

Solution solve(const SolveIndex& index, std::span<const FoundStar> stars, const SolveRequest& request);
/// The same with several indexes (Tycho-2's, and astrometry.net's for narrow fields): each looked in, each guess
/// checked against its own index's stars.
Solution solve(std::span<const SolveIndex* const> indexes, std::span<const FoundStar> stars, const SolveRequest& request);

/// How a solution is said in a line: "05h 35m 17s  -05° 23′ 28″ · 1.97″/px · 12.3° · 2.1 × 1.4° · 48 stars · 0.21 s".
std::string describe(const Solution& s);

}  // namespace slopcap::analysis
