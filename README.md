# SlopCap

**Records video of the planets, the Moon and the Sun** from ZWO, QHY, Player One, ToupTek and MallinCam cameras, on
Windows, Linux and macOS. It also helps with what decides how sharp the result is: collimation, focus per colour,
atmospheric dispersion. Recordings are SER files, ready for AutoStakkert!, PIPP and WinJUPOS.

![The Capture tab replaying a recording of Saturn: camera controls on the left, the live view with the target box, the histogram under it, focuser and mount on the right; Record is pressed and the frame count runs](docs/images/capture.gif)

<sub>A real recording of Saturn replayed as the camera (`--camera sim-loop:FILE.ser`), with a simulated focuser, mount
and filter wheel.</sub>

## Capture

- **Every frame reaches the disk.** Camera and disk don't wait on each other. Drops are counted, camera and disk
  apart. A ZWO camera has been recorded at 168 fps with none.
- **Live view** on the graphics card: debayer, stretch, histogram, clipping, sharpness and dispersion. Right-click
  the planet to centre the ROI on it.
- **Gain landmarks** from the camera itself: Unity, Low noise, Max DR, HCG.
- **WinJUPOS file names** (`2026-10-17-0315_4-L-Saturn.ser`) and a `.txt` of the settings beside each recording.
- **Target: Auto** tells the Moon, Mars, Jupiter, Saturn, Uranus and Neptune apart from the image and the clock.
- **A session log** of every setting, recording, drop and focuser move.

## Live stack

The Live stack tab centres each frame on the planet, undoes the seeing's shifts, averages the last 5, 10 or 20 seconds
and sharpens. With one camera, that is all it does.

![The Live stack tab's picture over 18 seconds: blurred at first, then sharp as the stack fills and the second camera is lined up](docs/images/binocular-stack.gif)

<sub>Simulated data: a synthetic Jupiter through simulated seeing, as two recordings replayed as cameras.</sub>

## Two cameras, one picture

On a binocular telescope, a colour camera on one side and a mono camera behind a red or near-infrared filter on the
other. Each gets its own stack. SlopCap lines the two up and takes colour and tones from the colour camera, fine
detail from the mono one, when the mono stack is the sharper. **Compare** shows each camera's newest frame beside
the result.

![The Compare view: one frame from the colour camera and one from the mono camera, joined by lines to the fused picture](docs/images/binocular-compare.gif)

<sub>Simulated data, as above: the colour camera in 2.5″ seeing, the near-infrared one in 1.0″.</sub>

## ADC

With an atmospheric dispersion corrector, the ADC tab measures how far red sits from blue, live, and says what to do:
spread the levers, close them, or turn the ADC. With the site and a target set, it shows what the air causes now.

![The ADC tab on a simulated Jupiter: red and blue about 1.8 px apart, an arrow over the planet, the reading plotted](docs/images/adc.gif)

<sub>Simulated data.</sub>

## Focus, colour by colour

Red, green and blue rarely focus at the same place. With an electronic focuser, a sweep scores every frame per
colour, fits a curve to each, shows the critical focus zone, and goes to the position you choose: Green,
Luminance-weighted, Balanced, Red or Blue. A sweep that starts off to one side carries on until the curve comes
down. Scores are saved as CSV.

![The Focus tab after a sweep: a curve per colour, the critical focus zone, and the five ways to choose](docs/images/focus-sweep.png)

<sub>A still from an earlier build, before the device rail: INDI's focuser simulator and a test camera whose colours
focus apart.</sub>

## Collimate

On a defocused star, the Collimate tab measures how far the secondary's shadow sits from the ring's centre and draws
the arrow to turn toward.

## Devices

One rail entry per kind of device. Each page has the connection and every setting; changes count at once.

![The rail's pages in turn: Cameras with two cameras and their facts, Filter wheel with named slots, Focuser with its temperature graph, Options](docs/images/device-pages.gif)

| | Supported | How |
|---|---|---|
| **Cameras** | ZWO, QHY, Player One, ToupTek, MallinCam; a `.ser` file replayed | the makers' SDKs, included |
| | a Nikon DSLR on USB: its live view as video, test pictures for focusing ([not yet run on a real one](docs/user-guide.md#a-nikon-dslr)) | Windows' own camera driver, or libusb |
| **Focusers** | ZWO EAF | ZWO's SDK, included |
| | myFocuserPro2 (Gemini EAF); MoonLite-compatible; QHY Q-Focuser | a serial port |
| | any focuser on an INDI server | INDI |
| **Filter wheel** | ZWO EFW | ZWO's SDK, included |
| **Mounts** | Meade LX200 Classic, Autostar, Audiostar, LX200GPS | serial or USB |
| | OnStep, OnStepX | USB, Bluetooth, Wi-Fi |
| | Celestron, through the hand controller | serial |
| | Sky-Watcher: SynScan hand controller, the mount's own motors, the SynScan app | serial, USB, EQDIR, Wi-Fi |
| | any mount on an INDI server | INDI |

- The mount panel nudges with guide pulses, parks, unparks and switches tracking. The drivers are written from the
  makers' published protocols and tested against simulations; only OnStep has been tried on a real mount.
- What each system needs: [Installing SlopCap](docs/install.md). Specs and settings: [the focuser](docs/user-guide.md#4-focus-focus-tab),
  [the mount](docs/user-guide.md#9-the-mount-optional).

## Remote viewing

One SlopCap shares its camera, others watch it over the local network. No server, no account.

- The viewer gets raw frames, lossless while the link carries about 5 fps, JPEG below that.
- Viewers change settings and press Record; recordings stay at the telescope.
- Full view (F11) for a projector.

[Remote viewing](docs/remote-viewing.md) has the rest.

## Get it

Zips on the [Releases](../../releases) page. No installer.

| | |
|---|---|
| **Windows** | `slopcap-windows-x64.zip`: one file, `slopcap.exe`. Windows 10 or 11, AVX2. |
| **Linux** | `slopcap-linux-x64.zip`: unzip and run. Ubuntu 26.04 or newer, AVX2. |
| **macOS** | `slopcap-macos-arm64.zip`: `SlopCap.app`. Apple silicon, macOS 27 or newer. |

[Installing SlopCap](docs/install.md) covers first launch, camera drivers, the focuser and the mount.

## Documentation

| | |
|---|---|
| [Installing SlopCap](docs/install.md) | getting it running on each system |
| [A night at the telescope](docs/user-guide.md) | the user guide: every tab and page, the command line |
| [Remote viewing](docs/remote-viewing.md) | sharing, watching, picture quality, firewalls |
| [Files, settings and logs](docs/files-and-logs.md) | where recordings, settings and logs are |
| [Troubleshooting](docs/troubleshooting.md) | when something doesn't work |

## Build

```bash
cmake --preset linux-release && cmake --build --preset linux-release
```

Dependencies, the other systems, tests and packaging: [docs/developing.md](docs/developing.md). The design and what's
still to come: [PLAN.md](PLAN.md).

## License

SlopCap is free software under the [GNU General Public License, version 3](LICENSE). Copyright (C) 2026 Daniel Mead.
The camera SDKs, Qt, Astronomy Engine, OpenNGC's deep-sky objects and the IBM Plex fonts that come with it are other
people's work under their own licenses; each download has them in `licenses/` ([what's there](tools/package/licenses/README.md)).
The Sky page's stars are not in SlopCap: they are an optional download from their publishers (Options → Catalogues),
under the publishers' terms ([which](third_party/stars/README.md)).
