// A mosaic of the Moon or the Sun: the frames, each the camera's field, that cover the whole disc with some overlap
// between neighbours, for a stitching program (Microsoft ICE, AutoStakkert!'s and PIPP's helpers, Photoshop) to put
// together after stacking. The disc a little larger than it is (a margin) so that the limb is never at a frame's
// edge; the frames in rows north to south, each row the other way from the last so the mount never goes far between
// two; only the frames that have some of the disc in them.
// Places are on the sky, in arcseconds from the disc's centre: east and north, as a mount moves. The camera is taken
// to be square with the sky (its width along right ascension), or turned a quarter (its width along declination).
#pragma once

#include <vector>

namespace slopcap::analysis {

struct MosaicTile {
    int row = 0, column = 0;      ///< from the north row and the east column
    double east = 0, north = 0;   ///< its centre, arcseconds from the disc's centre on the sky
};

struct MosaicPlan {
    double fieldWidth = 0, fieldHeight = 0;   ///< arcseconds on the sky: along right ascension, along declination
    double stepEast = 0, stepNorth = 0;       ///< between neighbouring centres
    int rows = 0, columns = 0;                ///< of the grid the tiles are from
    std::vector<MosaicTile> tiles;            ///< in the order to take them
};

/// The tiles for a disc `diameter` arcseconds across, with a field `width` along right ascension and `height` along
/// declination (arcseconds), neighbours overlapping by `overlap` of the field (0.05 to 0.6), the disc taken `margin`
/// larger (0.03: 3 %). A disc that fits in one field (with its margin) is one tile. Nothing for sizes that are none.
MosaicPlan planMosaic(double diameter, double width, double height, double overlap = 0.2, double margin = 0.03);

}  // namespace slopcap::analysis
