# Troubleshooting

When something goes wrong, the [session log](files-and-logs.md#session-logs) usually says why. Look there first.

## The camera isn't in the list

- **Is it in use?** Only one program can have a camera open. Close SharpCap, FireCapture, NINA or another SlopCap
  first. A camera that's busy may be listed but fail to open with "in use by another program?".
- **"ZWO support not built"** (or QHY, Player One, ToupTek, MallinCam): this copy of SlopCap was built without that
  vendor's driver (see [Building and testing](developing.md)). The released downloads for Windows, Linux and Mac
  include all five.
- **"ZWO SDK not found (ASICamera2.dll)"** (Windows; or `qhyccd.dll`, `PlayerOneCamera.dll`, `toupcam.dll`,
  `mallincam.dll`): the driver couldn't be unpacked or loaded. Put that DLL next to `slopcap.exe`; SharpCap's program
  folder has copies (its `ToupCam.dll` and `MallinCam.dll` are the last two).
- **Linux:** check the camera with `lsusb`. If it shows there but not in SlopCap, the USB permission rules from the
  INDI packages are missing: reinstall `indi-3rdparty-libs` and unplug and replug the camera.
- **Mac, QHY camera:** QHY cameras get their firmware from SlopCap when it starts, then reconnect. Give it about
  5 seconds after launching, then open the camera list again. Unplugging and replugging the camera while SlopCap is
  running needs a restart of SlopCap.
- **Windows:** the camera needs the vendor's USB driver installed (ZWO's or QHY's "system driver", for example). If
  SharpCap sees the camera, SlopCap will.
- **A Sony or a Nikon:** close the maker's programs and the Photos app's import, then run the camera's probe, which
  says what the system made of it ([Sony](user-guide.md#a-sony-camera-for-focusing),
  [Nikon](user-guide.md#a-nikon-dslr)).

## The live view is black, but the camera is connected

- SlopCap's preview draws with OpenGL 3.3. Over Windows Remote Desktop, and on some very old or virtual graphics, it
  isn't available, and the preview is drawn in software instead ("software preview" in its corner): slower, so pick
  **15 fps** on the toolbar there. Started with a working GPU and then reached over Remote Desktop, SlopCap keeps the
  GPU while it keeps painting; if it can't, quit and start SlopCap again in that session. **Recording works either
  way.** Remote viewing also shows the camera on another computer. `slopcap --software-preview` (or
  `SLOPCAP_SOFTWARE_PREVIEW=1`) chooses the software preview on any computer.
- Very short exposures and low gain can simply be dark: try **Auto** stretch on the toolbar.

## Frames are being dropped

There are two kinds, and the session log's stats lines (`dropped camera … disk …`) tell them apart:

- **Dropped by the camera:** the USB link couldn't deliver. Lower the camera's USB traffic setting (the rail's Cameras page, Settings),
  use a smaller ROI or 8-bit, plug the camera straight into the computer (not a hub), use a USB 3 port and cable.
- **Dropped by the disk:** the disk didn't keep up. Record to a faster disk (an internal SSD), use a smaller ROI or
  8-bit, or close other programs that use the disk. The session log's stats lines show the disk speed. SlopCap holds
  about 8 seconds of frames for the disk to catch up on (at most a quarter of the free memory, 1 to 4 GB). While a
  recording runs, the bottom bar's **buffer** figure turns orange, then red, as the disk falls behind, and SlopCap says
  so before frames are lost. An SSD that's nearly full stalls for longer and can't keep up with full frame at all, so
  free space helps too.

## SlopCap uses a lot of CPU

- Every frame the live view shows costs CPU, in SlopCap and in anything that copies the screen (Remote Desktop, Chrome
  Remote Desktop, TeamViewer). Pick **15 fps** on the live view's toolbar on a small PC or when you watch remotely;
  recordings keep every frame either way.
- The session log's `record: stop` line gives SlopCap's CPU use over that recording (`cpu 0.65 cores`).

## The focuser or mount won't connect

A focuser SlopCap drives itself (a ZWO EAF, a serial one):

- The reason is in red on the rail's **Focuser** page. Usually another program has it (N.I.N.A., an ASCOM driver, the
  maker's own): disconnect it there. For a serial focuser, check that the port picked is the focuser's.
- **Linux:** permission denied on the port means you're not in the `dialout` group. The `/dev/serial/by-id/…` name of
  a port never changes, unlike `/dev/ttyUSB0`.

Through INDI:

- An INDI focuser needs an **INDI server** running with the focuser's driver. Check **Focuser** → INDI server
  (normally `localhost:7624`).
- After a failed attempt SlopCap tries again every 10 seconds, so plugging the focuser in late is fine.
- The session log has what the driver said, e.g. *Failed to connect to port /dev/ttyUSB0*: the driver is using the
  wrong serial port. Set it with `indi_setprop` (for a myFocuserPro2: `'MyFocuserPro2.DEVICE_PORT.PORT=…'`, then
  `'MyFocuserPro2.CONFIG_PROCESS.CONFIG_SAVE=On'` to keep it).

A mount on SlopCap's own driver (**Mount** in the rail → Driver, or `--mount`):

- The session log says why, on a `mount: failed:` line. *Access is denied* (Windows) or *Device or resource busy*
  means another program has the port: close NINA, PHD2, an INDI driver or anything else using it. With an OnStep that
  NINA or PHD2 also use, the ASCOM OnStep driver holds the port while either is connected: disconnect the mount there
  first, or use OnStep's Wi-Fi (`onstep:tcp://HOST`), which takes a connection of its own. Two programs
  talking to one mount over one serial port confuse it, even where the system lets both open it.
- `slopcap --list-mounts` lists the serial ports this computer has; the mount's USB adapter should appear and
  disappear as you plug and unplug it.
- A port that opens but never answers is usually the wrong speed (add `@9600` or the mount's own, as in
  `lx200:COM3@9600`; `onstep:` tries the usual speeds itself) or the wrong kind of mount in the spec. For an LX200
  that's recognised wrongly, name it: `lx200-classic`, `lx200-meade` or `lx200-onstep`.
- **Linux:** permission denied means you're not in the `dialout` group, as above.

## The automatic target says "undecided"

It needs the image scale and your location to rule things out: set **Options → Optics → Focal length** and
**Options → Site** (Options is at the foot of the rail on the left). Uranus and Neptune are hard to tell apart from
the image alone. When in doubt, pick the target from the list yourself.

## The Sky page has no stars

It says "No stars: Options → Catalogues". The stars are a download of their own: **Options → Catalogues →
Download** (about 6 MB, once, then kept on this computer). If the download fails, the Catalogues section says why;
the catalogue in use, if any, stays.

## Framing: the Moon picture doesn't load

On Windows 10, NASA's server and Windows' own secure connection don't agree, so the Moon map never arrives. To give
SlopCap the picture by hand, download
`https://svs.gsfc.nasa.gov/vis/a000000/a004700/a004720/lroc_color_2k.jpg` in a browser and save it as
`%LOCALAPPDATA%\SlopCap\SlopCap\cache\framing\moon-lroc-color-2k.jpg`; it is kept for good.

## Remote viewing: the server doesn't show up

- Both computers must be on the same network (the same Wi-Fi or wired LAN) and on the same SlopCap version.
- The server's firewall must let SlopCap in ([Remote viewing](remote-viewing.md#network-and-firewall)). On Windows
  the network must be set to *Private*.
- Some networks block the announcement SlopCap uses to find servers. Use **Watch an address…** with the server's
  IP address.
- A slow link (for example a long outdoor cable running at 100 Mbit/s) gives fewer frames per second rather than a
  worse picture; that's on purpose.

## Mac: "SlopCap Not Opened" or "can't be opened"

SlopCap isn't notarized by Apple, so macOS refuses it the first time. Close the message, open *System Settings →
Privacy & Security*, scroll down to the line about SlopCap and choose **Open Anyway**, then confirm with your
password. The button is there for about an hour after the refusal: if it's gone, double-click SlopCap again first.
You only need to do this once. Right-click → **Open**, which older guides suggest, no longer gets past this since
macOS 15.

If it won't start at all, check the macOS version: the Mac download needs macOS 27 or newer.
