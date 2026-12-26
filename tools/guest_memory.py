# Lets the build drop `volatile` from the recompiled code's guest memory accesses.
#
# The codegen reads and writes guest memory through volatile pointers, so the compiler can neither reuse a value
# it has just loaded nor drop or combine accesses. This step makes two edits to the generated code:
#
#   *_pch.h        REX_LOAD_* / REX_STORE_* and the REX_STACK_ ones use REX_GUEST_VOLATILE instead of `volatile`. The REX_MM_* macros
#                  (GPU and audio registers) stay volatile.
#   *_recomp.N.cpp every loop header (a label that a later goto jumps back to) gets REX_LOOP_BARRIER().
#
# Both macros default to the original behaviour. HALO3_PLAIN_MEMORY (halo3/CMakeLists.txt) defines REX_PLAIN_MEMORY:
# plain accesses, plus a compiler barrier per loop turn. Without the barrier a loop that waits for another thread
# to write a value would load it once and spin forever.
#
# Run it after every codegen (tools/codegen.sh does). Running it twice changes nothing.
#
# Usage: python tools/guest_memory.py --gen <generated folder>
import os
import re
import sys

MACROS = '''// Added by tools/guest_memory.py.
#ifdef REX_PLAIN_MEMORY
#define REX_GUEST_VOLATILE
#define REX_LOOP_BARRIER() __asm__ __volatile__("" ::: "memory")
#else
#define REX_GUEST_VOLATILE volatile
#define REX_LOOP_BARRIER() ((void)0)
#endif

'''
FUNC = re.compile(r'^DEFINE_REX_FUNC\(')
LABEL = re.compile(r'^(loc_[0-9A-F]+):\s*$')
GOTO = re.compile(r'\bgoto (loc_[0-9A-F]+);')


def edit_pch(text):
    if 'REX_GUEST_VOLATILE' in text:
        return text, 0
    out, n, dentro = [], 0, False
    for line in text.split('\n'):
        # A macro may continue on the next line.
        dentro = dentro or bool(re.match(r'#define REX_(STACK_)?(LOAD|STORE)_U(8|16|32|64)\(', line))
        if dentro:
            line, k = re.subn(r'<volatile (u\d+)\*>', r'<REX_GUEST_VOLATILE \1*>', line)
            n += k
        dentro = dentro and line.endswith('\\')
        out.append(line)
    if n != 16:
        sys.exit('guest_memory: expected 16 access macros in the pch, found %d: the template changed' % n)
    text = '\n'.join(out)
    first = text.index('#define REX_LOAD_U8(')
    return text[:first] + MACROS + text[first:], n


def edit_code(text):
    if 'REX_LOOP_BARRIER' in text:
        return text, 0
    lines = text.split('\n')
    labels, headers = {}, set()
    for i, line in enumerate(lines):
        if FUNC.match(line):
            labels = {}
            continue
        m = LABEL.match(line)
        if m:
            labels[m.group(1)] = i
            continue
        for target in GOTO.findall(line):
            if target in labels:
                headers.add(labels[target])
    for i in headers:
        lines[i] += ' REX_LOOP_BARRIER();'
    return '\n'.join(lines), len(headers)


def main():
    gen = sys.argv[sys.argv.index('--gen') + 1]
    macros = loops = 0
    for f in sorted(os.listdir(gen)):
        pch = f.endswith('_pch.h')
        if not pch and not re.match(r'\w+_recomp\.\d+\.cpp$', f):
            continue
        path = os.path.join(gen, f)
        text = open(path, encoding='utf-8').read()
        new, n = edit_pch(text) if pch else edit_code(text)
        if new != text:
            open(path, 'w', encoding='utf-8', newline='\n').write(new)
        if pch:
            macros += n
        else:
            loops += n
    print('guest memory: %d access macros, %d loop headers' % (macros, loops))


if __name__ == '__main__':
    main()
