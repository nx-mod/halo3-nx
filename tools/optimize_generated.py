#!/usr/bin/env python3
"""Optimizes the recompiled code of one module, after tools/llamadas_directas.py. It changes no result.

    python tools/optimize_generated.py --gen halo3/generated/default [--report]

What GCC cannot do by itself with the generated code, and this step does for it:

1. Registers as locals, all of them. Functions pass their arguments and results in ctx, in memory, and GCC cannot keep
   r0-r13, f0-f13, v0-v13, v32-v63 and lr in the processor's registers: it writes them back again and again, inside loops
   too, since any call or any other thread might look. A liveness analysis of the whole program (what each function reads
   before writing it, and what some caller reads after a call) says exactly what has to be in ctx, and when. Every
   function keeps its registers in local variables; it loads the ones it is given at its start, stores before a call only
   what the callee may read, loads after it only what is read later, and stores at a return only what a caller reads.
   What the analysis does not understand counts as reading everything, and such a function is left as it was.
2. Addresses. REX_LOAD_U32(rA.u32 + 28) adds in 32 bits, which an ARM load cannot do by itself: an instruction per access.
   REX_LOAD_U32_D(rA.u32, 28) adds in 64 bits: base + rA is computed once and the displacement goes in the load. The two
   differ only past the ends of the 4 GB guest space, where nothing is mapped.
3. Plain memory. Guest accesses are volatile so that a loop that waits for another thread sees its write. A compiler
   barrier per loop turn does that; the rest can be plain (as tools/guest_memory.py, which this replaces).
4. 32-bit rotates (rlwinm, rlwimi) without the 64-bit copy of the register, when the mask leaves out the upper half.

--report also says what the analysis found out about indirect calls: only arguments and results, if all is well.
"""
import os
import re
import sys
import time

MARK = '// Added by tools/optimize_generated.py.'
MACROS = MARK + '''
#define REX_LOOP_BARRIER() __asm__ __volatile__("" ::: "memory")
#if REX_PLATFORM_WIN32 || (REX_PLATFORM_MAC && REX_ARCH_ARM64)
#define REX_HOST_D(x, d) (base + (u32)((u32)(x) + (d)) + REX_PHYS_HOST_OFFSET((u32)(x) + (d)))
#else
#define REX_HOST_D(x, d) (base + (uint64_t)(uint32_t)(x) + (int64_t)(d))
#endif
#define REX_LOAD_F32(x) rex::ppc::fp_load(base + (u32)(x) + REX_PHYS_HOST_OFFSET(x))
#define REX_LOAD_F32_D(x, d) rex::ppc::fp_load(REX_HOST_D(x, d))
#define REX_STORE_F32(x, y) rex::ppc::fp_store(base + (u32)(x) + REX_PHYS_HOST_OFFSET(x), y)
#define REX_STORE_F32_D(x, d, y) rex::ppc::fp_store(REX_HOST_D(x, d), y)
'''

# ---- the registers of the analysis, as bits, in the order they have in PPCContext -------------------------------------
NAMES = ['r3', 'r0', 'r1'] + ['r%d' % i for i in range(4, 14)] + ['f%d' % i for i in range(14)] + \
        ['v%d' % i for i in range(14)] + ['v%d' % i for i in range(32, 64)] + ['lr']
BIT = {n: 1 << i for i, n in enumerate(NAMES)}
ALL = (1 << len(NAMES)) - 1


def bits(*names):
    return sum(BIT[n] for n in names)


ABI_ARGS = bits('r1', 'r13', *['r%d' % i for i in range(3, 11)], *['f%d' % i for i in range(1, 14)], *['v%d' % i for i in range(1, 14)])
RESULTS = bits('r3', 'f1', 'v1')
FRAME = bits('r1', 'r13')
BACK = RESULTS | FRAME
# What a hook or the kernel may look at: the arguments, and what the compiler's own helpers use.
HOOK_READS = ABI_ARGS | bits('r0', 'r11', 'r12', 'lr')
if os.environ.get('OPTIMIZE_TEST'):     # the SDK's instruction tests (tests/ppc) look at every register, before and after
    ABI_ARGS = RESULTS = FRAME = BACK = HOOK_READS = ALL
FUNC = re.compile(r'^DEFINE_REX_FUNC\((\w+)\)')
LABEL = re.compile(r'^\s*(loc_[0-9A-F]+):')
GOTO = re.compile(r'\bgoto (loc_[0-9A-F]+);')
TOKEN = re.compile(r'\bctx\.((?:r|f|v)\d+|lr)\b')
DEF = re.compile(r'^\t+(?:ctx\.(r\d+)\.[us]64|ctx\.(f\d+)\.(?:f64|u64|s64)|ctx\.(lr)|ctx\.((?:r|f|v)\d+)) = (.*);$')
VDEF = re.compile(r'^\t+simde_mm_storeu?_(?:ps|pd|si128)\((?:\(simde__m128i\s*\*\))?ctx\.(v\d+)\.\w+, (.*)\);$')
# Lines that only read registers, unless one of them is assigned to on the way.
JUMP = re.compile(r'\b(?:return|goto|break|continue|throw)\b(?!.*")')
JUMPS = re.compile(r'(?:return;|goto loc_[0-9A-F]+;|if \([^{;]*\) goto loc_[0-9A-F]+;)(?:\s*//.*)?$')
# After a call that shares the registers above r13 with a piece of the function: ctx gets its own back.
GIVEN_BACK = re.compile(r'^\t+(?:\w+ = ctx\.\w+; )?ctx\.(\w+) = s_\1;$')
READS = re.compile(r'^\t+(?:REX_(?:MM_)?STORE_U\d+\(|temp\.\w+ = |ea = |cr\d\.(?:Compare|SetFromMask)\(|if \(|switch \(|'
                   r'xer\.\w+ = |rex::ppc::simd::StoreVector\w+\(|simde_mm_store_si128\(\(simde__m128i\*\)REX_RAW_ADDR\()')
WRITES = re.compile(r'&\s*ctx\.|\bctx\.(?:[rfv]\d+|lr)[\w.\[\]]*\s*(?:[-+*/|&^]|<<|>>)?=(?!=)|\+\+|--')
TRAP = re.compile(r'^(\t+)if \((.*)\) (ppc_trap\(ctx, base, \w+\));$')
ROTATE = re.compile(r'__builtin_rotateleft64\(((?:ctx\.)?r\d+)\.u32 \| \(\1\.u64 << 32\), (\d+)\) & 0x([0-9A-F]{1,8})\b(?!u)')
CALL = re.compile(r'^\t+(\w+)\(ctx, base\);$')
# Words of the generated code that pass the whole context along, or jump in ways this analysis does not follow.
OPAQUE = re.compile(r'\b(?:setjmp|longjmp|ppc_setjmp|ppc_longjmp|try|catch|__try|__except|SEH\w*|REX_SEH\w*|asm|__asm__)\b|'
                    r'(?:= ctx;|\bctx = |&ctx\b|\(ctx\)|\(ctx, (?!base\)))')
TRAPS = ('__builtin_trap()', 'REXCPU_FATAL(', '__builtin_debugtrap()', 'ppc_trap(')

ACCESS = re.compile(r'\bREX_(LOAD|STORE)_(U8|U16|U32|U64|F32)\(((?:ctx\.)?r\d+)\.u32 \+ (-?\d+)([,)])')


class Node:
    """A stretch of straight code; it may end in a call."""
    __slots__ = ('use', 'define', 'succ', 'callee', 'line', 'tail', 'live', 'soft', 'back')

    def __init__(self):
        self.use = self.define = self.live = self.soft = self.back = 0
        self.tail = False       # nothing but a return after the call
        self.succ = []
        self.callee = None      # a name, or '*' for an indirect call
        self.line = -1          # the call's or the return's line


class Function:
    __slots__ = ('name', 'file', 'start', 'end', 'nodes', 'opaque', 'written', 'live_in', 'soft_in', 'live_out', 'callees', 'refs', 'touched', 'first', 'returns', 'args', 'ret', 'rx', 'floats')


def parse(name, lines, start, end):
    f = Function()
    f.name, f.start, f.end = name, start, end
    f.opaque, f.written, f.live_in, f.live_out, f.soft_in, f.refs, f.callees = False, 0, 0, 0, 0, 0, set()
    body = range(start + 1, end)
    labels, leaders, closes, stack = {}, {start + 1}, {}, []
    for i in body:
        l = lines[i]
        m = LABEL.match(l)
        if m:
            labels[m.group(1)] = i
            leaders.add(i)
        s = l.strip()
        if s.endswith('{') and not s.startswith('//'):
            stack.append(i)
        elif s.startswith('}'):
            if not stack:
                f.opaque = True
                return f
            closes[stack.pop()] = i
            leaders.add(i)
            if s.endswith('{'):         # } else {
                f.opaque = True
                return f
    if stack:
        f.opaque = True
        return f
    switch_of = {}
    for a, b in closes.items():
        if lines[a].lstrip().startswith('switch'):
            cases = [i for i in range(a + 1, b) if lines[i].lstrip().startswith(('case ', 'default:'))]
            switch_of[a] = cases
            leaders.update(cases)
    nodes, node_at, pending = [], {}, []
    cur = None

    def new(i):
        n = Node()
        node_at[i] = len(nodes)
        nodes.append(n)
        return n

    after = None                        # the node that falls into the next one
    for i in body:
        l = lines[i]
        s = l.strip()
        if cur is None or i in leaders:
            n = new(i)
            if after is not None:
                after.succ.append(len(nodes) - 1)
            cur = after = n
        if not s or s.startswith('//'):
            continue
        if 'ctx' in l or 'REX_CALL_INDIRECT_FUNC(' in l:
            for t in TOKEN.findall(l):
                f.refs |= BIT.get(t, 0)
            if TRAP.match(l):           # the handler may look at any register, and changes none
                cur.use |= ALL & ~cur.define
                continue
            c = CALL.match(l)
            if c or 'REX_CALL_INDIRECT_FUNC(' in l:
                if not c:
                    for t in TOKEN.findall(l):
                        cur.use |= BIT.get(t, 0) & ~cur.define
                    if not re.match(r'^\t+REX_CALL_INDIRECT_FUNC\([^;]*\);$', l):
                        f.opaque = True
                        return f
                cur.callee = c.group(1) if c else '*'
                f.callees.add(cur.callee)
                cur.line = i
                k = i + 1
                while k < end and (not lines[k].strip() or GIVEN_BACK.match(lines[k])):
                    k += 1
                cur.tail = lines[k].lstrip().startswith(('return;', '}'))
                after, cur = cur, None
                continue
            if OPAQUE.search(l):
                f.opaque = True
                return f
            m = DEF.match(l) or VDEF.match(l)
            if m:
                g = m.groups()
                for t in TOKEN.findall(g[-1]):
                    cur.use |= BIT.get(t, 0) & ~cur.define
                d = BIT.get(next(x for x in g[:-1] if x), 0)
                cur.define |= d
                f.written |= d
            else:                       # partly written, or read: it has to be there
                reads = READS.match(l) and not WRITES.search(l)
                for t in TOKEN.findall(l):
                    b = BIT.get(t, 0)
                    cur.use |= b & ~cur.define
                    if not reads:
                        f.written |= b
        elif OPAQUE.search(l) and not s.startswith('REX_FUNC_PROLOGUE'):
            f.opaque = True
            return f
        # A way out that is not one of those below, or an else (after a hook that returns bool).
        if s.startswith('else') or JUMP.search(s) and not JUMPS.match(s):
            f.opaque = True
            return f
        if s.startswith('return;'):
            cur.line = i
            cur.succ = None             # an exit
            cur = after = None
        elif s.startswith('goto '):
            pending.append((cur, GOTO.search(s).group(1)))
            cur = after = None
        elif s.startswith('if ('):
            t = GOTO.search(s)
            if t:
                pending.append((cur, t.group(1)))
                after, cur = cur, None
            elif s.endswith('{'):
                pending.append((cur, closes[i]))
                after, cur = cur, None
        elif s.startswith('switch'):
            pending += [(cur, c) for c in switch_of[i]]
            cur = after = None
        elif s.startswith(TRAPS) and not s.startswith('__builtin_debugtrap'):
            cur = after = None
    if after is not None:               # falls off the end: a return
        n = Node()
        n.succ = None
        n.line = end
        nodes.append(n)
        after.succ.append(len(nodes) - 1)
    for n, t in pending:
        i = labels.get(t) if isinstance(t, str) else t
        if i is None or i not in node_at:
            f.opaque = True
            return f
        n.succ.append(node_at[i])
    f.nodes = nodes
    f.first = sorted(node_at)
    if len(f.first) < len(nodes):       # the one for falling off the end
        f.first.append(end)
    return f


# A register can be needed in three ways, after some point of a function:
#   live: some instruction reads it;
#   soft: a function that is not known may take it as an argument (an indirect call, a hook, the kernel);
#   back: it is what a function returns in (r3, f1, v1), and who called this one may look at it, or the stack pointer.
# By the ABI an argument or a result is never what a call before happened to leave in a register, so the last two end at
# the call before, except for what that call returns (r3, f1, v1, and whatever else some caller reads after it: a matrix
# comes back in several registers) and for what it certainly does not touch (Microsoft's compiler knew that of the
# functions it could see, and used it). A live one does not end so, and code that breaks the ABI on purpose still finds
# every register it reads.
class INDIRECT:
    """All the indirect calls together: what they may read, and what is read after them."""
    live_in, live_out = ABI_ARGS, 0


def around(f, n, functions):
    """For the node of a call: (touched, after, live, soft, back), what it may change, what has to be brought back after
    it, and what was needed before it."""
    live = soft = back = 0
    for t in n.succ or ():
        live |= f.nodes[t].live
        soft |= f.nodes[t].soft
        back |= f.nodes[t].back
    g = functions.get(n.callee)
    touched = g.touched if g else ALL
    if not n.tail:                      # the frame is as it was. See registers_as_locals about the tail
        touched &= ~FRAME
    results = BACK | (g.live_out if g else INDIRECT.live_out if n.callee == '*' else 0)
    after = (live | (soft | back) & results) & touched
    if g is None:
        reads, may = 0, INDIRECT.live_in if n.callee == '*' else HOOK_READS
        reads |= live & touched & ~BACK         # who knows if it writes it
    elif g.opaque:
        reads, may = ALL, 0
    else:
        reads, may = g.live_in, g.soft_in
    return touched, after, reads | live & ~touched, may | soft & ~touched, back & ~touched


def solve(f, functions):
    """Liveness inside one function. True if what it needs from its callers changed."""
    nodes = f.nodes
    changed = True
    while changed:
        changed = False
        for n in reversed(nodes):
            live = soft = back = 0
            if n.succ is None:
                live, back = f.live_out & f.touched, BACK
            elif n.callee:
                _, _, live, soft, back = around(f, n, functions)
            else:
                for t in n.succ:
                    live |= nodes[t].live
                    soft |= nodes[t].soft
                    back |= nodes[t].back
            keep = ~n.define
            live, soft, back = n.live | n.use | live & keep, n.soft | soft & keep, n.back | back & keep     # they only grow
            if live != n.live or soft != n.soft or back != n.back:
                n.live, n.soft, n.back = live, soft, back
                changed = True
    n = nodes[0]
    # A result that some path does not write is what it was given: `return ok ? x : 0`, with x in r3 already.
    live, soft = n.live | n.back & f.touched & RESULTS, n.soft
    if live | f.live_in != f.live_in or soft | f.soft_in != f.soft_in:
        f.live_in |= live
        f.soft_in |= soft
        return True
    return False


def analyse(functions, hooked=()):
    callers = {}
    for f in functions.values():
        for c in f.callees if not f.opaque else ():
            callers.setdefault(c, []).append(f)
        f.live_out = ALL if f.name in hooked else 0
        f.live_in = ALL if f.opaque else 0
    # What each function may write, with what it calls.
    for f in functions.values():
        f.touched = ALL if f.opaque or any(c not in functions for c in f.callees) else f.written
    work = list(functions.values())
    while work:
        f = work.pop()
        for g in callers.get(f.name, ()):
            if g.touched | f.touched != g.touched:
                g.touched |= f.touched
                work.append(g)
    work = [f for f in functions.values() if not f.opaque]
    while work:
        todo, queued = work, set()
        work = []

        def queue(*more):
            for g in more:
                if not g.opaque and g.name not in queued:
                    queued.add(g.name)
                    work.append(g)

        grown_in, grown_out = INDIRECT.live_in, INDIRECT.live_out
        for f in todo:
            if solve(f, functions):
                queue(*callers.get(f.name, ()))
                grown_in |= f.live_in
            for n in f.nodes:           # what is read after each call has to come out of the callee
                if not n.callee:
                    continue
                needed = 0
                for t in n.succ or ():
                    needed |= f.nodes[t].live
                g = functions.get(n.callee)
                needed &= (g.touched if g else ALL) & ~FRAME
                if n.callee == '*':
                    grown_out |= needed
                elif g is not None and needed | g.live_out != g.live_out:
                    g.live_out |= needed
                    queue(g, *callers.get(g.name, ()))
        # An indirect call may reach any function.
        if grown_out != INDIRECT.live_out:
            INDIRECT.live_out = grown_out
            queue(*callers.get('*', ()))
            for g in functions.values():
                if g.live_out | grown_out & ~BACK != g.live_out:
                    g.live_out |= grown_out & ~BACK
                    queue(g, *callers.get(g.name, ()))
        if grown_in != INDIRECT.live_in:
            INDIRECT.live_in = grown_in
            queue(*callers.get('*', ()))


def names(mask):
    return [n for n in NAMES if mask & BIT[n]]


def store(mask):
    return ' '.join('ctx.%s = %s;' % (n, n) for n in names(mask))


def load(mask):
    return ' '.join('%s = ctx.%s;' % (n, n) for n in names(mask))


# ---- arguments and results in the processor's registers -----------------------------------------------------------------
# A function X that others call directly becomes rx_X, which takes the registers it reads as parameters (as many as the
# ARM ABI passes in registers) and returns the one its callers want. __imp__X, for everybody else, takes them from ctx.
KIND = {'r': 'PPCRegister', 'f': 'PPCRegister', 'v': 'PPCVRegister', 'l': 'uint64_t'}
PASS = {'r': 'uint64_t', 'f': 'double', 'v': 'simde__m128i', 'l': 'uint64_t'}
READ = {'r': '%s.u64', 'f': '%s.f64', 'v': 'simde_mm_load_si128((const simde__m128i*)%s.u8)', 'l': '%s'}
GENERAL = ['r3', 'r4', 'r5', 'r6', 'r1', 'lr', 'r7', 'r8', 'r9', 'r10', 'r11', 'r12', 'r0']
FLOATING = ['f%d' % i for i in range(1, 14)] + ['v%d' % i for i in range(1, 14)] + ['f0', 'v0']


def read(name, prefix='', g=None):
    """The register, as g takes it if it is an argument."""
    x = READ[name[0]] % (prefix + name)
    return 'float(%s)' % x if g and name[0] == 'f' and g.floats >> int(name[1:]) & 1 else x


def passes(f, name):
    return 'float' if name[0] == 'f' and f.floats >> int(name[1:]) & 1 else PASS[name[0]]


def gives(f):
    return 'void' if not f.ret else 'float' if f.ret == 'f1' and f.returns else PASS[f.ret[0]]


def signatures(functions):
    direct = {c for f in functions.values() if not f.opaque for c in f.callees}
    wanted = dict.fromkeys(functions, 0)
    for f in functions.values():
        for n in f.nodes if not f.opaque else ():
            if n.callee in wanted:
                wanted[n.callee] |= around(f, n, functions)[1]
    for f in functions.values():
        f.args, f.ret, f.rx = [], None, not f.opaque and f.name in direct
        if not f.rx:
            continue
        f.args = [n for n in GENERAL if f.live_in & BIT[n]][:6] + [n for n in FLOATING if f.live_in & BIT[n]][:8]
        for n in ('r3', 'f1', 'v1'):
            if wanted[f.name] & BIT[n]:
                f.ret = n
                break
        else:
            f.ret = next((n for n in ('r3', 'f1', 'v1') if f.touched & BIT[n]), None)


def signature(f):
    return '%s rx_%s(PPCContext& __restrict ctx, uint8_t* base%s)' % (
        gives(f), f.name, ''.join(', %s p_%s' % (passes(f, n), n) for n in f.args))


def registers_as_locals(f, lines, functions, stats):
    """Rewrites the function so that it uses ctx only where the analysis says some other function looks."""
    def local(m):
        return m.group(1) if m.group(1) in BIT else m.group(0)
    given = bits(*f.args)
    calls, refs = {}, f.refs | given
    dirty = f.written | given           # what ctx may not have, or have old
    if f.ret:
        refs |= BIT[f.ret]
    for n in f.nodes:
        if n.callee:
            g = functions.get(n.callee)
            touched, after, _, _, _ = around(f, n, functions)
            calls[n.line] = n, g, after
            if g and g.rx:
                refs |= bits(*g.args)
                if g.ret and after & BIT[g.ret]:
                    refs |= BIT[g.ret]
                    dirty |= BIT[g.ret]
    own = f.written | dirty & ~given
    at_return = store((dirty & f.live_out | own & BACK) & ~(BIT[f.ret] if f.ret else 0))
    leave = 'return %s;' % ('float(f1.f64)' if gives(f) == 'float' else read(f.ret)) if f.ret else 'return;'
    for i in range(f.start + 1, f.end):
        l = lines[i]
        tabs = l[:len(l) - len(l.lstrip('\t'))]
        if i in calls:
            n, g, after = calls[i]
            if g is None:
                needs = INDIRECT.live_in if n.callee == '*' else HOOK_READS
                needs |= after & ~BACK
            else:
                needs = ALL if g.opaque else g.live_in | g.soft_in
            # r1 and r13 come back from a call as they were, except from a piece of this very function that a tail jump
            # reaches: it takes down the frame, and then this function returns. Then ctx has to have it on every path.
            needs |= after & FRAME
            if g and g.rx:
                needs &= ~bits(*g.args) | after & FRAME
                l = 'rx_%s(ctx, base%s);' % (g.name, ''.join(', ' + read(n, '', g) for n in g.args))
                if g.ret and after & BIT[g.ret]:
                    after &= ~BIT[g.ret]
                    l = {'r': '%s.u64 = %s', 'f': '%s.f64 = %s', 'v': 'simde_mm_store_si128((simde__m128i*)%s.u8, %s'}[
                        g.ret[0]] % (g.ret, l[:-1]) + (');' if g.ret[0] == 'v' else ';')
                l = tabs + l
                stats['direct'] += 1
            else:
                l = TOKEN.sub(local, l)
            first, then = store(dirty & needs), load(after & refs)
            l = (tabs + first + '\n' if first else '') + l + ('\n' + tabs + then if then else '')
        elif l.lstrip().startswith('return;'):
            l = (tabs + at_return + '\n' if at_return else '') + tabs + leave
        elif 'ctx' in l:
            m = TRAP.match(l)
            if m:
                l = '%sif (%s) { %s %s; }' % (m.group(1), m.group(2), store(dirty), m.group(3))
                l = re.sub(r'\bctx\.((?:r|f|v)\d+|lr)\b(?! = )', local, l)
            else:
                l = TOKEN.sub(local, l)
        lines[i] = l
    end = '\t' + leave + '\n}' if f.ret else '}'
    if any(n.line == f.end for n in f.nodes) and at_return:             # falls off its end
        end = '\t' + at_return + '\n' + end
    lines[f.end] = end
    declare = []
    for n in names(refs):
        if n in f.args:
            declare.append('\t%s %s%s;' % (KIND[n[0]], n, {'r': '{.u64 = p_%s}', 'f': '{.f64 = p_%s}', 'l': ' = p_%s',
                                                           'v': '; simde_mm_store_si128((simde__m128i*)%s.u8, p_%s)'}[n[0]] %
                                           ((n, n) if n[0] == 'v' else n)))
        else:
            needed = (f.live_in | f.soft_in) & BIT[n]
            declare.append('\t%s %s%s;' % (KIND[n[0]], n, ' = ctx.%s' % n if needed else '{}'))
    if f.rx:
        lines[f.start] = signature(f) + ' {'
        call = 'rx_%s(ctx, base%s)' % (f.name, ''.join(', ' + read(n, 'ctx.', f) for n in f.args))
        if f.ret:
            call = {'r': 'ctx.%s.u64 = %s', 'f': 'ctx.%s.f64 = %s', 'v': 'simde_mm_store_si128((simde__m128i*)ctx.%s.u8, %s)'}[
                f.ret[0]] % (f.ret, call)
        lines[f.end] += '\nDEFINE_REX_FUNC(%s) {\n\tREX_FUNC_PROLOGUE();\n\t%s;\n}' % (f.name, call)
    if declare:
        lines[f.start] += '\n' + '\n'.join(declare)
    stats['locals'] += len(declare)


# ---- single precision ------------------------------------------------------------------------------------------------
# The console keeps every float in a 64-bit register, so fmuls is double(float(a * b)) with a and b doubles: a 64-bit
# operation and two conversions, three times the latency of the 32-bit one. When a and b hold the value of some float,
# the 32-bit operation gives the same bits (+ - * / and the square root: 53 bits are enough for the second rounding not to
# matter), and for the fused ones it gives what the console does, which rounds once. This follows which registers hold
# one: f0-f31, inside a function, in what a function it calls directly returns in f1, and in its arguments: one that is a
# float in every direct call, and that the function does 32-bit arithmetic with, and neither 64-bit arithmetic nor a
# rounding, was declared as a float, so it is one in the indirect calls too.
FREG = re.compile(r'\b(?:ctx\.)?f(\d+)\b')
FDEF = re.compile(r'^\t+(?:ctx\.)?f(\d+)\.(f64|[us]64|f32|[us]32) = (.*);$')
ARITH = re.compile(r'^double\(float\(((?:ctx\.)?f(\d+)\.f64) ([-+*/]) ((?:ctx\.)?f(\d+)\.f64)\)\)$')
FUSED = re.compile(r'^double\(float\((-?)std::fma\(((?:ctx\.)?f(\d+)\.f64), ((?:ctx\.)?f(\d+)\.f64), (-?)((?:ctx\.)?f(\d+)\.f64)\)\)\)$')
ROOT = re.compile(r'^double\(float\(rex::ppc::fp_sqrt\(((?:ctx\.)?f(\d+)\.f64)\)\)\)$')
SAME = re.compile(r'^-?(?:__builtin_fabs\()?(?:ctx\.)?f(\d+)\.f64\)?$')
SELECT = re.compile(r'^(?:ctx\.)?f\d+\.f64 >= 0\.0 \? (?:ctx\.)?f(\d+)\.f64 : (?:ctx\.)?f(\d+)\.f64$')
FALL = (1 << 32) - 1
VOLATILE = (1 << 14) - 1


def floats_after(l, now, functions):
    """Which registers hold the value of a float after this line."""
    m = FDEF.match(l)
    if not m:
        c = CALL.match(l)
        if c or 'REX_CALL_INDIRECT_FUNC(' in l:
            name = c.group(1) if c else ''
            g = functions.get(name[7:]) if name.startswith('__imp__') else None
            return now & ~VOLATILE | (2 if g and g.returns else 0)
        for r in re.findall(r'\b(?:ctx\.)?f(\d+)\.\w+ = ', l):      # an assignment of another shape
            now &= ~(1 << int(r))
        return now
    d, kind, x = 1 << int(m.group(1)), m.group(2), m.group(3)
    ok = False
    if kind == 'f64':
        same, select = SAME.match(x), SELECT.match(x)
        ok = x.startswith(('double(float(', 'double(temp.f32)', 'double(1.0f / float(', 'double(std::fma(float(',
                           'double(rex::ppc::fp_sqrt(float(')) or \
            bool(same and now >> int(same.group(1)) & 1) or \
            bool(select and now >> int(select.group(1)) & 1 and now >> int(select.group(2)) & 1)
    return now | d if ok else now & ~d


def follow_floats(f, lines, functions, rewrite=None):
    """Forward over the function's nodes until nothing changes. Returns what f1 is at the returns and the registers that
    hold a float in each direct call, or rewrites."""
    nodes, n = f.nodes, len(f.nodes)
    begins = [FALL] * n
    begins[0] = f.floats
    ends = f.first[1:] + [f.end]
    todo, out, passed = [0], {}, {}
    seen = set()
    while todo:
        k = todo.pop()
        seen.add(k)
        now = begins[k]
        for i in range(f.first[k], ends[k]) if f.first[k] >= 0 else ():
            l = lines[i]
            if 'f' in l and ('.f64' in l or 'ctx, base' in l or 'REX_CALL_IND' in l or FDEF.match(l)):
                if i == nodes[k].line:
                    passed[k] = now
                now = floats_after(l, now, functions)
        if nodes[k].succ is None:
            out[k] = now
            continue
        for t in nodes[k].succ:
            if begins[t] & now != begins[t] or t not in seen:
                begins[t] &= now
                todo.append(t)
    if rewrite is None:
        return all(v & 2 for v in out.values()), [(nodes[k].callee, v) for k, v in passed.items()]
    for k in range(n):
        now = begins[k] if k in seen else 0
        for i in range(f.first[k], ends[k]) if f.first[k] >= 0 else ():
            l = lines[i]
            m = FDEF.match(l)
            if m and m.group(2) == 'f64' and 'float(' in l:
                x, y = m.group(3), None
                a = ARITH.match(x)
                if a and now >> int(a.group(2)) & now >> int(a.group(5)) & 1:
                    y = 'double(float(%s) %s float(%s))' % (a.group(1), a.group(3), a.group(4))
                a = FUSED.match(x)
                if a and now >> int(a.group(3)) & now >> int(a.group(5)) & now >> int(a.group(8)) & 1:
                    y = 'double(%sstd::fma(float(%s), float(%s), %sfloat(%s)))' % (a.group(1), a.group(2), a.group(4), a.group(6), a.group(7))
                a = ROOT.match(x)
                if a and now >> int(a.group(2)) & 1:
                    y = 'double(rex::ppc::fp_sqrt(float(%s)))' % a.group(1)
                now = floats_after(l, now, functions)
                rewrite['float ops'] += 1
                if y:
                    lines[i] = l.replace(x, y)
                    rewrite['singles'] += 1
            elif 'f' in l:
                now = floats_after(l, now, functions)
    return None


def single_precision(functions, files, hooked, stats):
    callers, opaque = {}, set()
    for f in functions.values():
        f.returns, f.floats = False, 0
        if f.opaque:
            for l in files[f.file][f.start + 1:f.end]:
                opaque.update(re.findall(r'\b(?:__imp__)?(\w+)\(ctx, base\)', l))
            continue
        for c in f.callees:
            callers.setdefault(c, []).append(f)
    for f in functions.values():        # everything is, until proved otherwise
        if f.opaque or f.name in hooked:
            continue
        f.returns = True
        if f.name in callers and f.name not in opaque:
            no = 1
            for l in files[f.file][f.start + 1:f.end]:
                m = FDEF.match(l)
                if not m or m.group(2) != 'f64' or 'f64' not in m.group(3):
                    continue
                x = m.group(3)
                used = sum(1 << r for r in set(map(int, FREG.findall(x))))
                if ARITH.match(x) or FUSED.match(x):
                    f.floats |= used
                elif not SAME.match(x) and not SELECT.match(x):
                    no |= used
            f.floats &= VOLATILE & ~no
    todo = [f for f in functions.values() if not f.opaque]
    waiting = {f.name for f in todo}
    while todo:
        f = todo.pop()
        waiting.discard(f.name)
        returns, passed = follow_floats(f, files[f.file], functions)
        again = []
        if f.returns and not returns:
            f.returns = False
            again += callers.get(f.name, ())
        for c, floats in passed:
            g = functions.get(c)
            if g and not g.opaque and g.floats & floats != g.floats:
                g.floats &= floats
                again.append(g)
        for g in again:
            if g.name not in waiting:
                waiting.add(g.name)
                todo.append(g)
    for f in functions.values():
        if not f.opaque:
            follow_floats(f, files[f.file], functions, stats)


# ---- floats in memory ----------------------------------------------------------------------------------------------------
# lfs and stfs go through a general register, where bytes are reversed: 5 cycles to get there or back. The bytes can be
# reversed in the floating-point register. A float that is only copied stays as it was: then GCC drops both reversals.
LFS = re.compile(r'^\ttemp\.u32 = REX_LOAD_U32\((.*)\);$')
LFS2 = re.compile(r'^\t((?:ctx\.)?f\d+)\.f64 = double\(temp\.f32\);$')
STFS = re.compile(r'^\ttemp\.f32 = float\(((?:ctx\.)?f\d+)\.f64\);$')
STFS2 = re.compile(r'^\tREX_STORE_U32\((.*), temp\.u32\);$')


def floats_in_memory(f, lines, stats):
    ends = f.first[1:] + [f.end]
    for k in range(len(f.nodes)):
        integer = set()                 # registers whose value came through a general register, to be copied
        i = f.first[k]
        while i < ends[k]:
            m, s = LFS.match(lines[i]), STFS.match(lines[i])
            if m and i + 1 < ends[k] and LFS2.match(lines[i + 1]):
                r = LFS2.match(lines[i + 1]).group(1)
                use = re.compile(r'(?<![\w.])%s\b' % re.escape(r))
                copied = used = False
                for j in range(i + 2, ends[k]):
                    l = lines[j]
                    if '//' in l or not use.search(l):
                        continue
                    t = STFS.match(l)
                    if t:
                        copied = True
                    elif l.startswith('\t%s.f64 = ' % r) and not use.search(l.split(' = ', 1)[1]):
                        break
                    else:
                        used = True
                        break
                if copied and not used:
                    integer.add(r)
                else:
                    integer.discard(r)
                    lines[i] = '\t%s.f64 = double(REX_LOAD_F32(%s));' % (r, m.group(1))
                    lines[i + 1] = ''
                    stats['float accesses'] += 1
                i += 2
                continue
            if s and i + 1 < ends[k] and STFS2.match(lines[i + 1]) and s.group(1) not in integer:
                lines[i] = '\tREX_STORE_F32(%s, float(%s.f64));' % (STFS2.match(lines[i + 1]).group(1), s.group(1))
                lines[i + 1] = ''
                stats['float accesses'] += 1
                i += 2
                continue
            d = FDEF.match(lines[i])
            if d:
                integer.discard(lines[i].strip().split('.f64')[0])
            i += 1


def loops_and_addresses(lines, start, end, stats):
    labels, loops = {}, set()
    for i in range(start + 1, end):
        l = lines[i]
        if 'loc_' in l:
            m = LABEL.match(l)
            if m:
                labels[m.group(1)] = i
            for t in GOTO.findall(l):
                if t in labels:
                    loops.add(labels[t])
        if 'REX_' in l:
            l, k = ACCESS.subn(r'REX_\1_\2_D(\3.u32, \4\5', l)
            stats['addresses'] += k
        if 'rotateleft64' in l:
            l, k = ROTATE.subn(r'__builtin_rotateleft32(\1.u32, \2) & 0x\3u', l)
            stats['rotates'] += k
        lines[i] = l
    for i in loops:
        lines[i] = re.sub(r'(loc_[0-9A-F]+:)', r'\1 REX_LOOP_BARRIER();', lines[i], count=1)
    stats['loops'] += len(loops)


# ---- the generator's own shapes -------------------------------------------------------------------------------------------
def simplify(text, sticky):
    """The generated code in the shapes the rest of this file knows. The same meaning, except that accesses through r1 go
    through the ordinary macros (the same on the Switch, where the physical alias has no offset)."""
    text = re.sub(r'(?<![\w.:>])f64\(', 'double(', text)
    text = re.sub(r'(?<![\w.:>])f32\(', 'float(', text)
    text = re.sub(r'\bREX_STACK_(LOAD|STORE)_', r'REX_\1_', text)
    # GCC has no musttail: REX_MUSTTAIL is empty for it, and it makes jumps of these by itself.
    text = re.sub(r'^(\t+)REX_MUSTTAIL return (\w+)\(ctx, base\);$', r'\1\2(ctx, base);\n\1return;', text, flags=re.M)
    text = re.sub(r'^(\t+)REX_TAIL_INDIRECT_FUNC\((.*)\);$', r'\1REX_CALL_INDIRECT_FUNC(\2);\n\1return;', text, flags=re.M)
    if 'REX_MUSTTAIL' in text or 'REX_TAIL_' in text:
        sys.exit('optimize_generated: a tail call of a shape this file does not know')
    if not sticky:      # no mfvscr in the module: nobody reads the saturation bit that every pack and conversion keeps
        text = re.sub(r'^\tctx\.vscr\.sat \|= u8\(rex::ppc::simd::Is\w+<.*\);\n', '', text, flags=re.M)
        text = re.sub(r'^\tctx\.vscr\.sat \|= (rex::ppc::simd::PackD3D<)', r'\t\1', text, flags=re.M)
    return text


def edit_pch(text):
    if MARK in text:
        return text
    if 'REX_GUEST_VOLATILE' in text:
        sys.exit('optimize_generated: tools/guest_memory.py already ran on this code: generate it again')
    # One macro may go on in the next line.
    macro = re.compile(r'^#define REX_(STACK_)?(LOAD|STORE)_U(8|16|32|64)\((?:.*\\\n)*.*$', re.M)
    found, displaced = [], []

    def plain(m):
        one, k = re.subn(r'<volatile (u\d+)\*>', r'<\1*>', m.group(0))
        if k != 1:
            sys.exit('optimize_generated: the access macros of the pch changed: %s' % m.group(0))
        found.append(m.group(0))
        if not m.group(1):
            two, q = re.subn(r'base \+ static_cast<u32>\(x\) \+ REX_PHYS_HOST_OFFSET\(x\)', 'REX_HOST_D(x, d)',
                             one.replace('\\\n', ' '))
            if q != 1:
                sys.exit('optimize_generated: the access macros of the pch changed: %s' % m.group(0))
            displaced.append(re.sub(r'REX_(LOAD|STORE)_U(\d+)\(x', r'REX_\1_U\2_D(x, d', two, count=1))
        return one

    text = macro.sub(plain, text)
    if len(found) != 16 or len(displaced) != 8:
        sys.exit('optimize_generated: expected 16 access macros in the pch, found %d' % len(found))
    first = text.index('#define REX_LOAD_U8(')
    return text[:first] + MACROS + '\n'.join(displaced) + '\n' + text[first:]


def main():
    gen = sys.argv[sys.argv.index('--gen') + 1]
    began = time.time()
    names = sorted(n for n in os.listdir(gen) if re.match(r'[\w-]+_recomp\.\d+\.cpp$', n))
    # The variants of a game share the header of the folder above theirs (docs/site/pages/codegen/variants.md of the SDK).
    home = gen if any(n.endswith('_pch.h') for n in os.listdir(gen)) else os.path.dirname(os.path.abspath(gen))
    pch = [n for n in os.listdir(home) if n.endswith('_pch.h')]
    if not names or len(pch) != 1:
        sys.exit('optimize_generated: no recompiled code in %s' % gen)
    path = os.path.join(home, pch[0])
    header = pch[0][:-len('_pch.h')] + ('' if home == gen else '_' + os.path.basename(os.path.abspath(gen))) + '_registers.h'
    pch_text = open(path, encoding='utf-8').read()
    if '#include "%s"' % header in pch_text:
        print('optimize_generated: done already')
        return
    new_pch = pch_text if MARK in pch_text else edit_pch(pch_text)
    files, functions = {}, {}
    texts = {n: open(os.path.join(gen, n), encoding='utf-8').read() for n in names}
    sticky = any(re.search(r'\bvscr\b(?!\.sat \|=|\.nj\b)', t) for t in texts.values())
    for n in names:
        text = simplify(texts[n], sticky)
        # A return under a condition gets a block, so that every return has a line of its own.
        lines = re.sub(r'^(\t+)if \((.*)\) return;$', r'\1if (\2) {\n\1\treturn;\n\1}', text, flags=re.M).split('\n')
        files[n] = lines
        i = 0
        while i < len(lines):
            m = FUNC.match(lines[i])
            if not m:
                i += 1
                continue
            j = i + 1
            while lines[j] != '}':
                j += 1
            f = parse(m.group(1), lines, i, j)
            f.file = n
            functions[f.name] = f
            functions['__imp__' + f.name] = f
            i = j + 1
    unique = {f.name: f for f in functions.values()}
    # __imp__X is always the recompiled function (tools/llamadas_directas.py makes the calls that way); a bare X may be a
    # hook, which can read anything, and which may call the original and read anything after it.
    hooked = set()
    for f in unique.values():
        if not f.opaque:
            for n in f.nodes:
                if n.callee and n.callee.startswith('__imp__') and n.callee[7:] in unique:
                    n.callee = n.callee[7:]
                elif n.callee and n.callee != '*':
                    hooked.add(n.callee)
                    n.callee = 'hook ' + n.callee
        f.callees = {c[7:] if c.startswith('__imp__') and c[7:] in unique else c if c == '*' else 'hook ' + c
                     for c in f.callees}
    for f in unique.values():
        if f.opaque:                    # left as it was, with ctx: what it calls has to leave everything there
            lines = files[f.file]
            for i in range(f.start + 1, f.end):
                hooked.update(re.findall(r'\b(?:__imp__)?(\w+)\(ctx, base\)', lines[i]))
    analyse(unique, hooked)
    signatures(unique)
    stats = dict(locals=0, loops=0, addresses=0, rotates=0, singles=0)
    stats['float ops'] = stats['direct'] = 0
    stats['float accesses'] = 0
    single_precision(unique, files, hooked, stats)
    for f in unique.values():
        if not f.opaque:
            floats_in_memory(f, files[f.file], stats)
    for f in unique.values():           # first what works line by line: the next step puts several in one
        loops_and_addresses(files[f.file], f.start, f.end, stats)
    for f in unique.values():
        lines = files[f.file]
        if not f.opaque:
            registers_as_locals(f, lines, unique, stats)
    for n, lines in files.items():
        with open(os.path.join(gen, n), 'w', encoding='utf-8', newline='\n') as o:
            o.write('\n'.join(lines))
    with open(os.path.join(home, header), 'w', encoding='utf-8', newline='\n') as o:
        o.write('%s\n#pragma once\nextern "C" {\n' % MARK +
                ''.join(signature(f) + ';\n' for f in unique.values() if f.rx) + '}\n')
    with open(path, 'w', encoding='utf-8', newline='\n') as o:      # last: it is what says the step is done
        o.write(new_pch.rstrip('\n') + '\n\n#include "%s"\n' % header)
    opaque = sum(f.opaque for f in unique.values())
    print('optimized: %d functions (%d left as they were), %d registers, %d addresses, %d rotates, %d loops, '
          '%d of %d single-precision operations in 32 bits, %d float accesses (%.0f s)' %
          (len(unique), opaque, stats['locals'], stats['addresses'], stats['rotates'], stats['loops'],
           stats['singles'], stats['float ops'], stats['float accesses'], time.time() - began))
    if '--report' in sys.argv:
        show = lambda m: ' '.join(n for n in NAMES if m & BIT[n])
        print('an indirect call may read:', show(INDIRECT.live_in & ~ABI_ARGS) or 'only arguments')
        print('read after an indirect call:', show(INDIRECT.live_out))
        print('calls with registers: %d' % stats['direct'])


if __name__ == '__main__':
    main()
