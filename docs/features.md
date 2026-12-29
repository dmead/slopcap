# All features

Each section links to the part of the [user guide](user-guide.md) that explains it. To get started, see [Installing
SlopCap](install.md).

**Contents**

- [Cameras](#cameras)
- [Recording](#recording)
- [Image quality](#image-quality)
- [Planning](#planning)
- [Collimation, focus and dispersion](#collimation-focus-and-dispersion)
- [Live stack](#live-stack)
- [Filter wheels and focusers](#filter-wheels-and-focusers)
- [Mounts](#mounts)
- [Plate solving and guiding](#plate-solving-and-guiding)
- [Automatic recording](#automatic-recording)
- [Remote viewing](#remote-viewing)
- [Scripts](#scripts)
- [Not yet tried on real equipment](#not-yet-tried-on-real-equipment)

## Cameras

[Connect the camera](user-guide.md#1-connect-the-camera)

- ZWO, QHY, Player One, ToupTek and MallinCam cameras, with their drivers included.
- Up to two cameras at once.
- [Nikon DSLRs](user-guide.md#a-nikon-dslr), for live view video and test pictures.
- [Sony Alpha and NEX cameras](user-guide.md#a-sony-camera-for-focusing), for focusing only.
- Recordings played back in place of a camera, for practice or demonstrations.

## Recording

[Record](user-guide.md#8-record)

- SER video for AutoStakkert!, PIPP and WinJUPOS, with a time stamp on every frame.
- WinJUPOS file names, with the settings saved in a `.txt` file beside each recording.
- Separate counts of frames dropped by the camera and by the disk.
- Limits by time or number of frames.
- [Automatic target names](user-guide.md#7-name-the-target) for the Moon, Mars, Jupiter, Saturn, Uranus and Neptune.
- A [seeing gate](user-guide.md#keeping-only-the-sharpest-frames-the-seeing-gate) that saves only the sharpest frames.
- A [list of your recordings](user-guide.md#afterwards), and a [log](files-and-logs.md) of each session.

## Image quality

[Get a good image](user-guide.md#2-get-a-good-image)

- Live view with debayering, stretch, white balance, histogram, sharpness and dispersion.
- Automatic exposure.
- Gain presets that suit your camera: Unity, Low noise, Max DR and HCG.
- A region of interest you can centre by right-clicking the planet.
- **Centre** and **Hold**, to keep the target in the frame.
- A live measure of the seeing.
- Camera settings remembered for each target and filter.

## Planning

[Before you start](user-guide.md#before-you-start-the-site-and-tonight)

- [Tonight](user-guide.md#tonight): the best time to image the Moon and each planet, how long you can record, and events
  on Jupiter.
- [Sky](user-guide.md#sky): a star chart that can send the mount to what you select.
- [Framing](user-guide.md#framing): a picture of your target with your camera's frame on it, and suggestions for
  deep-sky objects that fit.
- Saved sites, with coordinates copied from a map.

## Collimation, focus and dispersion

- [Collimation](user-guide.md#3-collimate-collimate-tab) on a defocused star, with an arrow showing which way to adjust.
- [Automatic focus](user-guide.md#4-focus-focus-tab) for red, green and blue separately, with the results saved as CSV.
- Live sharpness bars for focusing by hand.
- [ADC adjustment](user-guide.md#5-line-up-the-colours-adc-tab), with live instructions.
- [Polar alignment](user-guide.md#polar-alignment-by-drift-align-tab) without needing to see the pole.

## Live stack

[Live stack](user-guide.md#6-live-stack-live-stack-tab)

- The last 5, 10 or 20 seconds of video combined and sharpened as you watch.
- [Two cameras](user-guide.md#two-cameras) on a binocular telescope combined into one picture, with colour from one and
  fine detail from the other.

## Filter wheels and focusers

- [ZWO EFW filter wheels](user-guide.md#filter-wheel), with named slots, calibration and one-way turning. Windows and
  Linux only.
- [Focusers](user-guide.md#connect-the-focuser): ZWO EAF (Windows and Linux only), myFocuserPro2 (including the Gemini
  EAF), MoonLite-compatible, QHY Q-Focuser, and any focuser on an INDI server.
- Backlash correction for every focuser, and a temperature graph for those with a sensor.

## Mounts

[The mount](user-guide.md#9-the-mount-optional)

- OnStep, OnStepX, Meade, Celestron and Sky-Watcher mounts, and any mount on an INDI server.
- Move, stop, park and set the tracking rate from any tab.
- Go to and sync on the Moon, planets and bright stars.
- Tracking that follows the Moon's or a planet's own movement, on OnStepX.
- OnStep's own settings, such as site, limits and backlash.

## Plate solving and guiding

- [Plate solving](user-guide.md#plate-solving) to find where the telescope is pointing and correct the mount. The star
  catalogues are separate downloads.
- [Centring with a guide scope](user-guide.md#centre-a-target-with-a-guide-scope), for when the main camera can't see
  any stars.
- [Guiding with a second camera](user-guide.md#guiding-with-the-second-camera).
- [PHD2](user-guide.md#11-guiding-with-phd2-optional) control from within SlopCap.

## Automatic recording

- [Sequences](user-guide.md#10-sequences-sequence-tab) that record through each filter, with centring, exposure and
  focus before each one.
- [Mosaics](user-guide.md#mosaics-of-the-moon-and-the-sun-mosaic-tab) of the Moon and the Sun.
- [Record when steady](user-guide.md#wait-for-steady-air), which waits for good seeing.

## Remote viewing

[Remote viewing](remote-viewing.md)

- Watch and control the camera from another computer on your network.
- Full screen view for a projector.

## Scripts

- [`slopcap ctl`](user-guide.md#running-slopcap-from-a-script) controls a running SlopCap and replies in JSON.
- [Command-line options](user-guide.md#starting-slopcap-from-a-command-line) connect your equipment and start recording.

## Not yet tried on real equipment

These have been tested in simulation only:

- Player One, ToupTek, MallinCam, Sony and Nikon cameras
- the Meade, Celestron and Sky-Watcher mount drivers. OnStep's has been tried on a real OnStepX mount, and an LX200 has
  been used through INDI.
- following a target's own movement on OnStepX
- the directions given by polar alignment
- PHD2 control
- centring and guiding a real mount. Plate solving itself has been checked on real pictures.

The macOS version hasn't been tried with any real equipment yet.
