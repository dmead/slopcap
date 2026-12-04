// What a script needs to know about a frame to set the exposure and keep the target in the middle: how bright the
// brightest part is, how much is clipped, and where the target's disc is. The disc is the circle of its limb, so a
// crescent's or a gibbous Moon's centre is the centre of the whole Moon, not of the lit part.
//
// The limb is found on a coarse grid of the frame (2x2 means, so a Bayer mosaic evens out): the lit part is what
// stands a quarter of the way from the sky to the target's own brightest level (a thin crescent is several times
// fainter than a half Moon: no fixed level finds both); its outline's points that are not on the frame's edge are
// fitted with a circle that most of them lie on (the terminator's don't, and are left out).
#pragma once

#include "camera/camera.hpp"

#include <cstddef>
#include <span>

namespace slopcap::analysis {

struct FrameMeasure {
    int width = 0, height = 0;
    double peak = 0;         ///< 0..1 of full scale: the level the brightest 0.01% of the pixels (16 at least) reach
    double max = 0;          ///< the single brightest pixel (a hot pixel counts here, not in peak)
    double background = 0;   ///< the median: the sky, while the target fills less than half the frame
    double clipped = 0;      ///< the share of the pixels at full scale
    bool target = false;     ///< something stands out from the sky
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;   ///< the lit part's bounding box, frame pixels (within a grid step)
    bool cut = false;        ///< the lit part reaches the frame's edge
    bool disc = false;       ///< its limb fits a circle:
    double cx = 0, cy = 0;   ///< ... the centre, frame pixels (it can lie outside the frame)
    double radius = 0;
    double lit = 0;          ///< the share of that circle that is lit (1: a full disc; a crescent: little)
};

/// Measure one raw frame (8-bit, or 16-bit little-endian).
FrameMeasure measureFrame(std::span<const std::byte> pixels, int width, int height, int bitDepth, Bayer bayer);

}  // namespace slopcap::analysis
