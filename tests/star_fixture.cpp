#include "star_fixture.hpp"

#include "analysis/stars.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace slopcap::test {

namespace {

double hours(int h, int m, double s) { return h + m / 60.0 + s / 3600.0; }
double degrees(int sign, int d, int m, double s) { return sign * (d + m / 60.0 + s / 3600.0); }

struct Known {
    const char* name;          ///< the IAU's, or "" for none
    const char* designation;
    int hip;
    double ra, dec;            ///< SIMBAD: ICRS, epoch 2000
    float v, bv;
};

// brightest first
const Known kKnown[] = {
    {"Sirius", "α CMa", 32349, hours(6, 45, 8.91728), degrees(-1, 16, 42, 58.0171), -1.46f, 0.00f},
    {"Canopus", "α Car", 30438, hours(6, 23, 57.10988), degrees(-1, 52, 41, 44.3810), -0.74f, 0.15f},
    {"Arcturus", "α Boo", 69673, hours(14, 15, 39.67207), degrees(+1, 19, 10, 56.6730), -0.05f, 1.23f},
    {"Vega", "α Lyr", 91262, hours(18, 36, 56.33635), degrees(+1, 38, 47, 1.2802), 0.03f, 0.00f},
    {"Capella", "α Aur", 24608, hours(5, 16, 41.35871), degrees(+1, 45, 59, 52.7693), 0.08f, 0.80f},
    {"Rigel", "β Ori", 24436, hours(5, 14, 32.27210), degrees(-1, 8, 12, 5.8981), 0.13f, -0.03f},
    {"Betelgeuse", "α Ori", 27989, hours(5, 55, 10.30536), degrees(+1, 7, 24, 25.4304), 0.42f, 1.85f},
    {"Acrux", "α¹ Cru", 60718, hours(12, 26, 35.89522), degrees(-1, 63, 5, 56.7343), 0.77f, -0.24f},
    {"Deneb", "α Cyg", 102098, hours(20, 41, 25.91514), degrees(+1, 45, 16, 49.2197), 1.25f, 0.09f},
    {"Mirfak", "α Per", 15863, hours(3, 24, 19.37009), degrees(+1, 49, 51, 40.2455), 1.79f, 0.48f},
    {"Dubhe", "α UMa", 54061, hours(11, 3, 43.67152), degrees(+1, 61, 45, 3.7249), 1.79f, 1.07f},
    {"Alkaid", "η UMa", 67301, hours(13, 47, 32.43776), degrees(+1, 49, 18, 47.7602), 1.86f, -0.10f},
    {"Polaris", "α UMi", 11767, hours(2, 31, 49.09456), degrees(+1, 89, 15, 50.7923), 2.02f, 0.60f},
    {"Alcyone", "η Tau", 17702, hours(3, 47, 29.0765), degrees(+1, 24, 6, 18.488), 2.87f, -0.09f},
    {"", "61 Cyg", 104214, hours(21, 6, 53.9395), degrees(+1, 38, 44, 57.898), 5.20f, 1.07f},
};

/// A number from 0 up to 1, the same series every run.
struct Series {
    std::uint64_t state = 0x9e3779b97f4a7c15ull;
    double next() {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return static_cast<double>(state >> 11) / 9007199254740992.0;
    }
};

double apartDeg(double ra1, double dec1, double ra2, double dec2) {
    constexpr double r = 3.14159265358979323846 / 180;
    const double c = std::sin(dec1 * r) * std::sin(dec2 * r) + std::cos(dec1 * r) * std::cos(dec2 * r) * std::cos((ra1 - ra2) * 15 * r);
    return std::acos(std::max(-1.0, std::min(1.0, c))) / r;
}

}  // namespace

void installTestStars() {
    auto c = std::make_unique<analysis::StarCatalogue>();
    for (const Known& k : kKnown) {
        analysis::Star s;
        s.ra = k.ra;
        s.dec = k.dec;
        s.magnitude = k.v;
        s.colour = k.bv;
        s.hip = k.hip;
        s.nameAt = c->text(k.name);
        s.designationAt = c->text(k.designation);
        c->stars.push_back(s);
    }
    // the made-up ones: as many to each magnitude as the sky has (7.75 x 10^(0.47 m) to magnitude m), from 2.9 on,
    // nowhere within a degree of a known one
    Series series;
    int hip = 900000;
    const int first = static_cast<int>(7.75 * std::pow(10.0, 0.47 * 2.9)), last = static_cast<int>(7.75 * std::pow(10.0, 0.47 * 6.5));
    for (int k = first; k <= last; ++k) {
        const double ra = 24 * series.next(), dec = std::asin(2 * series.next() - 1) * 180 / 3.14159265358979323846;
        const float bv = static_cast<float>(-0.2 + 1.8 * series.next());
        bool near = false;
        for (const Known& known : kKnown) near = near || apartDeg(ra, dec, known.ra, known.dec) < 1;
        if (near) continue;
        analysis::Star s;
        s.ra = ra;
        s.dec = dec;
        s.magnitude = static_cast<float>(std::log10(k / 7.75) / 0.47);
        s.colour = bv;
        s.hip = ++hip;
        c->stars.push_back(s);
    }
    // brightest first, as a catalogue is
    std::stable_sort(c->stars.begin(), c->stars.end(), [](const analysis::Star& a, const analysis::Star& b) {
        return a.magnitude != b.magnitude ? a.magnitude < b.magnitude : a.hip < b.hip;
    });
    auto indexOf = [&](int known) {
        for (std::size_t i = 0; i < c->stars.size(); ++i)
            if (c->stars[i].hip == kKnown[known].hip) return static_cast<std::uint16_t>(i);
        return std::uint16_t{0};
    };
    // a few figures, between the known stars (by their place in kKnown)
    struct Figure {
        const char* abbreviation;
        const char* name;
        double ra, dec;
        int rank;
        std::vector<std::pair<int, int>> lines;
    };
    const Figure figures[] = {
        {"Cyg", "Cygnus", 20.6, 43.0, 1, {{8, 14}}},
        {"Lyr", "Lyra", 18.7, 36.0, 2, {{3, 14}}},
        {"Ori", "Orion", 5.6, 5.0, 1, {{5, 6}}},
        {"UMa", "Ursa Major", 11.3, 58.0, 1, {{10, 11}}},
    };
    for (const Figure& f : figures) {
        analysis::Constellation k;
        k.labelRa = f.ra;
        k.labelDec = f.dec;
        k.rank = f.rank;
        k.firstLine = static_cast<std::uint16_t>(c->lines.size());
        k.lineCount = static_cast<std::uint16_t>(f.lines.size());
        for (const auto& [a, b] : f.lines) c->lines.push_back({indexOf(a), indexOf(b)});
        c->constellationTexts.push_back({c->text(f.abbreviation), c->text(f.name)});
        c->constellations.push_back(k);
    }
    analysis::installStars(std::move(c));
}

}  // namespace slopcap::test
