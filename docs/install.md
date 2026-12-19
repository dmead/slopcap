# Installing SlopCap

SlopCap's live preview uses a graphics card that can do OpenGL 3.3 (any computer from the last ten years). Without one
(over Windows Remote Desktop, say) it draws the preview in software instead, more slowly; capture works either way.

## Windows

SlopCap for Windows (64-bit Windows 10 or 11, on a processor with AVX2: Intel Core since 2013, AMD since 2015) comes as
`slopcap-windows-x64.zip`, and the program in it is a single file, `slopcap.exe`. There is no installer and nothing else
to install: Qt, the camera drivers (ZWO, QHY, Player One, ToupTek, MallinCam) and ZWO's filter wheel and focuser
drivers are built into it.

1. Unzip it anywhere, for example to `C:\Users\<you>\slopcap\`.
2. Double-click `slopcap.exe`. The first time, Windows may say it protected your PC from an unknown app (SlopCap isn't
   signed): choose **More info**, then **Run anyway**.

The first time a camera is used, SlopCap unpacks the camera drivers to `%LOCALAPPDATA%\SlopCap\SlopCap\sdk\`. To try a
newer driver, put its DLL next to `slopcap.exe` (`ASICamera2.dll`, `qhyccd.dll`, `PlayerOneCamera.dll`, `toupcam.dll`
or `mallincam.dll`); a file there wins. An exe you build yourself without the drivers looks for them there too:
SharpCap's folder has them all (it calls the last two `ToupCam.dll` and `MallinCam.dll`; either name works).

The camera itself still needs the vendor's USB driver (the one SharpCap and FireCapture use too). If the camera works
in SharpCap, it works in SlopCap. A Sony camera in PC Remote mode needs nothing: Windows' own camera driver does (see
[A Sony camera, for focusing](user-guide.md#a-sony-camera-for-focusing)). Nor does a Nikon DSLR
([A Nikon DSLR](user-guide.md#a-nikon-dslr)).

**Remote viewing** needs SlopCap allowed through the Windows firewall on the computer that shares its camera. Windows
asks the first time you share; choose *Private networks*. See [Remote viewing](remote-viewing.md) for the command that
does it by hand.

**The focuser:** a ZWO EAF on USB, and serial focusers (myFocuserPro2 / Gemini EAF, MoonLite-compatible, QHY
Q-Focuser), SlopCap drives itself (see [Focus](user-guide.md#4-focus-focus-tab) in the user guide). Others go through
INDI, which is Linux and macOS software: SlopCap can use an INDI server on another computer (**Focuser** in the rail →
INDI server). **The mount** SlopCap drives itself over its COM port or the network, or through INDI the same way (see
[the mount](user-guide.md#9-the-mount-optional)).

**Known problem:** on Windows 10 the Framing page's Moon picture doesn't load (see
[Troubleshooting](troubleshooting.md#framing-the-moon-picture-doesnt-load)). Windows 11 is fine.

## Linux (Ubuntu)

**From the zip:** `slopcap-linux-x64.zip` runs as it is, with Qt and the camera, filter wheel and focuser drivers
inside, on Ubuntu 26.04 or newer (or another Linux with glibc 2.43 or newer), on a processor with AVX2 like the Windows
build. Unzip it and run `slopcap-linux-x64/slopcap`.

The cameras still need USB permission rules to be opened without root, and QHY cameras their firmware. The INDI
packages bring both (the zip's `udev/` folder has the rules alone):

```bash
sudo add-apt-repository ppa:mutlaqja/ppa && sudo apt install indi-3rdparty-libs indi-bin
```

A Sony camera (PC Remote mode) or a Nikon DSLR goes through libusb, which every desktop has; the permission to open
it usually comes from libgphoto2's rules, which desktops also have.

**The focuser and the mount:** SlopCap drives a ZWO EAF, the serial focusers and the common mounts itself. Add
yourself to the `dialout` group (`sudo usermod -aG dialout $USER`, then log in again) so it can open their serial
ports. Anything else goes through an INDI server (`indiserver` with the device's driver, from `indi-bin`).

**From source:** see [Building and testing](developing.md).

## macOS

SlopCap for Mac comes as `slopcap-macos-arm64.zip`, with `SlopCap.app` inside. It needs a Mac with Apple silicon on
**macOS 27 or newer**: the app runs on the macOS version it was built on and newer, and the releases are built on
macOS 27.

1. Unzip it (double-click the zip) and drag **SlopCap.app** onto **Applications**.
2. Double-click it. SlopCap isn't notarized by Apple, so the first time macOS refuses it: close that message, open
   *System Settings → Privacy & Security*, scroll down to the line about SlopCap and choose **Open Anyway** (it's
   there for about an hour after the refusal), then confirm with your password. After that it opens normally.
   (Right-click → **Open** no longer gets past this since macOS 15.)
3. The first time SlopCap shares a camera, watches one, or talks to an INDI server on another computer, macOS asks
   whether it may use the local network. Choose **Allow**.

**Cameras:** the ZWO, QHY, Player One, ToupTek and MallinCam drivers are inside the app (none has been tried with a
real camera on a Mac yet). QHY cameras on a Mac start up without their firmware: SlopCap sends it when it starts, and
the camera then reconnects by itself, which takes a few seconds. Wait a moment after launching before you open the
camera list.

**The mount and serial focusers** (myFocuserPro2 / Gemini EAF, MoonLite-compatible, QHY Q-Focuser) need nothing
else: SlopCap drives them itself over their USB serial port (`/dev/cu.…`), or a mount over the network (see
[the mount](user-guide.md#9-the-mount-optional)). The Mac build has no ZWO EAF or EFW driver yet.

**Anything else** goes through INDI. There's no ready-made INDI package for macOS: build it once with
`tools/macos-indi.sh` from the SlopCap source (it installs into `~/indi`), or use an INDI server on another computer
(**Focuser** in the rail → INDI server).

To build the app yourself, see [Building and testing](developing.md).
