#!/usr/bin/env python3
"""Copies Halo 3's 13 downloadable maps from Halo 3: ODST's second disc (Halo 3: Mythic) into one folder for the game.

    python3 tools/extract_dlc.py "Halo 3 ODST Disc 2.iso"          also takes an extracted disc's folder
    python3 tools/extract_dlc.py "Halo 3 ODST Disc 2.iso" -o dlc   another place than ./mythic

Needs only Python 3.8 or later. docs/dlc.md says where the folder goes.
"""

import argparse
import os
import shutil
import sys

from fase1_extraer import detectar_base, extraer, leer_descriptor, recorrer

# The map's file, its pictures' name and its title.
MAPS = [
    ("armory", "dlc_armory", "Rat's Nest"),
    ("bunkerworld", "dlc_bunkerworld", "Standoff"),
    ("warehouse", "dlc_warehouse", "Foundry"),
    ("ghosttown", "dlc_ghost_town", "Ghost Town"),
    ("lockout", "dlc_lockout", "Blackout"),
    ("sidewinder", "dlc_sidewinder", "Avalanche"),
    ("chillout", "dlc_chillout", "Cold Storage"),
    ("descent", "dlc_descent", "Assembly"),
    ("sandbox", "dlc_sandbox", "Sandbox"),
    ("spacecamp", "dlc_space_camp", "Orbital"),
    ("docks", "dlc_docks", "Longshore"),
    ("fortress", "dlc_citadel", "Citadel"),
    ("midship", "dlc_midship", "Heretic"),
]
PICTURES = (".blf", "_sm.blf", "_variant.blf", "_clip.blf", "_film.blf")


def wanted(name, picture):
    """The map's files on the disc. The game wants them side by side, without the disc's folders."""
    return ["maps/info/%s.mapinfo" % name, "maps/%s.map" % name] + ["maps/images/" + picture + p for p in PICTURES]


def read_folder(folder):
    """The folder's files by their path in lower case, each with its size and how to copy it."""
    files = {}
    for where, _, names in os.walk(folder):
        for name in names:
            path = os.path.join(where, name)
            key = os.path.relpath(path, folder).replace(os.sep, "/").lower()
            files[key] = (os.path.getsize(path), lambda to, path=path: shutil.copyfile(path, to))
    return files


def read_iso(disc):
    """The same for the files of an .iso."""
    base, _ = detectar_base(disc)
    return {path.lower(): (e["tam"], lambda to, e=e: extraer(disc, base, e, to))
            for path, e in recorrer(disc, base, *leer_descriptor(disc, base)) if not e["dir"]}


def copy_maps(files, out):
    missing = [path for name, picture, _ in MAPS for path in wanted(name, picture) if path not in files]
    if missing:
        sys.exit("This is not Halo 3: ODST's second disc, or it is not complete. Missing: %s%s"
                 % (", ".join(missing[:3]), " and %d more" % (len(missing) - 3) if len(missing) > 3 else ""))
    paths = [path for name, picture, _ in MAPS for path in wanted(name, picture)]
    need = sum(files[path][0] for path in paths)
    os.makedirs(out, exist_ok=True)
    if shutil.disk_usage(out).free < need:
        sys.exit("Not enough space: the maps take %.1f GB." % (need / 1e9))
    for number, (name, picture, title) in enumerate(MAPS, 1):
        print("%2d/%d  %s" % (number, len(MAPS), title), flush=True)
        for path in wanted(name, picture):
            size, copy = files[path]
            to = os.path.join(out, os.path.basename(path))
            if os.path.exists(to) and os.path.getsize(to) == size:
                continue
            copy(to + ".part")
            if path.endswith(".map"):
                with open(to + ".part", "rb") as f:
                    if f.read(8) != b"head\0\0\0\x0b":
                        sys.exit("%s is not a Halo 3 map." % path)
            os.replace(to + ".part", to)
    print("Done: %.1f GB in %s" % (need / 1e9, out))


def main():
    p = argparse.ArgumentParser(description="Copies Halo 3's downloadable maps from ODST's second disc.")
    p.add_argument("disc", help="the .iso, or the extracted disc's folder")
    p.add_argument("-o", "--out", default="mythic", help="the folder to make (default: mythic)")
    args = p.parse_args()
    if os.path.isdir(args.disc):
        copy_maps(read_folder(args.disc), args.out)
    elif os.path.isfile(args.disc):
        with open(args.disc, "rb") as disc:
            copy_maps(read_iso(disc), args.out)
    else:
        sys.exit("Not found: %s" % args.disc)


if __name__ == "__main__":
    main()
