// The stars in a picture: where each is, to a small part of a pixel, and how bright, for plate solving
// (analysis/platesolve.hpp) and guiding (analysis/guide.hpp).
//
// How, for a picture of a few megapixels in a few milliseconds:
//   the sky      the median of each 32-pixel square (of every other pixel), a 3 × 3 median over those squares so that
//                one holding a bright star or a planet takes its neighbours' level, and between their centres a
//                straight blend, pixel by pixel: the sky's level wherever it is, a gradient from the Moon included
//   its noise    the median distance from the sky, over a sample of the picture (a robust standard deviation)
//   the peaks    the picture less the sky, smoothed by a small Gaussian (1-4-6-4-1, each way), wherever it stands
//                `sigma` times its own noise above nothing and above its eight neighbours
//   each star    the centroid of what stands above the sky within a few pixels of its peak, its sum (the flux), its
//                highest pixel, and whether that reached the camera's top (saturated); a peak that is a single pixel
//                with almost nothing around it is a hot pixel, not a star, and is left out
// The work is split by rows over a few threads, and the loops are plain ones over floats, which the compiler turns into
// AVX2 (or NEON) instructions (util/simd.hpp).
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace slopcap::analysis {

/// A picture as one plane of brightness, in the camera's units (ADU).
struct Picture {
    std::vector<float> pixels;
    int width = 0, height = 0;
    int binned = 1;          ///< each pixel here is binned × binned of the camera's (2 for a colour camera's 2 × 2 cells)
    float saturation = 0;    ///< a pixel this bright or brighter is clipped (0: not known)
};

/// A raw frame (8-bit, or 16-bit little-endian) as one plane: a mono camera's as it is, a colour camera's (`bayer`)
/// with each 2 × 2 cell summed into one pixel, which is the brightness whatever the pattern.
Picture pictureOf(std::span<const std::byte> frame, int width, int height, int bitDepth, bool bayer);

struct FoundStar {
    double x = 0, y = 0;     ///< the camera's pixels (of the frame given, before any binning): 0, 0 is the middle of the
                             ///< top left pixel, x to the right, y down
    double flux = 0;         ///< the sum above the sky, ADU
    float peak = 0;          ///< its highest pixel above the sky
    double snr = 0;          ///< its peak in the smoothed picture over that picture's noise
    bool saturated = false;  ///< a pixel of it reached `saturation`
};

struct StarFinding {
    double sigma = 5;        ///< how many times the smoothed picture's noise a peak must stand above the sky
    int most = 300;          ///< the brightest this many are kept
    int edge = 3;            ///< peaks this near the picture's edge are left out (pixels here)
    int threads = 0;         ///< 0: as many as the computer has, at most 8
};

struct FoundStars {
    std::vector<FoundStar> stars;   ///< the brightest first
    double sky = 0;                 ///< the sky's median level, ADU
    double noise = 0;               ///< its robust standard deviation, ADU
};

FoundStars findStars(const Picture& picture, const StarFinding& how = {});

}  // namespace slopcap::analysis
