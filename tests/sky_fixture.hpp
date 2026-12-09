// A made-up sky for the plate-solving tests (tests/test_platesolve.cpp, tests/test_app_platesolve.cpp): stars strewn at
// random over the sphere, more of them faint than bright as the real sky has them, written as a catalogue file like
// astrometry.net's tycho2-cut.fits, and pictures of it through a known plate solution, as pictures or as SER files a
// simulated camera plays. No real star data is part of SlopCap (analysis/solve_index.hpp says why).
#pragma once

#include "analysis/platesolve.hpp"
#include "analysis/solve_index.hpp"
#include "analysis/star_detect.hpp"

#include <filesystem>
#include <vector>

namespace slopcap::test {

struct MadeUpSky {
    std::vector<double> ra, dec;   ///< degrees, J2000
    std::vector<float> mag;
};

/// `n` stars, magnitudes 3..11, ten times more stars every 2.5 magnitudes.
MadeUpSky madeUpSky(std::size_t n, unsigned seed);
/// `n` stars in a patch of sky `radiusDeg` around a place, magnitudes 6..15: a dense field for narrow pictures.
MadeUpSky madeUpPatch(double raDeg, double decDeg, double radiusDeg, std::size_t n, unsigned seed);

/// As astrometry.net publishes Tycho-2: one binary table, RA and DEC as doubles, MAG (and MAG_BT, MAG_VT, MAG_HP) as floats.
void writeCatalogueFits(const std::filesystem::path& file, const MadeUpSky& sky);

/// A made-up file in astrometry.net's index format (as its 5200 series is laid out: stars as 32-bit integers in a k-d
/// tree's data table with its range, a sweep byte each, quads of four star numbers, little-endian), of the stars within
/// `radiusDeg` of a place, with quads from `loArcmin` to `hiArcmin` across made from each star's brightest neighbours.
void writeAstrometryIndex(const std::filesystem::path& file, const MadeUpSky& sky, double raDeg, double decDeg, double radiusDeg,
                          double loArcmin, double hiArcmin, int part);

/// A picture of the sky through `wcs`: each star a Gaussian (sigma 1.3 px) as bright as its magnitude says, on a sky of
/// 1000 with a gentle gradient and noise; `strangers` stars that aren't in the catalogue, and every 20th star of it
/// missing.
analysis::Picture renderSky(const analysis::SolveIndex& ix, const analysis::Wcs& wcs, int w, int h, unsigned seed, int strangers = 8);

/// The same as a 16-bit mono SER of `frames` frames (each with its own noise), 2 a second.
void writeSkySer(const std::filesystem::path& file, const analysis::SolveIndex& ix, const analysis::Wcs& wcs, int w, int h, int frames = 3);

}  // namespace slopcap::test
