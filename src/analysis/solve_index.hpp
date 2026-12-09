// The plate solver's index (analysis/platesolve.hpp): stars, and "quads" of them by their shapes, made from a star
// catalogue on the user's computer (app/solve_catalogue.hpp downloads Tycho-2 and builds this from it, once; it is
// kept beside the download and read back at the next start).
//
// The idea is astrometry.net's (Lang, Hogg, Mierle, Blanton and Roweis 2010). Four stars near each other make a quad;
// its two stars furthest apart, A and B, set a frame in which A is at (0, 0) and B at (1, 1), and where the other
// two, C and D, fall in it is the quad's CODE: four numbers that don't change when the quad is moved, turned or
// scaled, so the same four stars give the same code on the sky and in a picture of it whatever the camera, its angle
// or its scale. A code is written one way only: C left of D (xC <= xD), and their mean left of the middle
// (xC + xD <= 1; else A and B swap places), and C and D always lie inside the circle on A-B. The solver looks a
// picture's quads up among the index's codes (a k-d tree each: analysis/kdtree.hpp), and each near one says where
// the picture might be, which its other stars then confirm or not.
//
// What is in it:
//   stars    every star of the catalogue as a direction (a unit vector, J2000) and its magnitude, in LAYERS by
//            brightness (the brightest 10,000, the next 30,000, 90,000, ...), each a k-d tree, so that the brightest
//            stars of a field of any size are found without looking at every faint one in it
//   bands    quads of one range of sizes each, from 15' to 11° between A and B by steps of √2: a picture's quads are
//            looked for in the bands that its scale allows. In each band the sky is cut into cells about a quad's
//            size (a cube's faces, divided evenly in angle), and each cell gets a few quads made from its brightest
//            stars, so the quads cover the sky evenly, as many where the stars are few as where they crowd.
#pragma once

#include "analysis/kdtree.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace slopcap::analysis {

/// A direction on the sky as a unit vector: x toward RA 0 Dec 0, y toward RA 6h, z toward the north pole.
struct Vec3 {
    double x = 0, y = 0, z = 0;
};
Vec3 unitVector(double raDeg, double decDeg);
void raDecDegrees(const Vec3& v, double& raDeg, double& decDeg);   ///< RA 0..360
double angleBetween(const Vec3& a, const Vec3& b);            ///< radians

/// Where a direction falls on the plane touching the sky at `centre` (the gnomonic projection, the TAN of FITS):
/// xi toward the east, eta toward the north, radians at the centre. None for a direction 90° or more away.
bool project(const Vec3& centre, const Vec3& v, double& xi, double& eta);
Vec3 deproject(const Vec3& centre, double xi, double eta);

/// Which of the sky's 48 parts (HEALPix, Nside 2) a place is in, numbered as astrometry.net numbers its index files'
/// parts: base pixel × 4 + x × 2 + y (HEALPix's own nested order has x and y the other way round).
int astrometryNetPart(double raDeg, double decDeg);

/// A quad's code from its four points (on a plane: pixels or xi/eta) in the order A, B, C, D (A-B the longest).
std::array<float, 4> quadCode(const double (&x)[4], const double (&y)[4]);

struct SolveIndexOptions {
    double smallestQuad = 15;    ///< arcmin: the smallest A-B of the first band (fields of about 0.4° need these)
    int bandCount = 11;          ///< each √2 larger than the one before
    int quadsPerCell = 2;
    int threads = 0;             ///< 0: the computer's
};

class SolveIndex {
public:
    struct Band {
        double lo = 0, hi = 0;                       ///< A-B, radians
        KdTree<4> codes;
        std::vector<std::array<std::uint32_t, 4>> quads;   ///< in the codes' order: A, B, C, D, by star
    };
    struct Layer {
        std::uint32_t first = 0;   ///< its stars are first .. first + tree.size() - 1
        KdTree<3> tree;
    };

    /// Which way build() makes an index: one kept on disk (save()) by a SlopCap whose build() made a different index
    /// from the same stars is made again rather than read. Add one whenever build() or SolveIndexOptions' defaults
    /// change what comes out (save()'s own format has its version in the file).
    static constexpr int kRecipe = 1;

    /// Builds the index from a catalogue: RA and Dec (degrees, J2000) and magnitude, star by star. `progress` (from
    /// the building threads) gets 0..1 now and then; `cancel` stops it (an empty index then).
    static SolveIndex build(std::span<const double> raDeg, std::span<const double> decDeg, std::span<const float> mag,
                            const SolveIndexOptions& how = {}, const std::function<void(double)>& progress = {},
                            const std::atomic<bool>* cancel = nullptr);

    /// One of astrometry.net's index files (its 5200 series: Gaia DR2 and Tycho-2 stars, for narrow fields; one quad
    /// size each, one of 48 parts of the sky): its stars and its quads, the codes made again here. The files have no
    /// magnitudes; the sweep each star was picked in (each small patch's brightest first) stands for one.
    static std::optional<SolveIndex> readAstrometryNet(const std::filesystem::path& file, std::string* error = nullptr);

    bool save(const std::filesystem::path& file, std::string* error = nullptr) const;
    static std::optional<SolveIndex> load(const std::filesystem::path& file, std::string* error = nullptr);

    bool empty() const { return mags_.empty(); }
    std::size_t stars() const { return mags_.size(); }
    std::size_t quads() const;
    std::size_t bytes() const;   ///< about what it takes in memory
    const std::vector<Band>& bands() const { return bands_; }

    Vec3 star(std::uint32_t i) const;   ///< its direction
    float magnitude(std::uint32_t i) const { return mags_[i]; }
    /// The brightest `want` stars (or a few more, all of the last layer looked in) within `radius` (radians) of
    /// `centre`, brightest first.
    std::vector<std::uint32_t> brightest(const Vec3& centre, double radius, std::size_t want) const;

private:
    /// The stars into the layers (brightest first, each layer a tree); for each star given, its place now.
    std::vector<std::uint32_t> layOut(std::size_t n, const std::function<Vec3(std::size_t)>& dir, std::span<const float> mag);

    std::vector<float> mags_;   ///< by star: the layers' stars one after the other, each layer in its tree's order
    std::vector<Layer> layers_;
    std::vector<Band> bands_;
};

}  // namespace slopcap::analysis
