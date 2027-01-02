#!/usr/bin/env python3
"""Checks tools/extract_dlc.py with a small made-up disc, as a folder and as an .iso."""

import os
import struct
import subprocess
import sys
import tempfile

TOOLS = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, TOOLS)
from extract_dlc import MAPS, wanted  # noqa: E402

SECTOR = 2048


def make_iso(tree):
    """An XDVDFS image. `tree` maps names to bytes, or to another tree."""
    image = bytearray(34 * SECTOR)

    def put(data):
        sector = len(image) // SECTOR
        image.extend(data + bytes(-len(data) % SECTOR))
        return sector, len(data)

    def put_folder(folder):
        placed = [(name, put_folder(v) + (0x10,) if isinstance(v, dict) else put(v) + (0,)) for name, v in folder.items()]
        table = bytearray()
        for i, (name, (sector, size, kind)) in enumerate(placed):
            length = (14 + len(name) + 3) & ~3
            right = (len(table) + length) // 4 if i + 1 < len(placed) else 0
            table += (struct.pack("<HHIIBB", 0, right, sector, size, kind, len(name)) + name.encode()).ljust(length, b"\xff")
        return put(bytes(table))

    root = put_folder(tree)
    volume = b"MICROSOFT*XBOX*MEDIA" + struct.pack("<II", *root)
    image[32 * SECTOR:32 * SECTOR + len(volume)] = volume
    image[32 * SECTOR + 0x7EC:33 * SECTOR] = b"MICROSOFT*XBOX*MEDIA"
    return bytes(image)


def run(disc, out):
    return subprocess.run([sys.executable, os.path.join(TOOLS, "extract_dlc.py"), disc, "-o", out],
                          capture_output=True, text=True)


with tempfile.TemporaryDirectory() as work:
    files = {path: (b"head\0\0\0\x0b" if path.endswith(".map") else b"") + path.encode() * 200
             for name, picture, _ in MAPS for path in wanted(name, picture)}
    tree = {"default.xex": b"XEX2", "Maps": {"info": {}, "images": {}}}
    for path, data in files.items():
        parts = path.split("/")
        (tree["Maps"] if len(parts) == 2 else tree["Maps"][parts[1]])[parts[-1]] = data
        os.makedirs(os.path.join(work, "disc", os.path.dirname(path)), exist_ok=True)
        with open(os.path.join(work, "disc", path), "wb") as f:
            f.write(data)
    with open(os.path.join(work, "disc.iso"), "wb") as f:
        f.write(make_iso(tree))

    for disc in ("disc", "disc.iso"):
        out = os.path.join(work, "out-" + disc)
        for _ in range(2):  # the second time there is nothing left to copy
            done = run(os.path.join(work, disc), out)
            assert done.returncode == 0, done.stderr
        assert sorted(os.listdir(out)) == sorted(os.path.basename(p) for p in files)
        for path, data in files.items():
            with open(os.path.join(out, os.path.basename(path)), "rb") as f:
                assert f.read() == data, path

    os.remove(os.path.join(work, "disc", "maps", "docks.map"))
    refused = run(os.path.join(work, "disc"), os.path.join(work, "no"))
    assert refused.returncode != 0 and "docks.map" in refused.stderr and not os.path.exists(os.path.join(work, "no"))
print("extract dlc test passed")
