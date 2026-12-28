# A night at the telescope

This guide walks through a planetary night with SlopCap: planning, connecting the camera, getting a good image,
collimating, focusing, and recording. It assumes a colour or mono astronomy camera (ZWO, QHY, Player One, ToupTek or
MallinCam) and, optionally, an electronic focuser (section 4), a filter wheel (section 7) and a mount (section 9).

## The screen

![SlopCap's main window on the Capture tab, replaying a recording of the Moon](images/capture.png)

- **Top bar:** the **Target** and **Filter** for naming recordings, **⇄ Remote** for [remote viewing](remote-viewing.md),
  the **camera pill** (which camera is connected; click it for the Cameras page).
- **Far left: the rail**, the one menu, in the order of a night:
  - **Plan:** **Tonight**, what is up tonight and when each target is at its best, **Sky**, a chart of the sky, and
    **Framing**, a real picture of the target with the camera's frame on it ([Before you start](#before-you-start-the-site-and-tonight)).
  - **Equipment:** **Cameras**, **Filter wheel**, **Focuser**, **Mount**, **Guiding** (PHD2, or SlopCap with the second
    camera) and **Plate solve**, the first five with a dot
    that is green while it's connected (Cameras: the first camera).
  - **Set up:** the **Collimate**, **ADC**, **Focus** and **Align** (polar alignment) tabs.
  - **Image:** the **Capture**, **Live stack**, **Sequence** and **Mosaic** tabs.
  - **Review:** **Session**, what has been recorded.
  - **Options** at the foot: the optics, the site, and the catalogues to download (the Sky page's stars).

  A tab is one of the screens with the live view in the middle and a column either side. Everything else is a page:
  click its entry and it takes the whole window to the right of the rail; click the entry again, or a tab, and the
  tab is back as it was. There are no settings windows: what you change on a page counts at once (a typed field when
  you press Enter or leave it) and is remembered.
- **Left: the camera.** Gain and exposure, region of interest (ROI), 8 or 16 bit, readout mode, and the capture
  options with the big **Record** button at the bottom.
- **Middle: the live view.** The toolbar above it sets the zoom (Fit, 100 %, 200 %), the stretch (Linear or Auto),
  how many frames a second it shows (30 fps unless you pick 15, 60 or the screen's rate; recordings keep every frame),
  colour (Debayer, Auto WB) and overlays (Target box, labelled with the target and the filter; Reticle), and has **Full screen**. Under it: the histogram, live
  sharpness and dispersion numbers, and the frame size.
- **Right: what the telescope is doing.** The target SlopCap thinks it sees, how steady the air is (Seeing), the
  focuser, the mount, and a raw histogram (the camera's real numbers, per colour channel, before any stretch).
- **Bottom bar:** frame rate at the camera, frames dropped (should stay at 0), recording speed and free disk space.

When SlopCap starts, a small window says what the Collimate, ADC and Live stack tabs are for and gives their steps.
Tick **Don't show again** in it and it stays away; **How this works** at the top of each of those tabs opens it
again, at that tab's part.

## Before you start: the site, and tonight

### The site

SlopCap works out what is up, and when, from the clock and where you are. Give it your site once, in **Options** in
the rail: **Latitude** and **Longitude** (south and west are negative).

You needn't know the numbers. **Open Google Maps** opens the map in your browser; right-click the spot you observe
from and click the coordinates at the top of the menu, which copies them. Come back to SlopCap and they are offered
under the button (*Copied: 40.7128° N, 74.0060° W*): **Use these** makes them the site. You can also paste or type
them into **Coordinates or a map address** and press Enter, as decimal degrees (`40.7128, -74.0060`), with N S E W
(`40.7128° N 74.0060° W`), in degrees, minutes and seconds (`40°42'46"N 74°00'22"W`), or as a map page's address
from Google Maps, OpenStreetMap, Bing or Apple Maps. A short link (`maps.app.goo.gl/…`) says nothing by itself: open
it in the browser and copy the address it turns into. SlopCap itself never asks a map or the network where you are.

**Saved sites.** Type a name in **Site name** (*Garden*, *Dark-sky field*) and press **Save site**. **Saved site**
then lists them, and picking one makes it the site at once; **Remove** forgets the one picked, **Show this site on
the map** opens the map there to check it. A script names one with `--set Site=Garden` (or `Site=40.71,-74.01`).

### Tonight (Tonight in the rail)

**Tonight** lays out the night ahead from your site. At the top: sunset, the hours of full darkness, sunrise, the
Moon's phase, and what the sky is doing now. Below, a row for the Moon and each planet, in the order they stand
highest through the night:

- what it will look like: its size, brightness, phase, and for Saturn how far the rings are open; and when it is
  highest, and how high;
- its height through the night as a curve over the twilight, with **the best stretch in green**: the time around its
  highest point when it is seen through no more than a tenth more air than at best. For a planet that climbs to 60°
  that is everything above 52°; for one that only reaches 30°, above 27°, since every degree counts down there.
  The white line is now;
- under it, in words: when that stretch is, when it rises or sets, **how long a recording may be** before the
  planet's turning smears the detail (with the focal length and focal ratio in Options; the camera's pixel size too
  once one is connected), and when the air spreads its colours enough to want the ADC even at its highest;
- for **Jupiter**, the moons' shadows and the moons crossing the disc while it stands 15° up, and the times the
  **Great Red Spot** crosses the middle. The Red Spot drifts: the row says the longitude it was taken at and when that
  was measured, and the further from that date, the less its times can be trusted;
- for **the Moon**, the craters and mountains on its terminator, where the low Sun shows them best.

**Target** makes the body the Capture tab's target; **Go to** sends the mount there (with a mount connected and the
body above the horizon now). **Night after** and **Night before** look at other nights. The page works the night out
again every minute while it is open.

### The sky (Sky in the rail)

**Sky** in the rail opens a chart of the whole sky over your site: what is up, where the mount points, and a quick
way to send it somewhere. It is drawn by SlopCap itself, so it works at the telescope with no network. It needs the
**Site** from Options (latitude and longitude; south and west are negative); without one the page says so, and **Set
the site** takes you there.

**The stars are a download of their own.** They are other people's data, so SlopCap doesn't carry them: in **Options
→ Catalogues**, **Download** fetches the star catalogue (about 6 MB) from its publishers once, checks it, and keeps it
on this computer; from then on the chart has every star to magnitude 6.5, their names and the constellations, with or
without a network. Until then the chart has the Sun, the Moon and the planets, and says "No stars: Options →
Catalogues" at its top. **Delete** there takes the stars away again.

![The Sky page before dawn: Jupiter picked, Mars and the Moon beside it](images/sky-page.png)

The chart is the sky as you see it lying on your back: the zenith in the middle, the horizon round the edge, **north
up and east to the left**. Stars are sized by brightness and tinted by colour, with the brightest named; the
constellations have their lines and names; the dashed line is the ecliptic, where the planets are. The Sun, the Moon
(with tonight's phase, turned as it is in the sky) and the planets carry their names. The two faint circles are 30°
and 60° above the horizon. A **green reticle** is where the mount points, an **amber ring** is the target of the
Capture tab, and a **white ring** is what you picked.

- **Wheel** zooms about the pointer (more stars and more names appear as you go in), **drag** moves the chart,
  **double click** shows the whole sky again.
- **Point** at something and the foot of the chart names it, with its magnitude, altitude and azimuth; over empty
  sky it reads the altitude and azimuth under the pointer.
- **Click** a planet, the Moon, the Sun or a star to pick it. A star must have a name or a designation (α Lyr, 61
  Cyg) to be picked; the faintest have neither.

The column on the right:

- **Time.** The chart shows the sky now and keeps up with the clock. The slider runs through tonight, from sunset
  to sunrise, to see when a planet clears the trees or how high it will be at midnight; **Now** goes back to the
  clock. (Where the Sun doesn't set or rise, the slider is the next 24 hours.) The time is this computer's, with UTC
  under it.
- **Show** turns the constellation lines and names, the star names, the ecliptic and the altitude circles off and on.
- **Picked** says what you clicked: its RA and Dec (of date, as the mount has them), its altitude and azimuth at the
  chart's time, its magnitude, and for the Sun, the Moon and the planets when it next rises, crosses the meridian
  (and how high) and sets.
- **Go to** sends the mount there and **Sync** tells the mount that this is what it points at (centre it in the
  camera first). Both need a connected mount and something that is above the horizon *now*: they always use where
  it is at this moment, even while the chart shows another time, and a line under the buttons says so then.
- **Set as target** makes a planet, the Moon or the Sun the Capture tab's target.

A star is good for more than looking at: go to a bright one near the planet to focus or collimate on it, or to Sync
the mount on before going to a planet that is hard to find in a small field.

**How exact it is.** The planets and the Moon are where the ephemeris has them (arcseconds). The stars' places are
the catalogue's for the year 2000 brought to tonight's coordinates, without the stars' own motion since then: for
most that is a few arcseconds, for the fast ones more (Arcturus is an arcminute from where the chart has it, Sirius
and Procyon half of one, Rigil Kentaurus over one and a half). A go-to lands that far off, which most mounts are
anyway; for a Sync that has to be exact, use a planet or a star that isn't one of these. Altitudes are without
refraction, which lifts things at the horizon by half a degree.

The star catalogue's stars, designations and constellations are d3-celestial's (Olaf Frohn, BSD license; its stars
are from XHIP, a compilation built on ESA's Hipparcos mission), 8,876 of them to magnitude 6.5, and their names the
International Astronomical Union's (Creative Commons Attribution). Whether their terms suit your use is for you to
judge before you download them.

### Framing (Framing in the rail)

**Framing** shows a real picture of the target with your camera's frame on it, at its true size and angle, so you can
see what will be in the frame before the mount goes there: which craters, whether Jupiter's moons fit, how much of
the Sun.

- **The Moon** is drawn from NASA's colour map of its surface (the Lunar Reconnaissance Orbiter's camera, from NASA's
  Scientific Visualization Studio), as it is tonight: turned to the angle of its pole, with its libration, and lit to
  its phase. The night side is drawn dim rather than black, so you can frame what will be lit later.
- **The Sun** is today's picture from NASA's Solar Dynamics Observatory, with today's sunspots, turned to the angle
  of the Sun's pole and scaled to its size. It is fetched again after an hour, or with **Load again**.
- **A planet**, or a star picked on the Sky page, is shown on a picture of the sky from the DSS2 survey (cut out by the
  CDS's hips2fits service), with the planets drawn where they are now and Jupiter's four moons beside it. The survey's
  plates are decades old, so the planets on them are not the planets you see: SlopCap draws them.
- **A galaxy, a nebula or a cluster** picked from **Deep sky that fits** (below) is shown the same way, on a cut-out
  big enough for it and the frame, with its outline from the catalogue.

**Deep sky that fits** is a short list of the galaxies, nebulae and clusters that suit your frame tonight: those that
fit in it with room around them, without being a speck in it (from a fifth of the frame to nine tenths), and that are
30° up for at least an hour of the dark. The catalogue is built into SlopCap: the Messier and Caldwell objects and
the others people know by name, 287 in all, from OpenNGC. The list holds the best twenty, the ones up longest (up to
five hours: more is more than a night's work on one target) and filling about 60 % of the frame first. **Fills** says
how much of the frame the object's outline takes with the camera at its **Angle**; **↻** marks one that fits only with
the camera turned, and its tooltip says to what angle (its long side along the frame's). **Up** is how long it is 30°
up between the end of evening twilight and the start of morning twilight (or what is left of that, later in the
night). Point at a line for the rest: its size and brightness, when it is up and highest, and how far the Moon is from
it. **Galaxies**, **Nebulae** and **Clusters** narrow the list (planetary nebulae and supernova remnants are among the
nebulae). Click a line to frame it. The list needs the site and the frame; it is worked out again when either changes,
and every ten minutes. The sizes are the catalogue's outlines (a galaxy's to a faint isophote, a nebula's as someone
measured it on a plate): long exposures show more than that, so leave room around the faint ones.

The pictures come from the internet the first time and are kept on this computer (the Moon's map for good, the sky
cut-outs for good, the Sun's for an hour). Nothing about you goes with a request: the maps are fixed addresses, and a
sky cut-out is asked for by its place in the sky. Untick **Images from the internet** and the page draws what it has
itself: the Moon and the Sun as discs, lit to their phase, and the sky from the star catalogue (once it is downloaded:
Options → Catalogues).

**The frame** is the frame you are recording (or the **Whole sensor**), from the camera's pixel size and the focal
length in Options. Its **Angle** is where the top of the picture points on the sky (0 north, 90 east): type it, or
press **From the mount** once the mount has been pulsed east and north (Centre, Hold and Align learn which way the
picture moves). **Drag the frame** to where you want the target to sit; drag elsewhere to move the picture, use the
wheel to zoom, double-click to see it all again. The line under the buttons says where the frame is (*3.2′ west,
1.5′ south of Moon's centre*). **On the target** puts it back in the middle, **Where the mount is** puts it where the
mount points now (the green reticle), and **Go to the frame** sends the mount there: the target's place at that
moment plus the frame's offset, so a frame on a crater stays on it while the Moon moves, and the mount then tracks at
the lunar or solar rate where it has one. **Show the mosaic's tiles** draws the Mosaic tab's tiles on the Moon or the
Sun. The page follows the Target box at the top.

## 1. Connect the camera

Click **Cameras** in the rail on the left (or the camera pill at the top right). The page has two areas, laid out
alike: **Camera 1 · capture**, the camera everything below is about, and under it **Camera 2 · binocular
(optional)**, a second camera for the Live stack tab (section 6).

In an area's top row, the box lists every camera that's plugged in, by maker (`asi:0 ASI585MC`, `qhy:0 QHY533M …`,
`playerone:0 Uranus-C`, `touptek:0 …`, `mallincam:0 …`; a Sony or a Nikon DSLR on USB too: see the two sections
below). Pick yours and press **Connect**; the refresh button beside the box lists them
afresh after you plug one in. The boxes on the device pages are picked from, never typed into: a click anywhere on
one opens its list. The camera the other area has connected is listed too, marked *in use*, and can't be picked
twice. A camera named on the command line that is none of the lines (`--camera sim-loop:FILE.ser`) has a line of its
own, the first, while it is the one chosen. SlopCap remembers the cameras and their settings for next time.

If a camera doesn't open, the reason is written in red under the box and stays there until the next try. The usual
one with a camera that is listed: another program (N.I.N.A., SharpCap, the maker's own) has it. Disconnect it there
and press Connect again.

Under the top row are the camera's facts, read-only: its state (previewing, recording; for camera 2, stacking), name,
maker and serial, the sensor (mono or colour, its size, pixel size, ADC depth, binning), the ROI and bit depth in use,
exposure, gain and offset with their ranges, the frame rate being delivered, dropped frames, and the temperature,
cooler and SDK version where the camera reports them. What a camera doesn't say is a dash. Beside the facts,
**Settings** has every control the camera offers; they are kept for that camera.

At the right of each area, a graph has the sensor's temperature over the last hour (newest at the right, the value
now in its corner), and on a cooled camera the cooler's power as a second, dashed line in percent. It is kept from
the moment the camera connects, whether the page is open or not, and starts afresh when the camera is disconnected;
nothing of it is written to disk. A camera that reports no temperature has no graph, and says so.

Click **Cameras** again, or the **Capture** tab, to go back to the live view.

No camera to hand? **Replay a recording…** at the foot of camera 1's box plays an existing `.ser` file as if it were
a camera, in real time. Everything below works on a replay, which is a good way to learn SlopCap indoors.

### A Sony camera, for focusing

A Sony mirrorless camera on USB (an a6000, for instance) can be used to **focus**, not to record: SlopCap takes test
pictures with it and scores each one at full resolution. It's listed as `sony:0 ILCE-6000`. **SlopCap itself hasn't run
a real Sony yet.** It was written from public descriptions of Sony's protocol and tested against a simulated camera,
which now behaves as the one real camera the probe (below) has met: an a6000, twice. That a6000 connected, gave all its
settings and took a picture, and its ISO moved from the computer; the picture's download broke off, which the probe and
SlopCap now recover from, untried on the camera. If you have one, run the probe first and send its report.

On the camera, before connecting:

- **MENU → Setup → USB Connection → PC Remote** (the camera then belongs to the computer while it's connected).
- **Mode dial on M**, so SlopCap can set the shutter speed and ISO. In other modes the camera sets them, and SlopCap
  takes pictures as they come.
- **Quality:** any. SlopCap reads the JPEG: a camera set to RAW or RAW & JPEG is switched to Fine while SlopCap has it
  (a raw file with every picture would double the wait), and back afterwards.
- On a telescope, with no electronic lens: **MENU → Custom Settings → Release w/o Lens → Enable**, or the shutter won't
  fire. With a lens, set it to manual focus (MF) so each picture is taken at once.
- A full battery, or the camera's mains adapter: test pictures use it up faster than you'd think.

Windows talks to the camera through its own driver: nothing to install. Close Imaging Edge and the Photos app's
import first, if they're open, as they take the camera over. If the camera doesn't show up, run the probe (below): it
says what Windows made of it and what to do. Often that is Device Manager → the camera → Update driver → Browse my
computer → Let me pick → Portable Devices → **MTP USB Device**; a Windows "N" edition needs the Media Feature Pack
first; a camera you gave the WinUSB driver (with Zadig) works as it is. On Linux, the desktop's camera service (gvfs)
may hold the camera: if SlopCap says it is in use, unmount it in the file manager (or `gio mount -u gphoto2://*`).

What to expect:

- **Every frame is a picture.** SlopCap presses the shutter, waits for the picture, downloads it (a second or so for
  24 megapixels over the a6000's USB 2) and shows its luminance, black and white, full size; a smaller **ROI** is a crop
  of it. Opening the camera takes one picture, to learn its size. Pictures follow one another while the camera is
  connected: **Interval** in the Cameras page's Settings puts that many seconds between them. The shutter is mechanical and wears,
  so disconnect the camera when you're done focusing.
- **Controls:** **Exposure** goes to the nearest shutter speed the camera has, **ISO** to the nearest ISO. Some
  cameras (the a6000 among them) take these only a notch at a time, as if you turned the dial: about two thirds of a
  second a notch, so going from 1/4000 to 1 second takes several seconds. The pictures wait meanwhile.
- **If the camera stops answering for a moment** (the a6000 did, in the middle of a download), SlopCap starts a new
  session with it and carries on: the picture is fetched again, or in pieces, if the camera still holds it. After
  three failures in a row the pictures stop, and SlopCap says why.
- **Focusing by hand:** turn the focuser and watch the sharpness bar: each picture is scored on its own.
- **A sweep** with an electronic focuser takes one picture at each position (**Frames / step** is 1 while a Sony is
  connected), and doesn't count a picture that was taken while the focuser was still moving or settling.
- **One channel:** the JPEG's luminance, so the per-colour focus of an astronomy camera isn't available.
- **No recording** (the Record button is off) and, on the a6000, no live view over USB as far as is known.

**The probe.** `slopcap-sonyprobe` (zips of its own, `slopcap-sonyprobe-windows-x64.zip` and, for Ubuntu 22.04 or
newer and WSL, `slopcap-sonyprobe-linux-x64.zip`, each with its README) asks the camera what it can do: Sony's
operations and settings, whether it has live view over USB, whether the shutter speed and ISO can be set from the
computer, and how long a picture takes to reach it. It takes one picture and moves the shutter speed and ISO one notch
and back (the other way too, when one way goes nowhere). It writes a report (`sonyprobe-<camera>-<time>.txt` and `.json`, no serial number in them) and the picture
beside itself; with no camera found, still the report, with what Windows made of each Sony USB device (its driver,
class and any Device Manager problem) and what to do about it.

### A Nikon DSLR

A Nikon DSLR on USB (a D5100 first) shows up as **two cameras**, because it can be used in two ways:

- `nikon:0 D5100 live view`: the camera's **live view as video**. Frames come several to some tens a second, small
  (640 pixels wide on a D5100, as far as is known) and compressed by the camera: good for finding a planet, centring
  it and focusing on it, with **Zoom** to see it large.
- `nikon-stills:0 D5100 test pictures`: **test pictures at full resolution**, as with a Sony camera: SlopCap takes a
  picture, fetches it and scores it, one after another. For focusing, not for recording.

One of the two at a time. **No real Nikon has run this yet**: it was written from public descriptions of Nikon's
protocol and tested against a simulated camera, and what a real D5100 does in a few places (marked below) is still to
be found out. If you have one, run the probe first (below) and send its report.

**Your pictures are safe.** SlopCap never writes to the camera's memory card, deletes from it or formats it: it has
nothing that could. Test pictures go into the camera's own memory and from there to the computer; a body that can
only store pictures on its card is refused with a message saying so, and no picture is taken. (Should a body store a
test picture on its card although told to keep it in memory, SlopCap stops after that one picture and leaves it
where it is.) The card can stay in.

On the camera, before connecting:

- **Mode dial on M**, so SlopCap can set the shutter speed. On a telescope, with no lens the camera can talk to, M
  is also the only mode in which a body of the D5100's class releases its shutter.
- **Image quality: JPEG** (fine, normal or basic; basic travels fastest over USB), image size L. NEF + JPEG works but
  every picture then takes much longer to fetch; NEF alone gives SlopCap nothing to score.
- **Focus: manual** (the switch on the lens, or on the camera), so a picture is taken at once.
- **Long exposure noise reduction: off**, or every long test picture takes twice its time.
- Without a card in the camera: **Slot empty release lock → Enable release** (on a D5100 among the Custom Settings,
  under f Controls; on some bodies in the Setup menu).
- The time after which the camera switches live view off by itself (on a D5100: Custom Settings → c Timers/AE lock →
  **Auto off timers** → Custom → Live view; the camera's manual has it for other bodies): the longest it has.
- A full battery, or the mains adapter: live view uses the battery up and warms the sensor.

Windows talks to the camera through its own driver: nothing to install. Close Nikon's own programs first (Camera
Control Pro, NX Studio, Nikon Transfer) and the Photos app's import, as they take the camera over. If the camera
doesn't show up, run the probe (below): it says what Windows made of it and what to do. On Linux, the desktop's camera
service (gvfs) may hold the camera: if SlopCap says it is in use, unmount it in the file manager (or `gio mount -u
gphoto2://*`).

What to expect of the **live view** camera:

- **Frames are the live view's own pictures**, their brightness only, black and white; a smaller **ROI** is a crop.
  Live view is on, the mirror up, from the moment you connect until you disconnect. It can be recorded like any
  camera, and a focus sweep takes several frames at each position as usual.
- **Zoom** (in the Cameras page's Settings) picks one of the camera's own magnifications: 0 is the whole frame, the
  highest should be about one screen pixel for one sensor pixel, which is what focusing on a planet wants. The camera
  zooms in on its focus point: move that with the camera's multi selector. *To be found out on the camera:* how many levels it
  has and how much each magnifies (the probe saves a picture of each).
- **Exposure** and **ISO** set the camera's shutter speed (the nearest it has) and ISO. *To be found out on the
  camera:* many bodies of this class, the D5100 among them as far as is known, do not show the exposure in live view
  in M mode: the live view picture keeps a brightness of the camera's own choosing whatever the shutter speed. If
  yours does that, try **Compensation** (the camera's exposure compensation, in stops), which on such bodies is what
  darkens and brightens live view, in modes P, S and A; a bright planet on black sky usually wants it well below
  zero, and spot metering set on the camera.
- **Aperture** appears with a lens that reports its f-number.
- **Live view ends by itself** after the time set on the camera, and sooner when the sensor gets warm. SlopCap starts
  it again: the frames pause for a moment, the mirror is heard, and the session log has one line saying so. A camera
  too warm to start it again is given a minute; after that the stream stops, saying why.
- With no card in the camera, SlopCap has to tell it to keep pictures in its memory before live view will start; that
  is put back when you disconnect, and the log says it was done.

What to expect of the **test pictures** camera (as with [a Sony](#a-sony-camera-for-focusing)):

- **Every frame is a picture.** The shutter fires, the camera keeps the picture in its memory, SlopCap fetches it (a
  second or two for a fine JPEG over the D5100's USB 2) and shows its luminance at full size. Pictures follow one
  another while the camera is connected: **Interval** in the Cameras page's Settings puts that many seconds between
  them. The mirror and the shutter are mechanical and wear, so disconnect when you're done focusing.
- **Controls:** Exposure, ISO, and where the camera has them Aperture and Compensation, as above.
- **A sweep** takes one picture at each position and doesn't count one taken while the focuser was still moving.
- **No recording** (the Record button is off), and one channel: the JPEG's luminance.

**The probe.** `slopcap-nikonprobe` (a zip of its own, `slopcap-nikonprobe-windows-x64.zip`, with its README; for
Ubuntu 22.04 or newer and WSL `slopcap-nikonprobe-linux-x64.zip`) asks the camera what it can do and tries each thing
SlopCap needs: its operations, events and every setting with the values it can take; whether live view starts, how
large its frames are and how many come a second, and a picture at each zoom level; the shutter speed and ISO moved
one notch and put back; one test picture into the camera's memory, timed. It writes a report
(`nikonprobe-<camera>-<time>.txt` and `.json`; the serial number and any text the camera holds, such as the owner's
name, are left out) and the pictures beside itself. It deletes nothing, formats nothing and writes nothing to the
card. With no camera found it still writes the report, with what Windows made of each Nikon USB device (its driver,
class and any Device Manager problem) and what to do about it.

## 2. Get a good image

- **Exposure** is in milliseconds; short exposures (a few ms) freeze the seeing. Under the slider is the most
  frames a second that exposure leaves room for; what the camera delivers is at the foot of the window. **Auto**,
  beside the word Exposure, finds the exposure that puts the brightest part of the target at 80 % of full scale: it
  measures a few frames, changes the exposure, and again until it is there.
- **Gain:** the buttons under the gain slider are the camera's own landmarks: **Unity** (one electron per step),
  **Low noise** (lowest read noise), **Max DR** (most dynamic range), **HCG** (where the high-conversion-gain mode
  switches on). They're a good place to start.
- **ROI:** a planet only fills a small part of the sensor. A smaller ROI (the size list, **Centre**) means a faster
  frame rate and smaller files. Right-click the planet in the live view and choose **Centre ROI here** to move the ROI
  onto it. The four numbers under the list are the frame's width, height and where its corner is on the sensor: type
  any size or place there (a size alone stays centred where the frame was).
- **Centre the target**, in the Target panel on the right, brings the planet to the middle of the frame: the frame
  moves on the sensor where it can; under a frame that is the whole sensor, the mount moves with guide pulses (it
  learns which way the picture moves first).
- **Hold**, beside it, keeps the target there from then on. Every two seconds SlopCap looks where the target is,
  and when it has drifted more than a little (4 % of the frame's smaller side) brings it back: between recordings
  the frame follows it on the sensor; during a recording, and under a frame that is the whole sensor, the mount is
  nudged with guide pulses. The first time the mount is used it centres the target once to learn which way its
  pulses move the picture. A line under the button says how it is doing ("holding", "target lost: waiting for it",
  "at the sensor's edge"). It is not sub-arcsecond guiding and does not try to be: stacking lines the frames up, the
  hold keeps the planet from leaving the frame. Declination is not turned round for a small error, since a mount's
  gears have slack. Without a mount that takes guide pulses, a frame that follows the target stops at the sensor's
  edge, and the line says so.
- **Seeing**, under the Target panel, is how steady the air is as the camera sees it: the target's sharpness over the
  last three minutes, as a share of the best second in that time. The sharpness doesn't change with exposure or gain,
  so with the focus left alone what moves it is the air. **Record when steady** waits until it is up to the share
  beside it (85 % unless you change it) and then records for the Capture tab's limit (section 8); pressed again while
  it waits, it stops waiting. It starts watching afresh when the camera, the frame or the focus changes, and needs a
  few seconds before it says anything.
- While something runs by itself (the exposure being set, centring, waiting for steady air, a sequence), a strip
  under the header says what, with a **Stop** that ends it (a hold stays on: its own button turns it off).
- **8-bit or 16-bit:** 8-bit is faster and is fine for planets; 16-bit keeps the camera's full range (the Moon, the
  Sun, faint moons).
- **Keep settings per target and filter**, at the foot of the camera's settings: when ticked, the gain, the exposure
  and the camera's other settings are remembered for each target with each filter, and the frame's size for each
  target. Picking Jupiter with the red filter (in the boxes at the top, by the wheel turning, or from a script) then
  puts back what Jupiter in red was last used with. Not during a recording: the change waits until it has ended.
- **Settings**, on the rail's Cameras page, has the rest: white balance, USB traffic, offset, and whatever else
  the camera offers.

Watch the histogram: the **clipped %** figure under it should be zero or close to it on the bright parts of the planet.
The live view's stretch doesn't change the recording; it's only for your eyes.

In the live view: the mouse wheel zooms, dragging pans, **F** fits the image to the window, **1** shows it pixel for
pixel, **C** toggles a crosshair.

## 3. Collimate (Collimate tab)

Do this on a bright star, before focusing, whenever the telescope has been moved or handled.

1. Put a bright star in the middle of the view and defocus until it's a ring 40–100 pixels across.
2. Tick **Analyse the live view.** SlopCap measures how far the shadow of the secondary mirror sits from the centre of
   the ring, as a percentage of the ring's radius, and draws an arrow.
3. Turn the secondary screw toward the arrow (the ring's thin side), a little at a time. Re-centre the star after
   each turn.
4. Stop when the offset is under 2 % (the dashed line on the chart), which is good for most Schmidt-Cassegrains.

## 4. Focus (Focus tab)

With an electronic focuser, SlopCap finds the best focus for each colour separately: on a colour camera the red,
green and blue images don't come to focus at exactly the same place, and SlopCap tells you by how much.

1. **Connect the focuser:** click **Focuser** in the rail. Its page is laid out like a camera's area: a box listing
   the focusers that can be chosen, the refresh button, and **Connect**. Pick yours and press Connect (the tabs'
   Focuser panels have a **Connect** for the chosen one too); with **Connect at start** ticked, SlopCap connects it by
   itself next time. SlopCap drives these itself, with nothing else installed, or reaches one through INDI:

   | Focuser | Spec |
   |---|---|
   | ZWO EAF, on this computer's USB (Windows, Linux) | `eaf` (`eaf:1` for the second one) |
   | myFocuserPro2 controllers, which is what the Gemini EAF is, on a serial port | `myfp2:COM6`, `myfp2:/dev/ttyUSB0` (`gemini:PORT` is the same) |
   | MoonLite, and the many focusers that speak its protocol, on a serial port | `moonlite:COM6` |
   | QHY Q-Focuser, on its USB serial port | `qfocuser:COM6` |
   | the focuser on an INDI server | `indi` (the server set on the page), `indi:HOST:PORT` |
   | a simulated focuser, to try things out | `sim` |

   (The specs are what `--focuser` takes on the command line.) The box lists the focusers that were found first: an
   EAF is, by itself. Under a line across the list are the ways to a focuser that can't be looked for: the INDI
   server's, each maker of serial focusers, and the simulated one. A serial focuser can't be found because SlopCap
   doesn't write to a port to see what is on it: pick its maker, and two more boxes appear under the first, for the
   **port** (this computer's serial ports, or *Network address…* with a field for the address) and the **speed**
   (*Usual speed* is 9600). No port is picked for you, and until you pick one there is nothing to connect. What you
   chose stays chosen. A focuser belongs to one program at a time: if N.I.N.A., an ASCOM driver or the maker's own
   program has it, disconnect it there first. When a focuser doesn't open, the reason is written in red under the
   box. Under the box are the focuser's facts (state, position, range, temperature, firmware) and its settings. For an
   EAF these include the ones kept in the focuser itself (maximum step, reverse direction, beep, its own backlash),
   which are written to it as you change them.

   On that page, set the **backlash** (about 600 steps for a Gemini EAF) and the **final approach**, the direction
   every move finishes in, so that it always takes up the slack the same way; SlopCap does this itself for every
   focuser, so the EAF's own backlash can stay at 0. The first move after connecting overshoots even toward that
   direction, since which way the gears sit isn't known yet. An INDI focuser whose USB drops out is reconnected by
   itself once it's back; one SlopCap drives itself is closed with a message, and Connect opens it again. The same
   page graphs the focuser's own temperature probe over the last hour, where its driver reports one, with the
   temperature now as a number: focus shifts as the telescope cools, so a fall of a degree or two since the last
   sweep is a reason to run another.
2. **Watch the live sharpness bars** (R, G, B) while you nudge the focuser with the ± step buttons (or type a
   position under them and press **Go to**); the tick on each bar is the best seen so far. **STOP**, above them,
   halts the focuser at once (and ends a sweep where it is). The focuser's position, STOP and step buttons are on
   every tab (Capture and Focus in the side column, Collimate and ADC at the bottom of the right one), and all of
   them work the same focuser.
3. **Run a sweep:** from the Capture tab's focuser panel, under the sharpness bars, or on the Focus tab. Run from
   Capture, the window stays on the live preview and the curves come in over its corner; the Focus tab (**Sweep
   settings, curves →**) has the rest of the settings, which both share. **Coarse ±1500** or **Fine ±350**
   sets the range around the focuser, and the range then follows the focuser wherever it goes, so it's always centred
   on where you are now. Set From or To yourself and the range stays put until you pick a preset again. Then **Run
   sweep**. SlopCap moves the focuser through the range, scores every frame and fits a curve per colour. If the
   sharpest position is still at one end when the range is done, the sweep **carries on past that end**, 3 positions
   at a time (up to twice the range again), until the curve comes down on both sides of its peak. Then it **goes to
   the best focus** for the colour chosen under Focus on (both are check boxes under the settings; without them the
   sweep covers exactly the range and stops at its last position).
4. **Read the result:** the chart shows sharpness against position for each colour; the table gives each colour's
   best position and how far it is from green. Choose what to focus on (**Green**, **Luminance-weighted**,
   **Balanced**, **Red** or **Blue**) and press **Go to**. Several sharpness measures are computed on the same frames;
   **Which metric is tightest** shows which one agreed with itself best on this sweep.

The camera stays in view on the Focus tab: the top of its left column shows the target close up, or the whole frame
with the box focus is scored in (**Target** / **Frame**); double-click it for the full preview. The other way round,
while a sweep runs (and after it), its curves show small in a corner of the preview on the other tabs: click them for
the Focus tab, or × to hide them until the next sweep.

With a Sony camera, or a Nikon's test pictures, every frame is a picture taken on purpose: a sweep takes one at each
position (see [A Sony camera, for focusing](#a-sony-camera-for-focusing) and [A Nikon DSLR](#a-nikon-dslr)).

With the focal ratio (**Options → Optics**) and the focuser's microns per step (**Focuser → Focuser step**) entered,
the chart also shows the critical focus zone: how far you can be from perfect focus before it shows. Each sweep's
numbers are saved as a CSV file in the recording folder.

## 5. Line up the colours (ADC tab)

Low in the sky the air acts like a weak prism: it lifts a planet's blue image a little above its red one, so the
planet has a blue fringe on top and a red one underneath, and the detail smears. An **ADC** (atmospheric dispersion
corrector: two prisms with levers, between the telescope and the camera) pushes the colours back together. The ADC
tab measures where the red and blue images sit from the green one, live, with a colour camera.

![The ADC tab on Jupiter before correcting: red and blue 2.2 px apart](images/jupiter-adc.png)

1. Centre the planet and set both ADC levers to **zero**.
2. Press **Remember uncorrected.** The dashed line on the plot is now the direction the ADC has to correct along.
3. Rotate the whole ADC in its holder so the levers are **level with the horizon**.
4. Spread the levers evenly, a little at a time, until the two arrows over the planet (from the green image to the
   red one and to the blue one, drawn twenty times longer than they are) shrink to nothing and the reading turns
   green.
   The big number is how far red is from blue; **Red from green** and **Blue from green** say which of them is off,
   and the plot shows both, with the dotted line between them.

The status line says what to do next. **Under-corrected** means spread the levers further. **Over-corrected** means
red and blue have crossed, so close them a little. **The ADC is turned** means what's left points across the dashed
line, so rotate the ADC itself, not the levers. Correct again every half hour or so as the planet climbs or sinks.

With **Options → Site** and a planet in **Target** (or a connected mount), the tab also shows how much dispersion the
air causes at the planet's altitude right now. With **Options → Optics → Focal length**, it shows the readings in
arcseconds as well as pixels. Uncorrected, the measured dispersion should come close to that figure; well over it
usually means the focal length in Options is wrong.

## 6. A live stack, and two cameras on a binocular (Live stack tab)

A single frame of a planet is noisy, and the air has bent and blurred it. The **Live stack** tab adds the frames up as
they arrive, the way a stacking program does after the night: every frame is centred on the planet (so drift and
shake are gone), its parts are moved back to where the air took them from, and the mean of the last few seconds is
sharpened. The result is a steady, clean, detailed picture that follows the planet live, good for showing on a
screen or a wall (**F11**, full view).

With one camera, that is all it does: the tab shows that camera's live stack.

With a **binocular telescope** (two telescopes side by side) and a camera on each, it makes one picture of the two.
The usual pair is a colour camera on one side and a mono camera behind a red or near-infrared filter on the other:
the seeing blurs infrared light less, so the mono side has the finer detail and the colour side has the colours.

1. Connect the first camera as usual (the rail's Cameras page, or `--camera`).
2. On the same page, in **Camera 2 · binocular (optional)**, pick the second camera from the box (its last line,
   **Replay a recording…**, plays a `.ser` file over and over as the second camera) and press **Connect**, or start
   SlopCap with `--camera2`. Its exposure, gain and other controls are in that area's Settings. The Live stack tab says how it is
   doing. It is only stacked, never recorded; **Record** still records the first camera.
3. Wait a few seconds. Each camera's frames go into a stack of their own, since the two telescopes look through
   different air. SlopCap then finds how the two pictures lie against each other (their sizes, a rotation, a shift)
   from the planet's edge and markings, and says so under the stack's controls.

The picture takes its colours and its tones from the colour camera, and only fine detail from the mono camera. That
matters: in infrared Jupiter's Great Red Spot is pale and its blue-grey festoons are dark, and a picture that simply
took its brightness from the infrared camera would show them that way.

On the right:

- **Fused / Compare / Colour / Mono:** the picture; each camera's newest frame, as the camera gives it, beside the
  picture; each camera's stack alone, sharpened by its own blur. **Compare** is also where the second camera's own
  view is: it shows the cameras' frames before there is a planet to stack, so use it to bring the planet into the
  second telescope's camera.
- **Detail from the mono camera:** how much of the fine structure comes from the mono camera instead of the colour one.
  "Fine" is measured against the mono camera's blur, not in pixels: with a long focal length or poor seeing, where
  the mono camera's stack has the planet's edge spread over more than about 9 px, the structure that comes from it is
  coarser to match.
  On a planet whose detail looks alike in both cameras' bands (Saturn's rings are the same in every colour), going
  above 50 % gives more of the mono camera's sharpness.
- **Sharpen:** wavelet sharpening. SlopCap measures how blurred each camera's stack is from the planet's edge (the one
  feature whose true shape it knows) and sharpens each to suit: more, and at coarser scales, in poor seeing; less in
  good; a picture sampled far finer than its blur (the edge spread over 20 px or more) has its finest pixel-scale
  noise left alone. 100 % is that amount, 0 % none, 200 % twice. It comes in over the first seconds, as the stack deepens and its
  noise goes. **Blur at the limb**, under **Stacks**, shows what was measured, in pixels, for each camera: with a
  colour camera in worse seeing than the mono one, the two numbers are far apart, and that is when the second camera
  adds most.
- **Brightness:** the picture's display gamma (1.4 unless you change it).
- **White balance:** red and blue against green. **Balance on the planet** sets them so the whole disc averages grey,
  which is close for Jupiter and Saturn and wrong for Mars.

On the left, **The last 5 s / 10 s / 20 s** sets how far back the stack reaches: longer is cleaner and sharper, shorter
follows changes sooner (a planet's rotation starts to smear its detail after about a minute at long focal lengths, so
20 s is safe). **Start again** empties the stacks, for after refocusing or moving the telescope.

Each camera's stack takes a few milliseconds per frame on a thread of its own. A camera that delivers frames faster
than that has some left out of the stack (the tab shows the share that went in); the recording still gets every frame.

## 7. Name the target

The **Target** list names your recordings. Leave it on **Auto** and SlopCap works out what it's looking at from the
image and the clock: Saturn by its rings, the Moon by its shape at tonight's phase, Mars, Jupiter, Uranus and Neptune
by size, colour and how dark the edge of the disc is. It never asks the mount. The Target panel says what it decided
and why; when it can't decide, it says what's left ("Moon or Jupiter") and recordings are named "Target" until it can.

Two settings help it a lot, both in the rail's **Options**: **Optics → Focal length** (with the camera's pixel size
this gives the image scale, so a planet's size in pixels means something) and **Site** (latitude and longitude, so it
knows what's above the horizon: [Before you start](#before-you-start-the-site-and-tonight) says how to find them).

Pick the target yourself when you know better; the name can't change during a recording either way. **Filter** adds
the filter to the file name (L, R, G, B, IR, CH4, UV): `2026-10-17-0315_4-L-Saturn.ser`.

With a **filter wheel** (a ZWO EFW; not yet on a Mac), click **Filter wheel** in the rail, pick the wheel in the box
(it lists the wheels found on this computer and, under a line, a simulated one to try things out; the button beside
it looks again) and **Connect**. With nothing picked, Connect opens the first wheel found. The page has a button per
slot, which turns the wheel there, and the slots' names, typed in place and kept for that wheel. The **Filter** box
then lists those names and turns the wheel too.

Under the slots are the two things N.I.N.A.'s own ZWO driver offers. **Turn one way only (unidirectional)** makes
every move go the same way round, so a filter lines up the same whichever slot the wheel came from (no slack between
them, and flats that match the lights), at the cost of longer moves. The wheel forgets it when it is let go of, so
SlopCap keeps it for that wheel and sets it each time it connects. **Calibrate** has the wheel turn to find its slots
again, then go back to the filter it was on: for a wheel that skips or misses slots, or leaves a filter off-centre
(on a 7-slot EFW it takes about half a minute). The usual cure is both: tick one way only, then Calibrate.

## 8. Record

Press **Record** (Ctrl+R, Cmd+R on a Mac). Press again to stop, or set a **Limit** and SlopCap stops by itself: after
a time (30 s to 10 min), after a number of frames (1,000 to 20,000), or, with **Other…**, after any number of seconds
or frames you type. Use **Folder…** to choose where recordings go.

Each recording is a SER video named like WinJUPOS expects, from the time at the middle of the recording and the
target: `2026-10-17-0315_4-Saturn.ser`. Next to it, a `.txt` file lists the camera settings, the focuser position and
the mount's coordinates. Every frame carries its own timestamp.

Keep an eye on **dropped** in the bottom bar. Frames dropped by the camera usually mean the USB link is busy (lower USB
traffic, or a smaller ROI); frames dropped by the disk mean the disk can't keep up (a faster disk or a smaller ROI).

### Keeping only the sharpest frames (the seeing gate)

Lucky imaging stacks a few hundred of a recording's sharpest frames and never uses the rest. With the seeing gate on,
SlopCap scores every frame as it arrives and writes only those at least as sharp as the best share of the last few
seconds: `set FrameGate=25/5` keeps the sharpest 25 % of each 5 seconds (`FrameGate=25` takes 5 s; `FrameGate=off`
writes every frame again). The bar rolls with the recording, so it follows the seeing, haze and the target's height
without a threshold to set, and nothing is held back in memory; the first 20 frames are always written.

The score is the fine-detail one of the Focus tab (the squared Laplacian over the squared signal) on the whole frame
binned 2x2, which a stacker's own frame ranking follows closely. The limit counts the frames the camera delivers, so
`limit 50` or `RecordFrames=3000` sets the pool the gate chooses from. The `.txt` file says `FrameGate=`, and
`Delivered=` and `Gated=` beside `Frames=` (what was written). As a guide for the Moon: a 50 s pool kept at 25 %
wrote 700 to 900 frames, and the best 600 of those were as good as the best 600 of the whole pool to within half a
percent.

## 9. The mount (optional)

The **Mount** panel on the right shows where the telescope points and what it's doing, and looks the same whatever
the mount. **N**, **E**, **W** and **S** nudge it: with **Speed** on *Guide pulse*, each tap sends a guide pulse of
the chosen length to bring the planet back into the ROI; with one of the mount's own speeds picked, it moves while
you hold the button. **Stop** halts every motion. What only some mounts have shows only on those: **Park** (it asks
first), **Unpark**, **Start tracking** and **Stop tracking**, and **Tracking rate** with the rates that mount has
(lunar for the Moon, solar for the Sun).

**Going to a body.** Under the tracking rate, a box lists the Moon and the planets with how high each stands now
(with the site entered in Options; one below the horizon is listed but can't be picked). Pick one and press **Go
to**: the mount slews there and tracks, at the lunar rate for the Moon where it has one. The strip under the header
says where it is going, and its **Stop** halts the slew. How close it lands depends on the mount's own alignment and
on its clock and site. When the body is in the camera and centred, **Sync** tells the mount that it points at it
now (it asks first), and the next gotos land truer. The Tonight and Sky pages have **Go to** too, and on the Sky
page a bright star can be picked, gone to and synced on: handy for focusing, or to sync near a planet that is hard to
find in a small field.

**A body's own motion.** The planets and the Moon move against the stars, the Moon by half a degree an hour. On a
mount that can track a little faster or slower than a rate (OnStepX), the tracking rate's list has **The body's own
motion**: the mount then follows the body picked in the box, and SlopCap keeps its rates up to date every half
minute. Picking one of the mount's own rates ends it. With **Hold** (section 2) on top, what is left of the drift
is taken out by looking at the picture.

**Mount** in the rail has the rest, in three columns across its page: the connection (which mount, Connect at start,
Connect and Disconnect), the mount's own settings where SlopCap can change them (OnStep), and the log (every command
SlopCap sent the mount and every reply and error). When something goes wrong, the Mount panel says so in red with a
**Log** button that opens the page. Two ways to reach the mount:

- **Through INDI**, with a mount driver running on the same INDI server as the focuser (for a Meade LX200,
  `indi_lx200classic`). Leave the Mount page's **Driver** on *INDI server's mount*.
- **Directly**, with nothing else installed: SlopCap has its own drivers for the common protocols. Pick the mount's
  kind in the Mount page's **Driver** and its serial port in **Port** (the box lists this computer's ports), and
  tick Connect at start. Under the port, a second box has the **speed** (*Usual speed* suits most; an OnStep on
  230400 baud is picked there). For a mount on the network, the port box's last line, *Network address…*, shows a
  field for its name or address (OnStep's Wi-Fi, a Sky-Watcher's own Wi-Fi at `192.168.4.1`).
  SlopCap never picks a port for you, and writes to none before you connect. Or start SlopCap with `--mount SPEC`,
  the driver and the port with a colon between:

  | Mount | Spec |
  |---|---|
  | Meade LX200, Autostar, Audiostar, LX200GPS, on a serial or USB cable | `lx200:COM3`, `lx200:/dev/ttyUSB0` (it asks which) |
  | OnStep or OnStepX, on USB or Bluetooth (it finds the speed) | `onstep:COM6`, `onstep:/dev/ttyUSB0` |
  | OnStep over its Wi-Fi | `onstep:tcp://192.168.0.1` (port 9999 unless you add `:PORT`) |
  | Celestron, through the hand controller | `nexstar:COM4` |
  | Sky-Watcher, through the SynScan hand controller | `synscan:COM4` |
  | Sky-Watcher on its own motors: the mount's USB port, an EQDIR cable, or its Wi-Fi | `skywatcher:COM5`, `skywatcher:udp://192.168.4.1` |
  | Sky-Watcher through the SynScan app (phone, tablet or PC) | `synscan-app` (this computer) or `synscan-app:udp://HOST` |
  | A simulated mount, to try things out | `sim` |

  On a Mac the serial port is `/dev/cu.usbserial-…` (or similar). Serial ports take `@BAUD` when the mount isn't at
  its usual speed (`lx200:COM3@19200`). `lx200` asks the mount which kind it is; `lx200-classic`, `lx200-meade` or
  `lx200-onstep` skip the question. `slopcap --list-mounts` prints the specs and the computer's serial ports. The port
  belongs to SlopCap while it's connected, so close any other program using it (an INDI server, by contrast, can be
  shared). Mounts without guide pulses of their own (the LX200 Classic, the
  hand controllers) get timed slow moves instead. A Sky-Watcher on its own motors needs Options → Site to know where
  it points, starts from its home position (pointing at the pole, counterweights down), and a sync on a known object
  puts it right. These drivers are written from the makers' published protocols and tested against simulations of
  them. The OnStep driver has been tried on an OnStepX 10.25a (a JTW Trident P75); the others not yet on a real mount
  (through INDI, the LX200 has).

  **OnStep** has a driver of its own (`onstep:`), which knows more of it than `lx200:` does. It tries 9600, 230400,
  115200, 57600, 38400 and 19200 baud until the mount answers (or give it one: `onstep:COM6@230400`). The panel shows
  the pier side, *at home*, and the mount's own faults in words ("at the meridian limit", "a motor fault"). The pad
  offers OnStep's ten speeds, 0.25× to its maximum. On connecting, SlopCap compares the mount's clock with the
  computer's and its site with Options → Site, and says so when they differ: a clock an hour out is usually the UTC
  offset after a change to or from daylight saving. Starting tracking is checked: after a soft reset an OnStep can
  say it tracks at a rate of 0, and SlopCap gives it its rate back. On OnStep the rate a move uses is also the rate
  PHD2's guide pulses go at, so SlopCap puts the mount's own rates back when the move ends. **The mount's own settings**, on the rail's
  Mount page, set what you'd otherwise set in OnStep's web server or app: site, elevation, UTC offset and
  the clock (from this computer, in one go), tracking rate and refraction compensation, horizon, overhead and
  meridian limits, automatic flips and the preferred pier side, guide-pulse and goto speeds, backlash, the buzzer,
  and the park position. These change the mount itself, so nothing is written until you press **Apply changes**, and
  then only what you changed. The log, beside them, has every command SlopCap sent the mount and every reply and error.

### Polar alignment by drift (Align tab)

A polar axis that is a little off makes whatever the mount tracks wander slowly north or south: fine for a few
seconds of video, but it walks the planet out of a small frame over a night, and it is what Hold and the guide
pulses spend their time correcting. **Align** (under Set up in the rail) measures how far off the axis is from that
wander, the drift method, which needs no view of the pole.

It needs the mount connected (SlopCap's own connection, which takes guide pulses: the first time it learns which way
north is in the picture by pulsing the mount, centring the target as it goes), the **Site** and the **Focal length**
in Options (the drift is measured in arcseconds), a target in the frame (a planet, the Moon or a bright star), the
mount tracking at the **sidereal** rate, and Hold off.

1. Point near the **meridian** (within two hours of it), not far from the celestial equator. The right column says
   where the mount points and what a measurement there tells (*near the meridian: a measurement here tells the
   azimuth*). Press **Measure the drift**: SlopCap watches the target for the time chosen (two minutes unless you
   pick another; longer tells a smaller error from the seeing's jitter), then says how fast it drifted and what to
   do: *The polar axis points about 8′ east of the pole: turn the mount's azimuth so that it moves west by about
   10′, then measure again.*
2. Point three to nine hours **east or west** of the meridian, above 15° (lower, the air bends the light by an
   amount that changes as the target moves). Measure again: this one tells the altitude (*too low: raise it by
   about 5′*).
3. Repeat both until the drift is too small to tell from the seeing (*No drift in declination that the seeing
   doesn't hide*).

The graph on the right is the target's place north and south at each look, with the straight line through them.
A planet's or the Moon's own motion against the stars is taken out (unless the mount already follows it: *The body's
own motion* as the tracking rate); for the Moon that is most of what is seen, so a bright star or a planet does the
job better. The rule behind it: on the meridian, a target drifting south means the axis points east of the pole;
in the east, a target drifting south means the axis is too low, and in the west too high (in the southern
hemisphere north and south change places). An axis 1′ off makes a target drift 0.26″ a minute.
`slopcap ctl drift [seconds=120]` does the same from a script.

## 10. Sequences (Sequence tab)

**Sequence** (under Image in the rail) records a set of filters by itself, and the set again as often as asked: the
timed colour sets that WinJUPOS derotates, or one filter over and over for a time-lapse. Its left column is the plan,
its right column how the run is going; the live view stays in the middle.

- **Filters:** a row per recording: the filter (the connected wheel's; without a wheel the one row records with
  whatever the Filter box at the top says), and how much, in **frames** or **seconds**. **Add a filter** adds a row
  for the wheel's next filter; **One per slot** makes a row for each of the wheel's filters, with the first row's
  amount; **×** takes a row out.
- **Rounds:** how many **times through** the list, and **a round every** so many seconds from one round's start to
  the next's (*back to back*: the next begins as the last ends). With four filters of 60 seconds and a round every
  five minutes, each set of four is a minute's colour picture and there is one every five minutes.
- **Before each recording:** the wheel turns, and then, as ticked: the target is centred (where the frame can move,
  by moving the frame, with the mount, or not), the **exposure** set for a peak of so much of full scale, a **focus**
  sweep run around where the focuser is (range, step, frames at each position), and the exposure checked again.
  After the first round the exposure and focus found for each filter are put back rather than found again, which
  takes a moment rather than a minute and keeps a round's timing; **Exposure and focus anew each round** finds them
  every time. **Wait for steady air to record** waits, before each recording, for the seeing to come up to the level
  set beside **Record when steady** on the Capture tab (five minutes at most).

Under the plan, what it comes to: how many recordings, how much disk, how long. **Run the sequence** checks that the
filters are on the wheel, that the focuser is there if it is to focus, and that the frames fit on the disk with 10 GB
to spare, and then goes; the button is then **Stop the sequence**, and the strip under the header says where it is
("round 2 of 4 · R (2 of 4) · focusing"). Each recording is listed on the right as it is saved, named after its
filter. Stopped, the recording under way is kept. A sequence a script started (`slopcap ctl sequence`) shows here
too, with the same Stop. The plan is remembered.

### Mosaics of the Moon and the Sun (Mosaic tab)

At a long focal length the Moon or the Sun is larger than the frame. **Mosaic** (under Image in the rail) records it
in tiles: the mount goes to each in turn, waits for the picture to settle, and records, and a stitching program
(Microsoft ICE, or AutoStakkert!'s and PIPP's helpers) puts the stacked tiles together afterwards.

Before you start: the mount connected and aligned well enough that a go-to lands within a fraction of a tile (a sync
on the Moon helps), the **Site** and the **Focal length** in Options (they give the disc's size and the field), the
frame as it will be recorded (its size is the field), and the camera square with the sky, its long side east-west
(or tick **Camera turned a quarter** for its long side north-south).

- **Body:** the Moon or the Sun (the Sun asks first about the solar filter).
- **Overlap:** how much of the field neighbouring tiles share (20 % unless you change it): stitching needs some to
  match them.
- **Each tile:** so many frames or seconds. **Settle:** seconds after each slew before recording.

The right column shows the tiles over the disc as they are now (north up, east to the left), numbered in the order
they will be taken: the northern row first, each row the other way from the last, and only tiles with some of the
disc in them. Under the plan: how many tiles, the field, and about how long and how much disk. **Run the mosaic**
goes; while it runs the tile under way is lit, the strip under the header says where it is, and each tile's
recording is listed as it is saved. The recordings are named after their tile (`…-Moon-tile03.ser`), and each
`.txt` says which tile it is, its row and column, and how far it is from the disc's centre. Before each tile the
mount goes to where the body's centre is at that moment plus the tile's offset, so the body's motion during the
mosaic doesn't open gaps, and it tracks at the lunar or solar rate where the mount has one.
`slopcap ctl mosaic Moon frames=500` does the same from a script.

## 11. Guiding with PHD2 (optional)

SlopCap can guide by itself with the second camera ([section 12](#12-plate-solving-and-guiding-with-the-second-camera-optional)).
If you already guide with [PHD2](https://openphdguiding.org) (a guide scope or an off-axis
guider, PHD2's own camera, star and calibration), SlopCap can watch it and tell it what to do, so you needn't switch
windows to see whether the star is still held or to start guiding again after a slew. **Guiding** in the rail is
the page for it.

**In PHD2, before the first time:**

- **Tools → Enable Server** has to be ticked. PHD2 remembers it. This is the one thing SlopCap needs switched on;
  without it SlopCap says *PHD2 isn't running on …, or its server is off*.
- PHD2 has to be running with its equipment profile chosen, and its equipment connected (**Connect Equipment**, the
  plug at the bottom left of PHD2's window). SlopCap doesn't connect PHD2's camera or mount: while they aren't
  connected, the page says so and **Start guiding** stays grey.
- For the page to show arcseconds, PHD2 has to know its own image scale: the guide scope's focal length and the
  guide camera's pixel size, in the profile (PHD2's new-profile wizard asks for both). Without them SlopCap shows
  pixels, as PHD2 itself then does.
- PHD2 on another computer: that computer's firewall has to let PHD2's port (4400) in. Windows asks about it the
  first time PHD2 opens its server; say yes for your own network.

**Connecting.** The field at the top says where PHD2 is: `localhost:4400` for a PHD2 on the same computer, which is
what it holds until you type something else. For another computer type its name or address (`192.168.1.20`); the
port after the colon is only needed when it isn't 4400. A second PHD2 running on the same computer has 4401, a third
4402. Press **Connect**. If it doesn't connect, the line under the field says why in
plain words. **Connect at start** connects when SlopCap starts; PHD2 has to be running by then, as SlopCap tries
once. A dot on the rail's Guiding entry shows the connection.

SlopCap never reconnects by itself. If PHD2 is closed or the network drops, the page says so (*PHD2 on … closed the
connection*), the buttons go grey, and **Connect** connects again when PHD2 is back. **Disconnect**, or closing
SlopCap, leaves PHD2 doing whatever it was doing: guiding goes on.

**What the page shows:**

| | |
|---|---|
| **State** | what PHD2 is doing, in its own terms: Stopped, Star selected, Looping, Calibrating, Guiding, Star lost, Paused; with *settling* while it waits for the star to steady |
| **PHD2 version**, **Profile** | which PHD2 and which of its equipment profiles |
| **Equipment** | whether PHD2's camera and mount are connected |
| **Lock position** | where on the guide camera PHD2 holds the star, in pixels |
| **Star SNR** | the guide star's signal-to-noise ratio in the last frame |
| **Pixel scale** | the guide camera's image scale as PHD2 works it out, or *Not known to PHD2* |
| **RMS RA**, **RMS Dec**, **RMS total** | how much the star wandered over the graph's steps, in arcseconds with the pixels in brackets (pixels alone without a pixel scale) |

**The buttons** are grey whenever they would do nothing:

- **Start guiding**: PHD2 starts taking frames, picks a guide star, calibrates if it has no calibration for this
  mount (a few minutes, the first time), guides, and waits until the star is steady. The line under the buttons
  follows it and ends with *Settled: guiding is steady*, or with PHD2's reason why not.
- **Stop**: PHD2 stops guiding and stops taking frames. It keeps its star, so Start guiding picks up again.
- **Pause** and **Resume**: PHD2 goes on watching the star but sends the mount nothing, for a moment when its
  corrections would do harm (the tube being touched, a cloud passing over the star).
- **Dither**: PHD2 moves the place where it holds the star by a random few pixels and settles there. **Dither
  by** is the most it moves (PHD2 multiplies it by its own dither scale); **Dither in RA only** keeps the move to
  one axis. PHD2 refuses a dither while an earlier one is still settling, so the button is grey until then.

The three settle numbers go with Start guiding and Dither: PHD2 calls guiding steady once the star has stayed
within **Settle within** pixels of its place for **Settle for** seconds, and gives up after **Settle timeout**
seconds. SlopCap keeps these, the dither's size, the address and Connect at start for the next time.

**The graph** shows the last hundred guide steps: the star's distance from its place in RA (blue, solid) and in
Dec (red, dashed), the newest step at the right, zero in the middle. The axis fits the steps (±0.5, ±1, ±2, ±4, …)
and says its scale at the left, in arcseconds or pixels. The **RMS** in its corner and in the facts is counted the
way PHD2's own graph counts its "RMS error": the scatter about the mean over those hundred steps, leaving out the
steps taken while PHD2 was settling after a start or a dither. With PHD2's graph set to 100 points the two should
agree.

**What else the page tells you.** When PHD2 loses the guide star the page says so once, with PHD2's reason (*low
SNR*, *low mass*: usually cloud, or the star has drifted off), and again when the star is back. Messages PHD2
puts up in its own window (*PHD2 says: …*) are passed on, and so is PHD2's answer when it refuses something. The
same lines go to SlopCap's status bar, so you see them from the Capture tab as well.

The link is written from PHD2's published protocol and tested against a simulation of it; it has not yet been
tried with a real PHD2.

## 12. Plate solving, and guiding with the second camera (optional)

Both work with the **second camera** (the one on the Cameras page below the first, as for Binocular mode): a guide
scope's, a finder's or a short refractor's. Both need the **plate-solving stars**: in **Options → Catalogues**,
**Download** fetches Tycho-2 (2.5 million stars, one file of 82 MB from astrometry.net) once, checks it and keeps it.
The first solve after that spends a few seconds making its index (about 100 MB of memory, and as much on disk, kept
beside the download); at each start after, it is read back in a tenth of a second. **Delete** removes both.

**Plate solve** (Equipment in the rail) works out where a camera points from the stars in its picture. Pick the
camera (the second, usually; the main one too, if its field is wide enough), then **Solve**: it takes the camera's
next frame, finds its stars and matches them with the catalogue's. **Solve and sync** then tells the mount it
points there, so that its go-tos land from then on. The page shows the centre (J2000, and of date as the mount
has it), the scale in arcseconds a pixel, the angle (the picture's up, from north through east; *mirrored* when it is
the sky seen in a mirror, as through a diagonal), the field, how many stars matched and how closely, how far the
mount was off, and how long it took. Pictures from about 0.4° to 20° across solve; a narrower field needs fainter
stars than Tycho-2 has.

It is fast when it knows roughly where to look: with **Look near where the mount points** ticked and a mount
connected, and a scale to go on (the second telescope's focal length there, the main one's in Options, or the
scale of the camera's last solve, which is kept), a solve takes a few hundredths of a second. Knowing nothing, it
tries the whole sky, usually in well under a second; a hint that is wrong only costs that. A solved scale is also
the guider's pixel scale.

**Narrow fields** (a long-focus telescope's: an SCT at 3 m gives a 13′ field, at f/6.3 about 23′) need fainter stars
than Tycho-2 has. **Download narrow-field stars here**, on the Plate solve page, fetches astrometry.net's index files
(built from ESA's Gaia DR2 and Tycho-2) for the main camera's field, around where the mount points: each file is one
of the sky's 48 parts at one quad size, and a field needs three sizes (about 100 to 180 MB a part), so a few targets'
worth is a few hundred MB. They are kept, listed in **Options → Catalogues** under *Narrow-field stars*, and deleted
there. With them, frames from an SCT at 1.7 and 3 m (0.46″ and 0.26″ a pixel) solved in under a hundredth of a second,
told where or not.

**Both cameras: the offset, and centring.** With the second camera's scope riding on the main telescope, **Solve
both** solves the second camera, then the main one near it, and keeps where the main camera's middle falls on the
second camera's picture (and the angle between them). From then on a solve of the second camera, wide and easy, says
where the main camera points: the page shows it as *Main camera at*, and **Solve and sync** syncs the mount there,
whatever is (or isn't) in the main camera's own picture (a planet's small field has no stars to solve). **Centre**,
with a target typed beside it (*M27*, *Jupiter*, *Vega*, or a place such as *19h 59m 36s +22 43 16*), sends the
mount there and solves (the second camera if the offset is known, else the main one); if the main camera's middle is
further from the target than *Within*, it syncs the mount where it really points and sends it again, up to five
times. Solve both again after moving either camera on its scope.

**Guiding with the second camera.** On the **Guiding** page, **Guide with: the second camera** shows SlopCap's own
guider in PHD2's place (the choice is kept). It works as PHD2 does:

- **Loop** takes frames and picks a guide star: the brightest that isn't clipped, well clear of the noise and the
  edges; or click a star in the picture.
- **Calibrate** sends west and east, then north and south pulses (after a few north ones that only take up Dec's
  slack), to learn how the star moves for each. The calibration is kept for the next time, with the declination
  and the side of the pier: at another declination RA's rate is scaled, and after a meridian flip both are turned
  round. **Forget calibration** after moving the camera on its scope.
- **Guide** calibrates first if there is no calibration, then corrects each frame's offset of the star: a share
  of it (the aggressiveness), RA's smoothed with the last correction, nothing under the minimum move, no pulse
  longer than the longest, and Dec one way at a time (it switches only when the star has gone the other way for
  three frames, by more than seeing moves it). A pulse's effect is judged on a frame taken after it ended.
- **Pause** watches without sending; **Dither** moves where the star is held by up to *Dither by* pixels (*in RA
  only* if ticked) and waits until it has stayed within *Settle within* for *Settle for*.

The facts give the guide star and its SNR, the lock position, the calibration (how fast the star moves for each axis
and which way, and how far from square the two came out), and the RMS in RA, Dec and both, in arcseconds once the
second camera has been plate solved. The graph is the same as PHD2's. The guide camera's exposure and gain are set
on the Cameras page, like the second camera's other controls.

Plate solving has been checked on N.I.N.A.'s frames of several targets (1.5° fields at 1.8″ a pixel, and 13′ and 23′
fields through an SCT: each solved, knowing nothing, in under 0.02 s) and on made-up skies; Solve both, Centre and the
guider against simulated mounts and cameras. None of it has yet moved a real mount.

## Afterwards

- **Session** in the rail lists the recordings in the recording folder, newest first: when, target, filter, frames,
  length, frame rate, dropped frames, size, exposure and gain, read from the `.txt` beside each. Dropped frames and a
  recording that ended with an error show in red. Click one to see its notes in full. It shows tonight's (since
  noon) unless you pick the last week's or everything; **Open the folder** opens it in the system's file manager.
  Nothing on the page changes a file.
- Stack the recordings as usual (AutoStakkert!, PSS…). The `.txt` files keep what you used.

  ![Craters along the Moon's shadow line in the south, their floors still dark](images/moon-terminator.jpg)

  *What can come of it: the southern Moon on 16 December 2026, recorded with SlopCap through L, R, G and B filters, then
  stacked and sharpened in other software.*

- `slopcap-diag --png OUT/ *.ser` (built from the source, not in the downloads) stacks the best frames of each
  recording and reports how good the optics and the night were: colour dispersion, edge sharpness per colour and
  side, halo, jitter.
- Every run of SlopCap writes a **session log** of the whole night; see [Files, settings and logs](files-and-logs.md).

## Keyboard and mouse

| Key | Does |
|---|---|
| Ctrl+R (Cmd+R) | start / stop recording |
| F11 (Mac: Ctrl+Cmd+F) | full view: the live view over the whole screen; Esc leaves |
| F | fit the image to the window |
| 1 | 100 %: one camera pixel per screen pixel |
| C | crosshair on / off |
| mouse wheel / drag | zoom / pan the live view |
| right-click | **Centre ROI here** |

## Starting SlopCap from a command line

Everything is in the window, but SlopCap can also be started ready to go, which is handy for scripts and shortcuts:

| Option | Does |
|---|---|
| `--camera SPEC` | connect at start: `asi`, `asi:1`, `qhy`, `playerone`, `touptek`, `mallincam`, `sony`, `nikon` (a Nikon's live view), `nikon-stills` (its test pictures), `sim:FILE.ser` (replay), `sim-loop:FILE.ser` (replay forever) |
| `--out DIR` | recording folder |
| `--record` | start recording as soon as the camera is connected |
| `--focuser SPEC` | connect the focuser: `eaf`, `myfp2:PORT`, `moonlite:PORT`, `qfocuser:PORT`, `sim`, or `HOST:PORT` / `indi:HOST:PORT` for the one on an INDI server ([section 4](#4-focus-focus-tab)) |
| `--list-focusers` | print the focusers found and the specs for this computer's serial ports, then quit |
| `--sweep` | with `--focuser`: run a focus sweep once the focuser is ready (`--sweep-range STEPS`, `--sweep-step STEPS`, `--sweep-frames N`) |
| `--mount SPEC` | drive the mount with SlopCap's own driver ([section 9](#9-the-mount-optional)) |
| `--list-mounts` | print the mount specs and this computer's serial ports, then quit |
| `--camera2 SPEC` | the Live stack tab's second camera, on a binocular's other telescope (the same specs) |
| `--tab capture` / `focus` / `collimate` / `adc` / `align` / `livestack` / `sequence` / `mosaic` | open on this tab (`binocular` still opens the Live stack) |
| `--pane tonight` / `sky` / `framing` / `cameras` / `wheel` / `focuser` / `mount` / `guiding` / `platesolve` / `session` / `options` | open this page of the rail |
| `--wheel SPEC` | open the filter wheel: `efw`, `efw:1`, `sim:5` (`--list-wheels` lists them) |
| `--serve`, `--connect HOST` / `auto` | share the camera, or watch another SlopCap ([remote viewing](remote-viewing.md)) |
| `--fullscreen` | start in full view |
| `--window WxH` | window size |
| `--software-preview` | draw the live view in software, as SlopCap does by itself without OpenGL 3.3 (Remote Desktop) |

`slopcap --help` lists every option, including the ones for scripts and tests; `slopcap --version` says which
SlopCap it is. These two and the `--list-…` options print on the console and open no window, so they work over ssh
too. (On Windows, in PowerShell, pipe them to `Out-String` to see them.)

## Running SlopCap from a script

A script (or another program) can work one running SlopCap through a whole session: no new SlopCap for each step, and
no clicking in the window.

**`slopcap ctl COMMAND`** does something to the SlopCap that is running and prints its answer as one line of JSON. It
returns when the thing is done: the wheel in place, the focuser arrived, the sweep over, the recording saved.

```
slopcap --camera qhy --wheel efw --focuser eaf --out D:\moon --require camera,wheel,focuser
slopcap ctl wait camera,wheel,focuser
slopcap ctl set Slots=L,R,G,B Gain=60 Target=Moon Roi=1408x1408
slopcap ctl filter R
slopcap ctl sweep range=150 step=15 frames=30
slopcap ctl expose 0.8
slopcap ctl centre
slopcap ctl record frames=3334
slopcap ctl quit
```

Or the whole night's set in one line, each filter centred, exposed, focused and recorded in turn:

```
slopcap ctl sequence L:10000,R:3334,G:3334,B:3334 level=0.8 sweep=150/15/30
```

| Command | Does | The answer has |
|---|---|---|
| `status` | nothing | the camera with its controls and ROI, the recording, the wheel, the focuser, the mount, free disk |
| `set NAME=VALUE ...` | each in order, as below; stops at the first that can't be done | `at`: the one that failed |
| `filter NAME` or a slot's number | turns the wheel | `filter`, `slot` |
| `wheel [calibrate] [oneway=on\|off]` | the wheel's state; turning one way only, on or off; a calibration run (a ZWO EFW's), answered when the wheel is back on the slot it was on | `slot`, `filter`, `oneWay`, `canCalibrate`, `calibrating` |
| `focus POSITION`, `+N`, `-N` | moves the focuser | `position` |
| `sweep [range=N] [step=N] [frames=N]` | a focus sweep around where the focuser is, ending at best focus. The window shows the Focus tab meanwhile, then the tab it was on, unless you chose one yourself | `position`, `message` |
| `roi WxH`, `WxH+X+Y`, `full` · `bits 8` | the format | `roi`, `bits` |
| `record frames=N` and / or `seconds=S` | records that much | `recording`: `file` and `path` as saved, `frames`, `seconds`, `fps`, `droppedCamera`, `droppedDisk` |
| `record start` · `record stop` | | `stop`: the same |
| `measure [frames=N]` | looks at the next frames | `peak`, `background`, `clipped` (0 to 1 of full scale), `target`, `cut`, `disc`: `x`, `y`, `radius`, `lit`, how far it is from the middle (`dx`, `dy`), where it is on the sensor; and `centre`: where the target is for centring and the hold, which is the disc's centre or, for a target whose outline is no circle (Saturn in its rings), the middle of its lit part |
| `expose [LEVEL]` | sets the exposure so that the brightest part is at LEVEL of full scale (0.8), never above 2 s unless `max=` microseconds says so. When it can't, because the picture doesn't follow (nothing in the frame) or the light keeps changing, it leaves the best exposure it found and says which, or puts back one it had raised. It waits for frames that show each new exposure, which some cameras send up to 2 s late | `value`, `peak`, `clipped` |
| `centre` · `centre by=mount` · `centre by=auto` | brings the disc to the middle of the frame: by moving the frame on the sensor, or the mount with guide pulses (auto: the frame where it can move, else the mount) | `dx`, `dy` left; `roi`, or `pulses` and `seconds` |
| `goto NAME` · `goto ra=HOURS dec=DEGREES` | sends the mount to a body (Moon, Mars, Jupiter, Saturn, Uranus, Neptune) or a place of date, and answers when it is there. Refused below the horizon (with the site set), and while parked | `to`, `ra`, `dec`, `altitude`, `seconds` |
| `sync NAME` · `sync ra=HOURS dec=DEGREES` | tells the mount that it points at that body (or place, of date) now | `body`, `ra`, `dec` |
| `track on` · `off` · `sidereal` · `lunar` · `solar` · `target [body=NAME]` | tracking on and off, the mount's rates, or a body's own motion followed (where the mount can); alone, says how it tracks | `tracking`, `rate`, `following` |
| `hold on` · `hold off` · `hold` | keeps the target in the middle from now on (`by=auto`, `roi` or `mount`; `tolerance=` pixels; `period=` seconds between looks); alone, says how it is doing. Answered at once, or after the mount has centred the target once to learn its pulses | `holding`, `by`, `state`, `dx`, `dy`, `corrections` |
| `sequence L:10000,R:3334,G:3334,B:3334` | for each filter: the wheel, centre, expose, a focus sweep, expose, centre, record that many frames (`R:30s`: that many seconds); the list as many times as `rounds=` | `filters`: for each its `exposure`, `peak`, `focus` and `recording` |
| `mosaic Moon` · `mosaic Sun sun=yes` | the disc in tiles: the mount to each, a recording of each (`overlap=0.2`, `frames=N` or `seconds=S` a tile, `settle=3`, `turned=yes`) | `tiles`: for each its `row`, `column`, `east`, `north`, `ra`, `dec` and `recording` |
| `drift [seconds=120] [every=2]` | drift alignment: watches the target's drift in declination and says how far the polar axis is off and which way to turn it ([Align](#polar-alignment-by-drift-align-tab)) | `northRate` (″ a minute), `rateError`, `hourAngle`, `altitude`, `place`, `east` or `low` (arcminutes), `azimuthTurn`, `advice`, `points` |
| `gate [level=0.85] [wait=600] [frames=N] [seconds=S]` | waits until the air is steady (the seeing up to that share of the last minutes' best) and then records that much, else for the Capture tab's limit | `seeing`: the share it began at, and `recording` |
| `solve [camera=main\|second] [sync=yes]` | plate solves that camera's next frame ([section 12](#12-plate-solving-and-guiding-with-the-second-camera-optional)), and syncs the mount there with `sync=yes` | `raDeg`, `decDeg` (J2000), `scale` (″ a pixel), `angle`, `mirrored`, `widthDeg`, `heightDeg`, `matched`, `rmsArcsec`, `starsFound`, `findSeconds`, `solveSeconds`, `blind` |
| `guide [loop\|calibrate\|start\|stop\|pause\|resume\|dither [pixels=N]]` | SlopCap's own guider on the second camera; answered at once | `state`, `paused`, `settling`, `calibrated`, `star`, `lock`, `rmsPx`, `frames` and `processed` since it last started, `processMs` and `processMaxMs` (its time per frame) |
| `stop` | ends whatever is running: a sequence, a sweep, a recording (which is saved). A hold stays on | |
| `limit SECONDS` · `limit 5000f` · `target NAME` · `slots A,B,C` · `out DIR` | the recording limit by time (0: none) or by frames, the names, the folder | |
| `wait camera,second,wheel,focuser,mount [seconds=S]` | waits until those are connected (20 s); `second` is the second camera | |
| `snapshot FILE` | a picture of the window | |
| `quit` | saves, stops a sweep and puts the focuser back, closes | |

- `set` takes camera controls by their names on the Cameras page (`Gain`, `Exposure` in microseconds, ...) and
  `Record`, `RecordFrames`, `Limit`, `FrameGate` (the seeing gate: `25/5`, `25` or `off`; section 8), `Filter`, `Roi`,
  `Bits`, `Focus`, `Target`, `Slots`, `Out`, `Site` (a saved site's name, or `LAT,LON`). `--set
  NAME=VALUE@SECONDS` takes the same names when SlopCap is started.
- A recording asked for by its frame count ends at that count; the Capture tab's limit does not cut it short.
- `measure`'s disc is the whole Moon's or planet's, from the circle of its limb: a crescent's centre is the Moon's
  centre, not the middle of the lit part. `peak` is the level the brightest 0.01% of the pixels reach, so a hot pixel
  does not count.
- `centre` needs a frame smaller than the sensor (`roi 1408x1408`) and moves it; near the sensor's edge it says it
  cannot follow. `centre by=mount` needs the mount on SlopCap's own connection (`--mount`), and that it takes guide
  pulses: it first pulses east and north to see which way the picture moves, then corrects, looking again at least
  every 10 seconds; `tolerance=8` (pixels) and `seconds=180` (the longest it may take) can be given. At a guide rate of
  half the sidereal rate the picture moves about 7 arcseconds a second.
- `sequence` takes `level=0.8` (`0`: leave the exposure), `sweep=150/15/30` (range, step, frames; `off`: no
  focusing), `centre=roi`, `mount` or `off` (unless said: the frame follows the disc when it is smaller than the
  sensor), `reserve=10` (GB), `rounds=N` (times through the list), `every=SECONDS` (from one round's start to the
  next's), `again=yes` (each round finds exposure and focus anew; else the first round's are put back) and
  `steady=0.85` (each recording waits for steady air, as `gate` does; `steadyWait=300` seconds at most). A filter
  `-` asks for none: the Filter box is left as it is. Before anything moves it checks the filters are on the wheel and that the frames fit
  on the disk with the reserve left. It carries on if the script that asked goes away; `slopcap ctl status` shows
  `running` (the filter, the step), and `slopcap ctl stop` ends it. If a step fails it stops there and says which
  (`at`).
- A recording is renamed to its mid-time when it ends. The answer and the log's `record: saved` line have the name
  it kept.
- The exit code is 0 when done, 1 when refused or failed (`"ok": false` and `"error"` say why), 2 when no SlopCap is
  running.
- `ctl` works from another session of the same user on the same computer (over ssh, say). Nothing listens on the
  network: it is a local socket only this user's programs can open.
- A SlopCap started with `--settings DIR` is reached with `slopcap ctl --settings DIR ...`.
- On Windows, in PowerShell, pipe the answer to see it: `slopcap ctl status | Out-String`. Quote anything with a
  comma in it (`slopcap ctl wait 'camera,wheel'`, `slopcap ctl set 'Slots=L,R,G,B'`): PowerShell splits a word at its
  commas, and SlopCap then gets two.

**One SlopCap at a time.** Starting SlopCap while one is running does not open a second window that finds the camera
taken: the running one comes to the front and is given the new launch's options (`--camera`, `--set`, `--pane`, ...).
`--new-instance` opens another anyway; give it its own `--settings DIR`.

**For a run nobody watches:**

| Option | Does |
|---|---|
| `--require camera,wheel,focuser,mount` | quit with exit code 3 unless each of these connects within 20 s, or as soon as one fails (a serial port another program holds, say) |
| `--quit-after SECONDS` | quit then; the exit code is 1 if the camera did not open, a `--set` could not be done or a recording failed |

With either, nothing waits for a click: what would be a box goes to the footer and the log. Quitting in the middle of
a focus sweep, from `ctl quit`, `--quit-after` or the window's close button, first stops the sweep and waits for the
focuser to be back where it was.
