#!/usr/bin/env python3
"""Finds Halo 3's shader containers in its map files, for the shader library.

Halo 3 keeps its compiled shaders inside the maps' tag data as Xbox 360 shader containers in the 2008 format
(signature 10 2A 11 00 for pixel shaders, 10 2A 11 01 for vertex shaders), the format XenosRecomp reads as it is,
but without a constant table (its offset is 0): the names of the constants are in Bungie's own tags.
This is the first step of the shader library (see shaders/README.md and halo3/PORTING.md): the same as NFS's
nfsmw_buscar_contenedores, for the newer format, and reading the maps either from a game folder or straight out of
the disc image.

A map keeps only the headers in its tag data. The code they describe lies elsewhere, in one pool: in the order of the
headers, each aligned to 32 bytes (a header left out shifts all the code after it). Nothing in the headers says where the pool begins, so it is found by its contents: the
one place where a sample of the shaders all start with a valid control flow program.

A header is a candidate, not a validated shader: the translator checks each one again. The same container appears in many
maps, so each distinct container is written once, whole (header and code), named in the order first found (p_000000.bin,
v_000001.bin, one counter for both kinds) with its first source in procedencia.tsv: the map, the header's place in it and
the length. The scan order (the maps sorted by name) must not change, or the names change.

Usage:
  halo3_shader_containers.py <game folder or .iso> <new output folder> [map name ...]

With map names (for example mainmenu), only those maps are scanned.
"""

import hashlib
import mmap
import os
import struct
import sys

MAX_CONTAINER = 1 << 20
POOL_ALIGNMENT = 0x1000
SAMPLE = 48


def disc_maps(iso):
    """Yields (name, open file, offset, length) for every .map in an Xbox 360 (GDFX) disc image."""
    f = open(iso, 'rb')
    base = None
    for off in (0, 0xFB20, 0x20600, 0x2080000, 0xFD90000):  # byte offsets, as DiscImageDevice
        f.seek(off + 32 * 2048)
        if f.read(20) == b'MICROSOFT*XBOX*MEDIA':
            base = off
            break
    if base is None:
        sys.exit(f'{iso}: not an Xbox 360 disc image')
    root_sector, root_size = struct.unpack('<II', f.read(8))
    found = []

    def walk(sector, size, path):
        f.seek(base + sector * 2048)
        data = f.read(size)

        def node(o):
            if o * 4 + 14 > len(data):
                return
            left, right, sec, length, attr, name_len = struct.unpack('<HHIIBB', data[o * 4:o * 4 + 14])
            if left == 0xFFFF and right == 0xFFFF:
                return
            name = data[o * 4 + 14:o * 4 + 14 + name_len].decode('latin1')
            if left:
                node(left)
            p = path + '/' + name
            if attr & 0x10:
                if length:
                    walk(sec, length, p)
            elif p.lower().endswith('.map'):
                found.append((p, base + sec * 2048, length))
            if right:
                node(right)

        node(0)

    walk(root_sector, root_size, '')
    for p, off, length in sorted(found):
        yield p, f, off, length


def folder_maps(folder):
    maps = os.path.join(folder, 'maps')
    for name in sorted(os.listdir(maps)):
        if name.lower().endswith('.map'):
            path = os.path.join(maps, name)
            yield '/maps/' + name, open(path, 'rb'), 0, os.path.getsize(path)


def headers(data, start, end):
    """The shader headers in data[start:end], as (offset, kind, header length, code length, microcode offset, its length)."""
    found = []
    i = start
    while True:
        i = data.find(b'\x10\x2a\x11', i, end)
        if i < 0 or i + 36 > end:
            return found
        virtual, physical = struct.unpack_from('>II', data, i + 4)
        shader, = struct.unpack_from('>I', data, i + 24)
        if 36 <= virtual < 0x10000 and physical < MAX_CONTAINER and shader + 32 <= virtual:
            at, size = struct.unpack_from('>II', data, i + shader)
            if size and size % 4 == 0 and at + size <= physical:
                found.append((i, data[i + 3] & 1, virtual, physical, at, size))
        i += 4


def is_program(data, at, size):
    """Whether the microcode at data[at:at + size] starts with control flow that ends and stays inside it."""
    first = size // 12  # the first instruction ends the control flow
    clause = 0
    while clause // 2 < first:
        pair = at + clause // 2 * 12
        if pair + 12 > at + size:
            return False
        a, b, c = struct.unpack_from('>III', data, pair)
        low, high = ((b >> 16) | (c << 16), c >> 16) if clause & 1 else (a, b & 0xFFFF)
        opcode = high >> 12
        if opcode in (1, 2, 3, 4, 5, 6, 13, 14):  # the kinds of exec
            address, count = low & 0xFFF, (low >> 12) & 7
            if address <= clause // 2 or (address + count) * 12 > size:
                return False
            first = min(first, address)
            if opcode in (2, 4, 6, 14):
                return True
        clause += 1
    return False


def find_pool(data, start, end, found):
    """Where the pool with the code of those headers begins, and each one's place in it; None if it is not there."""
    places = []
    total = 0
    for header in found:
        places.append(total)
        total += (header[3] + 31) & ~31
    step = max(1, len(found) // SAMPLE)
    sample = [(places[n] + found[n][4], found[n][5]) for n in range(0, len(found), step)]
    for base in range(start, end - total + 1, POOL_ALIGNMENT):
        if all(is_program(data, base + at, size) for at, size in sample):
            return base, places
    return None


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    source, out, only = sys.argv[1], sys.argv[2], set(sys.argv[3:])
    if os.path.exists(out):
        sys.exit(f'{out} already exists')
    os.makedirs(out)
    maps = disc_maps(source) if os.path.isfile(source) else folder_maps(source)
    seen = set()
    counter = 0
    with open(os.path.join(out, 'procedencia.tsv'), 'w') as index:
        index.write('archivo\torigen\tdesplazamiento\tlongitud\n')
        for name, f, offset, length in maps:
            if only and os.path.splitext(os.path.basename(name))[0] not in only:
                continue
            data = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
            found = headers(data, offset, offset + length)
            pool = find_pool(data, offset, offset + length, found) if found else None
            if pool is None:
                print(f'{name}: {len(found)} headers' + (', their code was not found' if found else ''), flush=True)
                continue
            new = 0
            for (i, kind, virtual, physical, _, _), place in zip(found, pool[1]):
                blob = data[i:i + virtual] + data[pool[0] + place:pool[0] + place + physical]
                key = hashlib.sha1(blob).digest()
                if key in seen:
                    continue
                file = f"{'v' if kind else 'p'}_{counter:06d}.bin"
                counter += 1
                seen.add(key)
                with open(os.path.join(out, file), 'wb') as w:
                    w.write(blob)
                index.write(f'{file}\t{name}\t{i - offset}\t{len(blob)}\n')
                new += 1
            print(f'{name}: {len(found)} containers, {new} new, code at {pool[0] - offset:#x}', flush=True)
    print(f'{counter} distinct containers in {out}')


if __name__ == '__main__':
    main()
