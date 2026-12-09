// The stars a chart of the sky needs: every star to magnitude 6.5 (what the eye sees from a dark site, about 8,900 of
// them), where each is, how bright and what colour, the names people know the bright ones by, and the constellations'
// names and lines. For the Sky page (app/sky_view.hpp): to see what is up and to pick a star to send the mount to or to
// sync it on; and for Framing's names of the stars in the frame.
//
// The catalogue is NOT part of SlopCap. It is other people's data, which each user downloads from its publishers if
// they want it (Options → Catalogues: app/star_catalogue.hpp fetches the files, checks them and builds the tables);
// until then there are no stars here and the Sky page shows the Sun, the Moon and the planets. Where it comes from:
//   stars                d3-celestial's (Olaf Frohn, BSD 3-Clause), which took them from XHIP, the Extended Hipparcos
//                        Compilation (Anderson and Francis 2012): place, V magnitude, B-V
//   names                the IAU Working Group on Star Names' catalogue ("Sirius", "Vega": about 340 of these stars)
//   designations, the constellations' names, where to write them, and their lines: d3-celestial's
//
// Places are J2000 (ICRS), and they are WHERE THE STAR WAS IN 2000: the source has no proper motions, so a star that
// moves fast is off by now. By 2027: Rigil Kentaurus 100", Arcturus 62", Sirius 36", Procyon 34", Altair and Pollux
// 18", and under 10" for most of the rest: nothing on a chart, and less than a mount's go-to is off by, but it is in
// every place from here. analysis/ephemeris.hpp's SkyFrame turns a place into one of date, with the aberration, and
// into altitude and azimuth.
#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace slopcap::analysis {

inline constexpr float kNoColour = 99.0f;   ///< a Star's colour when the catalogue has none for it (four stars)

struct Star {
    double ra = 0;         ///< hours, J2000
    double dec = 0;        ///< degrees
    float magnitude = 0;   ///< visual (V)
    float colour = 0;      ///< B-V: about -0.2 for a blue star, 0.65 for the Sun's, 1.5 and more for a red one; or kNoColour
    int hip = 0;           ///< its number in the Hipparcos catalogue: the one thing every star here has
    std::uint32_t nameAt = 0, designationAt = 0;   ///< (where its texts start in its catalogue's texts; 0: it has none)
    const char* texts = "";                         ///< (its catalogue's texts: name() and designation())

    std::string_view name() const;          ///< the IAU's name for it ("Sirius"); empty for most
    std::string_view designation() const;   ///< Bayer's letter, else Flamsteed's number, else its variable star name, with
                                            ///< the constellation ("α CMa", "π³ Ori", "61 Cyg", "V1803 Cyg"); empty for half
    std::string label() const;              ///< what to call it: the name, else the designation, else "HIP 12345"
};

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
    std::uint16_t firstLine = 0, lineCount = 0;   ///< (lines(): this many of its catalogue's lines, from here)
    const ConstellationLine* table = nullptr;     ///< (its catalogue's lines)

    std::span<const ConstellationLine> lines() const;
};

/// A whole catalogue, as app/star_catalogue.hpp builds it. installStars() points each Star's and Constellation's texts
/// and lines at its tables, so they need not be set.
struct StarCatalogue {
    std::vector<Star> stars;                     ///< the brightest first (so the first n are the n brightest)
    std::vector<ConstellationLine> lines;
    std::vector<Constellation> constellations;   ///< alphabetical by abbreviation (Serpens twice)
    std::string texts = std::string(1, '\0');    ///< every name and designation, each ended by a NUL; the first empty
    /// each constellation's abbreviation and name: where they start in texts
    std::vector<std::pair<std::uint32_t, std::uint32_t>> constellationTexts;

    /// Adds a text to texts and says where it starts (0 for an empty one; a text already there is not added again).
    std::uint32_t text(std::string_view t);

private:
    std::unordered_map<std::string, std::uint32_t> textAt_;   ///< (text(): the texts already there)
};

/// Every star of the catalogue in use, the brightest first; none until one is installed.
std::span<const Star> stars();

/// The star of that name or designation, whatever its case and with spaces around it ("sirius", " VEGA ", "61 Cyg",
/// "α CMa"); nullptr for any other text, and with no catalogue. Of two stars with one designation (a pair's), the brighter.
const Star* findStar(std::string_view name);

/// The 88 constellations (89 entries, with Serpens' two halves), in alphabetical order of their abbreviations; none
/// without a catalogue.
std::span<const Constellation> constellations();

/// Puts a catalogue in use, or takes it away (nullptr). Whatever was had from an earlier one (a Star, a span) stays
/// valid for the rest of the program's life, so a page drawing from it is never left with nothing under it; what it
/// should do is notice starsGeneration() and look again.
void installStars(std::unique_ptr<StarCatalogue> catalogue);

/// Counts the catalogues installed (and taken away): what was had from stars() is out of date once this has moved on.
int starsGeneration();

}  // namespace slopcap::analysis
