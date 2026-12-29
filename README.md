# SlopCap

SlopCap records video of the planets, the Moon and the Sun through a telescope. It runs on Windows, Linux and macOS,
and works with ZWO, QHY, Player One, ToupTek and MallinCam cameras.

It also helps you get a sharper result, with tools for collimation, focus, atmospheric dispersion and seeing.
Recordings are SER files, which open in AutoStakkert!, PIPP and WinJUPOS.

**[Download](../../releases)** · [Install](docs/install.md) · [User guide](docs/user-guide.md) · [All features](docs/features.md)

![The Capture tab showing the Moon, with a recording being started and stopped](docs/images/capture.gif)

<sub>A real recording of the Moon, played back in place of a camera. The focuser, mount and filter wheel are
simulated.</sub>

## Download

Get the zip for your system from the [Releases](../../releases) page. There is no installer.

| System | File | Needs |
|---|---|---|
| **Windows** | `slopcap-windows-x64.zip` | Windows 10 or 11, and a processor with AVX2 |
| **Linux** | `slopcap-linux-x64.zip` | Ubuntu 26.04 or newer, and a processor with AVX2 |
| **macOS** | `slopcap-macos-arm64.zip` | macOS 27 or newer, on Apple silicon |

[Installing SlopCap](docs/install.md) covers the first launch and connecting your equipment.

## Capture

- **Fast recording.** A slow disk doesn't hold up the camera. A ZWO camera has recorded at 168 fps with no dropped
  frames. If frames are dropped, SlopCap tells you whether the camera or the disk was the cause.
- **Live view** with debayering, stretch, a histogram and a sharpness reading. Right-click the planet to centre the
  capture area on it.
- **Automatic target names.** SlopCap can recognise the Moon, Mars, Jupiter, Saturn, Uranus and Neptune.
- **WinJUPOS file names**, with the settings saved in a `.txt` file beside each recording.
- **Record when steady** waits for good seeing, then starts recording.
- **Hold** keeps the planet in the frame.
- **Sequence** records through each filter in turn. **Mosaic** records the Moon or the Sun in tiles.
- **Scripting.** Control a running SlopCap from the command line with `slopcap ctl`.

<img src="docs/images/moon.jpg" width="640" alt="The nearly full Moon in colour, north up">

*The Moon on 22 December 2026, recorded with SlopCap through L, R, G and B filters, then stacked and sharpened in other
software.*

## Plan the night

- **Tonight** shows the best time to see the Moon and each planet from your site. It also lists events on Jupiter and
  the longest recording you can make before a planet's rotation blurs it.
- **Sky** is a star chart. Pick a planet or bright star and send the mount there. The stars are a separate 6 MB
  download, under **Options → Catalogues**.
- **Framing** shows how your target will fit in the camera's frame, and suggests galaxies, nebulae and clusters that
  fit tonight.

![The Tonight page, with a bar for each planet showing when it is best placed](docs/images/tonight.png)

## Focus

Red, green and blue rarely focus at the same point. With an electronic focuser, SlopCap steps through a range of
positions and measures the sharpness of each colour. You then choose which colour to favour, or a balance of all three,
and it moves the focuser there.

![The Focus tab after a sweep, with a sharpness curve for each colour](docs/images/focus-sweep.png)

<sub>Simulated focuser and camera.</sub>

## Collimation

Point at a bright star and defocus it into a ring. SlopCap measures how far off-centre the secondary mirror's shadow is,
and draws an arrow showing which way to adjust.

## Atmospheric dispersion

The atmosphere shifts a planet's red and blue images apart. If you use an atmospheric dispersion corrector (ADC),
SlopCap measures the shift live and tells you how to adjust the corrector.

![The ADC tab, with arrows showing how far red and blue are shifted on Jupiter](docs/images/adc.gif)

<sub>Simulated Jupiter.</sub>

## Live stack

SlopCap can stack and sharpen the last 5, 10 or 20 seconds of video as it arrives. This gives a clean, steady view of
the planet, which is good for showing to other people.

![The Live stack tab, with Jupiter getting sharper as frames are added](docs/images/binocular-stack.gif)

<sub>Simulated Jupiter and seeing.</sub>

### Two cameras

If you have a binocular telescope, you can combine a colour camera on one side with a mono camera on the other. The mono
camera sits behind a red or near-infrared filter, where the seeing blurs the image less. SlopCap takes the colour from the first
and the fine detail from the second.

![One frame from each camera beside the combined picture](docs/images/binocular-compare.gif)

<sub>Simulated Jupiter and seeing.</sub>

## Plate solving and guiding

SlopCap can work out where the telescope is pointing from the stars in a picture, then correct the mount. This needs a
star catalogue, which you can download from within SlopCap.

If you have a guide scope, SlopCap can use it to centre targets for the main camera. It can also guide with that camera,
or control PHD2.

![The Plate solve page with a solved picture of M27, then the Guiding page](docs/images/solve-guide.gif)

<sub>Real pictures of M27 and M33, with a simulated mount.</sub>

## Supported equipment

| | Model | Connection |
|---|---|---|
| **Cameras** | ZWO, QHY | USB |
| | Player One, ToupTek, MallinCam * | USB |
| | [Nikon DSLRs](docs/user-guide.md#a-nikon-dslr): live view and test shots for focusing * | USB |
| | [Sony Alpha and NEX](docs/user-guide.md#a-sony-camera-for-focusing): test shots for focusing only * | USB |
| **Focusers** | ZWO EAF (Windows and Linux) | USB |
| | myFocuserPro2 (Gemini EAF), MoonLite-compatible, QHY Q-Focuser | Serial |
| **Filter wheels** | ZWO EFW (Windows and Linux) | USB |
| **Mounts** | OnStep, OnStepX | USB, Bluetooth, Wi-Fi |
| | Meade LX200 Classic, LX200GPS, Autostar, Audiostar * | Serial, USB |
| | Celestron, through the hand controller * | Serial |
| | Sky-Watcher, through the hand controller, the SynScan app or directly * | Serial, USB, EQDIR, Wi-Fi |
| **Guiding** | [SlopCap's own guider](docs/user-guide.md#12-plate-solving-and-guiding-with-the-second-camera-optional), with a second camera * | Through the mount |
| | [PHD2](docs/user-guide.md#11-guiding-with-phd2-optional) * | Network |

\* Tested only in simulation so far, not on real equipment. The macOS version hasn't been tried with any real equipment
yet.

SlopCap also works with any focuser or mount on an INDI server.

![The Cameras, Filter wheel, Focuser and Mount pages](docs/images/device-pages.gif)

## Remote viewing

You can watch and control the camera from another computer on your network. Both computers run SlopCap, and recordings
stay on the one at the telescope. There is no account to set up. See [Remote viewing](docs/remote-viewing.md).

## Documentation

- [Installing SlopCap](docs/install.md)
- [User guide](docs/user-guide.md)
- [All features](docs/features.md)
- [Remote viewing](docs/remote-viewing.md)
- [Files, settings and logs](docs/files-and-logs.md)
- [Troubleshooting](docs/troubleshooting.md)

## Build from source

```bash
cmake --preset linux-release && cmake --build --preset linux-release
```

See [Building and testing](docs/developing.md) for dependencies, other systems and tests. [PLAN.md](PLAN.md) covers the
design and what's planned.

## License

SlopCap is free software under the [GNU General Public License, version 3](LICENSE). Copyright (C) 2026 Daniel Mead.

The camera SDKs, libraries, fonts and deep-sky catalogue included with SlopCap have
[their own licenses](tools/package/licenses/README.md). The star chart's data is a separate download, under
[its publishers' terms](third_party/stars/README.md).
