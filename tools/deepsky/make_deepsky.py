#!/usr/bin/env python3
"""Makes src/analysis/deepsky_data.inc, the deep-sky catalogue compiled into SlopCap (analysis/deepsky.hpp), from
OpenNGC. third_party/deepsky/README.md says what it is, whose, under which license, and what is done to it.

   tools/deepsky/make_deepsky.py --fetch DIR     download the files into DIR (an empty folder of its own), then make the table
   tools/deepsky/make_deepsky.py DIR             make it from the files already in DIR

Each file is checked against the SHA-256 recorded here, so the table can only come out as it is in the repository;
--allow-changed goes on with a file that differs (a newer OpenNGC: put its commit and hashes here and in the README).
Nothing but Python 3 is needed. The files are read as data: nothing in them is run.
"""
import argparse
import csv
import hashlib
import io
import os
import re
import sys
import urllib.request

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(REPO, "src", "analysis", "deepsky_data.inc")

OPENNGC = "https://raw.githubusercontent.com/mattiaverga/OpenNGC/be3cd6c5498806a2fbb2f7e0452ef802dbb02be0/database_files/"
SOURCES = {   # file: (where from, SHA-256)
    "NGC.csv": (OPENNGC + "NGC.csv", "54abea0b57b0a103831bfc7a8e3a99a23acfbf4bb581fcf3d8af539cbb826c84"),
    "addendum.csv": (OPENNGC + "addendum.csv", "c93f983dda6780b76b7b2e9271a856a892627710148a982ee98101a54c642fdd"),
}

# OpenNGC's object types, as analysis::DeepSkyKind has them. Those not here (a star, a double star, a duplicate entry,
# one that doesn't exist, a nova) are never taken.
KINDS = {
    "G": "Galaxy", "GPair": "GalaxyGroup", "GTrpl": "GalaxyGroup", "GGroup": "GalaxyGroup",
    "GCl": "GlobularCluster", "OCl": "OpenCluster", "*Ass": "StarCloud",
    "PN": "PlanetaryNebula", "HII": "EmissionNebula", "EmN": "EmissionNebula", "RfN": "ReflectionNebula",
    "Neb": "Nebula", "Cl+N": "ClusterNebula", "SNR": "SupernovaRemnant", "DrkN": "DarkNebula", "Other": "Other",
}


def fail(text):
    sys.exit("make_deepsky.py: " + text)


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
    return list(csv.DictReader(io.StringIO(data.decode("utf-8")), delimiter=";"))


def fetch(folder):
    os.makedirs(folder, exist_ok=True)
    for name, (url, _) in SOURCES.items():
        print("fetching", url)
        with urllib.request.urlopen(url, timeout=60) as r, open(os.path.join(folder, name), "wb") as f:
            f.write(r.read())


def designation(name):
    """OpenNGC's name as people write it: NGC0224 -> NGC 224, IC0434 -> IC 434, B033 -> B 33, Mel022 -> Mel 22,
    Cl399 -> Cr 399 (Collinder), ESO056-115 -> ESO 56-115, HCG092 -> HCG 92, C009 -> C 9."""
    m = re.fullmatch(r"([A-Za-z]+)(\d+)(.*)", name)
    if not m:
        return name
    prefix, number, rest = m.groups()
    prefix = {"Cl": "Cr"}.get(prefix, prefix)
    rest = re.sub(r"^-0*(\d)", r"-\1", rest)
    return f"{prefix} {int(number)}{rest}"


def hours(text):
    h, m, s = text.split(":")
    return int(h) + int(m) / 60 + float(s) / 3600


def degrees(text):
    sign = -1 if text.startswith("-") else 1
    d, m, s = text.lstrip("+-").split(":")
    return sign * (int(d) + int(m) / 60 + float(s) / 3600)


def number(text, none):
    return float(text) if text.strip() else none


def single(x):
    """A float literal for C++: 8 -> 8.0f, 6.25 -> 6.25f."""
    text = f"{x:g}"
    return text + (".0f" if re.fullmatch(r"-?\d+", text) else "f")


def literal(text):
    if any(ord(c) > 126 or ord(c) < 32 for c in text):
        fail(f"{text!r}: only plain ASCII is written into the table")
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("folder")
    ap.add_argument("--fetch", action="store_true", help="download the files into FOLDER first")
    ap.add_argument("--allow-changed", action="store_true")
    a = ap.parse_args()
    if a.fetch:
        fetch(a.folder)
    rows = read(a.folder, "NGC.csv", a.allow_changed) + read(a.folder, "addendum.csv", a.allow_changed)

    objects, skipped = [], []
    for r in rows:
        messier = int(r["M"]) if r["M"] else 0
        caldwell = 0
        found = re.findall(r"\bC (\d{3})\b", r["Identifiers"])
        if found:
            caldwell = int(found[0])
        elif re.fullmatch(r"C\d{3}", r["Name"]):
            caldwell = int(r["Name"][1:])
        names = [n.strip() for n in r["Common names"].split(",") if n.strip()]
        if not (messier or caldwell or names):
            continue
        if r["Name"] == "M102":   # (a duplicate of M 101: what M 102 was is argued over, and OpenNGC says neither)
            skipped.append((r["Name"], "a duplicate of M 101"))
            continue
        if r["Type"] not in KINDS:
            if messier or caldwell:
                skipped.append((r["Name"], f"type {r['Type']}"))
            continue
        major = number(r["MajAx"], 0.0)
        if major <= 0:
            skipped.append((r["Name"], "no size"))
            continue
        minor = number(r["MinAx"], major) or major
        angle = number(r["PosAng"], -1.0)
        if minor >= major:   # (round: no angle to speak of)
            minor, angle = major, -1.0
        magnitude = number(r["V-Mag"], number(r["B-Mag"], 99.0))
        name = names[0] if names else ""
        if name.lower().startswith("the "):
            name = name[4:]
        objects.append({
            "designation": designation(r["Name"]), "name": name, "kind": KINDS[r["Type"]],
            "ra": hours(r["RA"]), "dec": degrees(r["Dec"]), "major": major, "minor": minor, "angle": angle,
            "magnitude": magnitude, "messier": messier, "caldwell": caldwell,
            "constellation": {"Se1": "Ser", "Se2": "Ser"}.get(r["Const"], r["Const"]),   # (OpenNGC's for Serpens' halves)
            "sort": (0, messier) if messier else (1, caldwell) if caldwell else (2, 0),
        })

    # each Messier and Caldwell number once
    for key in ("messier", "caldwell"):
        seen = {}
        for o in objects:
            if o[key]:
                if o[key] in seen:
                    fail(f"{key} {o[key]} twice: {seen[o[key]]} and {o['designation']}")
                seen[o[key]] = o["designation"]
    objects.sort(key=lambda o: (o["sort"], o["designation"]))
    messiers = sum(1 for o in objects if o["messier"])
    caldwells = sum(1 for o in objects if o["caldwell"])
    if messiers < 105 or caldwells < 100:
        fail(f"only {messiers} Messier and {caldwells} Caldwell objects: is this OpenNGC?")

    out = [
        "// The deep-sky catalogue's table, for analysis/deepsky.cpp. MADE BY tools/deepsky/make_deepsky.py: change that, not this.",
        "// From OpenNGC by Mattia Verga (https://github.com/mattiaverga/OpenNGC, commit be3cd6c, 2026-10-18), under",
        "// CC BY-SA 4.0 (https://creativecommons.org/licenses/by-sa/4.0/); this table, a selection from it in another form,",
        "// is shared under the GNU GPL 3, which Creative Commons lists as compatible. third_party/deepsky/README.md has the",
        "// source, its license and what was done to it.",
        f"// {len(objects)} objects: {messiers} Messier, {caldwells} Caldwell, and the rest with a name; Messier's first, then",
        "// Caldwell's, then the others by designation.",
        "// clang-format off",
        "",
        "constexpr DeepSkyObject kDeepSky[] = {",
    ]
    for o in objects:
        out.append(
            f"    {{{literal(o['designation'])}, {literal(o['name'])}, DeepSkyKind::{o['kind']}, {o['ra']:.6f}, {o['dec']:.5f}, "
            f"{single(o['major'])}, {single(o['minor'])}, {single(o['angle'])}, {single(o['magnitude'])}, {o['messier']}, {o['caldwell']}, "
            f"{literal(o['constellation'])}}},")
    out += ["};", ""]
    with open(OUT, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out))
    print(f"wrote {OUT}: {len(objects)} objects ({messiers} Messier, {caldwells} Caldwell)")
    for name, why in skipped:
        print(f"  left out {name}: {why}")


if __name__ == "__main__":
    main()
