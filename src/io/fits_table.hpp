// Binary tables in FITS files, as far as the plate solver's catalogues need them: Tycho-2 as astrometry.net publishes
// it (tycho2-cut.fits: one table, a row per star, RA and Dec as doubles and the magnitudes as floats) and, later,
// astrometry.net's index files (several named tables in one file). A table's header is read, and its rows as they
// are in the file; values come out of them by column, turned from the file's big-endian order.
//
// What FITS is, as used here: the file is 2880-byte blocks. Each part (HDU) is a header of 80-character cards
// ("NAXIS2  =              2557501 / ...") ending with END, padded to a block, then its data, padded to a block. The
// first part is usually empty (NAXIS = 0); a table is an XTENSION = 'BINTABLE' part whose data is NAXIS2 rows of NAXIS1
// bytes, the columns (TFORMn: a count and a letter) packed one after another, then PCOUNT bytes of heap.
#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace slopcap::fits {

struct Column {
    std::string name;         ///< TTYPEn, as written (trailing spaces gone)
    char type = 0;            ///< TFORMn's letter: L B I J K E D A (logical, byte, int16, int32, int64, float, double, char)
    int repeat = 1;           ///< how many of them in each row
    std::size_t offset = 0;   ///< where they start in a row, bytes
    int bytes() const;        ///< the size of one
};

struct Table {
    std::map<std::string, std::string> header;   ///< the table part's cards, keyword to value (strings without quotes)
    std::vector<Column> columns;
    std::size_t rows = 0, rowBytes = 0;
    std::vector<std::byte> data;                 ///< rows × rowBytes, as in the file

    const Column* column(std::string_view name) const;   ///< by name, whatever its case; nullptr when there is none
    /// Element `k` of a numeric column in a row, as a double.
    double value(const Column& c, std::size_t row, int k = 0) const;
    /// The same for a whole column (its first element in each row), as floats or doubles.
    std::vector<float> floats(const Column& c) const;
    std::vector<double> doubles(const Column& c) const;
    std::optional<long long> integer(const std::string& key) const;   ///< a header card's value as a number
};

/// A picture: the first part's image (2 axes), as floats with BSCALE and BZERO applied (so a 16-bit camera's values
/// are 0..65535 whatever the file's signed storage), first row first as the file has it.
struct Image {
    std::map<std::string, std::string> header;
    int width = 0, height = 0;
    std::vector<float> pixels;
    std::optional<double> number(const std::string& key) const;   ///< a header card's value as a number
    std::string text(const std::string& key) const;               ///< ... as text ("" when there is none)
};
std::optional<Image> readImage(const std::filesystem::path& file, std::string* error = nullptr);

/// The first part's header alone, keyword to value.
std::optional<std::map<std::string, std::string>> readHeader(const std::filesystem::path& file, std::string* error = nullptr);

/// Reads the first binary table in the file, or the one whose EXTNAME is `name` (or, in a part with no EXTNAME, whose
/// first column is: astrometry.net names its index files' tables so). None, and why in `error`, when the file can't be
/// read, isn't FITS or has no such table. A column of raw bytes (nA) is left as the file has it: bytes() of a row.
std::optional<Table> readTable(const std::filesystem::path& file, std::string_view name = {}, std::string* error = nullptr);

/// The same, from a file's contents in memory.
std::optional<Table> readTable(const std::vector<std::byte>& file, std::string_view name = {}, std::string* error = nullptr);

}  // namespace slopcap::fits
