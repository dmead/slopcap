SlopCap Nikon probe, for Linux
==============================

This small program asks a Nikon DSLR what it can do over USB, so that SlopCap, a
free astronomy capture program, can learn to use it: its live view as video, and
test pictures for focusing. It was written for a D5100; any Nikon DSLR is worth
a try.

What it does to the camera:
  - reads what the camera says about itself and every one of its settings;
  - moves the shutter speed and the ISO one notch and puts them back;
  - starts live view for a few seconds, tries each live view zoom level, and
    ends live view again;
  - takes ONE test picture, into the camera's own memory, and fetches it.

What it does not do: it deletes nothing, formats nothing and writes nothing to
the memory card. It has no code that could. The card can stay in the camera,
whatever is on it. It installs nothing.

It runs on Ubuntu 22.04 or newer (or another Linux with glibc 2.35 or newer), and
in WSL on Windows. It needs libusb (sudo apt install libusb-1.0-0; gphoto2 brings
it already).

1. On the camera:
   - mode dial on M
   - image quality: JPEG (fine, normal or basic), not NEF (RAW) alone
   - focus: manual (the switch on the lens, or on the camera)
   - with no card in the camera: Slot empty release lock > Enable release
     (on a D5100: Custom Settings > f Controls; on some bodies: Setup menu)
2. Connect it by USB and switch it on.
   In WSL, attach it from Windows first, in PowerShell as administrator:
       usbipd list                         (find the camera's BUSID)
       usbipd bind --busid <BUSID>
       usbipd attach --wsl --busid <BUSID>
3. Nothing else may hold the camera: close gphoto2, darktable, Entangle. On a
   Linux desktop the file manager may have mounted it: unmount it there first
   (or: gio mount -u gphoto2://*).
4. Unzip and run it, with sudo unless you have a udev rule for the camera:
       unzip slopcap-nikonprobe-linux-x64.zip
       cd slopcap-nikonprobe-linux-x64
       sudo ./slopcap-nikonprobe
   It takes about half a minute. You will hear the mirror go up for live view
   and the shutter fire once.
5. It leaves its report beside it, in two files:
       nikonprobe-<camera>-<date>-<time>.txt
       nikonprobe-<camera>-<date>-<time>.json
   and pictures: a live view frame, one for each zoom level, and the test
   picture. Please send back the two report files, and the pictures if you can.
   The camera's serial number is left out of the report, and so is any text the
   camera holds (your name in its copyright setting, an image comment). If it
   finds no camera it still writes them, with what it saw.

Options:
   --no-shot           no picture
   --no-set            leave the shutter speed and ISO alone
   --no-live           no live view
   --no-zoom           live view, but no zoom levels
   --live-seconds 900  watch live view for that long: shows when the camera ends
                       it by itself, and that it starts again
   --out FOLDER        the report somewhere else
   --list              only list the cameras it sees

SlopCap is free software under the GNU General Public License, version 3 (LICENSE).
licenses/ holds the license of the C++ runtime built into the program (GCC's).
Source: https://github.com/dmead/slopcap (tools/nikonprobe)
