# Files, settings and logs

## Recordings

Recordings go to the folder chosen with **Folder…** on the Capture panel. Out of the box that's:

| | |
|---|---|
| Windows | `C:\Users\<you>\Videos\SlopCap` |
| Linux | `~/Videos/SlopCap` |
| macOS | `~/Movies/SlopCap` |

Each recording is two files:

- **`2026-10-17-0315_4-Saturn.ser`**: the video, in the SER format that AutoStakkert!, PIPP, PSS, SER Player and
  WinJUPOS read. The name is WinJUPOS-style: the date, then the time at the *middle* of the recording to a tenth of a
  minute, then the filter (if set) and the target. Every frame has its own timestamp.
- **`2026-10-17-0315_4-Saturn.txt`**: what was used: camera, gain, exposure and every other control, ROI, bit depth
  (and for 16-bit, the camera's real depth: `ADCBits=12`), readout mode, filter, start time, duration, frame count,
  the focuser position, and the mount's RA / Dec when a mount is connected. When the target is the Sun, the Moon or
  a planet, also what it was like at the middle of the recording: `Altitude`, `Azimuth` and `Airmass` (with the site
  entered in Options), `Distance`, `Diameter`, `Magnitude`, `Illuminated`, the central meridian (`CM1`, `CM2` and
  `CM3` for Jupiter's three systems, `CM1` and `CM3` for Saturn, `CM` for Mars: west longitudes, as WinJUPOS uses),
  `RingTilt`, `PoleAngle`, the Moon's `LibrationLon`, `LibrationLat` and `Colongitude`, and `ImageScale` in
  arcseconds per pixel (with the focal length in Options). `Hold=` says whether the target was being held in the
  middle, and by what. The site's coordinates are not written (versions up to 0.2.0 wrote them, as `Site=`: delete that
  line before sharing such a file), but the altitude and azimuth with the time still give a rough idea of where you are.

16-bit recordings hold each value in the top bits of its 16 (a 12-bit camera's 4095 is stored as 65520), as every
camera delivers them, and their SER header says 16. Recordings made before November 2026 said the camera's depth
(12) there, which some programs read as values running up to 4095 only; SlopCap's own replay handles both.

A recording that was cut short (a crash, the power going) is still readable: SlopCap keeps the file's header up to date
while it writes.

Focus sweeps save a CSV of every frame's scores in the same folder.

## Session logs

Every time SlopCap runs, it writes a log of the session, the place to look when you want to know what happened during
a night:

| | |
|---|---|
| Windows | `%LOCALAPPDATA%\SlopCap\SlopCap\logs\` |
| Linux | `~/.local/share/SlopCap/SlopCap/logs/` |
| macOS | `~/Library/Application Support/SlopCap/SlopCap/logs/` |

One file per run, named by the start time in UTC (`slopcap-2026-10-17-020512.log`); SlopCap keeps the newest 100 and
deletes older ones. It records:

- the SlopCap version, the computer's name, the command line, and the settings at start, **the site's coordinates and
  the recording folder among them**: take those out before you post a log somewhere public;
- the camera and its controls, and every change to them;
- every recording's start, stop and the name it was saved under (`record: saved`), with frames dropped, how fast the disk kept up, the CPU SlopCap used, and how
  long the disk needed after the camera stopped to write what was still in memory (`drain`);
- a line of statistics every 10 seconds (frame rate, drops, disk speed, free space, sharpness, target);
- INDI connections and everything the focuser's and mount's drivers say, including errors such as a serial port that
  won't open;
- focuser moves and focus sweeps, mount guide pulses;
- what a script asked for through `slopcap ctl` (`control:` lines), and a sequence's plan;
- the automatic target's decisions and the measurements behind them;
- remote viewing: who connected, and every change in picture quality with its reason.

## Settings

SlopCap remembers the last cameras, the recording folder, the target and filter, the focuser, wheel and mount
connections, the optics, the saved sites, and each camera's settings. They're kept in the usual place for each system:

| | |
|---|---|
| Windows | the registry, `HKEY_CURRENT_USER\Software\SlopCap\SlopCap` |
| Linux | `~/.config/SlopCap/SlopCap.conf` |
| macOS | `~/Library/Preferences/com.slopcap.SlopCap.plist` |

To start from scratch, quit SlopCap and delete that entry or file.

## Downloads

- **The star catalogue** (**Options → Catalogues**): `catalogues/stars/`, in the folder that holds `logs/` above.
  **Delete** there removes it.
- **The Framing page's pictures:** `%LOCALAPPDATA%\SlopCap\SlopCap\cache\framing\` (Windows),
  `~/.cache/SlopCap/SlopCap/framing/` (Linux), `~/Library/Caches/SlopCap/SlopCap/framing/` (macOS). Deleting them is
  safe: they are fetched again when needed.
