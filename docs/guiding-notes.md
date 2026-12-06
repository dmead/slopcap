# Guiding with PHD2: text for the user guide

Notes for folding into `docs/user-guide.md` (a section after "The mount", or a part of it) once the Guiding page is
in the rail. The text below the line is written for the guide as it stands; the page itself is
`src/app/guiding_pane.*`, the link under it `src/devices/phd2.*`. A picture of the page with a simulated PHD2
guiding comes from a hidden test, as the Focus tab's does:
`SLOPCAP_DOCS_DIR=DIR slopcap-app-tests "[docs]"` writes `DIR/guiding.png` (the page alone, without the window
around it).

The link is written from PHD2's published protocol (the PHD2 wiki's *EventMonitoring* page) and tested against a
simulation of PHD2 built from the same page. It has not yet been tried with a real PHD2; the last paragraph of the
text says so and should go when it has. Two sentences depend on how the page is wired into the window: the dot on
the rail's entry (`GuidingPane::connectedChanged`) and the lines in the status bar (`GuidingPane::message`).

---

## 10. Guiding with PHD2 (optional)

SlopCap doesn't guide. If you already guide with [PHD2](https://openphdguiding.org) (a guide scope or an off-axis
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
what it holds until you type something else. For another computer type its name or address (`nuc.lan`,
`192.168.1.20`); the port after the colon is only needed when it isn't 4400. A second PHD2 running on the same
computer has 4401, a third 4402. Press **Connect**. If it doesn't connect, the line under the field says why in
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
