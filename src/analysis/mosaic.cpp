#include "analysis/mosaic.hpp"

#include <algorithm>
#include <cmath>

namespace slopcap::analysis {

namespace {
/// How many frames `field` wide, `step` apart, cover `span`.
int count(double span, double field, double step) {
    if (span <= field) return 1;
    return static_cast<int>(std::ceil((span - field) / step - 1e-9)) + 1;
}
}  // namespace

MosaicPlan planMosaic(double diameter, double width, double height, double overlap, double margin) {
    MosaicPlan plan;
    if (!(diameter > 0) || !(width > 0) || !(height > 0)) return plan;
    overlap = std::clamp(overlap, 0.05, 0.6);
    margin = std::clamp(margin, 0.0, 0.5);
    const double span = diameter * (1 + margin), radius = span / 2;
    plan.fieldWidth = width, plan.fieldHeight = height;
    plan.stepEast = width * (1 - overlap), plan.stepNorth = height * (1 - overlap);
    plan.columns = count(span, width, plan.stepEast);
    plan.rows = count(span, height, plan.stepNorth);
    // the grid centred on the disc
    const double east0 = (plan.columns - 1) * plan.stepEast / 2, north0 = (plan.rows - 1) * plan.stepNorth / 2;
    for (int r = 0; r < plan.rows; ++r) {
        std::vector<MosaicTile> row;
        for (int c = 0; c < plan.columns; ++c) {
            const double e = east0 - c * plan.stepEast, n = north0 - r * plan.stepNorth;
            // some of the disc in it: the field's nearest point to the disc's centre is within the disc
            const double nx = std::max(0.0, std::abs(e) - width / 2), ny = std::max(0.0, std::abs(n) - height / 2);
            if (nx * nx + ny * ny < radius * radius) row.push_back({r, c, e, n});
        }
        if (r % 2 == 1) std::reverse(row.begin(), row.end());   // (back the other way)
        plan.tiles.insert(plan.tiles.end(), row.begin(), row.end());
    }
    return plan;
}

}  // namespace slopcap::analysis
