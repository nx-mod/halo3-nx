#!/usr/bin/env python3
"""hot_functions.py <out> <program.elf> <recording ...> [<program.elf> <recording ...> ...]

Writes halo3/hot_functions.ld: the order the linker puts the most used functions in. The program is 36 MB of code and a
frame runs a little of hundreds of functions all over it, so the processor waits to load code and to look up its pages.
Together at the start they take half the pages or less. Only their place changes, not the code.

A recording is a ralentissements.log ([perf] registro_ralentizaciones), made by the program given before it. Threads
follow one another, the game's main thread first; inside each, the functions seen most come first.
"""

import bisect
import collections
import re
import subprocess
import sys

NM = '/opt/devkitpro/devkitA64/bin/aarch64-none-elf-nm'
# What a thread's name says it does; the rest are the game's own workers.
GROUPS = (('main', 'MAIN_THREAD'), ('ring', 'GPU ring'), ('sound', 'XMA Decoder'), ('other', ''))


def functions(elf):
    found = []
    for line in subprocess.run([NM, '-S', elf], capture_output=True, text=True, check=True).stdout.splitlines():
        q = line.split()
        if len(q) == 4 and q[2] in 'tT':
            found.append((int(q[0], 16), int(q[1], 16), q[3]))
    return sorted(found)


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    weight = collections.defaultdict(collections.Counter)
    size = {}
    table, starts = [], []
    for path in sys.argv[2:]:
        if path.endswith('.elf'):
            table = functions(path)
            starts = [f[0] for f in table]
            continue
        with open(path, errors='ignore') as f:
            windows = re.split(r'(?m)^(?=#\d+ )', f.read())[1:]
        # A single long frame (A-COUP) is mostly loading: what only runs there goes last.
        threads = [(t, 0.001 if 'A-COUP' in w[:40] else 1.0)
                   for w in windows for t in re.split(r'(?m)^(?=   fil ")', w)[1:]]
        for thread, scale in threads:
            name = thread.split('"')[1]
            group = next(g for g, mark in GROUPS if mark in name)
            seen = [(float(p), a) for p, a in re.findall(r'([\d.]+)%\s+pc imagen\+0x([0-9a-f]+)', thread)]
            seen += [(0.1, a) for line in re.findall(r'(?m)^ +more pc (.*)$', thread) for a in line.split()]
            seen += [(0.01, a) for line in re.findall(r'pile (.*)', thread) for a in re.findall(r'imagen\+0x([0-9a-f]+)', line)]
            for w, a in seen:
                at = int(a, 16)
                i = bisect.bisect_right(starts, at) - 1
                if i >= 0 and at < table[i][0] + table[i][1]:
                    # The compiler's suffixes (.isra.0, .constprop.1) change from build to build.
                    function = table[i][2].split('.')[0]
                    weight[group][function] += w * scale
                    size[function] = table[i][1]
    done = {'_start', ''}
    with open(sys.argv[1], 'w') as out:
        out.write('/* Made by tools/hot_functions.py from recordings of the game. The start code has to stay first. */\n'
                  '.text : {\n  KEEP (*(.crt0))\n')
        for group, _ in GROUPS:
            order = [f for f, _ in sorted(weight[group].items(), key=lambda x: (-x[1], x[0])) if f not in done]
            done.update(order)
            out.write(f'  /* {group} */\n')
            for f in order:
                out.write(f'  *(.text.{f} .text.{f}.*)\n')
            print(f'{group}: {len(order)} functions, {sum(size[f] for f in order) / 1e6:.2f} MB')
        out.write('}\n')


if __name__ == '__main__':
    main()
