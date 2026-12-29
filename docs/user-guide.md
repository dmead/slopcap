# User guide

This guide follows a night of imaging from start to finish: planning, connecting the camera, collimating, focusing and
recording. You need an astronomy camera from ZWO, QHY, Player One, ToupTek or MallinCam. An electronic focuser, a filter
wheel and a mount are optional.

**Contents**

- [The screen](#the-screen)
- [Before you start: the site, and tonight](#before-you-start-the-site-and-tonight)
- [1. Connect the camera](#1-connect-the-camera)
- [2. Get a good image](#2-get-a-good-image)
- [3. Collimate](#3-collimate-collimate-tab)
- [4. Focus](#4-focus-focus-tab)
- [5. Line up the colours](#5-line-up-the-colours-adc-tab)
- [6. Live stack](#6-live-stack-live-stack-tab)
- [7. Name the target](#7-name-the-target)
- [8. Record](#8-record)
- [9. The mount](#9-the-mount-optional)
- [10. Sequences and mosaics](#10-sequences-sequence-tab)
- [11. Guiding with PHD2](#11-guiding-with-phd2-optional)
- [12. Plate solving, and guiding with the second camera](#12-plate-solving-and-guiding-with-the-second-camera-optional)
- [Afterwards](#afterwards)
- [Keyboard and mouse](#keyboard-and-mouse)
- [Command line](#starting-slopcap-from-a-command-line) and [scripts](#running-slopcap-from-a-script)

## The screen

![SlopCap's main window on the Capture tab, playing back a recording of the Moon](images/capture.png)

- **Top bar:** the **Target** and **Filter** used to name recordings, **⇄ Remote** for [remote
  viewing](remote-viewing.md), and the connected camera. Click the camera's name to open the Cameras page.
- **Left menu:** every tab and page, in the order you'd use them during a night. The other SlopCap documents call this
  menu "the rail".
  - **Plan:** **Tonight**, **Sky** and **Framing**.
  - **Equipment:** **Cameras**, **Filter wheel**, **Focuser**, **Mount**, **Guiding** and **Plate solve**. A green dot
    means connected.
  - **Set up:** **Collimate**, **ADC**, **Focus** and **Align** (polar alignment).
  - **Image:** **Capture**, **Live stack**, **Sequence** and **Mosaic**.
  - **Review:** **Session**, a list of your recordings.
  - **Options:** your telescope's optics, your site, and optional downloads.
- **Camera column (left):** gain, exposure, region of interest (ROI), bit depth, and the **Record** button.
- **Live view (middle):** the toolbar above it sets the zoom, stretch, colour, overlays and preview frame rate. The
  preview shows 30 frames a second unless you change it. Recordings always keep every frame. Below the live view are the
  histogram, sharpness, colour dispersion and frame size.
- **Telescope column (right):** the target, the seeing, the focuser, the mount, and a histogram of the camera's raw
  values.
- **Bottom bar:** the camera's frame rate, dropped frames (this should stay at 0), recording speed and free disk space.

The Set up and Image entries are tabs, which keep the live view in the middle. The rest are pages, which fill the
window. To close a page, click its menu entry again or click a tab.

There are no Save or OK buttons for settings. A change takes effect immediately, or when you press Enter if you are
typing in a box, and SlopCap remembers it.

When SlopCap starts, a small window explains the Collimate, ADC and Live stack tabs. Tick **Don't show again** to stop
it appearing. **How this works**, at the top of each of those tabs, opens it again.

## Before you start: the site, and tonight

### The site

SlopCap needs to know where you are to work out what is in the sky. Set your site once, in **Options**.

The easiest way is to copy it from a map:

1. Click **Open Google Maps**.
2. Right-click the place you observe from, then click the coordinates at the top of the menu to copy them.
3. Go back to SlopCap and click **Use these**.

You can also type **Latitude** and **Longitude** yourself. South and west are negative.

**Coordinates or a map address** accepts any of these. Press Enter after typing or pasting:

- decimal degrees: `40.7128, -74.0060` or `40.7128° N 74.0060° W`
- degrees, minutes and seconds: `40°42'46"N 74°00'22"W`
- a page address from Google Maps, OpenStreetMap, Bing Maps or Apple Maps. For a short link such as `maps.app.goo.gl/…`,
  open it in a browser first and copy the full address.

SlopCap never looks up your location itself.

**Saved sites.** To save a site, type a name in **Site name** and press **Save site**. Choose it from **Saved site** to
switch to it. **Remove** deletes the chosen site, and **Show this site on the map** opens a map so you can check it.

### Tonight

**Tonight** shows what is worth imaging. At the top are sunset, the hours of darkness, sunrise and the Moon's phase.
Below is a row for the Moon and each planet, in the order they reach their highest point. Each row shows:

- its size, brightness and phase, and how far Saturn's rings are open.
- its height through the night. **Green marks the best time to image it.** The white line is now.
- when it rises or sets.
- **the longest recording you should make** before the planet's rotation blurs the detail. This needs the focal length
  and focal ratio in Options.
- whether it is low enough for an ADC to help.
- for **Jupiter**, when its moons and their shadows cross the disc, and when the **Great Red Spot** is in the middle.
  The spot drifts, so these times become less accurate as its last measured position gets older. The row gives the date
  of that measurement.
- for **the Moon**, the craters and mountains near the terminator, where shadows show them best.

**Target** makes that body the target for your recordings. **Go to** sends the mount there. **Night before** and **Night
after** show other nights.

<sub>Green covers the time when you look through at most a tenth more air than at the planet's highest point. For a
planet that climbs to 60°, that means above 52°. For one that only reaches 30°, it means above 27°.</sub>

### Sky

**Sky** is a chart of the whole sky above your site. It works without an internet connection, but it needs your
[site](#the-site).

**Download the stars first.** They are not included with SlopCap. Go to **Options → Catalogues** and press **Download**
(about 6 MB). You only need to do this once. Without them, the chart shows only the Sun, the Moon and the planets.

![The Sky page before dawn, with Jupiter selected](images/sky-page.png)

The chart shows the sky as you'd see it lying on your back, with **north at the top and east on the left**. The middle
is straight overhead and the edge is the horizon. The two faint circles are 30° and 60° above the horizon, and the
dashed line is the ecliptic, which the planets follow.

- The **green reticle** is where the mount is pointing.
- The **amber ring** is your target.
- The **white ring** is the object you selected.

Scroll to zoom, drag to move, and double-click to see the whole sky again. Point at an object to see its name, or click
to select it. You can only select stars that have a name or designation.

The right-hand column has:

- **Time:** move the slider to see the sky at any time tonight. **Now** returns to the present.
- **Show:** turn constellation lines, names and other markings on or off.
- **Picked:** the selected object's position and brightness. For the Sun, the Moon and planets, it also shows when they
  next rise, set and cross the meridian.
- **Go to** and **Sync:** send the mount to the object, or tell the mount it is pointing at it now. Centre the object in
  the camera before you sync. Both always use the object's position now, even if the chart is showing another time. The
  object must be above the horizon.
- **Set as target:** make the Sun, the Moon or a planet your target.

A bright star near your planet is useful for focusing, collimating, or syncing the mount before you go to the planet.

**Accuracy.** Planets are accurate to arcseconds. Star positions don't include the stars' own movement since the year
2000. For most stars that is a few arcseconds, but Arcturus is off by about 1′, Sirius and Procyon by about 0.5′, and
Rigil Kentaurus by more than 1.5′. Don't use those four for a precise sync. Altitudes ignore refraction, which raises
objects at the horizon by about half a degree.

**Star data.** The chart has 8,876 stars, down to magnitude 6.5. The stars, designations and constellations come from
d3-celestial by Olaf Frohn (BSD license), which uses the XHIP catalogue, based on ESA's Hipparcos mission. Star names
come from the International Astronomical Union (Creative Commons Attribution). Check that these terms suit your use
before you download.

### Framing

**Framing** shows a picture of your target with your camera's frame drawn on it, at the right size and angle. Use it to
check what will fit before you move the mount.

- **The Moon** is NASA's colour map, shown with tonight's phase and tilt. The dark side is dim rather than black, so you
  can frame areas that will be lit later.
- **The Sun** is today's picture from NASA's Solar Dynamics Observatory, including today's sunspots. **Load again** gets
  a newer one.
- **Planets and stars** are shown on a picture from the DSS2 sky survey. SlopCap draws the planets, and Jupiter's four
  largest moons, where they are now. Ignore any planets in the survey picture itself, because it is decades old.
- **Galaxies, nebulae and clusters** are also shown on the DSS2 survey, with an outline from the catalogue.

**The frame.** SlopCap works out the frame's size from the camera's pixel size and the focal length in Options. You can
show the area you are recording or the **Whole sensor**.

- **Angle** is the direction of the top of the picture: 0 is north and 90 is east. Type it, or press **From the mount**
  if SlopCap has already learned it. It learns the angle when you use Centre, Hold or Align.
- **Drag the frame** to position it. Drag anywhere else to move the picture, scroll to zoom, and double-click to see
  everything.
- **On the target** puts the frame back in the middle. **Where the mount is** moves it to where the mount is pointing.
- **Go to the frame** sends the mount there. The frame's position is relative to the target, so it stays on the same
  crater as the Moon moves. The mount then tracks at the lunar or solar rate, if it has one.
- **Show the mosaic's tiles** draws the tiles from the Mosaic tab.

**Deep sky that fits** lists up to 20 galaxies, nebulae and clusters that suit your frame tonight. Each one fills
between a fifth and nine tenths of the frame, and is at least 30° up for an hour or more of darkness. Click one to frame
it, or point at it for details.

- **Fills** is how much of the frame it takes up. **↻** means it only fits if you turn the camera. Point at it to see
  the angle.
- **Up** is how long it is above 30° in the dark.
- **Galaxies**, **Nebulae** and **Clusters** filter the list.

The list is chosen from 287 well-known objects in the OpenNGC catalogue, including the Messier and Caldwell lists. Long
exposures often show more than the catalogue's outline, so leave some room around faint objects.

**Internet use.** SlopCap downloads the pictures when it first needs them, then keeps them. The Sun's picture is
replaced after an hour. No information about you is sent. A request for a sky picture only contains the position in the
sky. If you untick **Images from the internet**, SlopCap draws simple versions instead.

## 1. Connect the camera

1. Click **Cameras** in the left menu.
2. Under **Camera 1 · capture**, choose your camera from the list. If you have just plugged it in, press the refresh
   button.
3. Press **Connect**.
4. Click **Capture** to see the live view.

SlopCap remembers the camera and its settings for next time.

**If the camera won't connect,** the reason appears in red under the list. The usual cause is that another program, such
as N.I.N.A. or SharpCap, is using it. Disconnect it there and try again. If the camera isn't listed, see
[Troubleshooting](troubleshooting.md#the-camera-isnt-in-the-list).

The page also shows the camera's details, such as its sensor, frame rate and temperature. A dash means the camera
doesn't report that value. **Settings** has every control the camera offers. A graph shows the sensor temperature for
the last hour, and the cooler's power if it has one.

**Camera 2 · binocular (optional)** connects a second camera. You can use it for a [live stack](#two-cameras) or for
[plate solving and guiding](#12-plate-solving-and-guiding-with-the-second-camera-optional).

**No camera?** Choose **Replay a recording…** at the bottom of the list to play a `.ser` file as if it were a camera.
This is a good way to learn SlopCap indoors.

### A Sony camera, for focusing

You can use a Sony mirrorless camera, such as an a6000, to **focus only**. SlopCap takes test pictures and measures
their sharpness. It can't record video from the camera.

> **SlopCap hasn't been tried with a real Sony camera yet.** It has been tested with a simulated one, based on two test
> runs of the probe program on a real a6000. In those runs the camera connected and took a picture, but the picture's
> download failed. SlopCap now tries to recover from that. If you have a Sony camera, please [run the
> probe](#the-sony-probe) first and send its report.

**Set up the camera before you connect it:**

- **USB:** set **MENU → Setup → USB Connection → PC Remote**.
- **Mode dial:** turn it to **M** so SlopCap can set the shutter speed and ISO.
- **No lens attached:** set **MENU → Custom Settings → Release w/o Lens → Enable**, or the shutter won't fire.
- **Lens attached:** set it to manual focus.
- **Power:** use a full battery or the mains adapter. Test pictures drain the battery quickly.
- **Picture quality:** any setting works. SlopCap switches RAW to Fine JPEG while it is connected, then switches it
  back.

The camera appears in the list as, for example, `sony:0 ILCE-6000`.

**If Windows doesn't find the camera:**

- Close Imaging Edge and the Photos app's import window.
- Run the probe. It tells you what is wrong and how to fix it.
- The usual fix is in Device Manager. Find the camera and choose Update driver → Browse my computer → Let me pick →
  Portable Devices → **MTP USB Device**.
- Windows "N" editions need the Media Feature Pack first.
- A camera set to use the WinUSB driver with Zadig also works.

**If Linux says the camera is in use,** unmount it in the file manager or run `gio mount -u gphoto2://*`.

**Using it:**

- SlopCap takes one picture after another while the camera is connected, and shows each one in black and white. A
  24-megapixel picture takes about a second to download from an a6000. **Interval**, in Settings, adds a pause between
  pictures.
- **Disconnect the camera when you finish focusing.** Every picture wears the shutter.
- **Exposure** and **ISO** use the nearest value the camera has. Some cameras, including the a6000, can only change one
  step at a time, so a big change can take several seconds.
- **To focus by hand,** turn the focuser and watch the sharpness bar.
- **To focus automatically,** run a [sweep](#4-focus-focus-tab). It takes one picture at each position. It ignores any
  picture taken while the focuser was moving.
- Sharpness is measured for the whole picture, not for each colour.
- If the camera stops responding, SlopCap reconnects and tries again. After three failures in a row it stops and tells
  you why.

#### The Sony probe

`slopcap-sonyprobe` is a separate program that checks what your camera can do. Download
`slopcap-sonyprobe-windows-x64.zip`, or `slopcap-sonyprobe-linux-x64.zip` for Ubuntu 22.04 or newer and WSL. Each zip
has a README.

The probe takes one picture, and changes the shutter speed and ISO by one step and back. It saves the picture and a
report, `sonyprobe-<camera>-<time>.txt` and `.json`. The report doesn't include the serial number. If it can't find a
camera, the report explains what Windows found and what to do.

### A Nikon DSLR

A Nikon DSLR on USB appears as two cameras. You can use one at a time:

- **Live view**, such as `nikon:0 D5100 live view`, gives small, compressed video. It is good for finding, centring and
  focusing on a planet, and you can record it.
- **Test pictures**, such as `nikon-stills:0 D5100 test pictures`, takes full-size pictures for focusing only.

> **SlopCap hasn't been tried with a real Nikon camera yet**, only with a simulated one. It was written for the D5100
> first. If you have a Nikon, please [run the probe](#the-nikon-probe) first and send its report.

**Your pictures are safe.** SlopCap never deletes anything from the memory card or formats it. It tells the camera to
keep test pictures in its internal memory instead of on the card. If a camera can only save to the card, SlopCap refuses
to use it. If a camera ignores the instruction and saves a test picture to the card, SlopCap stops after that picture
and leaves it there.

**Set up the camera before you connect it:**

- **Mode dial:** turn it to **M**.
- **Image quality:** JPEG, size L. Basic is the fastest. NEF + JPEG works but is slow, and NEF alone doesn't work.
- **Focus:** manual.
- **Long exposure noise reduction:** off, or long exposures take twice as long.
- **No memory card:** set **Slot empty release lock → Enable release**. On a D5100 this is in the Custom Settings, under
  f Controls.
- **Live view timer:** set it to the longest time. On a D5100 this is Custom Settings → c Timers/AE lock → **Auto off
  timers** → Custom → Live view.
- **Power:** use a full battery or the mains adapter.

**If the camera isn't found,** close Nikon's own programs (Camera Control Pro, NX Studio, Nikon Transfer) and the Photos
app's import window, then run the probe. If Linux says the camera is in use, unmount it in the file manager or run `gio
mount -u gphoto2://*`.

**Using live view:**

- The picture is black and white, and about 640 pixels wide on a D5100, as far as we know.
- **Zoom**, in Settings, uses the camera's own magnification. 0 shows the whole frame. Use the highest level for
  focusing on a planet. The camera zooms in on its focus point, which you move with the multi selector.
- **Exposure** and **ISO** may not change the brightness of live view. Many cameras like the D5100 choose the brightness
  themselves in M mode. If yours does, switch to P, S or A and use **Compensation** instead. For a bright planet, set it
  well below zero and use spot metering.
- **Aperture** appears if the lens supports it.
- The camera turns live view off when its timer runs out or the sensor gets warm. SlopCap turns it back on, after a
  minute if the camera is too warm. If that doesn't work, SlopCap stops and tells you why.
- The mirror stays up until you disconnect.

**Using test pictures:**

- SlopCap takes one picture after another while the camera is connected. Each takes a second or two to download.
  **Interval**, in Settings, adds a pause.
- **Disconnect the camera when you finish focusing.** Every picture wears the mirror and shutter.
- A sweep takes one picture at each position. It ignores any picture taken while the focuser was moving.
- Sharpness is measured for the whole picture, not for each colour.

#### The Nikon probe

`slopcap-nikonprobe` is a separate program that checks what your camera can do. It isn't on the Releases page yet, so
you need to build it from source.

The probe tries live view at each zoom level, changes the shutter speed and ISO by one step and back, and takes one test
picture. It saves the pictures and a report, `nikonprobe-<camera>-<time>.txt` and `.json`. The report leaves out the
serial number and any text stored in the camera, such as the owner's name. The probe never writes to the memory card or
deletes anything. If it can't find a camera, the report explains what Windows found and what to do.

## 2. Get a good image

**Exposure.** Short exposures of a few milliseconds freeze the seeing. **Auto** finds the exposure that puts the
brightest part of the target at 80 % of full scale. The number under the slider is the fastest frame rate that exposure
allows. The actual frame rate is in the bottom bar.

**Gain.** The buttons under the slider are good starting points for your camera:

- **Unity:** one electron per step
- **Low noise:** the lowest read noise
- **Max DR:** the most dynamic range
- **HCG:** where the camera's high-conversion-gain mode turns on

**ROI (region of interest).** A planet only fills a small part of the sensor. Recording a smaller area gives a faster
frame rate and smaller files. Choose a size from the list, then right-click the planet and choose **Centre ROI here**.
You can also type the width, height and position.

**8-bit or 16-bit.** 8-bit is faster and is fine for planets. 16-bit keeps the camera's full range, which helps with the
Moon, the Sun and faint moons.

**Check the histogram.** The **clipped %** below it should be close to zero. The stretch only changes what you see on
screen, not the recording.

**Other camera settings,** such as white balance, USB traffic and offset, are under **Settings** on the Cameras page.

**Keep settings per target and filter.** Tick this to have SlopCap remember the gain, exposure and other camera settings
for each target and filter, and the frame size for each target. When you choose that target and filter again, it
restores them. It never does this during a recording.

### Keep the target in the frame

**Centre the target** moves the planet to the middle once. **Hold** keeps it there.

- If the ROI is smaller than the sensor, SlopCap moves the ROI. Otherwise it moves the mount with guide pulses.
- During a recording, Hold always uses the mount.
- The first time it uses the mount, SlopCap sends a few test pulses to learn which way the picture moves.
- Hold checks every two seconds, and corrects when the target has drifted by more than 4 % of the frame's shorter side.
- Without a mount that accepts guide pulses, Hold stops when the ROI reaches the edge of the sensor.

Hold is not precise guiding. It only stops the planet leaving the frame, and your stacking software does the fine
alignment. It ignores small declination errors if correcting them would mean reversing the mount's gears.

### Wait for steady air

**Seeing** shows how sharp the target is now, compared with the best second in the last three minutes. Changing the
exposure or gain doesn't affect it. It starts again if you change the camera, frame or focus.

**Record when steady** waits until the seeing reaches the level beside it (85 % unless you change it), then records up
to your [limit](#8-record). Press it again to cancel.

When SlopCap is doing something by itself, a strip at the top of the window says what. **Stop** ends it. To end a hold,
use the **Hold** button.

## 3. Collimate (Collimate tab)

Collimate before you focus, whenever the telescope has been moved or handled.

1. Centre a bright star and defocus it until it is a ring 40 to 100 pixels across.
2. Tick **Analyse the live view**. SlopCap measures how far the secondary mirror's shadow is from the centre of the
   ring, and draws an arrow.
3. Adjust the secondary's screws a little at a time, to move toward the arrow (the thin side of the ring). Centre the
   star again after each change.
4. Stop when the offset is below 2 %, the dashed line on the chart. That is good enough for most Schmidt-Cassegrains.

## 4. Focus (Focus tab)

A telescope rarely focuses red, green and blue at the same point. With an electronic focuser and a colour camera,
SlopCap finds the best position for each colour.

### Connect the focuser

1. Click **Focuser** in the left menu.
2. Choose your focuser. A ZWO EAF is found automatically. For a focuser on a serial port, choose its make, then its
   **port** and **speed**. *Usual speed* is 9600.
3. Press **Connect**. Tick **Connect at start** to connect automatically next time.
4. Set the **backlash** (about 600 steps for a Gemini EAF) and the **final approach**, which is the direction every move
   finishes in. SlopCap handles backlash for every focuser, so leave the EAF's own backlash at 0.

| Focuser | Command-line name |
|---|---|
| ZWO EAF on USB (Windows and Linux) | `eaf` (`eaf:1` for the second one) |
| myFocuserPro2, including the Gemini EAF, on a serial port | `myfp2:COM6`, `myfp2:/dev/ttyUSB0` (or `gemini:PORT`) |
| MoonLite and compatible focusers, on a serial port | `moonlite:COM6` |
| QHY Q-Focuser, on its USB serial port | `qfocuser:COM6` |
| A focuser on an INDI server | `indi` (the server set on the page), `indi:HOST:PORT` |
| A simulated focuser, for trying things out | `sim` |

Use the command-line name with [`--focuser`](#starting-slopcap-from-a-command-line).

- SlopCap never searches serial ports or chooses one for you, because writing to the wrong port could disturb another
  device.
- Only one program can use a focuser at a time. If it won't connect, close N.I.N.A., ASCOM or the maker's software. The
  reason appears in red.
- Settings stored in an EAF itself, such as maximum step, reverse and beep, are changed as soon as you edit them.
- The first move after connecting overshoots on purpose, to take up any slack.
- If an INDI focuser's USB connection drops, SlopCap reconnects when it comes back. For other focusers, press
  **Connect** again.
- The page graphs the focuser's temperature, if it has a sensor. Focus shifts as the telescope cools, so refocus after a
  change of a degree or two.

### Focus by hand

Use the step buttons, or type a position and press **Go to**. Watch the **R**, **G** and **B** sharpness bars. The mark
on each bar is the best so far. **STOP** halts the focuser immediately. These controls are on the Capture, Focus,
Collimate and ADC tabs.

### Run a focus sweep

A sweep moves the focuser through a range of positions, measures the sharpness of each colour, and goes to the best one.

1. Choose **Coarse ±1500** or **Fine ±350** steps. The range is centred on the focuser's current position. You can type
   your own **From** and **To** instead.
2. Press **Run sweep**. You can also start a sweep from the Capture tab.
3. Read the chart. It shows a sharpness curve for each colour. The table shows each colour's best position and how far
   it is from green.
4. To focus somewhere else, choose **Green**, **Luminance-weighted**, **Balanced**, **Red** or **Blue** and press **Go
   to**.

If the sharpest position is at the end of the range, the sweep continues until sharpness falls again. It can go as far
as twice the range beyond either end. You can turn this off, along with going to the best focus, in the boxes under the
settings.

**Which metric is tightest** compares several ways of measuring sharpness, and shows which gave the most consistent
result.

The chart can also show the critical focus zone, which is how far you can be from perfect focus before it matters. Enter
your focal ratio in **Options → Optics** and the microns per step in **Focuser → Focuser step**.

Each sweep is saved as a CSV file in your recording folder. While a sweep runs, its curves also appear in a corner of
the other tabs. Click them to open the Focus tab, or × to hide them.

With a [Sony](#a-sony-camera-for-focusing) or [Nikon](#a-nikon-dslr) camera taking test pictures, a sweep takes one
picture at each position and doesn't measure the colours separately.

## 5. Line up the colours (ADC tab)

When a planet is low, the atmosphere acts like a weak prism. It shifts the blue image up and the red image down, which
blurs the detail. An atmospheric dispersion corrector (ADC) has two prisms that push the colours back together. The ADC
tab measures the shift live. You need a colour camera.

![The ADC tab on Jupiter before correction, with red and blue 2.2 px apart](images/jupiter-adc.png)

1. Centre the planet and set both ADC levers to **zero**.
2. Press **Remember uncorrected**. The dashed line on the plot shows the direction to correct along.
3. Turn the whole ADC in its holder until the levers are **level with the horizon**.
4. Spread the levers evenly, a little at a time, until the two arrows disappear and the reading turns green.

The big number is the distance between red and blue. The arrows point from the green image to the red and blue ones, and
are drawn twenty times longer than the real shift.

The status line tells you what to do next:

- **Under-corrected:** spread the levers further.
- **Over-corrected:** close the levers a little.
- **The ADC is turned:** rotate the whole ADC, not the levers.

Check again every half hour or so, as the planet rises or sets.

If you have set your **Site** in Options and chosen a target, or connected a mount, the tab shows how much dispersion to
expect at the planet's height. If you have set the **Focal length**, it shows readings in arcseconds too. Before
correction, the measured value should be close to the expected one. If it is much larger, the focal length in Options is
probably wrong.

## 6. Live stack (Live stack tab)

The Live stack tab combines the last few seconds of video into one cleaner, sharper picture that updates as you watch.
For each frame, SlopCap centres the planet and corrects the distortion caused by the air. It is good for showing people
the planet on a big screen. Press **F11** for full screen.

- **The last 5 s / 10 s / 20 s** sets how much video to combine. Longer is cleaner and sharper. Shorter reacts faster to
  changes. 20 seconds is safe, because rotation only starts to blur a planet after about a minute at long focal lengths.
- **Start again** clears the stack. Use it after you refocus or move the telescope.
- **Sharpen** sets the amount of sharpening. SlopCap measures the blur at the planet's edge and adjusts the sharpening
  to match. 100 % is its recommended amount.
- **Brightness** changes the brightness of the display (gamma).
- **White balance** adjusts red and blue. **Balance on the planet** makes the average colour of the disc grey. This
  works well for Jupiter and Saturn, but not for Mars.

The live stack doesn't affect your recording. If the camera is too fast for the stack to keep up, the stack skips some
frames and the tab shows how many it used. The recording still gets every frame.

### Two cameras

With a binocular telescope and a camera on each side, SlopCap can combine both into one picture. The usual pair is a
colour camera, and a mono camera behind a red or near-infrared filter. Seeing blurs infrared light less, so the mono
camera records finer detail.

1. Connect the first camera as usual.
2. On the Cameras page, choose the second one under **Camera 2 · binocular (optional)** and press **Connect**.
3. Open the Live stack tab and wait a few seconds while SlopCap lines up the two pictures.

SlopCap takes the colour and brightness from the colour camera, and only the fine detail from the mono camera. This
keeps the planet looking natural. In infrared, for example, Jupiter's Great Red Spot is pale.

The second camera is never recorded. **Record** only records the first one.

- **Fused** shows the combined picture. **Colour** and **Mono** show each camera's own stack.
- **Compare** shows each camera's latest frame beside the combined picture. Use it to find the planet in the second
  camera.
- **Detail from the mono camera** sets how much fine detail comes from the mono camera. Above 50 % gives a sharper
  picture on planets that look similar in both cameras, such as Saturn.
- **Blur at the limb** shows how blurred each camera's stack is, in pixels. The mono camera helps most when its number
  is much lower than the colour camera's.

## 7. Name the target

The **Target** box sets the name used for your recordings.

**Auto** works out the target from the image, the date and the time. It recognises the Moon, Mars, Jupiter, Saturn,
Uranus and Neptune. The Target panel shows its choice and the reason. If it isn't sure, it lists the possibilities and
names the recording "Target". Auto works better if you set the **Focal length** and **Site** in Options. It doesn't use
the mount's position.

You can also choose the target yourself. The name can't change during a recording.

**Filter** adds the filter to the file name, such as `2026-10-17-0315_4-L-Saturn.ser`.

### Filter wheel

SlopCap supports the ZWO EFW on Windows and Linux.

1. Click **Filter wheel** in the left menu, choose your wheel and press **Connect**.
2. Type a name for each slot. SlopCap remembers the names for that wheel.
3. Press a slot's button to turn to it, or use the **Filter** box at the top of the window.

If filters don't line up the same way each time, or the wheel skips slots, use these two settings together:

- **Turn one way only (unidirectional)** always turns the wheel in the same direction. Moves take longer, but each
  filter stops in the same place. The wheel forgets this setting, so SlopCap sets it again each time you connect.
- **Calibrate** makes the wheel find its slots again, then return to the current filter. It takes about half a minute on
  a 7-slot EFW.

## 8. Record

Press **Record** or Ctrl+R (Cmd+R on a Mac). Press it again to stop.

- **Limit** stops the recording after a set time or number of frames. **Other…** lets you type your own.
- **Folder…** sets where recordings are saved.

Each recording is a SER video with a time stamp on every frame. Its name follows the WinJUPOS format, using the time at
the middle of the recording: `2026-10-17-0315_4-Saturn.ser`. A `.txt` file beside it lists the camera settings, focuser
position and mount position.

Watch **dropped** in the bottom bar:

- **Dropped by the camera:** the USB connection is too busy. Lower the USB traffic setting or use a smaller ROI.
- **Dropped by the disk:** the disk is too slow. Use a faster disk or a smaller ROI.

### Keeping only the sharpest frames (the seeing gate)

Stacking software only uses a recording's sharpest frames. The seeing gate saves disk space by writing only those
frames.

To turn it on, use a [script command](#running-slopcap-from-a-script) or the `--set` option:

| Setting | What it does |
|---|---|
| `FrameGate=25/5` | keeps frames as sharp as the best 25 % of the last 5 seconds |
| `FrameGate=25` | the same, using the standard 5 seconds |
| `FrameGate=off` | writes every frame |

The gate adjusts as the seeing changes, so there is no sharpness threshold to set. The first 20 frames are always
written.

The recording limit counts frames from the camera, not frames written. The `.txt` file gives both, as `Delivered=` and
`Frames=`, along with `Gated=` and the `FrameGate=` setting.

As an example, a 50-second recording of the Moon at 25 % wrote 700 to 900 frames. The best 600 of those were as sharp,
to within half a percent, as the best 600 from the whole recording.

<sub>Sharpness is the squared Laplacian divided by the squared signal, measured on the whole frame after 2×2
binning.</sub>

## 9. The mount (optional)

### Connect the mount

Click **Mount** in the left menu. There are two ways to connect:

- **Directly.** Choose your mount under **Driver** and its serial port under **Port**, then press **Connect**. Most
  mounts work with *Usual speed*. For a mount on the network, choose *Network address…* at the end of the port list.
- **Through INDI.** Leave **Driver** on *INDI server's mount*. SlopCap uses the mount on the same INDI server as the
  focuser.

Tick **Connect at start** to connect automatically. SlopCap never chooses a port for you.

You can also use `--mount` with one of these names:

| Mount | Command-line name |
|---|---|
| Meade LX200, Autostar, Audiostar, LX200GPS, on a serial or USB cable | `lx200:COM3`, `lx200:/dev/ttyUSB0` |
| OnStep or OnStepX, on USB or Bluetooth | `onstep:COM6`, `onstep:/dev/ttyUSB0` |
| OnStep over Wi-Fi | `onstep:tcp://192.168.0.1` (port 9999 unless you add `:PORT`) |
| Celestron, through the hand controller | `nexstar:COM4` |
| Sky-Watcher, through the SynScan hand controller | `synscan:COM4` |
| Sky-Watcher, directly by USB, EQDIR cable or Wi-Fi | `skywatcher:COM5`, `skywatcher:udp://192.168.4.1` |
| Sky-Watcher, through the SynScan app | `synscan-app` (on this computer) or `synscan-app:udp://HOST` |
| A simulated mount, for trying things out | `sim` |

- On a Mac, the serial port looks like `/dev/cu.usbserial-…`.
- To set the speed, add `@BAUD`, such as `lx200:COM3@19200`.
- `lx200` detects the type of mount. To choose it yourself, use `lx200-classic`, `lx200-meade` or `lx200-onstep`.
- `slopcap --list-mounts` lists these names and your serial ports.
- Only one program can use a serial port at a time. Several programs can share an INDI server.

> **Only the OnStep driver has been tried on a real mount** (a JTW Trident P75 with OnStepX 10.25a). The others have
> only been tested in simulation. A real LX200 has been used through INDI.

**Sky-Watcher, connected directly:** set your **Site** in Options first. Start with the mount in its home position,
pointing at the pole with the counterweights down. Then sync on a known object.

### Move the mount

The **Mount** panel shows where the telescope is pointing.

- **N**, **E**, **S** and **W** move the mount. With **Speed** set to *Guide pulse*, each press makes a small move. At
  other speeds, the mount moves for as long as you hold the button.
- **Stop** stops all movement.
- **Park**, **Unpark**, **Start tracking**, **Stop tracking** and **Tracking rate** appear if your mount supports them.

Mounts that don't accept guide pulses, such as the LX200 Classic, make short slow moves instead.

If something goes wrong, the panel shows a message in red. Press **Log** to see every command and reply.

### Go to a planet

1. Choose the Moon or a planet from the list in the Mount panel. The list shows how high each one is now. You can't
   choose one below the horizon.
2. Press **Go to**. The mount moves there and starts tracking. **Stop** at the top of the window cancels.
3. When the target is centred in the camera, press **Sync**. This makes the next move more accurate.

The [Tonight](#tonight) and [Sky](#sky) pages have **Go to** as well. On the Sky page you can also go to a bright star,
which is useful for focusing or syncing.

### Follow a moving target

Planets and the Moon move slowly against the stars. The Moon moves about half a degree an hour. On OnStepX, set
**Tracking rate** to **The body's own motion** to follow the target you chose in the list. Turn on
[Hold](#keep-the-target-in-the-frame) as well to correct any remaining drift.

### OnStep

Choose the OnStep driver rather than LX200 for an OnStep mount. It finds the connection speed by itself, and shows the
side of the pier and any faults.

When it connects, SlopCap compares the mount's clock and site with your computer's and tells you if they differ. A clock
that is an hour out usually means the UTC offset is wrong after a daylight saving change.

**The mount's own settings**, on the Mount page, include the site, clock, tracking, limits, meridian flips, speeds,
backlash and park position. These change the mount itself, so nothing is sent until you press **Apply changes**.

SlopCap also corrects two OnStep problems. After a reset, OnStep can say it is tracking when its rate is 0, so SlopCap
restores the rate. OnStep also uses the same speed for moves and guide pulses, so SlopCap restores the guide speed after
each move.

### Polar alignment by drift (Align tab)

If the mount isn't aligned with the pole, the target slowly drifts north or south. **Align** measures that drift and
tells you how to adjust the mount. You don't need to see the pole.

**Before you start:**

- connect the mount directly, not through INDI
- set your **Site** and **Focal length** in Options
- set tracking to **sidereal** and turn off Hold
- put a bright star or a planet in the frame. The Moon also works, but not as well.

**Steps:**

1. Point within two hours of the **meridian**, near the celestial equator. Press **Measure the drift** and wait two
   minutes. SlopCap tells you how far to turn the mount's **azimuth**.
2. Point three to nine hours **east or west** of the meridian, at least 15° above the horizon. Measure again. SlopCap
   tells you how far to raise or lower the mount's **altitude**.
3. Repeat both steps until SlopCap says it can't see any drift.

If the seeing is poor, choose a longer time for a more accurate result. The first time, SlopCap centres the target with
a few test pulses to learn which way is north. The graph shows the target's position over time.

<sub>An error of 1′ makes a target drift by up to 0.26″ a minute. SlopCap allows for the Moon's and planets' own
movement.</sub>

You can also run `slopcap ctl drift` from a script.

## 10. Sequences (Sequence tab)

A sequence records through a list of filters by itself, and can repeat the list. Use it for colour sets to derotate in
WinJUPOS, or for a time-lapse.

1. **Add your filters.** Each row is one recording, with a length in **frames** or **seconds**. **Add a filter** adds a
   row, and **One per slot** adds every filter in the wheel. Without a filter wheel, there is one row, which uses the
   name in the Filter box.
2. **Set the rounds.** Choose how many times to go through the list, and how often to start a round. *Back to back*
   leaves no gap.
3. **Choose what to do before each recording:** centre the target, set the exposure, or run a focus sweep. You can also
   tick **Wait for steady air to record**, which waits up to five minutes.
4. Press **Run the sequence**. Press it again to stop. SlopCap keeps the recording it was making.

SlopCap finds the exposure and focus for each filter in the first round, then uses the same values in later rounds. This
keeps the timing regular. Tick **Exposure and focus anew each round** to measure them every time.

Before it starts, SlopCap checks that it has the filters and focuser it needs, and that the recordings will fit on the
disk with 10 GB left over. The tab shows the expected time and disk space, and lists each recording as it finishes.

### Mosaics of the Moon and the Sun (Mosaic tab)

If the Moon or the Sun is too big for the frame, SlopCap can record it in overlapping tiles. Stack each tile, then join
them in a program such as Microsoft ICE.

**Before you start:**

- connect the mount and sync it, so that it lands within a fraction of a tile
- set your **Site** and **Focal length** in Options
- set the ROI you want to record
- turn the camera so its long side runs east to west, or tick **Camera turned a quarter** if it runs north to south

**Steps:**

1. Choose the Moon or the Sun. **For the Sun, fit your solar filter first.** SlopCap asks you to confirm.
2. Set the **Overlap** (20 % is a good start), the length of each recording, and **Settle**, the wait after each move.
3. Check the plan. The tab shows the tiles, the time and the disk space.
4. Press **Run the mosaic**.

SlopCap allows for the target's movement, so the tiles stay lined up. Each file is named after its tile, such as
`…-Moon-tile03.ser`, and its `.txt` file gives the tile's position.

You can also run `slopcap ctl mosaic Moon frames=500` from a script.

## 11. Guiding with PHD2 (optional)

If you guide with [PHD2](https://openphdguiding.org), you can watch and control it from SlopCap's **Guiding** page.
SlopCap can also [guide by itself](#guiding-with-the-second-camera) with a second camera.

> **This hasn't been tried with a real copy of PHD2 yet**, only with a simulated one.

**Set up PHD2 first:**

- Tick **Tools → Enable Server**. You only need to do this once.
- Choose your equipment profile and press **Connect Equipment**. SlopCap can't do this for you.
- Enter the guide scope's focal length and the guide camera's pixel size in the profile. Without them, SlopCap shows
  pixels instead of arcseconds.
- If PHD2 is on another computer, allow port 4400 through that computer's firewall.

**Connect:**

1. Enter PHD2's address. Use `localhost:4400` for this computer, or a name or address such as `192.168.1.20`. A second
   copy of PHD2 on the same computer uses port 4401.
2. Press **Connect**. If it fails, the reason appears below.

**Connect at start** connects when SlopCap starts, if PHD2 is already running. If the connection is lost, press
**Connect** again. Closing SlopCap or pressing **Disconnect** doesn't stop PHD2 guiding.

**Controls:**

- **Start guiding** chooses a star, calibrates if needed, and starts guiding. The line below shows its progress.
- **Stop** stops guiding.
- **Pause** stops corrections but keeps watching the star. **Resume** continues.
- **Dither** moves the star a few pixels in a random direction. **Dither by** sets the largest move, and **Dither in RA
  only** limits it to one axis.
- **Settle within**, **Settle for** and **Settle timeout** decide when guiding counts as steady. The star must stay
  within that many pixels for that many seconds.

**What the page shows:**

| | |
|---|---|
| **State** | what PHD2 is doing, such as Looping, Calibrating, Guiding, Star lost or Paused |
| **PHD2 version**, **Profile** | the version and equipment profile in use |
| **Equipment** | whether PHD2's camera and mount are connected |
| **Lock position** | where PHD2 is holding the star, in pixels |
| **Star SNR** | how clear the guide star is (signal-to-noise ratio) |
| **Pixel scale** | the guide camera's scale, if PHD2 knows it |
| **RMS RA**, **RMS Dec**, **RMS total** | how much the star is moving. Lower is better. |

The graph shows the last hundred guide steps, with RA in solid blue and Dec in dashed red. The RMS should match PHD2's
own graph when that is set to 100 points.

Messages from PHD2 also appear on the page and in SlopCap's bottom bar, including when the star is lost or found again.

## 12. Plate solving, and guiding with the second camera (optional)

Plate solving works out exactly where a camera is pointing from the stars in its picture. SlopCap can use this to
correct the mount and centre targets. It can also guide with a second camera on a guide scope.

> **These haven't been used to move a real mount yet.** Plate solving has been checked on real pictures. Centring and
> guiding have only been tested in simulation.

### Plate solving

**Download the star catalogue first.** Go to **Options → Catalogues** and press **Download** under the plate-solving
stars. It is 82 MB, and you only need to do this once. The first solve takes a few seconds longer while SlopCap prepares
it, and it then uses about another 100 MB of disk space.

1. Click **Plate solve** in the left menu.
2. Choose the camera to use. This is usually the second one, because it sees more stars.
3. Press **Solve** to see where it is pointing, or **Solve and sync** to correct the mount as well.

The page shows the position, scale, angle and field of view, and how far off the mount was.

- Solving usually takes well under a second. It is faster if you tick **Look near where the mount points** and enter the
  focal length.
- The standard catalogue works for pictures from about 0.4° to 20° across.

**Narrow fields.** A long telescope with a field smaller than 0.4° needs fainter stars. Point the mount at your target
and press **Download narrow-field stars here**. This downloads the stars around that part of the sky, usually a few
hundred MB. You can delete them in **Options → Catalogues**.

### Centre a target with a guide scope

A planet's small field often has no stars to solve. With a second camera on a guide scope, SlopCap can still work out
where the main camera is pointing.

1. Point at an area with stars in both cameras and press **Solve both**. SlopCap learns the offset between the two
   cameras.
2. Type a target beside **Centre**, such as *M27*, *Jupiter*, *Vega* or *19h 59m 36s +22 43 16*.
3. Press **Centre**. SlopCap moves the mount, solves, and corrects until the target is within the distance set in
   *Within*. It tries up to five times.

Press **Solve both** again if you move either camera on its telescope.

### Guiding with the second camera

On the **Guiding** page, choose **Guide with: the second camera**. The controls work like PHD2's:

- **Loop** takes pictures and chooses a guide star. Click a different star to use that instead.
- **Calibrate** learns how the star moves when the mount moves. SlopCap keeps the calibration and adjusts it for
  declination and meridian flips. Press **Forget calibration** if you move the camera on its telescope.
- **Guide** starts guiding, and calibrates first if needed.
- **Pause** stops corrections but keeps watching the star.
- **Dither** moves the star by up to the number of pixels in *Dither by*, then waits for it to settle.

Set the guide camera's exposure and gain on the Cameras page. The page shows the same graph and RMS as for PHD2. Plate
solve the second camera once to see them in arcseconds.

## Afterwards

- **Review your recordings.** **Session**, in the left menu, lists them with the newest first. Dropped frames and errors
  are shown in red. Click a recording to see its details, or press **Open the folder**.
- **Stack your recordings** in a program such as AutoStakkert! or PSS.
- **Check the session log** if something went wrong. See [Files, settings and logs](files-and-logs.md).
- **Measure your optics.** `slopcap-diag --png OUT/ *.ser` reports colour dispersion, edge sharpness and other
  measurements for each recording. It isn't in the download, so you need to build it from source.

## Keyboard and mouse

| Key | What it does |
|---|---|
| Ctrl+R (Mac: Cmd+R) | start or stop recording |
| F11 (Mac: Ctrl+Cmd+F) | show the live view full screen. Esc leaves. |
| F | fit the picture to the window |
| 1 | show the picture at 100 % |
| C | turn the crosshair on or off |
| Mouse wheel | zoom |
| Drag | move the picture |
| Right-click | choose **Centre ROI here** |

## Starting SlopCap from a command line

These options are useful for shortcuts and scripts.

| Option | What it does |
|---|---|
| `--camera SPEC` | connect a camera: `asi`, `asi:1`, `qhy`, `playerone`, `touptek`, `mallincam`, `sony`, `nikon` (live view), `nikon-stills` (test pictures), `sim:FILE.ser` (play a recording), `sim-loop:FILE.ser` (play it repeatedly) |
| `--camera2 SPEC` | connect the second camera, with the same names |
| `--focuser SPEC` | connect a [focuser](#connect-the-focuser): `eaf`, `myfp2:PORT`, `moonlite:PORT`, `qfocuser:PORT`, `sim`, or `HOST:PORT` / `indi:HOST:PORT` for an INDI server |
| `--wheel SPEC` | connect a filter wheel: `efw`, `efw:1`, `sim:5` |
| `--mount SPEC` | connect a [mount](#connect-the-mount) |
| `--list-focusers`, `--list-wheels`, `--list-mounts` | list the names you can use, then quit |
| `--out DIR` | set the recording folder |
| `--record` | start recording when the camera connects |
| `--sweep` | run a focus sweep when the focuser connects. Set it with `--sweep-range STEPS`, `--sweep-step STEPS` and `--sweep-frames N` |
| `--tab NAME` | open a tab: `capture`, `focus`, `collimate`, `adc`, `align`, `livestack`, `sequence`, `mosaic` |
| `--pane NAME` | open a page: `tonight`, `sky`, `framing`, `cameras`, `wheel`, `focuser`, `mount`, `guiding`, `platesolve`, `session`, `options` |
| `--serve` | [share the camera](remote-viewing.md) |
| `--connect HOST`, `--connect auto` | watch another computer's camera |
| `--set NAME=VALUE@SECONDS` | change a setting that many seconds after starting (3 if you leave it out). See [`set`](#settings-for-set) |
| `--fullscreen` | start in full screen |
| `--window WxH` | set the window size |
| `--software-preview` | draw the live view without the graphics card. SlopCap does this by itself if there is no OpenGL 3.3. |
| `--help`, `--version` | list every option, or show the version |

`--help`, `--version` and the `--list-…` options don't open a window, so they work over SSH. In Windows PowerShell, add
`| Out-String` to see their output.

## Running SlopCap from a script

`slopcap ctl COMMAND` controls a copy of SlopCap that is already running. It waits until the command has finished, then
prints the result as one line of JSON.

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

To centre, expose, focus and record through each filter with one command:

```
slopcap ctl sequence L:10000,R:3334,G:3334,B:3334 level=0.8 sweep=150/15/30
```

The exit code is 0 for success, 1 if the command failed or was refused, and 2 if SlopCap isn't running. If a command
fails, the JSON has `"ok": false` and an `"error"`.

**In Windows PowerShell:**

- Add `| Out-String` to see the output: `slopcap ctl status | Out-String`.
- Put quotes around anything with a comma: `slopcap ctl wait 'camera,wheel'` or `slopcap ctl set 'Slots=L,R,G,B'`.

### Commands

**Camera and recording**

| Command | What it does | Result |
|---|---|---|
| `status` | reports the state of everything | camera, recording, wheel, focuser, mount, free disk space |
| `set NAME=VALUE ...` | changes [settings](#settings-for-set), in order. Stops at the first one that fails | `at`: the one that failed |
| `roi WxH`, `WxH+X+Y` or `full` | sets the ROI | `roi`, `bits` |
| `bits 8` | sets the bit depth | `roi`, `bits` |
| `record frames=N` and/or `seconds=S` | makes one recording | `recording`: `file`, `path`, `frames`, `seconds`, `fps`, `droppedCamera`, `droppedDisk` |
| `record start`, `record stop` | starts or stops recording | `stop` gives the same as above |
| `gate [level=0.85] [wait=600] [frames=N] [seconds=S]` | waits for steady air, then records | `seeing` when it started, `recording` |
| `measure [frames=N]` | measures the next frames | `peak`, `background`, `clipped`, `target`, `cut`, `disc`, `centre` ([details](#details)) |
| `expose [LEVEL]` | sets the exposure so the brightest part is at LEVEL (0.8 unless you give one) | `value`, `peak`, `clipped` |
| `centre`, `centre by=mount`, `centre by=auto` | centres the target by moving the ROI, the mount, or whichever suits | `dx`, `dy`, and `roi` or `pulses` and `seconds` |
| `hold on`, `hold off`, `hold` | keeps the target centred, stops, or reports. Options: `by=auto`, `roi` or `mount`; `tolerance=` pixels; `period=` seconds | `holding`, `by`, `state`, `dx`, `dy`, `corrections` |

**Filter wheel and focuser**

| Command | What it does | Result |
|---|---|---|
| `filter NAME` or slot number | turns the wheel | `filter`, `slot` |
| `wheel [calibrate] [oneway=on\|off]` | reports the wheel's state, calibrates it, or sets one-way turning | `slot`, `filter`, `oneWay`, `canCalibrate`, `calibrating` |
| `focus POSITION`, `focus +N`, `focus -N` | moves the focuser | `position` |
| `sweep [range=N] [step=N] [frames=N]` | runs a focus sweep around the current position | `position`, `message` |

**Mount**

| Command | What it does | Result |
|---|---|---|
| `goto NAME` or `goto ra=HOURS dec=DEGREES` | moves to the Moon, a planet or a position. Refused if parked or below the horizon | `to`, `ra`, `dec`, `altitude`, `seconds` |
| `sync NAME` or `sync ra=HOURS dec=DEGREES` | tells the mount what it is pointing at | `body`, `ra`, `dec` |
| `track on`, `off`, `sidereal`, `lunar`, `solar`, or `target [body=NAME]` | sets the tracking. `target` follows a moving body. With nothing after it, reports the tracking | `tracking`, `rate`, `following` |
| `drift [seconds=120] [every=2]` | measures [polar alignment](#polar-alignment-by-drift-align-tab) | `northRate` (″ a minute), `rateError`, `hourAngle`, `altitude`, `place`, `east` or `low` (arcminutes), `azimuthTurn`, `advice`, `points` |

**Sequences and mosaics**

| Command | What it does | Result |
|---|---|---|
| `sequence L:10000,R:3334,G:3334,B:3334` | records each filter for that many frames, or `R:30s` for seconds ([options](#details)) | `filters`: `exposure`, `peak`, `focus` and `recording` for each |
| `mosaic Moon`, `mosaic Sun sun=yes` | records the disc in tiles. Options: `overlap=0.2`, `frames=N` or `seconds=S`, `settle=3`, `turned=yes` | `tiles`: `row`, `column`, `east`, `north`, `ra`, `dec` and `recording` for each |

**Plate solving and guiding**

| Command | What it does | Result |
|---|---|---|
| `solve [camera=main\|second] [sync=yes]` | [plate solves](#plate-solving) the next frame, and syncs the mount if asked | `raDeg`, `decDeg` (J2000), `scale` (″ a pixel), `angle`, `mirrored`, `widthDeg`, `heightDeg`, `matched`, `rmsArcsec`, `starsFound`, `findSeconds`, `solveSeconds`, `blind` |
| `guide [loop\|calibrate\|start\|stop\|pause\|resume\|dither [pixels=N]]` | controls SlopCap's own guider. Replies immediately | `state`, `paused`, `settling`, `calibrated`, `star`, `lock`, `rmsPx`, `frames`, `processed`, `processMs`, `processMaxMs` |

**SlopCap itself**

| Command | What it does |
|---|---|
| `wait camera,second,wheel,focuser,mount [seconds=S]` | waits until those are connected, for 20 seconds unless you say otherwise. `second` is the second camera |
| `stop` | stops a sequence, sweep or recording. The recording is saved. A hold continues |
| `limit SECONDS`, `limit 5000f` | sets the recording limit by time (0 for none) or frames |
| `target NAME`, `slots A,B,C`, `out DIR` | sets the target, the filter names or the recording folder |
| `snapshot FILE` | saves a picture of the window |
| `quit` | saves, returns the focuser if a sweep was running, and closes SlopCap |

### Settings for `set`

`set` accepts any camera control by the name shown on the Cameras page, such as `Gain`, or `Exposure` in microseconds.
It also accepts:

`Record`, `RecordFrames`, `Limit`, [`FrameGate`](#keeping-only-the-sharpest-frames-the-seeing-gate), `Filter`, `Roi`,
`Bits`, `Focus`, `Target`, `Slots`, `Out`, and `Site` (the name of a saved site, or `LAT,LON`).

### Details

**`record`:** a recording with a set number of frames ignores the limit on the Capture tab. SlopCap renames each file
when it ends, to use the time at the middle of the recording. The result gives the final name.

**`measure`:**

- `peak`, `background` and `clipped` go from 0 to 1. `peak` ignores the brightest 0.01 % of pixels, so hot pixels don't
  affect it.
- `disc` has `x`, `y`, `radius`, `lit`, the distance from the middle (`dx`, `dy`) and the position on the sensor. It
  describes the whole disc, even for a crescent.
- `centre` is the point used for centring. It is the middle of the disc or, for a shape like Saturn with its rings, the
  middle of the lit part.

**`expose`:** the exposure never goes above 2 seconds unless you set `max=` in microseconds. If it can't reach the
level, it says why. It either keeps the best exposure it found or restores the previous one.

**`centre`:** moving the ROI only works if it is smaller than the sensor. `by=mount` needs the mount connected directly,
and first sends test pulses. It also accepts `tolerance=8` (pixels) and `seconds=180` (the longest it may take).

**`sweep`:** SlopCap shows the Focus tab during the sweep, then returns to the previous tab.

**`sequence`** accepts these options:

| Option | What it does |
|---|---|
| `level=0.8` | the exposure level. `0` leaves the exposure alone |
| `sweep=150/15/30` | the focus sweep's range, step and frames. `off` skips focusing |
| `centre=roi`, `mount` or `off` | how to centre. If you leave this out, it moves the ROI when that is smaller than the sensor |
| `rounds=N` | how many times to go through the list |
| `every=SECONDS` | the time from the start of one round to the next |
| `again=yes` | measures exposure and focus again in every round |
| `steady=0.85`, `steadyWait=300` | waits for steady air before each recording, for up to that many seconds |
| `reserve=10` | how many GB of disk space to leave free |

Use `-` as the filter name to leave the filter as it is. SlopCap checks the filters and disk space before it starts. The
sequence continues even if your script stops. `slopcap ctl status` shows its progress and `slopcap ctl stop` ends it. If
a step fails, the sequence stops and `at` says which one.

### Running more than one copy

If SlopCap is already running, starting it again brings the open window to the front and passes on your options. To open
a second copy, use `--new-instance` with its own `--settings DIR`. To control that copy, use `slopcap ctl --settings DIR
...`.

`ctl` works from any session of the same user on the same computer, including over SSH. It can't be reached from the
network.

### Unattended runs

| Option | What it does |
|---|---|
| `--require camera,wheel,focuser,mount` | quits with exit code 3 if any of these fails to connect within 20 seconds |
| `--quit-after SECONDS` | quits after that time. The exit code is 1 if the camera didn't open, a `--set` failed or a recording failed |

With either option, SlopCap shows messages in the bottom bar and log instead of in boxes that need a click. If it quits
during a focus sweep, it first returns the focuser to where it was.
