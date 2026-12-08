# Third-party licenses

SlopCap itself is under the GNU General Public License, version 3: `../LICENSE`. It comes with other people's
software, each under its own license:

| | |
|---|---|
| `camera-sdks/` | the makers' drivers. ZWO's cameras, filter wheel (EFW) and focuser (EAF) (`zwo-asi.txt`: one text for the three libraries), QHY (`qhyccd.txt`), Player One (`player-one.txt`), ToupTek and MallinCam (`touptek-mallincam-LGPL-2.1.txt`). The texts are the ones INDI ships with each SDK (indi-3rdparty). |
| `astronomy-engine.txt` | Astronomy Engine by Don Cross (MIT license), built into the program: where the Sun, the Moon and the planets are. <https://github.com/cosinekitty/astronomy> |
| `d3-celestial.txt` | d3-celestial by Olaf Frohn (BSD 3-Clause license): the Sky page's stars, their designations, and the constellations' names and lines are made from its data files and built into the program. <https://github.com/ofrohn/d3-celestial> The stars' names are the International Astronomical Union's: the IAU Catalog of Star Names of its Working Group on Star Names (Creative Commons Attribution), <https://www.iau.org/public/themes/naming_stars/>. |
| `openngc.txt` | OpenNGC by Mattia Verga (Creative Commons Attribution-ShareAlike 4.0): the Framing page's galaxies, nebulae and clusters are a selection from its database, built into the program. <https://github.com/mattiaverga/OpenNGC> |
| `qt/` (Windows, macOS) | Qt 6 (built into `slopcap.exe`; on macOS the frameworks and plugins in `SlopCap.app`), used under the GPL-3.0, with the libraries Qt includes (zlib, PCRE2, libpng, libjpeg, FreeType, HarfBuzz and others). `qtbase-*.spdx` lists each one with its license and copyright; the license texts are beside it. |
| `mingw-runtime/` (Windows) | the GCC C++ runtime, winpthreads and the MinGW-w64 runtime, built into `slopcap.exe`. |
| `homebrew/` (macOS) | the license files of each Homebrew package that a library in `SlopCap.app/Contents/Frameworks` comes from (ICU, GLib, OpenSSL, FreeType, HarfBuzz, libusb and others). |
| `ibm-plex-fonts.txt` (Windows, macOS) | the IBM Plex fonts inside the program (SIL Open Font License 1.1). |
| `debian/` (Linux) | the copyright file of each Ubuntu package that a bundled library, plugin or the IBM Plex fonts come from, and in `debian/common-licenses/` the license texts they refer to. |
