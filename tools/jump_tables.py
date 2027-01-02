#!/usr/bin/env python3
"""Lists the jump tables of an unpacked program (REXGLUE_DUMP_IMAGE during codegen) as [[switch_tables]] for the codegen.

    python3 tools/jump_tables.py out/odst_image.bin > odst/switch_tables.toml

Only tables of whole addresses placed right after their bctr, the kind ReXGlue cuts to one entry when nothing checks the index
before the jump. Such a table ends where the code goes on: at its lowest target after it.
"""

import sys

import numpy as np

BASE = 0x82000000


def tables(w):
    for i in np.flatnonzero(w == 0x4E800420):  # bctr
        i = int(i)
        # lis r12 / addi r12 (the table's address) / slwi r0,index,2 / lwzx r0,r12,r0 / mtctr r0, with others in between
        before = [int(x) for x in w[max(0, i - 12):i]]
        shift = next((x for x in reversed(before) if x & 0xFC00FFFF == 0x5400103A), None)
        if shift is None or not any(x & 0xFC0007FE == 0x7C00002E for x in before):
            continue
        start = i + 1
        end = len(w)
        labels = []
        at = start
        while at < end:
            target = int(w[at])
            place = (target - BASE) // 4
            if target & 3 or not BASE <= target < BASE + 4 * len(w) or abs(place - i) > 0x8000:
                break
            labels.append(target)
            if place > i:
                end = min(end, place)
            at += 1
        if labels:
            yield BASE + 4 * i, (shift >> 21) & 31, labels


if __name__ == "__main__":
    print("# Jump tables of the program, by tools/jump_tables.py.\n")
    for address, register, labels in tables(np.fromfile(sys.argv[1], dtype=">u4")):
        print("[[switch_tables]]\naddress = 0x%08X\nregister = %d\nlabels = [%s]\n"
              % (address, register, ", ".join("0x%08X" % x for x in labels)))
