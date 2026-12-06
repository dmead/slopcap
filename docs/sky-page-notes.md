# The Sky page: text for the user guide

Notes to fold into `docs/user-guide.md` (a section of its own after "9. The mount", or part of it), written as the
guide is. The picture is `docs/images/sky-page.png`, made by `SLOPCAP_DOCS_DIR=DIR slopcap-app-tests "[docs]"`
(`DIR/sky.png`; `DIR/sky-zoomed.png` is the same sky six notches in on Jupiter). What the page needs from the window
is at the end.

---

## The sky (Sky in the rail)

**Sky** in the rail opens a chart of the whole sky over your site: what is up, where the mount points, and a quick
way to send it somewhere. It is drawn by SlopCap itself from what it carries, so it works at the telescope with no
network. It needs the **Site** from Options (latitude and longitude; south and west are negative); without one the
page says so, and **Set the site** takes you there.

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

The stars are from d3-celestial's data (from the Hipparcos catalogue, 8,876 of them to magnitude 6.5), their names
the International Astronomical Union's; `licenses/` in each download has the details.

---

## What the page needs from the window (not for the guide)

`SkyPage` (`src/app/sky_page.hpp`) only shows and asks:

- `setSite(latitude, longitude)` whenever Options changes (and at the start); `setMountReady(mount.ready())` on the
  mount's changes; `setMountPointing(ra, dec)` when the mount reports coordinates (`std::nullopt` when it has none);
  `setTarget(name)` with the Target box's text.
- `goToRequested(name, raHours, decDegrees)` and `syncRequested(...)`: the place of date at the moment of the click.
  The page does not ask about the Sun (a solar filter), a parked mount or a slew under way, and it does not confirm
  a Sync, as the Mount panel does: whoever answers these signals has to. For a body, passing the name on
  (`Automation::goTo` with `arg`) rather than the numbers keeps the tracking rate and "the body's own motion" as
  they are for a go-to from the Mount panel; for a star only the numbers will do.
- `targetRequested(name)`: "Sun", "Moon" or a planet's name, as the Target box has them.
- `siteRequested()`: open Options.
- The chart's toggles and zoom are not kept between runs.
