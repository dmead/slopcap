# The star catalogue's data

The stars, their names and the constellations of the Sky page (`src/analysis/stars.hpp`) are **not part of
SlopCap**. They are other people's data, so SlopCap doesn't carry them: each user who wants them downloads them from
their publishers, in **Options → Catalogues** (as N.I.N.A. does with its optional databases), and judges for
themselves whether the publishers' terms suit their use. `src/app/star_catalogue.cpp` fetches the five files below,
refuses one whose SHA-256 is not the one recorded there, keeps them in the application's data folder
(`catalogues/stars`), and builds the tables from them on that computer. Nothing of them is in this repository or in
a SlopCap download.

| File | From | Whose, and its license | Size | SHA-256 |
|---|---|---|---|---|
| `stars.8.json` | d3-celestial, `data/stars.8.json` | Olaf Frohn, BSD 3-Clause | 5,385,740 | `e3ec6cde89bae0dde064d91c1edb9ec53c3c40d5c12fdf5d30f9a4de5dbc2143` |
| `starnames.json` | d3-celestial, `data/starnames.json` | the same | 680,627 | `19c84bc885f8a97c3b8e1f6a380084c575a9758dedfe35256e911a823ec3a695` |
| `constellations.json` | d3-celestial, `data/constellations.json` | the same | 50,581 | `ab4ae692027cbc042c0d6791a84456a65eb7c55656107fd00c58ff6e55d4d8b2` |
| `constellations.lines.json` | d3-celestial, `data/constellations.lines.json` | the same | 27,136 | `294f66bef5d5cf50b1e17f16d2efa1d97a15131612c68dd935adef6e7373e13c` |
| `IAU-CSN.txt` | the IAU Working Group on Star Names | the IAU, Creative Commons Attribution | 71,800 | `84fac0c90f1b19abc491c2793469e0caa7b003ad1bc93a790ca41147010d0eb0` |

The hashes are of the files as they were on 2026-12-05.

**d3-celestial** by Olaf Frohn, <https://github.com/ofrohn/d3-celestial>, at commit
`7e720a3de062059d4c5400a379146a601d9010e0` (2022-07-05, the newest):
`https://raw.githubusercontent.com/ofrohn/d3-celestial/7e720a3de062059d4c5400a379146a601d9010e0/data/<file>`. Its
readme says "Released under BSD License", and its `LICENSE` is the 3-clause text. The readme names where its data
came from: the stars from XHIP, the Extended Hipparcos Compilation (Anderson and Francis 2012, VizieR V/137D), which
is built on ESA's Hipparcos mission; the designations from Kostjuk's cross index (VizieR IV/27A), the General
Catalogue of Variable Stars and others; the constellations' names and lines from the IAU's constellation pages,
"name positions and some line modifications by me". XHIP's own `ReadMe` has no license statement.

**The IAU Catalog of Star Names** (IAU-CSN), <https://www.pas.rochester.edu/~emamajek/WGSN/IAU-CSN.txt>: the list as
its header dates it, "Last updated 2022-04-04" (451 names). The header says: "All IAU-produced products (Images,
Videos, Texts) are released under Creative Commons Attribution (i.e. free to use in all perpetuity, world-wide, as
long as the source is mentioned)", and asks that the IAU's own page be cited:
<https://www.iau.org/public/themes/naming_stars/>. Its address always has the newest list; a newer one is refused
until its hash is put in `src/app/star_catalogue.cpp` and here.

## What is done to them

- **Stars:** every star of `stars.8.json` (41,411, to magnitude 8) of magnitude 6.5 or brighter, 8,874, and the two
  fainter ones a constellation line ends on (HIP 69481, 6.62; HIP 43100, 6.58): 8,876. From each: the Hipparcos number
  (`id`), the place (`coordinates`: degrees, J2000, at epoch 2000.0; the RA is turned into hours), the magnitude
  (`mag`) and B-V (`bv`; four stars have none). Sorted by magnitude, then by number.
- **Names:** a star gets the name `IAU-CSN.txt` has for its Hipparcos number (the first column, the name in ASCII):
  339 of the 8,876. Each named star is checked to be where the IAU's list has it (the furthest apart: 14").
- **Designations:** from `starnames.json`: Bayer's letter (a number after it written as a superscript), else
  Flamsteed's number, else the variable star name (`V0822` as `V822`), then the constellation: 3,955 stars.
- **Constellations:** from `constellations.json` the abbreviation, the name, where the name is written and the
  `rank`; from `constellations.lines.json` the lines. Every corner of a line is the place of a star of
  `stars.8.json`, to the last digit, so the lines are kept as pairs of stars: 743 lines. Serpens is two entries in
  both files, in the same order.

## The plate-solving stars

Plate solving (`src/analysis/platesolve.hpp`) and guiding with the second camera need far more stars than the Sky
page: **Tycho-2** (Høg et al. 2000, "The Tycho-2 Catalogue of the 2.5 Million Brightest Stars", A&A 355, L27), from
ESA's Hipparcos mission, as astrometry.net publishes it. They are downloaded the same way, in **Options →
Catalogues**, by `src/app/solve_catalogue.cpp`, which refuses a file whose SHA-256 is not the one recorded there,
keeps it in the application's data folder (`catalogues/tycho2`) and builds the solver's index from it on that
computer each run. Nothing of it is in this repository, in its tests (they make up a sky of their own:
`tests/sky_fixture.hpp`) or in a SlopCap download.

| File | From | Size | SHA-256 |
|---|---|---|---|
| `tycho2-cut.fits` | <https://data.astrometry.net/tycho2-cut.fits> | 81,846,720 | `df742a9136b0b55a55753e1184e96fb4f100ab9665feee1a88ca824eded15ff0` |

The hash is of the file as it was on 2026-12-09 (its date there: 2017-01-12). It is one FITS binary table of
2,557,501 stars: `RA` and `DEC` (degrees, J2000, at epoch 2000.0), `MAG_BT`, `MAG_VT`, `MAG_HP` and `MAG`. SlopCap
reads `RA`, `DEC` and `MAG`. astrometry.net (<https://astrometry.net>, Dustin Lang and others) offers it with its
index files; Tycho-2 itself is ESA's and the Copenhagen University Observatory's, and its terms, as for the Hipparcos
data above, are for each user to judge.

### For narrow fields

Fields under about half a degree need fainter stars: astrometry.net's **5200-series index files** ("LITE", built
from ESA's Gaia DR2 merged with Tycho-2), downloaded by `src/app/gaia_tiles.cpp` from
<https://portal.nersc.gov/project/cosmo/temp/dstn/index-5200/LITE/> (the address data.astrometry.net links to) for
the places and field sizes asked for on the Plate solve page, into the application's data folder (`catalogues/gaia`).
Each file, `index-52SS-PP.fits`, holds the quads of one size (scale SS: 2′·√2^SS to 2′·√2^(SS+1) across) in one of
the sky's 48 HEALPix parts (PP, Nside 2, numbered face × 4 + x × 2 + y), with the stars they use as a k-d tree of
32-bit integers and a "sweep" byte each (no magnitudes in the LITE files), 6 MB (SS 6) to 330 MB (SS 0).
astrometry.net publishes no hashes for them: a download is checked by reading it whole as an index. SlopCap reads
their stars and quads (`SolveIndex::readAstrometryNet`) and makes the quads' codes again itself. Nothing of them is
in this repository or a download; the tests write small made-up files in the same format (`tests/sky_fixture.hpp`).
Gaia's data is ESA's (Gaia Collaboration 2018, A&A 616, A1), and its terms are for each user to judge.

## Before 0.2.0

Until December 2026 the tables were made from these files by `tools/stars/make_stars.py` and compiled into the
program. They were taken out before 0.2.0, and out of the history that was never published, so that SlopCap passes
on none of this data: whether ESA's terms for the Hipparcos data, on which XHIP is built, allow it to be passed on
with a program under the GPL is a question for each user, not one SlopCap answers for them. The Yale Bright Star
Catalogue was looked at too and set aside: its terms are no clearer (NASA's copy is offered "solely for the purposes
of scientific research", and Debian keeps its package in non-free).
