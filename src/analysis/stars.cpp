#include "analysis/stars.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <mutex>

namespace slopcap::analysis {

namespace {

/// Equal but for the case of their ASCII letters (the Greek ones compare as they are).
bool sameText(std::string_view a, std::string_view b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
        return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
    });
}

// Every catalogue installed is kept to the end, so that what was taken from one never dangles; there are a handful
// in a program's life at most (one at start, one more for each download).
std::mutex kept;
std::vector<std::unique_ptr<StarCatalogue>>& catalogues() {
    static std::vector<std::unique_ptr<StarCatalogue>> all;
    return all;
}
std::atomic<const StarCatalogue*> inUse{nullptr};
std::atomic<int> generation{0};

}  // namespace

std::string_view Star::name() const { return texts + nameAt; }

std::string_view Star::designation() const { return texts + designationAt; }

std::string Star::label() const {
    if (nameAt) return std::string(name());
    if (designationAt) return std::string(designation());
    return "HIP " + std::to_string(hip);
}

std::uint32_t StarCatalogue::text(std::string_view t) {
    if (t.empty()) return 0;
    const auto [it, added] = textAt_.try_emplace(std::string(t), static_cast<std::uint32_t>(texts.size()));
    if (added) {
        texts.append(t);
        texts.push_back('\0');
    }
    return it->second;
}

std::span<const Star> stars() {
    const StarCatalogue* c = inUse.load();
    return c ? std::span<const Star>(c->stars) : std::span<const Star>();
}

const Star* findStar(std::string_view name) {
    auto space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    while (!name.empty() && space(name.front())) name.remove_prefix(1);
    while (!name.empty() && space(name.back())) name.remove_suffix(1);
    if (name.empty()) return nullptr;
    for (const Star& s : stars())   // (brightest first: of two with one designation, the brighter)
        if ((s.nameAt && sameText(s.name(), name)) || (s.designationAt && sameText(s.designation(), name))) return &s;
    return nullptr;
}

std::span<const ConstellationLine> Constellation::lines() const {
    return table ? std::span<const ConstellationLine>(table + firstLine, lineCount) : std::span<const ConstellationLine>();
}

std::span<const Constellation> constellations() {
    const StarCatalogue* c = inUse.load();
    return c ? std::span<const Constellation>(c->constellations) : std::span<const Constellation>();
}

void installStars(std::unique_ptr<StarCatalogue> catalogue) {
    const StarCatalogue* now = nullptr;
    if (catalogue) {
        for (Star& s : catalogue->stars) s.texts = catalogue->texts.c_str();
        for (std::size_t i = 0; i < catalogue->constellations.size(); ++i) {
            Constellation& c = catalogue->constellations[i];
            c.table = catalogue->lines.data();
            if (i < catalogue->constellationTexts.size()) {
                c.abbreviation = catalogue->texts.c_str() + catalogue->constellationTexts[i].first;
                c.name = catalogue->texts.c_str() + catalogue->constellationTexts[i].second;
            }
        }
        now = catalogue.get();
        std::lock_guard lock(kept);
        catalogues().push_back(std::move(catalogue));
    }
    inUse.store(now);
    ++generation;
}

int starsGeneration() { return generation.load(); }

}  // namespace slopcap::analysis
