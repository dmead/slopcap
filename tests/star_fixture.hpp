// A sky for the tests: the star catalogue is an optional download (app/star_catalogue.hpp), so the tests bring their
// own. About fifteen stars everyone knows, at SIMBAD's places (ICRS, epoch 2000) with their V magnitudes, B-V,
// Hipparcos numbers and designations; then some 8,700 made-up ones, fainter, thrown over the whole sky as the real
// ones thin out (about three times as many each magnitude), each nameless, numbered from HIP 900000; and a few
// constellations with lines between the known stars. Enough for the Sky page to look like a sky and to be driven as
// one; tests/test_app_star_catalogue.cpp holds the real catalogue to SIMBAD and the U.S. Naval Observatory when its
// files are at hand.
#pragma once

namespace slopcap::test {

/// Puts the test sky in use (analysis::installStars). The application tests' main does this before any test runs; a
/// test that changes the catalogue calls it again when it is done.
void installTestStars();

}  // namespace slopcap::test
