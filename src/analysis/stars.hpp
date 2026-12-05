// The stars a chart of the sky needs, compiled into the program so that the chart works with no network: every star
// to magnitude 6.5 (what the eye sees from a dark site, 8,876 of them), where each is, how bright and what colour, the
// names people know the bright ones by, and the constellations' names and lines. For the Sky page (app/sky_view.hpp):
// to see what is up and to pick a star to send the mount to or to sync it on.
//
// The tables are made by tools/stars/make_stars.py (src/analysis/stars_data.inc) from other people's data, which
// third_party/stars/README.md lists with its licenses:
//   stars                d3-celestial's (Olaf Frohn, BSD 3-Clause), which took them from XHIP, the Extended Hipparcos
//                        Compilation (Anderson and Francis 2012): place, V magnitude, B-V
//   names                the IAU Working Group on Star Names' catalogue ("Sirius", "Vega": 339 of these stars)
//   designations, the constellations' names, where to write them, and their lines: d3-celestial's
//
// Places are J2000 (ICRS), rounded to 0.0001° (0.4"), and they are WHERE THE STAR WAS IN 2000: the source has no proper
// motions, so a star that moves fast is off by now. By 2027: Rigil Kentaurus 100", Arcturus 62", Sirius 36", Procyon
// 34", Altair and Pollux 18", and under 10" for most of the rest: nothing on a chart, and less than a mount's go-to is
// off by, but it is in every place from here. analysis/ephemeris.hpp's SkyFrame turns a place into one of date, with
// the aberration, and into altitude and azimuth.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace slopcap::analysis {

inline constexpr float kNoColour = 99.0f;   ///< a Star's colour when the catalogue has none for it (four stars)

struct Star {
    double ra = 0;         ///< hours, J2000
    double dec = 0;        ///< degrees
    float magnitude = 0;   ///< visual (V)
    float colour = 0;      ///< B-V: about -0.2 for a blue star, 0.65 for the Sun's, 1.5 and more for a red one; or kNoColour
    int hip = 0;           ///< its number in the Hipparcos catalogue: the one thing every star here has
    std::uint16_t nameAt = 0, designationAt = 0;   ///< (where its texts start in the tables: name() and designation())

    std::string_view name() const;          ///< the IAU's name for it ("Sirius"); empty for most
    std::string_view designation() const;   ///< Bayer's letter, else Flamsteed's number, else its variable star name, with
                                            ///< the constellation ("α CMa", "π³ Ori", "61 Cyg", "V1803 Cyg"); empty for half
    std::string label() const;              ///< what to call it: the name, else the designation, else "HIP 12345"
};

/// Every star, the brightest first (so the first n are the n brightest).
std::span<const Star> stars();

/// The star of that name or designation, whatever its case and with spaces around it ("sirius", " VEGA ", "61 Cyg",
/// "α CMa"); nullptr for any other text. Of two stars with one designation (a pair's), the brighter.
const Star* findStar(std::string_view name);

/// A line of a constellation's figure, between two of stars() by their index there.
struct ConstellationLine {
    std::uint16_t from = 0, to = 0;
};

struct Constellation {
    const char* abbreviation = "";   ///< the IAU's three letters ("UMa"); Serpens is two entries, both "Ser"
    const char* name = "";           ///< "Ursa Major"; "Serpens Caput" and "Serpens Cauda"
    double labelRa = 0;              ///< where a chart writes the name: hours and
    double labelDec = 0;             ///< degrees, J2000
    int rank = 3;                    ///< 1 for the best known (22 of them), 2, or 3
    std::uint16_t firstLine = 0, lineCount = 0;   ///< (lines(): this many of the lines' table, from here)

    std::span<const ConstellationLine> lines() const;
};

/// The 88 constellations (89 entries, with Serpens' two halves), in alphabetical order of their abbreviations.
std::span<const Constellation> constellations();

}  // namespace slopcap::analysis
