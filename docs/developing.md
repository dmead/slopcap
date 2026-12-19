# Building and testing

SlopCap is C++20 with Qt 6 (Widgets, OpenGL, Network), built with CMake presets and Ninja, tested with Catch2. The
camera backends use the ZWO, QHY, Player One, ToupTek and MallinCam SDKs when the build finds them; without them
SlopCap still builds and can replay recordings and do remote viewing.

## The quickest way: Docker

`docker/build.sh` builds and tests inside a pinned image (`docker/Dockerfile`: Ubuntu 26.04, GCC 15, Qt 6, Catch2, the
camera SDKs and INDI from the INDI PPA, MinGW-w64, Xvfb + Mesa so the OpenGL tests run without a screen). It works
the same on any machine with Docker; on Windows run it from Git Bash with `MSYS_NO_PATHCONV=1`.

```bash
docker/build.sh                          # linux-debug: build + tests
docker/build.sh linux-asan linux-tsan    # sanitizer builds + tests
docker/build.sh windows-static           # Windows: one self-contained build/windows-static/slopcap.exe
docker/build.sh windows-tests            # the same plus every test program, to run on Windows (below)
docker/build.sh --shell                  # a shell in the build environment
```

Output goes to `build/<preset>/` in your checkout. The image is tagged with a hash of its Dockerfile and only rebuilt
when the Dockerfile changes; with a registry in `docker/registry`, machines pull it instead of building it.

**The Windows exe** is built with MinGW and a statically built Qt (`docker/Dockerfile.mingw`; building that Qt takes
a while, once). To build the camera drivers in, point `SLOPCAP_WIN_SDK_DLL_DIR` at a folder holding the Windows
`ASICamera2.dll`, `qhyccd.dll`, `PlayerOneCamera.dll`, `toupcam.dll` and `mallincam.dll` (copied from SharpCap's folder,
for example, where the last two are `ToupCam.dll` and `MallinCam.dll`; they aren't in this repository). Each one found
is built in; the build checks every SDK function SlopCap calls against the DLL's exports:

```bash
SLOPCAP_WIN_SDK_DLL_DIR=tools/camprobe/build-win/sdk docker/build.sh windows-static
```

## Natively

**Linux (Ubuntu 26.04):**

```bash
sudo apt install build-essential cmake ninja-build catch2 qt6-base-dev fonts-ibm-plex
sudo add-apt-repository ppa:mutlaqja/ppa && sudo apt install indi-3rdparty-libs indi-bin   # SDKs, INDI tests
cmake --preset linux-debug && cmake --build --preset linux-debug && ctest --preset linux-debug
cmake --preset linux-release && cmake --build --preset linux-release                        # -O3 -march=x86-64-v3
```

**macOS (Apple silicon or Intel):** Xcode's command-line tools, then:

```bash
brew install qtbase cmake ninja catch2 libusb
tools/macos-sdks.sh        # once: the camera SDKs from INDI's indi-3rdparty, hash-checked, into build/mac-sdk
tools/macos-indi.sh        # once: INDI built into ~/indi (Homebrew has none), for the focuser, mount and INDI tests
cmake --preset macos-debug && cmake --build --preset macos-debug && PATH=~/indi/bin:$PATH ctest --preset macos-debug
tools/macos-app.sh --dmg   # build/macos-release/SlopCap.app (Qt, SDKs, libusb inside; signed ad hoc) + SlopCap.dmg
```

**Windows (MSVC):** the `windows-msvc` preset exists (Visual Studio Build Tools, Catch2 from vcpkg) but isn't
maintained; the MinGW static build above is the one that's used.

| Preset | |
|---|---|
| `linux-debug`, `linux-release` | GCC or Clang |
| `linux-asan`, `linux-tsan` | AddressSanitizer + UBSan; ThreadSanitizer |
| `linux-coverage` | gcov, for `tools/coverage.sh` |
| `macos-debug`, `macos-release`, `macos-asan` | Apple clang, Homebrew Qt |
| `windows-static` | the self-contained Windows exe (MinGW cross-build in Docker) |
| `windows-tests` | the same exe plus every test program, run on Windows by `tools/windows-tests.sh` |
| `windows-cross` | Windows command-line tools (MinGW cross-build) |
| `windows-msvc` | native MSVC |

## Tests

`ctest --preset <preset>` runs the tests below. The long programs (**indi-devices**, **mounts**, **app**) are registered
as shards, one test case each (`app-1`, `app-2`, ...; `ctest -R '^app-'` runs one program's), so that
`ctest --parallel N` runs them side by side: `docker/build.sh` does, on half the cores, and a run takes about as long
as its longest test case (under a minute) instead of five. Each `app` shard gets an X display of its own where there
is an Xvfb (`tests/own-display.sh`); on a desktop they share the screen and take turns. `SLOPCAP_TEST_JOBS=1` with
`docker/build.sh` runs everything in turn.

They are:

- **slopcap-tests:** the core: SER reading and writing (including damaged files), the capture pipeline and its drop
  counting, the simulated camera, the CPU preview, focus scoring and sweeps, collimation, target identification, and
  the ephemeris against JPL Horizons ([below](#the-ephemeris)), the star catalogue's tables on a sky of the tests' own
  ([below](#the-star-catalogue)), the deep-sky list, the live stack and fusion, drift alignment, mosaics, and the Sony
  and Nikon cameras against fakes.
- **gl-render:** the GPU preview against the CPU reference. Needs a screen (or Xvfb); skipped where there's none,
  such as over SSH on a Mac.
- **indi-devices:** the INDI client, focuser and mount against INDI's simulators on a private `indiserver`. Skipped
  when INDI isn't installed. The same program has the link to PHD2 (`[phd2]`) against a fake PHD2 on a port of its
  own (`tests/fakes/fake_phd2.*`, built from PHD2's EventMonitoring page), which needs no INDI.
- **mounts:** the built-in mount drivers against fakes that speak each protocol, over memory, TCP and UDP, a serial
  port (a pseudo-terminal; on Windows a fake COM port behind the Win32 calls, as there is no other to test with), and
  the Mount they sit behind.
- **remote:** remote viewing: protocol, lossless and JPEG frame coding, discovery, rate control, a server and a
  client on loopback.
- **app:** the application, driven the way a user drives it (`tests/test_app_*.cpp`, needs a screen or Xvfb): the
  window's rail and panes, its dialogs and menus (answered by `tests/app_harness.cpp`), a replayed recording as the camera, recording and
  its file names, saved settings, full view, focus sweeps and the mount against INDI's simulators, collimation, two
  windows in one process sharing and watching a camera, and the `slopcap` program itself with its command-line
  options. The same executable tests the camera backends against fakes of their SDKs (`tests/fakes/`: the fakes' C
  functions take the real libraries' place there), so every SDK call and error path runs without a camera. ToupTek's
  fake is written once (`fake_toup.inc`) and compiled under MallinCam's names too, as the backend is.

**The Framing page against the real pictures:** its tests use pictures made in the test (a Moon map whose colours
encode longitude and latitude, a Sun with a spot in a known place), so they say nothing about which way the real
sources face. A hidden test draws the page from the real ones for a person to look at: fetch NASA's
`lroc_color_2k.jpg` (`FramingPage::kMoonMap`) as `moon.jpg`, SDO's latest HMI picture (`kSunNow`) as `sun.jpg`, and a
1000 x 1000 DSS2 colour cut-out from hips2fits, 1.5 degrees about Alcyone, as `sky.jpg`, into a folder; then
`SLOPCAP_FRAMING_LIVE=DIR slopcap-app-tests "[.live]"` writes `moon-drawn.png`, `sun-drawn.png` and `sky-drawn.png`
there. In December 2026 they showed the map with east to the right (Mare Crisium right of centre), SDO's pictures with
solar north up, and the cut-out with north up and east to the left, as the page assumes; the star catalogue's names
fell on the Pleiades' stars. NASA's server would not complete a TLS handshake with Windows 10's own TLS (the Windows
build's Qt uses it); Windows 11 can.

**How long the rail's switches take:** `slopcap-app-tests "[.timing]"` clicks each entry and tab twice, with a
camera running and a mount, and prints the time spent in the click and to the window painted after it. It doesn't
pass or fail. In December 2026 (debug build) each switch took 1 to 60 ms except the Framing page's first time, whose
Moon is drawn just after the page shows; the rail itself is painted with the new choice before any page is built,
which `rail: the one menu…` checks.

**Screenshots for the docs:** the README's Focus tab picture comes from a hidden test that sweeps INDI's focuser
simulator with a test camera whose colours focus apart: `SLOPCAP_DOCS_DIR=DIR slopcap-app-tests "[docs]"` (under
Xvfb in the build image) writes `DIR/focus.png` (the README's `docs/images/focus-sweep.png`), and
`DIR/capture-sweep.png`, the Capture tab halfway through with the curves over the preview; and `DIR/sky.png`
(`docs/images/sky-page.png`) and `DIR/sky-zoomed.png`, the Sky page over Greenwich before a dawn of October 2026.
Since 0.2.0 the tests draw that sky with their own stars (`tests/star_fixture.*`, mostly made up), as the real
catalogue is a download; `docs/images/sky-page.png` was made before that. The ADC picture is a real 2022 Jupiter
recording replayed as the camera (`--camera sim:FILE.ser`); the recording isn't in the repository. The user guide's
Capture picture, the README's GIFs and its Tonight picture (December 2026) are replays too, run in the build image under
Xvfb (1600x900 windows, a fresh `--settings` folder with Greenwich as the site): a real recording of the Moon (its
2x2 colour cells averaged to mono), the simulated Jupiter pair, and frames of M27 and M33 with copies of the
plate-solving stars, through `--camera`/`--camera2 sim-loop:FILE.ser` with `--wheel sim:7 --mount sim --focuser sim`.
Their frames were taken with `slopcap ctl snapshot FILE`, pages opened by a second launch's `--pane` (handed to the
running SlopCap), and the one button no option reaches (Live stack's Compare) pressed by an X11 click sent with
`QT_XCB_NO_XI2=1`; put together unedited apart from cropping and scaling. None of those recordings is in the
repository.

**Coverage:** `tools/coverage.sh [MIN]` builds the `linux-coverage` preset (gcov) in the Docker image, runs every
test and prints line coverage of `src/` per file and folder (`build/linux-coverage/coverage.txt`; it exits 1 below
`MIN` percent). CI requires 90 %.

**On Windows** the same test programs run natively: `docker/build.sh windows-tests` builds them with the release's
settings (with `SLOPCAP_WIN_SDK_DLL_DIR`, as for a release, so the camera backends are built and tested against their
fakes), and `tools/windows-tests.sh` runs them from Git Bash on a Windows desktop (the GL and application tests open
windows for a few minutes). There is no `indiserver` for Windows, so the INDI tests run INDI's simulators in WSL:
set `SLOPCAP_INDI_WSL` to a WSL distro with `indi-bin` installed. A program that skips everything counts as failed
there, since that is how a missing screen, OpenGL or INDI shows.

`SLOPCAP_TEST_SER=/path/to/recording.ser ctest …` also replays a real recording. `tools/remote-test.sh FILE.ser` tests
remote viewing end to end with three SlopCaps in containers (an observatory, a desktop, a projector in full view).

## Continuous integration

**Locally:** `tools/ci-local.sh [REF]` (on Windows: `MSYS_NO_PATHCONV=1 tools/ci-local.sh` from Git Bash) runs the
Linux and Windows jobs below on this machine, in Docker, for a commit (default `HEAD`; uncommitted changes aren't
tested). It checks the commit out into its own worktree, `build/ci/src`, and keeps that worktree's build folders, so
only the first run builds everything. Each job is logged under `build/ci/runs/<time>-<commit>/` with a `summary.txt`;
the script exits 1 if any job failed. The windows-tests job builds the Windows test programs and, on Windows, runs them
with `tools/windows-tests.sh` (it needs `SLOPCAP_WIN_SDK_DLL_DIR` and `SLOPCAP_INDI_WSL`; elsewhere it builds them and
fails as not run). `--jobs "linux-debug coverage"` runs a subset; `--windows-smoke` also starts the
Windows exe on this desktop as the windows-smoke job does (a window opens for about ten seconds). `--upload DEST`
copies the zips and the summary to an [rclone](https://rclone.org) destination (for example `drive:slopcap-builds`)
after a run in which every job passed; settings for one machine, such as a default destination, go in
`build/ci/settings.sh`, which git ignores (see the script's header). The Linux zip's start in a bare Ubuntu container
needs an `ubuntu:26.04` image (`docker pull ubuntu:26.04`); without one it is skipped. The macos job needs a Mac:
follow [Natively](#natively) there and run `ctest --preset macos-debug`.

**On GitHub:** `.github/workflows/ci.yml` runs the same jobs, plus macOS, only when started by hand (*Actions → ci →
Run workflow*), because each run costs a private repository's minutes:

| Job | What it does |
|---|---|
| **linux** (4 jobs) | `docker/build.sh` with `linux-debug`, `linux-asan`, `linux-tsan` (build + tests) and `linux-release`, in the same image as above; the release build is packed into `slopcap-linux-x64.zip` and started in a bare Ubuntu container. |
| **coverage** | `tools/coverage.sh 90`: every test on a gcov build; fails below 90 % of `src/`; the report is on the run's summary page. |
| **windows-exe** | builds `slopcap.exe` in the MinGW image (no camera drivers: they aren't in the repository) and keeps it, and `slopcap-windows-x64.zip`, as artifacts. |
| **windows-tests** | builds every test program for Windows next to that exe and runs them on a real Windows runner (`tools/windows-tests.sh`); without the camera DLLs the backends' tests aren't built there, and the runner has no GPU or WSL for the GL and INDI ones, which the local run does. |
| **windows-smoke** | starts that exe on a real Windows runner, replays a small generated recording, records it, and checks the session log (including the CPU it used) and the file. |
| **macos** | Apple silicon: Homebrew Qt, the SDKs (`tools/macos-sdks.sh`) and INDI (`tools/macos-indi.sh`, cached), `macos-debug` with every test, then `SlopCap.app`, `SlopCap.dmg` and `slopcap-macos-arm64.zip` as artifacts, and a run of the packed app. |

The Docker images are cached in GitHub's Actions cache, so the slow parts (Qt for Windows, about an hour) happen
once. The zips, the `.dmg` and the Windows exe can be downloaded from each run's page under *Artifacts*.

## Packages

`tools/package.sh linux|windows|macos` makes `build/package/slopcap-<system>-<arch>.zip`: the program, a README for
that system (`tools/package/README-*.md`), `LICENSE`, the third-party licenses in `licenses/` and the observer pages of
`docs/`. The Linux zip carries the Qt libraries and plugins and the camera SDKs with a launcher, so it runs without Qt
installed (it needs glibc 2.43, Ubuntu 26.04 or newer); build `linux-release` first. The Windows zip takes
`build/windows-static/slopcap.exe` (with the camera drivers inside when it was built with `SLOPCAP_WIN_SDK_DLL_DIR`),
the Mac zip `SlopCap.app` from `tools/macos-app.sh`.

`licenses/` starts from `tools/package/licenses/` (its README says what each part is; the camera SDKs' texts are
INDI's). Linux adds the Debian copyright file of every package the bundled files come from, found with `dpkg -S`.
Windows adds what `docker/build.sh windows-static` leaves in `build/windows-static/licenses`: Qt's license texts and
SBOM, the MinGW runtime's licenses and the IBM Plex fonts' (the image keeps them in `/opt/licenses`). The Mac zip adds
Homebrew Qt's SBOM, the license files of the Homebrew package behind every other library in `Frameworks/`, and Qt's
license texts and the fonts' license, which Homebrew doesn't have: `SLOPCAP_MAC_LICENSES` names a folder laid out like
`build/windows-static/licenses` (copy that one to the Mac), and the zip isn't made without it.

**Releases** are zips only, never a bare exe. Raise the version in `CMakeLists.txt` (the Mac app shows it), tag the
commit, run `tools/ci-local.sh --windows-smoke TAG` with `SLOPCAP_WIN_SDK_DLL_DIR` set (so the exe has the camera
drivers), push the commit and the tag, then
`tools/release.sh TAG NOTES.md`: it publishes that run's zips, unchanged, on GitHub, and only when every job passed
and each zip holds the README, `LICENSE` and `licenses/`. A Mac zip goes up with them when it was made on a Mac from
the same commit after `macos-debug`'s tests passed there, and added to the run: the zip in the run's folder, and in its
`summary.txt` a `  macos  pass` line and the zip's `  package:` line (path and SHA-256).

GitHub lists a release's files below its notes, so `NOTES.md` starts with a `## Downloads` table naming each zip in
backticks in its first column; `release.sh` turns those names into download links with sizes and adds the SHA-256s
under the table. `tools/release.sh --update TAG NOTES.md` replaces a published release's notes the same way, and
uploads any of the run's zips the release doesn't have yet (a Mac zip added a day later); `--dry-run` prints the notes
and changes nothing.

GitHub counts macOS minutes ten times and Windows minutes twice against a private repository's monthly allowance,
which is why `ci.yml` only runs when started by hand and `tools/ci-local.sh` is the everyday check.

## Command-line tools

Built next to `slopcap` (`build/<preset>/`):

| Tool | Does |
|---|---|
| `slopcap-bench --camera SPEC …` / `--sim FILE.ser` / `--list` | records through the full capture pipeline and reports frames per second, drops, the frame ring's peak and MB/s |
| `slopcap-serinfo [--csv] FILE.ser…` | a SER file's header, frames on disk against the header, timestamps, the real frame rate, the frames lost on the way and the longest gap; reads any program's SER files the same way (`--csv`: one line per file) |
| `slopcap-camprobe [--json]` | what every connected ZWO and QHY camera reports (its controls, readout modes, gain landmarks); the fixtures from real cameras are in `tools/camprobe/fixtures` |
| `slopcap-sonyprobe [--no-shot] [--shots N] [--no-set] [--live N] [--device N\|TEXT] [--out DIR] [--keep-serial] [--list] [--all-usb]` | what a Sony camera in PC Remote mode does over USB: DeviceInfo, Sony's handshake and every property (decoded and raw), live view (`GetObject 0xFFFFC002`), setting the shutter speed and ISO one notch and back (directly or in steps), and pictures, timed from the shutter to the computer; a report in `.txt` and `.json` plus the pictures, in the current folder, also when it finds no camera. On Windows the report has what Device Manager made of each Sony USB device (driver, class, USB class, problem code), whether Portable Devices works and the edition, with advice (`tools/sonyprobe/diagnose.*`; `--all-usb`: every USB device). The serial number is left out unless `--keep-serial`. Reports from real cameras go in `tools/sonyprobe/fixtures` |
| `slopcap-nikonprobe [--no-live] [--live-seconds N] [--no-zoom] [--no-set] [--no-shot] [--device N\|TEXT] [--out DIR] [--keep-serial] [--list] [--all-usb]` | what a Nikon DSLR does over USB: DeviceInfo (operations, events and properties by name, and raw), the vendor's property list, every property's value and what it can be (decoded and raw), DeviceReady and the polled events, the shutter speed and ISO one notch along and back, live view (whether it starts and what that needed, the header's size, the frame's size, frames a second counted by content, each zoom level with a picture, ending by itself when watched for long with `--live-seconds`), and one picture into the camera's memory, timed; a report in `.txt` and `.json` plus the pictures, also when it finds no camera (Windows: what Device Manager made of each Nikon USB device, with advice, through the Sony probe's `diagnose.*`). The serial number is left out unless `--keep-serial`, and every text the camera holds but its image size (the owner's name, a comment) always. It can't change the card: it works through `nikon::Session`, which has no operation that could |
| `slopcap-diag [--png OUT/] FILE.ser…` | optical diagnostics from planetary recordings: stacks the best frames and reports dispersion, limb sharpness per colour and side, halo and jitter |
| `slopcap-focusbench FILE.ser [frames] [metric]` | times the focus scorer on a recording |
| `slopcap-binofuse --colour OSC.ser [--detail MONO.ser] --out PREFIX …` | the live stack and the two-camera fusion on recordings, as fast as they can be read, with each stage timed; writes the stacks and the fused picture as PNM |
| `slopcap-mountprobe SPEC [--settings] [--set KEY=VALUE] [--move] [--log]` | one of SlopCap's own mount drivers without the app: what the mount is, what the driver found on connecting and its state; `--settings` the mount's own settings (OnStep) with their keys, `--set` writes one as the Mount page does and reads them back, `--move` pulses, moves and a short goto each way (OnStep: then home), `--send CMD` a raw command, `--log` every command and reply |

`slopcap` itself takes the options in [the user guide](user-guide.md#starting-slopcap-from-a-command-line), and for
scripted screenshots and smoke tests also `--listen ADDRESS`, `--set NAME=VALUE[@SECONDS]`,
`--snapshot SECONDS:FILE`, `--screenshot FILE --quit-after SECONDS` and `--settings DIR` (an INI file instead of the
user's settings); `--pane NAME` with them takes a picture of one of the rail's panes. `slopcap --help` lists them all.

## Platform notes

**Docker.** The image is tagged with the Dockerfile's hash. With a registry in `docker/registry`, a machine pulls the
image instead of building it, and an environment that changed is pushed when it's first built (`docker/build.sh
--push` to retry). `.devcontainer/` opens the same environment in VS Code. The checkout is mounted at the same path as
on the host, so `build/<preset>/` and compile errors read the same from either side.

**Windows.** `windows-static` builds in its own image (`docker/Dockerfile.mingw`: Fedora's MinGW-w64 GCC and a
statically built Qt 6), for AVX2 (`-march=x86-64-v3`) like `linux-release`. MinGW's GCC only keeps the stack 16-byte
aligned on Windows, so a spilled 32-byte AVX register written with an aligned move can crash at random (GCC bug 54412);
`-Wa,-muse-unaligned-vector-move` has the assembler make those moves unaligned. With `SLOPCAP_WIN_SDK_DLL_DIR`, the
camera SDK DLLs found there are embedded in the exe; on first use they're written to
`%LOCALAPPDATA%\SlopCap\SlopCap\sdk\<hash>\` and loaded from there (a DLL placed next to the exe wins, to try a newer
SDK). Which DLLs go inside is `SLOPCAP_EMBED_SDK_DLLS`: the five camera SDKs and ZWO's `EFW_filter.dll` and
`EAF_focuser.dll`, whose license texts are in `tools/package/licenses/camera-sdks` (ZWO's one text covers its camera,
wheel and focuser libraries: it is the one INDI ships beside all three). A DLL goes on that list only with its
maker's license text in the package. The SDKs are delay-loaded, so without them SlopCap still starts and the Cameras page's list says which is missing.
Settings live in the registry (`HKCU\Software\SlopCap\SlopCap`). The preview draws with OpenGL 3.3; without it (Windows' own
OpenGL 1.1, Remote Desktop sessions) the software preview draws it with QPainter (`ViewRenderer` in
`src/preview/render_cpu.*`), and `--software-preview` or `SLOPCAP_SOFTWARE_PREVIEW=1` chooses that on a machine with a GPU. The focuser and
the mount have SlopCap's own drivers as well as INDI (no ASCOM).

**macOS.** `tools/macos-sdks.sh` takes the ZWO (1.41), QHY (26.7.21), Player One (3.10.1), ToupTek and MallinCam
(60.32226) SDKs from INDI's indi-3rdparty repository, the same source as the Linux packages, every file hash-checked;
the build copies them and Homebrew's libusb into SlopCap.app. ZWO's EFW and EAF libraries aren't fetched, so the Mac
build has no ZWO wheel or focuser. QHY cameras start without firmware on a Mac: SlopCap uploads it from the SDK in the
background at launch and the camera reappears on USB a few seconds later. Homebrew has no INDI, so
`tools/macos-indi.sh` builds indiserver and the drivers into `~/indi`. Recording uses `F_NOCACHE` where Linux uses
`O_DIRECT`; App Nap is off for SlopCap so capture and sharing keep full speed in the background.
`-DSLOPCAP_FONT_DIR=<folder>` embeds IBM Plex from wherever its TTFs are. The app is signed ad hoc, not notarized, and
runs on the macOS version Homebrew's Qt and libraries were built for and newer: Homebrew builds them for the macOS
they're installed on, so an app made on macOS 27 needs 27. Reaching older versions would take Qt built with a lower
deployment target.

**Sony cameras** need no vendor SDK. `src/camera/ptp.*` is PTP itself over a `ptp::Transport`; Windows' transport
(`ptp_wpd.*`) sends every operation, Sony's included, through Windows Portable Devices' MTP-extension commands, so the
camera stays on Windows' own driver (`ptp_wpd_win.cpp` is the COM side; mingw-w64 lacks those keys, so the file defines
the GUIDs it uses); a camera on WinUSB (Zadig's, or one Windows has no driver for) goes over PTP's USB bulk pipes
through WinUSB's API instead (`ptp_winusb_win.cpp`). Linux and macOS use PTP over USB bulk pipes (`ptp_usb.*`) on
libusb, loaded at run time (`ptp_libusb.cpp` declares the few libusb functions and structures it uses, so the build
needs no libusb headers); a Sony device's vendor-specific interface with a pair of bulk pipes counts as PTP too, as
gphoto2 finds cameras by their IDs rather than their class.
PTP over USB reads the camera's interrupt pipe (its events) all the time on a thread of its own, and after a stuck
transaction `Transport::recover()` cancels it (PTP's Cancel request), takes in whatever the camera still sends, asks its
status, sends PTP's Device Reset request and opens a new session, saying what each step got. These came from the a6000
reports: no answer at all to a live view request, which spoiled everything after it (and gphoto2's stalls on Windows
came just as an event arrived); then a picture's download that broke a few milliseconds in, the camera sending the
rest regardless, through the reset. On WinUSB every transfer is overlapped, with an event per pipe, waited for and
aborted by `ptp_winusb_win.cpp` itself (no pipe timeout policy, no blocking calls from two threads), bulk-in transfers
are 64 KB at most, the interrupt pipe keeps one read out from call to call, and errors carry Windows' number. `sony_ptp.*` is Sony's extension (the SDIO handshake, all properties in one
dataset, values set directly or a notch at a time, the shutter buttons, a picture fetched from handle 0xFFFFC001 once
ObjectInMemory says so; the a6000's values read 0 for a moment after the handshake, so `settle()` waits for them). The
a6000 flags its shutter speed and ISO fixed (getSet 0) even on M yet moves them a notch at a time, so `Prop::changeable()`
(enabled 1) decides what may be changed and `settable()` (getSet 1 too) only whether SetControlDeviceA is tried first;
while a notch's direction isn't known, one that goes nowhere (the end of the range: it sat at 1/4000) is tried the other
way. `Session::reconnect()` is the transport's recovery and the handshake again; with `setRecoverDownloads(true)` a
download that breaks is fetched again, then in pieces (`fetchInPieces()`, GetPartialObject), while the camera holds the
picture. `sony_camera.*` is the `ICamera` that turns pictures into frames, through the baseline JPEG decoder in
`jpeg_luma.*` (luminance only); it turns those recoveries on, gives any other stuck link a new session (three failures
in a row end the stream), and sets RAW or RAW+JPEG to Fine while it has the camera. The codes follow public
descriptions of the protocol (libgphoto2's among them, LGPL: none of its code is used). SlopCap itself hasn't run a real
Sony yet, and the probe has met one camera (an a6000, twice, on WinUSB, with 0.1.1 and 0.1.2; nothing since 0.1.3's
WinUSB rewrite): `slopcap-sonyprobe` is the first step, and
`tools/package.sh sonyprobe` packs it on its own (`build/package/tools/slopcap-sonyprobe-windows-x64.zip`, which
`tools/ci-local.sh`'s windows-exe job makes and lists as `tool:`, never as a release zip), and `tools/package.sh
sonyprobe-linux` builds it for Ubuntu 22.04 and newer (WSL's included) in `docker/Dockerfile.probe-linux` (glibc 2.35,
GCC 13 from Ubuntu's toolchain PPA, the C++ runtime linked in) and starts it there once
(`slopcap-sonyprobe-linux-x64.zip`, made by the linux-release job). Its releases are tagged `sonyprobe-v*` and published
by hand with `gh release create` as pre-releases (not Latest); the programs' version strings come from the `v*` tags
alone. The tests run all of it
against `tests/fakes/fake_sony.*`, a camera behind each seam: the transport, WPD's commands, USB's containers and
packets.

**Nikon DSLRs** (a D5100 first) go through the same PTP layers, found by `ptp_devices.*` (one maker's cameras among the
system's: WPD devices of its USB vendor id on Windows, WinUSB, libusb; `SonyCamera` and `NikonCamera` both use it, and
a test's fakes take its place). For Nikon only Still Image interfaces count, and `openUsbCamera()` is told the vendor
and to refuse anything else, so nothing of Nikon's that isn't a PTP camera is ever written to. `nikon_ptp.*` is Nikon's
extension: DeviceInfo checked first (vendor extension 0x0A, or a manufacturer of "Nikon" when the camera speaks MTP
and gives Microsoft's), the vendor's own property list merged in (GetVendorPropCodes), DeviceReady asked while the
camera works, events from the polled operation (GetEvent), properties one at a time through PTP's own
GetDevicePropDesc / Get / SetDevicePropValue (`ptp::PropDesc`), live view (StartLiveView, GetLiveViewImg, EndLiveView),
and a picture into the camera's memory (InitiateCaptureRecInMedia with its destination parameter, else the older
InitiateCaptureRecInSdram, else AfCaptureSDRAM) fetched from handle 0xFFFF0001. What a body can do is read from the
operations and properties it lists, never from its model name. The codes and the order of things follow public
sources (PTP's tables, libgphoto2's `ptp.h` and Nikon driver, digiCamControl's Nikon classes; none of their code is
used), and where those differ or leave a D5100's behaviour open, the code goes by what the camera answers:

- *The live view header* differs in size from body to body (128 and 384 bytes are reported): the JPEG is found by its
  start marker, and a marker in the header by chance is passed over (`nikon::locateJpeg`).
- *Starting live view:* libgphoto2 first sends pictures to the camera's memory (RecordingMedia) and enters PC control
  mode; digiCamControl does neither. `Session::startLiveView()` starts it plainly, sets RecordingMedia only when the
  camera says it has no card or refuses, tries control mode last, notes what it needed, and `restore()` puts both
  back.
- *Live view ending:* "not in live view" from GetLiveViewImg, or (a Nikon 1 is said to answer so for a frame that
  isn't ready) "invalid status" for seconds with LiveViewStatus off. `NikonCamera` starts it again, says so once in
  the log (`cameraLog()`, which the session log takes in), and gives a camera too warm to start a minute.
- *Zoom:* the sources list different values for LiveViewImageZoomRatio; the control counts through whatever the
  property's own description lists.
- *Shutter speed:* Nikon's property 0xD100 (numerator and denominator) where listed, else PTP's 0x500D (1/10000 s).
- *The picture's copy in the camera's memory:* most bodies let go of it with the download; one that still holds that
  very file is told to drop it (DelImageSDRAM), or it would refuse the next picture. A second file at the same
  handle (the JPEG after the NEF) is never dropped unfetched.
- *A body that stores on its card all the same* (an ObjectAdded event for a card object): `nikon::CardOnly`, the
  picture left where it is, and no further picture taken.

The card is never changed: `Session` sends only the operations in `kAllowed` (no DeleteObject, FormatStore,
SendObject, or the plain InitiateCapture that stores on the card) and sets only the properties in `kSettable`; the
tests' fake counts any such operation and every test checks the count is zero. Not known until a real camera says:
whether a D5100 lists InitiateCaptureRecInMedia, whether its live view follows the shutter speed and ISO in M (many
bodies of its class don't simulate exposure; exposure compensation is offered as a control for that reason), what
each zoom level shows, how fast frames come, and when live view ends by itself. `slopcap-nikonprobe` answers all of
these; `tools/package.sh nikonprobe` packs it (`build/package/tools/slopcap-nikonprobe-windows-x64.zip`, from
`build/windows-static/slopcap-nikonprobe.exe`) and `nikonprobe-linux` builds it for Ubuntu 22.04 and newer, as for the
Sony probe, whose report writing, transaction trace and Windows diagnosis it shares (`tools/sonyprobe/probe.*`,
`console.hpp`, `diagnose.*` with a `Maker`). The tests run all of it against `tests/fakes/fake_nikon.*`, behind the
same three seams (`tests/fakes/fake_ptp.*`).

**Remote viewing.** The protocol is described at the top of `src/net/protocol.hpp`. `tools/remote-test.sh FILE.ser`
runs it end to end in three containers on one Docker network: an observatory server, a desktop viewer and a projector
viewer in full view.

## The ephemeris

`src/analysis/ephemeris.*` says where the Sun, the Moon and the planets are and what they look like: for the automatic
target, the ADC tab's altitude, the Tonight, Sky and Framing pages, go-to by name, a body's own motion as the mount's
rate offsets, drift alignment, mosaics and a recording's sidecar. Its header is the reference: every quantity with
its unit and sign, and how accurate it is.

- **Positions** come from [Astronomy Engine](https://github.com/cosinekitty/astronomy) (MIT), whose C source is in
  `third_party/astronomy/` exactly as released: `astronomy.c`, `astronomy.h` and `LICENSE`, with a README naming the
  release tag, the commit and each file's SHA-256. CMake builds it as the static library `slopcap_astronomy`: as C99
  (the project's languages are C and C++ for this one file), without SlopCap's warning flags and without a preset's
  `CMAKE_CXX_FLAGS`, so the sanitizer and coverage builds leave it alone. Only `ephemeris.cpp` includes its header.
  Its license goes into every package as `licenses/astronomy-engine.txt`. To update it, follow the README there.
- **Time:** Julian dates in UTC. Astronomy Engine extrapolates TT − UT into the future (75 s by 2026); the clocks say
  69.184 s since 2017, and `ephemeris.cpp` gives it that instead, which is also what Horizons assumes. A new leap
  second would change the constant there.
- **On top of it, written here:** the apparent place from a site as well as from the Earth's centre; diameters from
  the IAU's radii; the phase; central meridians (Mars; Jupiter's Systems I, II and III; Saturn's I and III), the
  Moon's libration and colongitude and the north pole's position angle, from the IAU rotation models
  (`Astronomy_RotationAxis`); airmass; the rates of a body's own motion, also as the mount's rate offsets take them;
  a night's twilights and an altitude curve (rise, set and altitude searches are Astronomy Engine's, as is the
  refraction); and how long a recording may be before rotation smears it. Longitudes are west on the planets and
  east on the Moon.
- **`src/analysis/sidecar.*`** turns that into the key / value lines a recording's `.txt` gets about its target.
- **Tests:** `tests/test_ephemeris.cpp` holds all of it to values from JPL Horizons, hard-coded with the settings
  they were asked with: all nine bodies at three dates from the Earth's centre and from two sites, and the discs of
  Mars, Jupiter, Saturn and the Moon at eight more. What Horizons doesn't have comes from elsewhere: Jupiter's Systems
  I and II from a worked example in Meeus's *Astronomical Algorithms*, Saturn's System I from the A.L.P.O.'s yearly
  tables. `./slopcap-tests "[ephemeris]"` runs them alone.

## The star catalogue

`src/analysis/stars.*` has the stars the Sky page draws: all 8,876 to magnitude 6.5 with their places, magnitudes and
colours, the IAU's names for 339 of them, Bayer and Flamsteed designations, and the constellations' names and lines.
**They are not part of SlopCap**: the data is other people's, so each user downloads it, as N.I.N.A. does with its
optional databases (Options → Catalogues). Until then `stars()` is empty and the Sky page has the Sun, the Moon and
the planets.

- **The data:** the stars, designations and constellations from [d3-celestial](https://github.com/ofrohn/d3-celestial)
  (Olaf Frohn, BSD 3-Clause; its stars are from the XHIP compilation of Hipparcos), the names from the IAU Working
  Group on Star Names' catalogue (Creative Commons Attribution). `third_party/stars/README.md` has each file's
  address, hash and license, and what is taken from it.
- **`app/star_catalogue.*`** downloads the five files from their publishers, refuses one whose SHA-256 isn't the
  one recorded there, keeps them in the application's data folder (`catalogues/stars`; `$SLOPCAP_CATALOGUES`
  instead), and builds the tables from them (`buildStars()`, what `tools/stars/make_stars.py` did before 0.2.0) when
  they arrive and, on a thread of its own, at each start. `analysis::installStars()` puts a catalogue in use; what
  was had from the one before stays valid, and `starsGeneration()` tells a page to look again.
- **Places** are J2000 at epoch 2000 with no proper motions: the header says what that comes to (a minute of arc for
  Arcturus by now, a few seconds for most). `SkyFrame` in `ephemeris.hpp` takes all of them to the date and over a
  site's horizon with one matrix a star (precession, nutation, annual aberration, the Earth's turn).
- **Tests** bring their own sky (`tests/star_fixture.*`: fifteen known stars at SIMBAD's places and some 8,700
  made-up faint ones). `tests/test_stars.cpp` holds the tables' workings and `SkyFrame` to the ephemeris of single
  bodies; `tests/test_app_star_catalogue.cpp` the building from small made-up files, the download and the Options
  section, and, with `SLOPCAP_STAR_FILES` naming a folder that holds the five real files, the real catalogue: its
  counts, five stars to SIMBAD's places and magnitudes, eleven altitudes and azimuths to the U.S. Naval
  Observatory's celestial navigation data (0.5″ for stars that stand still; the others differ by their proper
  motion), and its lines. `tests/test_app_sky.cpp` (`./slopcap-app-tests "[sky]"`) drives the page.

## The deep-sky catalogue

`src/analysis/deepsky.*` has the 287 galaxies, nebulae and clusters of the Framing page's short list (the Messier and
Caldwell objects and the named ones), with their places, outlines (axes and angle), magnitudes and constellations, and
works out the list: what fits a frame (`frameFill`, `bestFrameAngle`) and is up in the dark (`deepSkyShortList`).

- **The data** is a selection from [OpenNGC](https://github.com/mattiaverga/OpenNGC) (Mattia Verga, CC BY-SA 4.0,
  which may go into a GPL-3 program). `third_party/deepsky/README.md` has the files' addresses, hashes and license and
  what is taken; the credit goes into every package as `licenses/openngc.txt`.
- **`tools/deepsky/make_deepsky.py --fetch DIR`** downloads the two files, checks their hashes and writes
  `src/analysis/deepsky_data.inc` again, byte for byte the same.
- **The list:** the dark is astronomical twilight's (nautical's where it never gets darker), from the moment asked about;
  an object is up at 30° or more, sampled every ten minutes; it fits at 20 % to 90 % of the frame, at the camera's angle
  or turned (long axis along the frame's long side, else across a corner); the best are the longest up, counted to
  five hours, weighed by how near they fill 60 % of the frame.
- **Tests:** `tests/test_deepsky.cpp` (`./slopcap-tests "[deepsky]"`): the table, names, fills and angles worked by
  hand, and the list's every entry checked again against the sky; `tests/test_app_framing.cpp` drives the list on the
  page.

## Where things are

| Path | What |
|---|---|
| `src/io/ser.*` | SER reader and writer: timestamp trailer, truncated-file recovery, real-world quirks |
| `src/io/ser_direct.*`, `direct_file.*` | the unbuffered, aligned SER writer (O_DIRECT / F_NOCACHE / unbuffered Windows I/O) that keeps a cut-off file readable |
| `src/camera/camera.hpp` | `ICamera`: the interface every camera backend implements |
| `src/camera/asi_camera.*`, `qhy_camera.*`, `playerone_camera.*` | the ZWO, QHY and Player One backends (built when their SDKs are found) |
| `src/camera/touptek_camera.hpp`, `touptek_family.inc` | ToupTek and MallinCam: one backend, a template over the brand, since MallinCam's SDK is ToupTek's under other names (`touptek_camera.cpp`, `mallincam_camera.cpp` bind each brand's symbols) |
| `src/camera/sim_camera.*` | `SimCamera`: replays a SER recording as a camera (real-time pacing, ROI, drop counting) |
| `src/camera/open_camera.*` | opens a camera from a spec: `asi[:N]`, `qhy[:N]`, `playerone[:N]`, `touptek[:N]`, `mallincam[:N]`, `sony[:N\|:NAME]`, `nikon[:N\|:NAME]`, `nikon-stills[:N\|:NAME]`, `sim:FILE.ser`, `sim-loop:FILE.ser` |
| `src/camera/ptp*`, `sony_ptp.*`, `sony_camera.*`, `jpeg_luma.*` | Sony cameras in PC Remote mode: PTP over WPD or WinUSB (Windows) or libusb, Sony's extension, test shots as frames, the JPEG's luminance (see Platform notes) |
| `src/camera/ptp_devices.*`, `nikon_ptp.*`, `nikon_camera.*` | Nikon DSLRs over the same PTP layers: one maker's cameras among the system's, Nikon's extension, and the two cameras one Nikon is: its live view as video (`nikon`), test pictures taken into its memory (`nikon-stills`) (see Platform notes) |
| `src/pipeline/frame_ring.*` | `FrameRing`: pre-allocated, page-aligned frame slots passed from capture to writer without locks |
| `src/pipeline/capture_session.*` | `CaptureSession`: the capture and writer threads; counts camera drops apart from ring drops; times and CPU over the capture, the writer's drain apart; the ring's size from free RAM (`recordingRingBytes`) |
| `src/preview/` | the live view: `LatestFrame` tap, the GPU debayer and stretch (`GlRenderer`), the CPU reference, histograms |
| `src/analysis/` | per-channel focus scoring (four metrics) and sweep fits, collimation, atmospheric dispersion, the ephemeris (`ephemeris.*`, `sidecar.*`: [above](#the-ephemeris)), the night's plan and its events (`plan.*`, `events.*`: Jupiter's moons and Red Spot, the Moon's terminator), target identification, the live stack and two-camera fusion, drift alignment, mosaics, framing |
| `third_party/astronomy/` | Astronomy Engine's C source, as released (its README names the release and the files' hashes) |
| `src/analysis/stars.*`, `src/app/star_catalogue.*`, `third_party/stars/` | the star catalogue ([above](#the-star-catalogue)): the tables, the download, and where the data comes from under which licenses |
| `src/analysis/deepsky.*`, `third_party/deepsky/`, `tools/deepsky/` | the deep-sky catalogue and the Framing page's short list ([above](#the-deep-sky-catalogue)) |
| `src/devices/` | a small INDI client (Qt Network), the backlash-aware focuser with its backends (INDI, ZWO's EAF SDK, serial focusers by their makers' protocols), the filter wheel, the mount façade over INDI or `src/mounts/`, and the link to PHD2 (`phd2.*`: its event stream and JSON-RPC server, for the rail's Guiding page, `src/app/guiding_pane.*`) |
| `src/mounts/` | SlopCap's own mount drivers (LX200, OnStep, NexStar / SynScan, Sky-Watcher, the SynScan app, a simulator), their transports and worker thread, specs (`open_mount.*`); see [the design](design/mounts.md) |
| `src/net/` | remote viewing: protocol, frame codec (lossless and JPEG), discovery, rate control, server and client |
| `src/app/` | the GUI: main window and the rail, the device pages, the tabs' panels, the Tonight, Sky, Framing and Session pages, full view, session log, and the control port with the automation behind `slopcap ctl` (`control_port.*`, `automation.*`) |
| `tools/` | the command-line tools above, packaging (`package.sh`), coverage, macOS and remote-test scripts; `tools/perf/` compares SlopCap with SharpCap and FireCapture (its README has the procedure) |
| `tests/` | Catch2 tests; `tests/fakes/` the camera SDK fakes, the mounts', a Sony camera's and a Nikon's (with a small JPEG encoder); `tests/app_harness.*` the application tests' helpers |

The design, its reasoning and the to-do list are in [PLAN.md](../PLAN.md).
