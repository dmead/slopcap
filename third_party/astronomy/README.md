# Astronomy Engine (C)

Positions of the Sun, the Moon and the planets, rise and set times, rotation axes: what `src/analysis/ephemeris.cpp`
is built on. By Don Cross, MIT license (`LICENSE`). <https://github.com/cosinekitty/astronomy>

The files are upstream's, byte for byte (`.gitattributes` keeps git from touching their line endings):

| | |
|---|---|
| Release | `v2.1.19` (2023-12-14), the latest |
| Commit | `61dc07020aaa6885d2c7f688a4d82beaf6edb9ef` |

| File | From | SHA-256 |
|---|---|---|
| `astronomy.c` | `source/c/astronomy.c` | `388920479d819713963ffd0f8ab0677944f66c6c94239ceddddd3b0d5d064432` |
| `astronomy.h` | `source/c/astronomy.h` | `83a31011957c2b87e22f0828820f370f1a495aa4d51357bb57d714cde839dc00` |
| `LICENSE` | `LICENSE` | `690dd98cb13ba4db77c6327deea852a816892bb9debbad5943405c66972f8023` |

`CMakeLists.txt` builds `astronomy.c` as the static library `slopcap_astronomy`: as C99, without SlopCap's warning
flags, and with `ASTRONOMY_ENGINE_NO_CURRENT_TIME` (its clock function is the only part that needs a system header;
SlopCap passes times in). Only `ephemeris.cpp` includes `astronomy.h`.

**To update:** take the three files from a newer release tag, put the tag, commit and hashes (`sha256sum`) here, copy
`LICENSE` to `tools/package/licenses/astronomy-engine.txt` (it goes into every package), and run the tests:
`tests/test_ephemeris.cpp` compares the results with JPL Horizons.
