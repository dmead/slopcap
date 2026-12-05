#!/usr/bin/env python3
"""Makes src/analysis/stars_data.inc, the star catalogue compiled into SlopCap (analysis/stars.hpp), from other people's
data files. third_party/stars/README.md says what they are, whose, under which licenses, and what is done to them.

   tools/stars/make_stars.py --fetch DIR     download the files into DIR (an empty folder of its own), then make the table
   tools/stars/make_stars.py DIR             make it from the files already in DIR

Each file is checked against the SHA-256 recorded here, so the table can only come out as it is in the repository;
--allow-changed goes on with a file that differs (a newer list of names: put its hash and date here and in the README).
Nothing but Python 3 is needed. The files are read as data: nothing in them is run.
"""
import argparse
import hashlib
import json
import math
import os
import sys
import urllib.request

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(REPO, "src", "analysis", "stars_data.inc")

D3 = "https://raw.githubusercontent.com/ofrohn/d3-celestial/7e720a3de062059d4c5400a379146a601d9010e0/"
SOURCES = {   # file: (where from, SHA-256)
    "stars.8.json": (D3 + "data/stars.8.json", "e3ec6cde89bae0dde064d91c1edb9ec53c3c40d5c12fdf5d30f9a4de5dbc2143"),
    "starnames.json": (D3 + "data/starnames.json", "19c84bc885f8a97c3b8e1f6a380084c575a9758dedfe35256e911a823ec3a695"),
    "constellations.json": (D3 + "data/constellations.json", "ab4ae692027cbc042c0d6791a84456a65eb7c55656107fd00c58ff6e55d4d8b2"),
    "constellations.lines.json": (D3 + "data/constellations.lines.json",
                                  "294f66bef5d5cf50b1e17f16d2efa1d97a15131612c68dd935adef6e7373e13c"),
    # (the list as it was on 2026-12-05: "Last updated 2022-04-04". Its address always has the newest one.)
    "IAU-CSN.txt": ("https://www.pas.rochester.edu/~emamajek/WGSN/IAU-CSN.txt",
                    "84fac0c90f1b19abc491c2793469e0caa7b003ad1bc93a790ca41147010d0eb0"),
}
FAINTEST = 6.5   # every star to this magnitude, and the few fainter ones a constellation line ends on
SUPERSCRIPT = str.maketrans("0123456789", "\u2070\u00b9\u00b2\u00b3\u2074\u2075\u2076\u2077\u2078\u2079")


def fail(text):
    sys.exit("make_stars.py: " + text)


def read(folder, name, allow_changed):
    path = os.path.join(folder, name)
    if not os.path.exists(path):
        fail(f"{path} is missing (--fetch downloads it from {SOURCES[name][0]})")
    with open(path, "rb") as f:
        data = f.read()
    got = hashlib.sha256(data).hexdigest()
    if got != SOURCES[name][1]:
        text = f"{name} is not the file the table was made from: SHA-256 {got}, expected {SOURCES[name][1]}"
        if not allow_changed:
            fail(text + " (--allow-changed goes on with it)")
        print("warning: " + text)
    return data.decode("utf-8")


def fetch(folder):
    os.makedirs(folder, exist_ok=True)
    for name, (url, _) in SOURCES.items():
        print("fetching", url)
        request = urllib.request.Request(url, headers={"User-Agent": "make_stars.py"})
        with urllib.request.urlopen(request, timeout=120) as reply, open(os.path.join(folder, name), "wb") as f:
            f.write(reply.read())


def separation(ra1, dec1, ra2, dec2):
    """Degrees between two places given in degrees."""
    a1, d1, a2, d2 = (math.radians(v) for v in (ra1, dec1, ra2, dec2))
    h = math.sin((d2 - d1) / 2) ** 2 + math.cos(d1) * math.cos(d2) * math.sin((a2 - a1) / 2) ** 2
    return math.degrees(2 * math.asin(min(1.0, math.sqrt(h))))


def designation(entry):
    """"α CMa", "π³ Ori", "61 Cyg", "V1803 Cyg": Bayer's letter first, else Flamsteed's number, else the variable star
    name; nothing for a star that has none of them."""
    if not entry or not entry.get("c"):
        return ""
    bayer = entry.get("bayer", "")
    if bayer.startswith("undefined"):   # (one entry of the file is broken so)
        bayer = ""
    if bayer:
        letter = bayer.rstrip("0123456789")
        return letter + bayer[len(letter):].translate(SUPERSCRIPT) + " " + entry["c"]
    if entry.get("flam"):
        return entry["flam"] + " " + entry["c"]
    var = entry.get("var", "")
    if var:
        if var[0] == "V" and var[1:].isdigit():   # V0822 -> V822
            var = "V" + var[1:].lstrip("0")
        return var + " " + entry["c"]
    return ""


def iau_names(text):
    """{Hipparcos number: (name, RA degrees, Dec degrees)} from the IAU Catalog of Star Names. The name is the first
    18 columns (it may have spaces in it); the other fields are counted back from the date, the last but the notes."""
    names = {}
    for line in text.splitlines():
        if not line.strip() or line[0] in "#$":
            continue
        fields = line.split()
        dates = [i for i, f in enumerate(fields) if len(f) == 10 and f[4] == "-" and f[7] == "-" and f[:4].isdigit()]
        if not dates:
            fail("a line of IAU-CSN.txt has no date: " + line)
        hip, ra, dec = fields[dates[-1] - 4], fields[dates[-1] - 2], fields[dates[-1] - 1]
        name = line[:18].strip()
        if hip == "_" or not name.isascii():
            continue
        if int(hip) in names:
            print(f"warning: {name} and {names[int(hip)][0]} both name HIP {hip}; keeping the first")
            continue
        names[int(hip)] = (name, float(ra), float(dec))
    return names


def c_string(text):
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def pool(name, texts, out):
    """A table of texts, each ended by a NUL, the first of them empty: {text: where it starts}."""
    at = {"": 0}
    out.append(f"constexpr char {name}[] =")
    row = '    "\\0"'
    size = 1
    for text in texts:
        if text in at:
            continue
        at[text] = size
        if len(row) > 110:
            out.append(row)
            row = "   "
        row += f" {c_string(text)} \"\\0\""
        size += len(text.encode("utf-8")) + 1
    out.append(row + ";")
    if size > 65535:
        fail(f"{name} is {size} bytes: more than a 16-bit offset reaches")
    return at


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("folder", help="where the data files are (or go, with --fetch)")
    parser.add_argument("--fetch", action="store_true", help="download the data files first")
    parser.add_argument("--allow-changed", action="store_true", help="go on with a file whose hash differs")
    parser.add_argument("--out", default=OUT, help="the table to write (default: src/analysis/stars_data.inc)")
    args = parser.parse_args()
    if args.fetch:
        fetch(args.folder)
    files = {name: read(args.folder, name, args.allow_changed) for name in SOURCES}

    # ---- the stars: every one to FAINTEST, by its Hipparcos number
    catalogue = {}
    by_place = {}
    for feature in json.loads(files["stars.8.json"])["features"]:
        lon, lat = feature["geometry"]["coordinates"]
        bv = feature["properties"]["bv"]
        star = {"hip": int(feature["id"]), "ra": lon % 360.0, "dec": lat, "mag": float(feature["properties"]["mag"]),
                "bv": float(bv) if bv not in ("", None) else None}
        if star["hip"] in catalogue:
            fail(f"HIP {star['hip']} is in stars.8.json twice")
        catalogue[star["hip"]] = star
        by_place.setdefault((lon, lat), []).append(star)

    # ---- the lines: each corner is a star's place, to the last digit
    figures = []   # (constellation, [(hip, hip)])
    line_stars = set()
    for feature in json.loads(files["constellations.lines.json"])["features"]:
        segments = []
        for part in feature["geometry"]["coordinates"]:
            corners = []
            for lon, lat in part:
                here = by_place.get((lon, lat))
                if not here:
                    fail(f"a corner of {feature['id']}'s lines, {lon} {lat}, is no star's place")
                corners.append(min(here, key=lambda s: s["mag"])["hip"])
            for a, b in zip(corners, corners[1:]):
                if a != b and (a, b) not in segments and (b, a) not in segments:
                    segments.append((a, b))
        line_stars.update(h for s in segments for h in s)
        figures.append((feature["id"], segments))

    chosen = [s for s in catalogue.values() if s["mag"] <= FAINTEST or s["hip"] in line_stars]
    chosen.sort(key=lambda s: (s["mag"], s["hip"]))   # brightest first
    index = {s["hip"]: i for i, s in enumerate(chosen)}
    if len(chosen) > 65535:
        fail("more stars than a 16-bit index reaches")

    # ---- their names (the IAU's) and designations
    names = iau_names(files["IAU-CSN.txt"])
    entries = json.loads(files["starnames.json"])
    worst = (0.0, "")
    named = 0
    for s in chosen:
        s["name"] = ""
        if s["hip"] in names:
            name, ra, dec = names[s["hip"]]
            off = separation(s["ra"], s["dec"], ra, dec)
            worst = max(worst, (off, name))
            if off > 0.05:
                fail(f"{name} (HIP {s['hip']}) is {off:.3f} degrees from where the IAU's list has it")
            s["name"] = name
            named += 1
        s["designation"] = designation(entries.get(str(s["hip"])))

    # ---- the constellations: a name, where to write it, and its lines
    labels = {}
    for feature in json.loads(files["constellations.json"])["features"]:
        labels.setdefault(feature["id"], []).append(feature)
    seen = {}
    constellations = []
    lines = []
    for abbreviation, segments in figures:
        nth = seen.get(abbreviation, 0)   # (Serpens is two, in the same order in both files)
        seen[abbreviation] = nth + 1
        if nth >= len(labels.get(abbreviation, [])):
            fail(f"constellations.json has no name for {abbreviation}'s lines")
        label = labels[abbreviation][nth]
        lon, lat = label["geometry"]["coordinates"]
        constellations.append((abbreviation, label["properties"]["name"], (lon % 360.0) / 15.0, lat,
                               int(label["properties"]["rank"]), len(lines), len(segments)))
        lines += [(index[a], index[b]) for a, b in segments]
    if any(seen.get(k, 0) != len(v) for k, v in labels.items()):
        fail("a constellation has a name but no lines")

    # ---- the table
    out = [
        "// The star catalogue's tables, for analysis/stars.cpp. MADE BY tools/stars/make_stars.py: change that, not this.",
        "// Stars: d3-celestial's stars.8.json (Olaf Frohn, BSD 3-Clause; from XHIP, Anderson and Francis 2012), names: the",
        "// IAU Working Group on Star Names' IAU-CSN.txt (CC BY), designations, constellation names and lines: d3-celestial.",
        "// third_party/stars/README.md has the sources, their licenses and what was done to them.",
        f"// {len(chosen)} stars (to magnitude {FAINTEST}, and {sum(1 for s in chosen if s['mag'] > FAINTEST)} fainter that a line ends on),"
        f" brightest first; {named} with a name; {len(lines)} lines; {len(constellations)} constellations.",
        "// clang-format off",
        "",
    ]
    name_at = pool("kStarNames", [s["name"] for s in chosen], out)
    out.append("")
    designation_at = pool("kStarDesignations", [s["designation"] for s in chosen], out)
    out.append("")
    out.append("// RA (hours) and Dec (degrees) J2000, V, B-V, Hipparcos number, where its name and designation are")
    out.append("constexpr Star kStars[] = {")
    for s in chosen:
        bv = f"{s['bv']:.3f}f" if s["bv"] is not None else "kNoColour"
        row = f"{{{s['ra'] / 15.0:.6f},{s['dec']:.4f},{s['mag']:.2f}f,{bv},{s['hip']},{name_at[s['name']]},{designation_at[s['designation']]}}},"
        out.append("    " + row + (f"   // {s['name']}" if s["name"] else ""))
    out.append("};")
    out.append("")
    out.append("// the two stars each line joins, by their place in kStars")
    out.append("constexpr ConstellationLine kLines[] = {")
    for abbreviation, name, _, _, _, first, count in constellations:
        out.append(f"    // {name}")
        row = "   "
        for a, b in lines[first:first + count]:
            if len(row) > 110:
                out.append(row)
                row = "   "
            row += f" {{{a}, {b}}},"
        if count:
            out.append(row)
    out.append("};")
    out.append("")
    out.append("// abbreviation, name, where the name goes (RA hours, Dec degrees, J2000), rank (1: the best known), its lines")
    out.append("constexpr Constellation kConstellations[] = {")
    for abbreviation, name, ra, dec, rank, first, count in constellations:
        out.append(f"    {{{c_string(abbreviation)}, {c_string(name)}, {ra:.4f}, {dec:.2f}, {rank}, {first}, {count}}},")
    out.append("};")
    out.append("// clang-format on")
    with open(args.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out) + "\n")

    print(f"{len(chosen)} stars, {named} named, {sum(1 for s in chosen if s['designation'])} with a designation, "
          f"{len(lines)} lines in {len(constellations)} constellations")
    print(f"the IAU's places agree with the catalogue's within {worst[0] * 3600:.1f} arcsec ({worst[1]})")
    print(f"wrote {args.out} ({os.path.getsize(args.out)} bytes)")


if __name__ == "__main__":
    main()
