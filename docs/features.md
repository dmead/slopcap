# What SlopCap does

Every feature, grouped by what it is for, each with a line on what it does and a link to where
[the user guide](user-guide.md) explains it. [Installing SlopCap](install.md) gets it running.

## Contents

1. [Cameras](#1-cameras)
2. [Recording](#2-recording)
3. [Getting a good image](#3-getting-a-good-image)
4. [Planning the night](#4-planning-the-night)
5. [Collimation, focus and dispersion](#5-collimation-focus-and-dispersion)
6. [Live stack, and two cameras on a binocular](#6-live-stack-and-two-cameras-on-a-binocular)
7. [Filter wheel](#7-filter-wheel)
8. [Focusers](#8-focusers)
9. [The mount](#9-the-mount)
10. [Plate solving](#10-plate-solving)
11. [Guiding](#11-guiding)
12. [Recording by itself: sequences, mosaics, steady air](#12-recording-by-itself-sequences-mosaics-steady-air)
13. [After the night](#13-after-the-night)
14. [Remote viewing](#14-remote-viewing)
15. [Scripts and the command line](#15-scripts-and-the-command-line)
16. [The window](#16-the-window)
17. [Systems](#17-systems)
18. [Not yet tried on real hardware](#18-not-yet-tried-on-real-hardware)

## 1. Cameras

- **ZWO, QHY, Player One, ToupTek and MallinCam** cameras, through the makers' own SDKs, which come with SlopCap. One
  Cameras page for up to two cameras: each with its facts (sensor, pixel size, bit depth, temperature) and every
  setting the camera has. [Connect the camera](user-guide.md#1-connect-the-camera)
- **A Sony Alpha or NEX** in PC Remote mode: test pictures for focusing, a sweep taking one at each position.
  [A Sony camera, for focusing](user-guide.md#a-sony-camera-for-focusing)
- **A Nikon DSLR** on USB: its live view as video, or test pictures at full resolution. [A Nikon DSLR](user-guide.md#a-nikon-dslr)
- **A recording replayed as a camera** (`.ser`), once or over and over: to try things out, or to show a night again.
- **Only what is there is listed.** The camera boxes list the cameras found on this computer, and a refresh button
  looks again.

## 2. Recording

- **Every frame reaches the disk.** Camera and disk don't wait on each other: frames dropped by the camera and by the
  disk are counted apart, and a buffer takes up a disk that falls behind for a while. [Record](user-guide.md#8-record)
- **SER files** with a timestamp on every frame, ready for AutoStakkert!, PIPP and WinJUPOS, named as WinJUPOS
  expects (`2026-10-17-0315_4-L-Saturn.ser`), with a `.txt` beside each: the camera's settings, the focuser's
  position, the mount's coordinates.
- **A limit** by time or by frames, and a folder of your choosing.
- **Target: Auto** tells the Moon, Mars, Jupiter, Saturn, Uranus and Neptune apart from the image and the clock, and
  names the recordings. [Name the target](user-guide.md#7-name-the-target)
- **Filter** in the name, from the wheel or typed.

## 3. Getting a good image

- **Live view** on the graphics card: debayer, auto stretch or linear, auto white balance, histogram with the share
  clipped, sharpness, dispersion; zoom, pan, crosshair, full view. [Get a good image](user-guide.md#2-get-a-good-image)
- **Exposure: Auto** finds the exposure that puts the brightest part of the target at 80 % of full scale.
- **Gain landmarks** from the camera itself: Unity, Low noise, Max DR, HCG.
- **ROI** by size or by place on the sensor; right-click the planet to centre the ROI on it; 8- or 16-bit.
- **Centre the target** moves the frame on the sensor, or the mount with guide pulses when the frame is the whole
  sensor. **Hold** keeps the target there from then on.
- **Seeing**: how steady the air is, as the target's sharpness against the best of the last three minutes.
- **Keep settings per target and filter**: gain, exposure and the camera's other settings remembered for Jupiter in
  red, the Moon in L, and so on, and put back when you pick them again.

## 4. Planning the night

- **The site**, picked on a map: right-click your place in Google Maps and SlopCap offers the copied coordinates;
  sites can be saved by name. [The site](user-guide.md#the-site)
- **Tonight**: when the Moon and each planet stand best, how long a recording may be before the planet's turning smears
  it, Jupiter's moon events and Great Red Spot transits, the Moon's terminator; Target and Go to from each.
  [Tonight](user-guide.md#tonight-tonight-in-the-rail)
- **Sky**: a chart of the whole sky over the site at any time; pick a planet or a bright star, then Go to, Sync or set
  it as the target. The stars are an optional download. [The sky](user-guide.md#the-sky-sky-in-the-rail)
- **Framing**: a real picture of the target (NASA's Moon map as it is lit tonight, today's Sun from SDO, the DSS2 sky)
  with the camera's frame on it, a mosaic's tiles, and the galaxies, nebulae and clusters that fit the frame tonight.
  [Framing](user-guide.md#framing-framing-in-the-rail)

## 5. Collimation, focus and dispersion

- **Collimate**: on a defocused star, how far the secondary's shadow sits from the ring's centre, and the arrow to
  turn toward. [Collimate](user-guide.md#3-collimate-collimate-tab)
- **Focus per colour**: a sweep scores every frame for red, green and blue, fits a curve to each, shows the critical
  focus zone, carries on past the end until the curve comes down, and goes to the position you choose: Green,
  Luminance-weighted, Balanced, Red or Blue. Scores are saved as CSV; live sharpness bars for focusing by hand.
  [Focus](user-guide.md#4-focus-focus-tab)
- **ADC**: where the red and blue images sit from the green one, live, with what to do (spread the levers, close
  them, or turn the ADC), and what the air causes at the planet's altitude now. [Line up the colours](user-guide.md#5-line-up-the-colours-adc-tab)
- **Polar alignment by drift** (Align): how far the polar axis is off, and which way to turn it, from the target's
  drift. [Polar alignment](user-guide.md#polar-alignment-by-drift-align-tab)

## 6. Live stack, and two cameras on a binocular

- **Live stack**: each frame centred on the planet, the seeing's shifts undone, the last 5, 10 or 20 seconds averaged
  and sharpened to suit the blur, live; for a screen or a wall. [Live stack](user-guide.md#6-a-live-stack-and-two-cameras-on-a-binocular-live-stack-tab)
- **Two cameras, one picture**: on a binocular telescope, a colour camera and a mono one behind a red or near-infrared
  filter, each stacked apart, lined up with each other, colour and tones from one and fine detail from the other.
- **Compare**, **Colour** and **Mono** views beside the fused picture.

## 7. Filter wheel

- **ZWO EFW**: a button per slot, the slots' names kept per wheel, the Filter box turning it.
  [Name the target](user-guide.md#7-name-the-target)
- **Turn one way only** and **Calibrate**, as N.I.N.A.'s own ZWO driver has them; one way is set again each time the
  wheel connects, since the wheel forgets it.

## 8. Focusers

- **ZWO EAF** through ZWO's SDK; **myFocuserPro2** (the Gemini EAF), **MoonLite**-compatible and **QHY Q-Focuser** on a
  serial port; any focuser on an **INDI** server. [Focus](user-guide.md#4-focus-focus-tab)
- **Backlash and final approach** handled by SlopCap for every focuser; a temperature graph where the focuser has a
  probe; STOP and the step buttons on every tab.
- **No guessing at ports**: SlopCap never writes to a serial port you didn't pick.

## 9. The mount

- **Its own drivers**: Meade LX200 Classic, Autostar, Audiostar and LX200GPS; OnStep and OnStepX (USB, Bluetooth,
  Wi-Fi); Celestron through the hand controller; Sky-Watcher through the SynScan hand controller, on its own motors
  (USB, EQDIR, Wi-Fi) or through the SynScan app; or any mount on an INDI server. [The mount](user-guide.md#9-the-mount-optional)
- **The Mount panel** on every tab: where it points, nudges by guide pulse or the mount's own speeds, Stop, Park,
  Unpark, tracking and its rate.
- **Go to and Sync** on the Moon, the planets and bright stars, from the panel, Tonight or Sky.
- **The body's own motion** (OnStepX): the mount follows a planet's or the Moon's own drift against the stars.
- **OnStep's own settings** (site, clock, limits, flips, speeds, backlash, park) on the Mount page, written only when
  you apply them; a log of every command and reply.

## 10. Plate solving

- **Where a camera points**, from the stars in its picture: SlopCap's own solver, a few hundredths of a second when
  told roughly where, well under a second knowing nothing. **Solve and sync** tells the mount.
  [Plate solving](user-guide.md#12-plate-solving-and-guiding-with-the-second-camera-optional)
- **The stars are downloads**: Tycho-2 (82 MB) for fields from 0.4° to 20°, its index made once and kept; Gaia-based
  index files for a long-focus telescope's narrow field, fetched for the place and field you need.
- **Solve both**: with a guide scope on the main telescope, the offset between the two cameras is learnt, so the
  guide camera says where the main one points even when its own picture has no stars (a planet's small field).
- **Centre** on a target by name (M27, Jupiter, Vega) or by place: go to, solve, sync and go again until it is
  within the distance you set.

## 11. Guiding

- **SlopCap's own guider** on the second camera: Loop, Calibrate (with Dec's backlash taken up first), Guide, Pause,
  Dither and settling, as PHD2 does them; the calibration kept and adjusted for declination and the side of the
  pier; a graph and RMS in arcseconds once the camera is plate solved.
  [Guiding with the second camera](user-guide.md#12-plate-solving-and-guiding-with-the-second-camera-optional)
- **PHD2**, watched and steered from the Guiding page: its state, star, RMS and graph; Start, Stop, Pause, Dither.
  [Guiding with PHD2](user-guide.md#11-guiding-with-phd2-optional)

## 12. Recording by itself: sequences, mosaics, steady air

- **Sequence**: each filter in turn, centred, exposed and focused before each recording, round after round, a round
  every so many minutes for WinJUPOS's derotation. [Sequences](user-guide.md#10-sequences-sequence-tab)
- **Mosaic**: the Moon or the Sun in tiles, the mount sent to each in turn and each recorded, for stitching
  afterwards. [Mosaics](user-guide.md#mosaics-of-the-moon-and-the-sun-mosaic-tab)
- **Record when steady**: waits for the air to settle, then records. [Get a good image](user-guide.md#2-get-a-good-image)

## 13. After the night

- **Session**: the recordings in the folder, newest first, with their target, filter, frames, rate, dropped frames,
  size, exposure and gain; their notes in full. [Afterwards](user-guide.md#afterwards)
- **A session log** of every setting, recording, drop and focuser move. [Files, settings and logs](files-and-logs.md)

## 14. Remote viewing

- **One SlopCap shares its camera, others watch it** over the local network: no server, no account. Raw frames,
  lossless while the link carries about 5 frames a second, JPEG below that; viewers can change settings and press
  Record, while the recordings stay at the telescope. [Remote viewing](remote-viewing.md)
- **Full view** (F11) for a projector.

## 15. Scripts and the command line

- **`slopcap ctl`** drives a running SlopCap from a script: set, filter, focus, sweep, expose, centre, record, go to,
  sync, sequence, mosaic, plate solve, guide, wait, and more; each answers with JSON when the thing is done.
  [Running SlopCap from a script](user-guide.md#running-slopcap-from-a-script)
- **Options at start**: the camera, focuser, wheel and mount to connect, the tab or page to open, the folder, full
  view, a recording at once. [Starting SlopCap from a command line](user-guide.md#starting-slopcap-from-a-command-line)

## 16. The window

- **A rail down the left**, as N.I.N.A.'s equipment pages are: Plan (Tonight, Sky, Framing), Equipment (Cameras,
  Filter wheel, Focuser, Mount, Guiding, Plate solve), Set up (Collimate, ADC, Focus, Align), Image (Capture, Live
  stack, Sequence, Mosaic), Review (Session) and Options. [The screen](user-guide.md#the-screen)
- **Keyboard**: Ctrl+R records, F11 full view, F fits, 1 is 100 %, C the crosshair. [Keyboard and mouse](user-guide.md#keyboard-and-mouse)

## 17. Systems

- **Windows** 10 or 11 and **Linux** (Ubuntu 26.04 or newer) on a processor with AVX2, and **macOS** 27 on Apple
  silicon; a zip, no installer. The ZWO focuser and filter wheel aren't on the Mac yet. [Installing SlopCap](install.md)

## 18. Not yet tried on real hardware

Written from the makers' published protocols and checked against simulations, but not yet run on the real thing:
the Sony and Nikon cameras; SlopCap's own mount drivers other than OnStep's (tried on an OnStepX; an LX200 has been
driven through INDI); the body's own motion on OnStepX; drift alignment's directions on a real mount; the PHD2 link
with a real PHD2; and plate solving and the own guider moving a real mount (the solver has been checked on real
frames, the guider's cost on the telescope's computer).
