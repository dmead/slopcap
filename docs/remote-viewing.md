# Remote viewing

You can watch and control the telescope's camera from another computer on the same network. This is useful for showing
people the view on a projector, or for working indoors.

Both computers run SlopCap, on Windows, Linux or macOS, and both need the **same version**. The one with the camera is
the *server*. The others are *viewers*. There is no account to set up.

## Share a camera

On the computer with the camera, click **⇄ Remote** at the top and choose **Share this camera on the network**. The live
view shows **SHARED WITH …** and the names of the computers watching.

From a command line, use `slopcap --camera qhy --serve`. To share on one network address only, replace `--serve` with
`--listen ADDRESS`.

## Watch a camera

On the other computer, click **⇄ Remote** and choose the server from the list. If it isn't there, choose **Watch an
address…** and type its address, such as `192.168.1.20`.

From a command line, use `slopcap --connect 192.168.1.20`, or `slopcap --connect auto` to use the first server found.

The live view shows **LIVE FROM …**, and the bottom bar shows the connection speed. If the connection drops, SlopCap
reconnects by itself.

## What a viewer can do

- **Change camera settings,** such as gain, exposure and ROI. The change appears on every computer.
- **Record.** The recording is saved on the server, not on the viewer's computer.
- **Show the picture full screen** with the **Full screen** button or F11. Press Esc to leave. If you have several
  screens, you can choose which one to use. The controls hide after 3 seconds. Move the mouse to bring them back.

## Picture quality

Viewers receive the camera's raw frames, so stretch, colour and zoom work just as they do on the server.

SlopCap keeps the picture sharp and lowers the frame rate first. If the network can't carry about 5 full-quality frames
a second, it switches to JPEG. It only reduces the picture size if that still isn't enough.

A planet in a small ROI usually stays at full quality. A full-frame, 16-bit picture of the Moon from a large sensor is
too much for a 100 Mbit/s network, so it is sent as JPEG. The session log records each change and the reason.

## Network and firewall

The server's firewall must allow TCP port **45720** and UDP port **45721**. If port 45720 is in use, SlopCap uses the
next free one, up to 45729.

- **Windows:** when Windows asks, allow SlopCap on *Private* networks. You can also run this as administrator:

  ```powershell
  New-NetFirewallRule -DisplayName "SlopCap remote" -Direction Inbound -Program "C:\path\to\slopcap.exe" -Action Allow -Profile Private,Domain
  ```

- **macOS:** when macOS asks, allow local network access. You can change this later in System Settings → Privacy &
  Security → Local Network.
- **Linux:** if you use a firewall, open 45720/tcp and 45721/udp.

If the list says a server has a different version of SlopCap, update the older of the two.
