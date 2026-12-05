SlopCap Nikon probe
===================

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
whatever is on it. It installs nothing on the computer.

You need: the camera, its USB cable, a charged battery, and a Windows 10 or 11
computer.

1. On the camera:
   - mode dial on M
   - image quality: JPEG (fine, normal or basic), not NEF (RAW) alone
   - focus: manual (the switch on the lens, or on the camera)
   - with no card in the camera: Slot empty release lock > Enable release
     (on a D5100: Custom Settings > f Controls; on some bodies: Setup menu)
   - a lens on the camera, or the camera on a telescope: either will do
2. Close anything that may take the camera over: Nikon's own programs (Camera
   Control Pro, NX Studio, Nikon Transfer), the Photos app's import, an AutoPlay
   window. If you have used the camera in WSL (usbipd), give it back to Windows:
   in PowerShell as administrator, usbipd list, then
   usbipd detach --busid <BUSID> and usbipd unbind --busid <BUSID>.
3. Connect the camera to the computer by USB and switch it on.
4. Unzip this folder somewhere (the Desktop is fine) and double-click
   slopcap-nikonprobe.exe. Windows may warn about a program it doesn't know:
   "More info", then "Run anyway". The probe takes about half a minute. You will
   hear the mirror go up for live view and the shutter fire once. The window says
   what it found; press Enter to close it.
5. It leaves its report beside it, in two files:
       nikonprobe-<camera>-<date>-<time>.txt
       nikonprobe-<camera>-<date>-<time>.json
   and pictures: one live view frame (...-liveview.jpg, and ...-liveview.bin, the
   same as the camera sent it), one for each zoom level (...-liveview-zoomN.jpg)
   and the test picture (...-shot1.jpg). Please send back the two report files,
   and the pictures too if you can: they show what each zoom level gives.
   The camera's serial number is left out of the report, and so is any text the
   camera holds (your name in its copyright setting, an image comment).

If it says "No Nikon camera found", it still writes the report, and says what
Windows made of the camera and what to do: often Device Manager > the camera >
Update driver > Browse my computer > Let me pick > Portable Devices > MTP USB
Device. On a Windows "N" edition, add the Media Feature Pack first (Settings >
Apps > Optional features). An older body may need Setup menu > USB set to MTP/PTP
rather than Mass Storage. Send the report in any case: it shows what went wrong.

Options, for a Command Prompt in this folder:
   slopcap-nikonprobe --no-shot           no picture
   slopcap-nikonprobe --no-set            leave the shutter speed and ISO alone
   slopcap-nikonprobe --no-live           no live view
   slopcap-nikonprobe --no-zoom           live view, but no zoom levels
   slopcap-nikonprobe --live-seconds 900  watch live view for that long: shows
                                          when the camera ends it by itself, and
                                          that it starts again
   slopcap-nikonprobe --out FOLDER        the report somewhere else
   slopcap-nikonprobe --list              only list the cameras and phones it sees
   slopcap-nikonprobe --all-usb           every USB device in the report, as Device
                                          Manager has it

SlopCap is free software under the GNU General Public License, version 3 (LICENSE).
licenses/ holds the licenses of the compiler's runtime built into the program.
Source: https://github.com/dmead/slopcap (tools/nikonprobe)
