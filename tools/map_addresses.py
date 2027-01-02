#!/usr/bin/env python3
"""Finds the addresses of one game in another that shares its code, and carries its codegen files over.

    python3 tools/map_addresses.py a.bin a_init.cpp b.bin b_init.cpp 0x8247D988 ...
    python3 tools/map_addresses.py a.bin a_init.cpp b.bin b_init.cpp --toml in.toml -o out.toml

The first prints the same places in b, the second rewrites every address of a codegen file. a.bin and b.bin are the unpacked programs (REXGLUE_DUMP_IMAGE during codegen). Functions are paired by
their code, without the parts that move between builds, and by who calls whom. What is not found is listed, and left out of the
file.
"""

import argparse
import bisect
import difflib
import re
import sys

import numpy as np

BASE = 0x82000000


def tokens(path):
    """The program as words, without what changes when code or data move."""
    w = np.fromfile(path, dtype=">u4").astype(np.uint64)
    op = w >> np.uint64(26)
    ra = (w >> np.uint64(16)) & np.uint64(31)
    t = w.copy()
    t[op == 18] &= np.uint64(0xFC000003)  # b, bl
    t[op == 15] &= np.uint64(0xFFFF0000)  # lis, addis
    moves = ((op == 14) | (op == 24) | ((op >= 32) & (op <= 55)) | (op == 58) | (op == 62)) & (ra != 1)
    t[moves] &= np.uint64(0xFFFF0000)  # loads, stores and addi, but not the stack's
    return w, t


def shape(w):
    """Each word's operation alone, without registers or numbers."""
    op = w >> np.uint64(26)
    wide = (op == 19) | (op == 31) | (op == 59) | (op == 63) | (op == 4) | (op == 5) | (op == 6)
    return np.where(wide, (op << np.uint64(11)) | (w & np.uint64(0x7FE)), op << np.uint64(11))


def functions(init, size):
    """(start, end) of each function in words, from the generated *_init.cpp."""
    at = sorted({(int(x, 16) - BASE) // 4 for x in re.findall(r"\{\s*0x(82[0-9A-Fa-f]{6})", open(init).read())})
    at = [x for x in at if 0 <= x < size]
    return {x: min(y, x + 20000) for x, y in zip(at, at[1:] + [size])}


def calls(w, start, end):
    """(place, target) of each bl of a function, in words."""
    out = []
    for i in range(start, end):
        x = int(w[i])
        if x >> 26 == 18 and x & 3 == 1:
            d = x & 0x03FFFFFC
            out.append((i, i + (d - 0x04000000 if d & 0x02000000 else d) // 4))
    return out


class Map:
    """Pairs the functions of a and b: first those whose code is found once in each, then the functions that paired ones
    call at the same place, and those between two pairs."""

    def __init__(self, a, b, init_a, init_b):
        self.wa, ta = tokens(a)
        self.wb, tb = tokens(b)
        self.sa, self.sb = shape(self.wa), shape(self.wb)
        self.fa, self.fb = functions(init_a, len(self.wa)), functions(init_b, len(self.wb))
        self.pair, self.back, self.lines = {}, {}, {}
        for ca, cb, least in ((ta, tb, 6), (self.sa, self.sb, 16)):
            seen = []
            for code, funcs in ((ca, self.fa), (cb, self.fb)):
                d = {}
                for s, e in funcs.items():
                    if e - s >= least:
                        d.setdefault(code[s:e].tobytes(), []).append(s)
                seen.append(d)
            for key, x in seen[0].items():
                y = seen[1].get(key, ())
                if len(x) == 1 and len(y) == 1:
                    self.join(x[0], y[0])
        self.starts_a, self.starts_b = sorted(self.fa), sorted(self.fb)
        todo = list(self.pair)
        while todo:
            todo = self.spread(todo) or self.between()

    def join(self, x, y):
        if x in self.pair or y in self.back:
            return False
        self.pair[x], self.back[y] = y, x
        return True

    def align(self, x, y):
        """Runs of equal operations (place in a, place in b, length) of two functions, and how alike they are."""
        if (x, y) not in self.lines:
            m = difflib.SequenceMatcher(None, self.sa[x:self.fa[x]].tolist(), self.sb[y:self.fb[y]].tolist(), autojunk=False)
            self.lines[x, y] = (m.get_matching_blocks()[:-1], m.ratio())
        return self.lines[x, y]

    def alike(self, x, y, least):
        la, lb = self.fa[x] - x, self.fb[y] - y
        return la < 6000 and 2 * min(la, lb) >= least * (la + lb) and self.align(x, y)[1] >= least

    def spread(self, todo):
        new = []
        for x in todo:
            y = self.pair[x]
            if self.fa[x] - x > 6000 or self.fb[y] - y > 6000:
                continue
            there = dict(calls(self.wb, y, self.fb[y]))
            blocks = self.align(x, y)[0]
            for i, target in calls(self.wa, x, self.fa[x]):
                run = next((r for r in blocks if r[0] <= i - x < r[0] + r[2]), None)
                other = there.get(y + run[1] + i - x - run[0]) if run and run[2] >= 4 else None
                if other in self.fb and target in self.fa and target not in self.pair and other not in self.back:
                    if self.alike(target, other, 0.7) and self.join(target, other):
                        new.append(target)
        return new

    def between(self):
        """Functions beside a pair, on the same side in both."""
        new = []
        for a, b in ((self.starts_a, self.starts_b), (self.starts_a[::-1], self.starts_b[::-1])):
            at = {y: i for i, y in enumerate(b)}
            for i in range(1, len(a)):
                before = self.pair.get(a[i - 1])
                if before is None or a[i] in self.pair or at[before] + 1 >= len(b):
                    continue
                y = b[at[before] + 1]
                if y not in self.back and self.alike(a[i], y, 0.8) and self.join(a[i], y):
                    new.append(a[i])
        return new

    def find(self, address):
        i = (address - BASE) // 4
        k = bisect.bisect_right(self.starts_a, i) - 1
        if address & 3 or k < 0 or self.starts_a[k] not in self.pair:
            return None
        x = self.starts_a[k]
        y = self.pair[x]
        if i == x:
            return BASE + 4 * y
        for at_a, at_b, size in self.align(x, y)[0]:
            if at_a <= i - x < at_a + size and (size >= 4 or self.align(x, y)[1] > 0.95):
                return BASE + 4 * (y + at_b + i - x - at_a)
        return None


def carry(text, m):
    """Each address of the file that is found, in b; the table or line of one that is not goes to `lost`."""
    lost, kept = [], [0]

    def swap(block):
        bad = []

        def one(x):
            to = m.find(int(x.group(), 16))
            if to is None:
                bad.append(x.group())
                return x.group()
            kept[0] += 1
            return "0x%08X" % to

        new = re.sub(r"0x82[0-9A-Fa-f]{6}\b", one, block)
        if bad:
            lost.append((bad, block.strip()[:60]))
            return ""
        return new

    out = []
    for block in re.split(r"(?m)^(?=\[\[)", text):
        if block.startswith("[["):
            code = "\n".join(line.split("#")[0].rstrip() for line in block.splitlines() if line.split("#")[0].strip())
            out.append(swap(code + "\n\n"))
        else:
            out += [swap(line) if "0x82" in line.split("#")[0] else line
                    for line in (re.sub(r"\s+#.*", "", x) if "0x82" in x else x for x in block.splitlines(True))
                    for line in [line if line.endswith("\n") else line + "\n"] if "0x82" in line.split("#")[0] or "#" not in line]
    return "".join(out), kept[0], lost


def main():
    p = argparse.ArgumentParser(description="Finds the addresses of one game in another that shares its code.")
    p.add_argument("a", help="the unpacked program")
    p.add_argument("init_a", help="its generated/default/*_init.cpp")
    p.add_argument("b")
    p.add_argument("init_b")
    p.add_argument("address", nargs="*")
    p.add_argument("--toml", help="a codegen file of a")
    p.add_argument("-o", "--out", help="the same file for b")
    args = p.parse_args()
    m = Map(args.a, args.b, args.init_a, args.init_b)
    print("%d of %d functions of a are in b" % (len(m.pair), len(m.fa)), file=sys.stderr)
    for text in args.address:
        to = m.find(int(text, 16))
        print(text, "0x%08X" % to if to else "not found")
    if args.toml:
        new, kept, lost = carry(open(args.toml).read(), m)
        open(args.out, "w").write(new)
        print("%s: %d addresses carried over, %d entries left out" % (args.out, kept, len(lost)))
        for bad, block in lost:
            print("  not found: %s in %s" % (", ".join(bad[:3]), block.splitlines()[0]))


if __name__ == "__main__":
    main()
