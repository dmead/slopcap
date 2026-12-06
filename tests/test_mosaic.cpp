// A mosaic's tiles (analysis/mosaic.hpp): the whole disc covered, the neighbours overlapping, nothing outside it,
// and an order that never goes far.
#include "analysis/mosaic.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace slopcap::analysis;
using Catch::Approx;

namespace {
/// Is (e, n) inside some tile, with at least `inset` arcseconds of it to spare?
bool covered(const MosaicPlan& p, double e, double n, double inset = 0) {
    for (const auto& t : p.tiles)
        if (std::abs(e - t.east) <= p.fieldWidth / 2 - inset && std::abs(n - t.north) <= p.fieldHeight / 2 - inset) return true;
    return false;
}
}  // namespace

TEST_CASE("mosaic: the tiles cover the disc and overlap", "[mosaic]") {
    // nothing for sizes that are none; one tile for a disc that fits
    CHECK(planMosaic(0, 100, 100).tiles.empty());
    CHECK(planMosaic(1800, 0, 100).tiles.empty());
    const auto one = planMosaic(1800, 2400, 1900);
    REQUIRE(one.tiles.size() == 1);
    CHECK(one.tiles[0].east == 0);
    CHECK(one.tiles[0].north == 0);
    CHECK(one.rows == 1);
    CHECK(one.columns == 1);

    // the Moon (31') with a field of 11' x 8' (a small camera at 2000 mm), 20 % overlap
    const double moon = 1860, w = 660, h = 480;
    const auto plan = planMosaic(moon, w, h, 0.2);
    CHECK(plan.stepEast == Approx(528));
    CHECK(plan.stepNorth == Approx(384));
    CHECK(plan.columns == 4);   // 1916" to cover: 660 + 3 x 528 = 2244
    CHECK(plan.rows == 5);      // 480 + 4 x 384 = 2016
    CHECK(plan.tiles.size() == 20);   // (even the corners have some of the disc)
    // a finer grid: its corners are off the disc, and left out
    const auto fine = planMosaic(moon, w / 2, h / 2, 0.2);
    CHECK(fine.columns == 8);
    CHECK(fine.rows == 10);
    CHECK(fine.tiles.size() < static_cast<std::size_t>(fine.rows * fine.columns));
    for (const auto& t : fine.tiles) CHECK_FALSE((t.row == 0 && t.column == 0));
    // every point of the disc and its margin is in a tile
    const double r = moon * 1.03 / 2;
    for (double a = 0; a < 360; a += 7.5)
        for (const double f : {0.0, 0.3, 0.6, 0.9, 1.0}) {
            const double e = f * r * std::cos(a * 3.14159265358979 / 180), n = f * r * std::sin(a * 3.14159265358979 / 180);
            CAPTURE(a, f);
            CHECK(covered(plan, e, n));
        }
    // each tile has some of the disc in it, and the grid is centred
    double sumE = 0, sumN = 0;
    for (const auto& t : plan.tiles) {
        const double nx = std::max(0.0, std::abs(t.east) - w / 2), ny = std::max(0.0, std::abs(t.north) - h / 2);
        CHECK(std::hypot(nx, ny) < r);
        sumE += t.east, sumN += t.north;
    }
    CHECK(sumE / static_cast<double>(plan.tiles.size()) == Approx(0).margin(1e-6));
    CHECK(sumN / static_cast<double>(plan.tiles.size()) == Approx(0).margin(1e-6));
    // neighbours overlap: across the step, the edges of two neighbouring tiles share a fifth of the field
    CHECK(w - plan.stepEast == Approx(0.2 * w));
    // the order: north row first, each row the other way from the last, one step at a time within a row
    CHECK(plan.tiles.front().row == 0);
    CHECK(plan.tiles.back().row == plan.rows - 1);
    for (std::size_t i = 1; i < plan.tiles.size(); ++i) {
        const auto &a = plan.tiles[i - 1], &b = plan.tiles[i];
        CHECK(b.row >= a.row);
        if (a.row == b.row) CHECK(std::abs(a.column - b.column) == 1);
        if (a.row == b.row) CHECK(std::abs(a.east - b.east) == Approx(plan.stepEast));
    }
    CHECK(plan.tiles[0].east > plan.tiles[1].east);   // (the north row from east to west)

    // the camera turned a quarter: the same disc, the field's long side along declination
    const auto turned = planMosaic(moon, h, w, 0.2);
    CHECK(turned.columns == 5);
    CHECK(turned.rows == 4);
    // more overlap, more tiles; a larger margin, more tiles
    CHECK(planMosaic(moon, w, h, 0.4).tiles.size() > plan.tiles.size());
    CHECK(planMosaic(moon, w, h, 0.2, 0.3).tiles.size() >= plan.tiles.size());
    // the overlap is held to sense
    CHECK(planMosaic(moon, w, h, 0.99).stepEast == Approx(w * 0.4));
}
