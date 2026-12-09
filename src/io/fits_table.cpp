#include "io/fits_table.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdlib>
#include <cctype>
#include <cstring>
#include <fstream>
#include <functional>

namespace slopcap::fits {

namespace {

constexpr std::size_t kBlock = 2880, kCard = 80;

std::string trim(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    std::size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    return s.substr(i);
}

std::string upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

/// A card's value: a quoted string without its quotes and padding, or what stands before a comment's slash.
std::string cardValue(std::string_view card) {
    if (card.size() < 10 || card[8] != '=') return {};
    std::string_view v = card.substr(10);
    std::size_t i = 0;
    while (i < v.size() && v[i] == ' ') ++i;
    if (i < v.size() && v[i] == '\'') {
        std::string out;
        for (std::size_t k = i + 1; k < v.size(); ++k) {
            if (v[k] == '\'') {
                if (k + 1 < v.size() && v[k + 1] == '\'') {   // '' is a quote
                    out += '\'';
                    ++k;
                    continue;
                }
                break;
            }
            out += v[k];
        }
        return trim(out);
    }
    const std::size_t slash = v.find('/');
    return trim(std::string(v.substr(0, slash)));
}

/// Reads `n` bytes at `at` into `out`; false when the file is shorter.
using Reader = std::function<bool(std::size_t at, std::size_t n, std::byte* out)>;

std::optional<Table> read(const Reader& in, std::string_view name, std::string* error) {
    auto fail = [&](const std::string& why) -> std::optional<Table> {
        if (error) *error = why;
        return std::nullopt;
    };
    const std::string wanted = upper(std::string(name));
    std::size_t at = 0;
    std::vector<std::byte> block(kBlock);
    for (int part = 0; part < 1000; ++part) {
        // the header, card by card until END
        std::map<std::string, std::string> cards;
        bool end = false;
        while (!end) {
            if (!in(at, kBlock, block.data()))
                return fail(part == 0 ? "not a FITS file (too short)" : name.empty() ? "no table in the file" : "no table " + std::string(name) + " in the file");
            at += kBlock;
            for (std::size_t c = 0; c < kBlock / kCard && !end; ++c) {
                const std::string_view card(reinterpret_cast<const char*>(block.data()) + c * kCard, kCard);
                const std::string key = trim(std::string(card.substr(0, 8)));
                if (part == 0 && c == 0 && cards.empty() && key != "SIMPLE") return fail("not a FITS file");
                if (key == "END") end = true;
                else if (!key.empty() && key != "COMMENT" && key != "HISTORY") cards[key] = cardValue(card);
            }
        }
        auto number = [&](const char* key) -> long long {
            const auto it = cards.find(key);
            try {
                return it == cards.end() || it->second.empty() ? 0 : std::stoll(it->second);
            } catch (const std::exception&) {
                return 0;
            }
        };
        // the data's size: NAXIS1 × NAXIS2 × ... × |BITPIX| / 8, and a table's heap
        const long long naxis = number("NAXIS"), bitpix = number("BITPIX");
        std::size_t bytes = 0;
        if (naxis > 0) {
            bytes = static_cast<std::size_t>(std::llabs(bitpix) / 8);
            for (long long k = 1; k <= naxis; ++k) bytes *= static_cast<std::size_t>(number(("NAXIS" + std::to_string(k)).c_str()));
            bytes += static_cast<std::size_t>(number("PCOUNT"));
        }
        const bool table = cards["XTENSION"] == "BINTABLE";
        // a table is named by its EXTNAME, or (astrometry.net's index files) by its one column's name
        if (table && (wanted.empty() || upper(cards["EXTNAME"]) == wanted || (cards["EXTNAME"].empty() && upper(cards["TTYPE1"]) == wanted))) {
            Table t;
            t.header = cards;
            t.rowBytes = static_cast<std::size_t>(number("NAXIS1"));
            t.rows = static_cast<std::size_t>(number("NAXIS2"));
            const long long fields = number("TFIELDS");
            std::size_t offset = 0;
            for (long long k = 1; k <= fields; ++k) {
                const std::string n = std::to_string(k);
                std::string form = cards["TFORM" + n];
                Column col;
                col.name = cards["TTYPE" + n];
                std::size_t i = 0;
                while (i < form.size() && std::isdigit(static_cast<unsigned char>(form[i]))) ++i;
                col.repeat = i > 0 ? std::stoi(form.substr(0, i)) : 1;
                col.type = i < form.size() ? form[i] : 0;
                col.offset = offset;
                if (col.bytes() == 0) return fail("column " + col.name + " has a type this reader doesn't know (" + form + ")");
                offset += static_cast<std::size_t>(col.bytes()) * static_cast<std::size_t>(col.repeat);
                t.columns.push_back(col);
            }
            if (offset > t.rowBytes) return fail("the table's columns are wider than its rows");
            t.data.resize(t.rows * t.rowBytes);
            if (!t.data.empty() && !in(at, t.data.size(), t.data.data())) return fail("the file ends inside the table");
            return t;
        }
        at += (bytes + kBlock - 1) / kBlock * kBlock;
    }
    return fail("no table in the file");
}

template <class T>
T bigEndian(const std::byte* p) {
    std::array<std::byte, sizeof(T)> b;
    std::memcpy(b.data(), p, sizeof(T));
    if constexpr (std::endian::native == std::endian::little) std::reverse(b.begin(), b.end());
    T v;
    std::memcpy(&v, b.data(), sizeof(T));
    return v;
}

}  // namespace

int Column::bytes() const {
    switch (type) {
        case 'L': case 'B': case 'A': return 1;
        case 'I': return 2;
        case 'J': case 'E': return 4;
        case 'K': case 'D': return 8;
        default: return 0;
    }
}

const Column* Table::column(std::string_view name) const {
    const std::string n = upper(std::string(name));
    for (const auto& c : columns)
        if (upper(c.name) == n) return &c;
    return nullptr;
}

double Table::value(const Column& c, std::size_t row, int k) const {
    const std::byte* p = data.data() + row * rowBytes + c.offset + static_cast<std::size_t>(k) * static_cast<std::size_t>(c.bytes());
    switch (c.type) {
        case 'L': case 'B': case 'A': return static_cast<double>(std::to_integer<std::uint8_t>(*p));
        case 'I': return bigEndian<std::int16_t>(p);
        case 'J': return bigEndian<std::int32_t>(p);
        case 'K': return static_cast<double>(bigEndian<std::int64_t>(p));
        case 'E': return bigEndian<float>(p);
        case 'D': return bigEndian<double>(p);
        default: return 0;
    }
}

std::vector<float> Table::floats(const Column& c) const {
    std::vector<float> out(rows);
    for (std::size_t r = 0; r < rows; ++r) out[r] = static_cast<float>(value(c, r));
    return out;
}

std::vector<double> Table::doubles(const Column& c) const {
    std::vector<double> out(rows);
    for (std::size_t r = 0; r < rows; ++r) out[r] = value(c, r);
    return out;
}

std::optional<long long> Table::integer(const std::string& key) const {
    const auto it = header.find(key);
    if (it == header.end() || it->second.empty()) return std::nullopt;
    try {
        return std::stoll(it->second);
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::optional<double> Image::number(const std::string& key) const {
    const auto it = header.find(key);
    if (it == header.end() || it->second.empty()) return std::nullopt;
    try {
        return std::stod(it->second);
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::string Image::text(const std::string& key) const {
    const auto it = header.find(key);
    return it == header.end() ? std::string() : it->second;
}

std::optional<std::map<std::string, std::string>> readHeader(const std::filesystem::path& file, std::string* error) {
    std::ifstream f(file, std::ios::binary);
    if (!f) {
        if (error) *error = "can't open " + file.string();
        return std::nullopt;
    }
    std::map<std::string, std::string> header;
    std::vector<char> block(kBlock);
    for (int b = 0;; ++b) {
        if (!f.read(block.data(), static_cast<std::streamsize>(kBlock))) {
            if (error) *error = file.string() + " isn't a FITS file (too short)";
            return std::nullopt;
        }
        for (std::size_t c = 0; c < kBlock / kCard; ++c) {
            const std::string_view card(block.data() + c * kCard, kCard);
            const std::string key = trim(std::string(card.substr(0, 8)));
            if (b == 0 && c == 0 && key != "SIMPLE") {
                if (error) *error = file.string() + " isn't a FITS file";
                return std::nullopt;
            }
            if (key == "END") return header;
            if (!key.empty() && key != "COMMENT" && key != "HISTORY") header[key] = cardValue(card);
        }
    }
}

std::optional<Image> readImage(const std::filesystem::path& file, std::string* error) {
    auto fail = [&](const std::string& why) -> std::optional<Image> {
        if (error) *error = why;
        return std::nullopt;
    };
    std::ifstream f(file, std::ios::binary);
    if (!f) return fail("can't open " + file.string());
    Image im;
    std::vector<char> block(kBlock);
    bool end = false;
    for (int b = 0; !end; ++b) {
        if (!f.read(block.data(), static_cast<std::streamsize>(kBlock))) return fail(file.string() + " isn't a FITS file (too short)");
        for (std::size_t c = 0; c < kBlock / kCard && !end; ++c) {
            const std::string_view card(block.data() + c * kCard, kCard);
            const std::string key = trim(std::string(card.substr(0, 8)));
            if (b == 0 && c == 0 && key != "SIMPLE") return fail(file.string() + " isn't a FITS file");
            if (key == "END") end = true;
            else if (!key.empty() && key != "COMMENT" && key != "HISTORY") im.header[key] = cardValue(card);
        }
    }
    const int bitpix = static_cast<int>(im.number("BITPIX").value_or(0));
    if (im.number("NAXIS").value_or(0) < 2) return fail(file.string() + " holds no picture");
    im.width = static_cast<int>(im.number("NAXIS1").value_or(0));
    im.height = static_cast<int>(im.number("NAXIS2").value_or(0));
    const int bytes = std::abs(bitpix) / 8;
    if (im.width <= 0 || im.height <= 0 || (bytes != 1 && bytes != 2 && bytes != 4 && bytes != 8)) return fail(file.string() + ": a picture of a kind this reader doesn't know");
    const std::size_t n = static_cast<std::size_t>(im.width) * static_cast<std::size_t>(im.height);
    std::vector<std::byte> raw(n * static_cast<std::size_t>(bytes));
    if (!f.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()))) return fail(file.string() + " ends inside its picture");
    const double scale = im.number("BSCALE").value_or(1), zero = im.number("BZERO").value_or(0);
    im.pixels.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const std::byte* p = raw.data() + i * static_cast<std::size_t>(bytes);
        double v = 0;
        switch (bitpix) {
            case 8: v = std::to_integer<std::uint8_t>(*p); break;
            case 16: v = bigEndian<std::int16_t>(p); break;
            case 32: v = bigEndian<std::int32_t>(p); break;
            case -32: v = bigEndian<float>(p); break;
            case -64: v = bigEndian<double>(p); break;
            default: return fail(file.string() + ": BITPIX " + std::to_string(bitpix) + " isn't one this reader knows");
        }
        im.pixels[i] = static_cast<float>(zero + scale * v);
    }
    return im;
}

std::optional<Table> readTable(const std::filesystem::path& file, std::string_view name, std::string* error) {
    std::ifstream f(file, std::ios::binary);
    if (!f) {
        if (error) *error = "can't open " + file.string();
        return std::nullopt;
    }
    return read(
        [&](std::size_t at, std::size_t n, std::byte* out) {
            f.clear();
            f.seekg(static_cast<std::streamoff>(at));
            f.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(n));
            return static_cast<std::size_t>(f.gcount()) == n;
        },
        name, error);
}

std::optional<Table> readTable(const std::vector<std::byte>& file, std::string_view name, std::string* error) {
    return read(
        [&](std::size_t at, std::size_t n, std::byte* out) {
            if (at > file.size() || file.size() - at < n) return false;
            std::memcpy(out, file.data() + at, n);
            return true;
        },
        name, error);
}

}  // namespace slopcap::fits
