# SlopCap for Mac

SlopCap records video of the planets, the Moon and the Sun from an astronomy camera, and helps you get the telescope
ready for it: planning, collimation, focus, and knowing what you are pointed at.

## Start it

1. Drag **SlopCap.app** from this folder to **Applications**.
2. Double-click it. SlopCap isn't notarized by Apple, so the first time macOS refuses it: close that message, open
   *System Settings → Privacy & Security*, scroll down to the line about SlopCap and choose **Open Anyway** (it's
   there for about an hour after the refusal), then confirm with your password. After that it opens normally.
   (Right-click → **Open** no longer gets past this since macOS 15.)
3. The first time SlopCap shares a camera, watches one, or talks to an INDI server on another computer, macOS asks
   whether it may use the local network: choose **Allow**.

To try it without a camera, pick **Replay a recording…** at the foot of the camera's list (Cameras, in the rail on the left) and
choose a `.ser` file: it plays as if it were a camera.

## What it needs

- A Mac with Apple silicon, on macOS 27 or newer.

## Cameras

The ZWO, QHY, Player One, ToupTek and MallinCam camera drivers are inside the app. QHY cameras start up on a Mac
without their firmware: SlopCap sends it when it starts and the camera reconnects by itself, which takes a few
seconds, so wait a moment after launching before you open the camera list.

## Focuser and mount

SlopCap drives serial focusers (myFocuserPro2 / Gemini EAF, MoonLite, QHY Q-Focuser) and the common mounts itself,
over their USB serial port (`/dev/cu.…`) or the network: LX200 and OnStep, Celestron NexStar, Sky-Watcher SynScan and
direct, and the SynScan app. Pick them on the **Focuser** and **Mount** pages in the rail. The Mac build has no ZWO
EAF or EFW driver yet.

Anything else goes through INDI. There's no ready-made INDI package for macOS: build it once with
`tools/macos-indi.sh` from the SlopCap source, or use an INDI server on another computer (**Focuser** → INDI server).
See [the user guide](docs/user-guide.md#4-focus-focus-tab), sections 4 and 9.

## More

`docs/` has the whole guide: [a night at the telescope](docs/user-guide.md), [remote viewing](docs/remote-viewing.md),
[files, settings and logs](docs/files-and-logs.md) and [troubleshooting](docs/troubleshooting.md). Recordings go to
`~/Movies/SlopCap` unless you pick another folder; each night's log is in
`~/Library/Application Support/SlopCap/SlopCap/logs`.

## License

SlopCap is free software under the GNU General Public License, version 3 (`LICENSE`). The camera drivers, Qt and the
other libraries inside the app, and the fonts, Astronomy Engine and OpenNGC's catalogue built into it, are under their
own licenses, in `licenses/` (its `README.md` says which is which).
