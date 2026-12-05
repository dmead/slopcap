// The history was rewritten before it was published: the generated star table (src/analysis/stars_data.inc) was
// taken out of this commit and every one after it, because the stars are other people's data. From 0.2.0 on they are
// a download each user chooses (Options → Catalogues). Here there are none: the Sky page has no stars, and the tests
// that hold the catalogue to SIMBAD and the USNO fail.
#include "analysis/stars.hpp"

namespace slopcap::analysis {

std::string_view Star::name() const { return {}; }

std::string_view Star::designation() const { return {}; }

std::string Star::label() const { return "HIP " + std::to_string(hip); }

std::span<const Star> stars() { return {}; }

const Star* findStar(std::string_view) { return nullptr; }

std::span<const ConstellationLine> Constellation::lines() const { return {}; }

std::span<const Constellation> constellations() { return {}; }

}  // namespace slopcap::analysis
