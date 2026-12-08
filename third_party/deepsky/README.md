# The deep-sky catalogue's data

The galaxies, nebulae and clusters of the Framing page's short list: `src/analysis/deepsky.hpp`, whose table
(`src/analysis/deepsky_data.inc`, 33 KB of text) `tools/deepsky/make_deepsky.py` makes from the files below. The files
themselves aren't kept here (4 MB): the script fetches them, and refuses one that is not the file the table was made
from.

| File | From | Whose, and its license | Size | SHA-256 |
|---|---|---|---|---|
| `NGC.csv` | OpenNGC, `database_files/NGC.csv` | Mattia Verga, CC BY-SA 4.0 | 3,942,946 | `54abea0b57b0a103831bfc7a8e3a99a23acfbf4bb581fcf3d8af539cbb826c84` |
| `addendum.csv` | OpenNGC, `database_files/addendum.csv` | the same | 17,496 | `c93f983dda6780b76b7b2e9271a856a892627710148a982ee98101a54c642fdd` |

Fetched on 2026-12-08.

**OpenNGC** by Mattia Verga, <https://github.com/mattiaverga/OpenNGC>, at commit
`be3cd6c5498806a2fbb2f7e0452ef802dbb02be0` (2026-10-18, "Revise data from Simbad", the newest):
`https://raw.githubusercontent.com/mattiaverga/OpenNGC/be3cd6c5498806a2fbb2f7e0452ef802dbb02be0/database_files/<file>`.
Its readme describes it as "A license friendly NGC/IC objects database" and says that, because of other catalogues'
license limitations, "OpenNGC is released under CC-BY-SA-4.0 license"; the repository's `.reuse/dep5` and `LICENSES/`
put the data under CC-BY-SA-4.0 and its scripts under MIT. Each row codes the source of each of its fields (the
`Sources` column).

**The license.** CC BY-SA 4.0 (<https://creativecommons.org/licenses/by-sa/4.0/>) asks for credit, a link to the
license, a note of what was changed, and that an adaptation be shared under the same license or a compatible one.
Creative Commons lists the GNU GPL version 3 as compatible with BY-SA 4.0
(<https://creativecommons.org/share-your-work/licensing-considerations/compatible-licenses/>), so the table, an
adaptation compiled into a GPL-3 program, is shared under the GPL with the rest of SlopCap. The credit and the note
of changes are here, in the table's header, and in every package as `licenses/openngc.txt`.

## What is done to it

- **Which objects:** those with a Messier number (column `M`), a Caldwell number (`C nnn` among the `Identifiers`, or
  an addendum entry named `Cnnn`: the Cave Nebula, the Double Cluster, the Hyades) or a common name, of a type that is
  a galaxy, a group of them, a cluster, a nebula of any kind or a remnant, and with a size: 287 (107 Messier, 108
  Caldwell). Left out: M 40 (a double star), M 102 (a duplicate entry of M 101: which object Messier meant is argued
  over), M 73 (an asterism with no size) and C 99 (the Coalsack, with no size).
- **From each:** the designation as people write it (`NGC0224` as `NGC 224`, `B033` as `B 33`, `Mel022` as `Mel 22`,
  `Cl399` as `Cr 399` for Collinder), the first common name (a leading "the" dropped), the type (`Type`, as
  `analysis::DeepSkyKind`), the place (`RA`, `Dec`: J2000, as hours and degrees), the axes (`MajAx`, `MinAx`:
  arcminutes; a missing minor axis is the major one), the position angle (`PosAng`; none for a round outline), the
  magnitude (`V-Mag`, else `B-Mag`) and the constellation (`Const`; OpenNGC's `Se1` and `Se2` for Serpens' halves
  both as `Ser`).

Nothing else is taken: no other identifiers, no surface brightness, Hubble types, distances or notes.

## Why OpenNGC

It states a license that fits a GPL program, has sizes (and for most elongated objects angles) to frame by, and
carries the Messier and Caldwell numbers itself. What it costs: objects outside the NGC and IC, such as most of the
Sharpless nebulae (Sh2-101, the Tulip, isn't here; Sh2-155 is, as the Cave Nebula, C 9), are not in it.
