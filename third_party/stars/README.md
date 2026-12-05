# The star catalogue's data

The stars, their names and the constellations of the Sky page: `src/analysis/stars.hpp`, whose tables
(`src/analysis/stars_data.inc`, 527 KB of text, 320 KB in the program) `tools/stars/make_stars.py` makes from the
files below. The files themselves aren't kept here (6 MB): the script fetches them, and refuses one that is not the
file the table was made from.

| File | From | Whose, and its license | Size | SHA-256 |
|---|---|---|---|---|
| `stars.8.json` | d3-celestial, `data/stars.8.json` | Olaf Frohn, BSD 3-Clause | 5,385,740 | `e3ec6cde89bae0dde064d91c1edb9ec53c3c40d5c12fdf5d30f9a4de5dbc2143` |
| `starnames.json` | d3-celestial, `data/starnames.json` | the same | 680,627 | `19c84bc885f8a97c3b8e1f6a380084c575a9758dedfe35256e911a823ec3a695` |
| `constellations.json` | d3-celestial, `data/constellations.json` | the same | 50,581 | `ab4ae692027cbc042c0d6791a84456a65eb7c55656107fd00c58ff6e55d4d8b2` |
| `constellations.lines.json` | d3-celestial, `data/constellations.lines.json` | the same | 27,136 | `294f66bef5d5cf50b1e17f16d2efa1d97a15131612c68dd935adef6e7373e13c` |
| `IAU-CSN.txt` | the IAU Working Group on Star Names | the IAU, Creative Commons Attribution | 71,800 | `84fac0c90f1b19abc491c2793469e0caa7b003ad1bc93a790ca41147010d0eb0` |

All fetched on 2026-12-05.

**d3-celestial** by Olaf Frohn, <https://github.com/ofrohn/d3-celestial>, at commit
`7e720a3de062059d4c5400a379146a601d9010e0` (2022-07-05, the newest):
`https://raw.githubusercontent.com/ofrohn/d3-celestial/7e720a3de062059d4c5400a379146a601d9010e0/data/<file>`. Its
readme says "Released under BSD License", and `LICENSE` is the 3-clause text, copied here as
`LICENSE-d3-celestial.txt` (SHA-256 `a8c79239001ad4bea243d1796b85084e1fc39309c5c5a663930a1b46320254c6`). The readme
names where its data came from: the stars from XHIP, the Extended Hipparcos Compilation (Anderson and Francis 2012,
VizieR V/137D); the designations from Kostjuk's cross index (VizieR IV/27A), the General Catalogue of Variable Stars
and others; the constellations' names and lines from the IAU's constellation pages, "name positions and some line
modifications by me".

**The IAU Catalog of Star Names** (IAU-CSN), <https://www.pas.rochester.edu/~emamajek/WGSN/IAU-CSN.txt>: the list as
its header dates it, "Last updated 2022-04-04" (451 names). The header says: "All IAU-produced products (Images,
Videos, Texts) are released under Creative Commons Attribution (i.e. free to use in all perpetuity, world-wide, as
long as the source is mentioned)", and asks that the IAU's own page be cited:
<https://www.iau.org/public/themes/naming_stars/>. The working group's site (<https://exopla.net/star-names/modern-iau-star-names/>)
adds that the names themselves "are free to use and not subject to copyright or intellectual property licensing".
That site's table is newer (names adopted since 2022) but is a web page, not a file; the names in SlopCap are the
2022 list's.

## What is done to them

- **Stars:** every star of `stars.8.json` (41,411, to magnitude 8) of magnitude 6.5 or brighter, 8,874, and the two
  fainter ones a constellation line ends on (HIP 69481, 6.62; HIP 43100, 6.58): 8,876. From each: the Hipparcos number
  (`id`), the place (`coordinates`: degrees, J2000, at epoch 2000.0, four decimals; the RA is turned into hours),
  the magnitude (`mag`) and B-V (`bv`; four stars have none). Sorted by magnitude, then by number.
- **Names:** a star gets the name `IAU-CSN.txt` has for its Hipparcos number (the first column, the name in ASCII):
  339 of the 8,876. The other 112 names are of fainter stars or of ones without a Hipparcos number. The script checks
  that each named star is where the IAU's list has it (the furthest apart: 14").
- **Designations:** from `starnames.json`: Bayer's letter (a number after it written as a superscript), else
  Flamsteed's number, else the variable star name (`V0822` as `V822`), then the constellation: 3,955 stars. One
  entry's letter is the text `undefined3` and is left out.
- **Constellations:** from `constellations.json` the abbreviation, the name (`name`), where the name is written
  (`coordinates`) and the `rank`; from `constellations.lines.json` the lines. Every corner of a line is the place of a
  star of `stars.8.json`, to the last digit, so the lines are kept as pairs of stars: 743 lines (a line that is in a
  figure twice is kept once). Serpens is two entries in both files, in the same order.

Nothing else is taken: no names in other languages, no deep-sky objects, boundaries or Milky Way.

## Why not the Yale Bright Star Catalogue

It was the first choice (9,110 stars with proper motions and spectral types; VizieR V/50). Its terms, as found on
2026-12-05, don't fit a program under the GPL:

- the catalogue's own `ReadMe` (read at <https://vizier.cfa.harvard.edu/ftp/cats/V/50/ReadMe>; the CDS's own servers
  answered "currently unavailable" that day) has no license at all;
- NASA's copy says (<https://heasarc.gsfc.nasa.gov/W3Browse/star-catalog/bsc5p.html>, "A Note on Licensing") that it is
  provided "solely for the purposes of scientific research", that the HEASARC "does not own the copyright and,
  therefore, does not control the licensing for commercial usage", and that Yale University Observatory or the authors
  may still hold the copyright;
- Debian keeps its package of the catalogue (`yale`) in non-free: the Astronomical Data Center allowed passing the
  files on with a program, the package's copyright file records, but not changed versions of them
  (<https://metadata.ftp-master.debian.org/changelogs/non-free/y/yale/stable_copyright>).

A table made from it and built into the program is a changed version, passed on under the GPL, which lets anyone
change it again and sell it. So the stars come from a source that states a license. What that costs: proper motions
(see `src/analysis/stars.hpp` for what they come to) and some 220 stars (the Bright Star Catalogue has 9,096).

XHIP itself, where d3-celestial's stars come from, carries no license statement either: its `ReadMe`
(<https://vizier.cfa.harvard.edu/ftp/cats/V/137D/ReadMe>) has none, and the CDS's general rules, which could not be
read that day, are quoted by others as free access "essentially dedicated to a scientific usage", with credit.
SlopCap relies on d3-celestial's own license for d3-celestial's files, as it relies on Astronomy Engine's for the
planetary theories in it. Should that ever be in doubt, the table's layout doesn't depend on the source: another
catalogue with Hipparcos numbers takes a change to the script alone.

## Licenses in a package

`LICENSE-d3-celestial.txt` goes into every package as `licenses/d3-celestial.txt` (the copy is
`tools/package/licenses/d3-celestial.txt`; BSD wants its text with a binary), and `tools/package/licenses/README.md`
credits both sources, which is the attribution the IAU's license asks for.

## To make the table again

```bash
tools/stars/make_stars.py --fetch /tmp/stars     # an empty folder of its own: downloads the five files, then makes the table
tools/stars/make_stars.py /tmp/stars             # from the files already there
```

It needs only Python 3, and writes `src/analysis/stars_data.inc`; the same files give the same table, byte for byte.
For a newer list of names: `--allow-changed`, then put the new hash and date in the script and here, and the new
counts in `tests/test_stars.cpp`, which holds the catalogue to SIMBAD's places and the U.S. Naval Observatory's
altitudes.
