"""N16x: catch a kernel-module function on a non-debug boot via the QEMU gdbstub (TCG), no kd. Claude, 2026-11-30.
Waits (QMP) until <module> is in PsLoadedModuleList, then plants gdb breakpoints at <module>+rva and prints, per hit,
the registers, the current process, stack return addresses mapped to modules and UTF-16 strings behind rcx/rdx/r8/r9
and the first stack args.
usage: python -I tools/gdbci.py <inst> <seconds> <module.dll> <rva> [rva ...]     (19041.1288 offsets)
"""
import re, struct, sys, time
sys.stdout.reconfigure(encoding='utf-8', errors='backslashreplace')   # -I ignores PYTHONIOENCODING
sys.path.insert(0, __file__.rsplit('\\', 1)[0])
from qmp_threads import Qmp, ustr, PS_MODULES, LDR_BASE, LDR_SIZE, LDR_NAME, EP_NAME
from gdbwl import Rsp

inst, secs, modname, rvas = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3].lower(), [int(x, 16) for x in sys.argv[4:]]
t0 = time.time()
q = Qmp(4444 + inst)


def modules(kb):
    out = []; h = kb + PS_MODULES; e = q.q(h)
    while e and e != h and len(out) < 400:
        out.append((q.q(e + LDR_BASE), struct.unpack('<I', q.read(e + LDR_SIZE, 4))[0], ustr(q, e + LDR_NAME))); e = q.q(e)
    return out


kb = mb = None
while time.time() - t0 < secs and mb is None:
    time.sleep(2)
    regs = q.hmp('info registers')
    m = re.search(r'IDT=\s*([0-9a-f]+)', regs)
    if not m or not int(m.group(1), 16) >> 47:
        continue
    if kb is None:
        e0 = q.read(int(m.group(1), 16) + 0x0e * 16, 16)
        kpf = struct.unpack_from('<H', e0, 0)[0] | (struct.unpack_from('<H', e0, 6)[0] << 16) | (struct.unpack_from('<I', e0, 8)[0] << 32)
        if q.read(kpf - 0x405000, 2) == b'MZ':
            kb = kpf - 0x405000
            print('%5.1fs nt %x' % (time.time() - t0, kb), flush=True)
    if kb:
        for b, s, n in modules(kb):
            if n.lower() == modname:
                mb = b
if mb is None:
    sys.exit('module not found')
print('%5.1fs %s %x' % (time.time() - t0, modname, mb), flush=True)
g = Rsp(1234 + inst)
print('stop:', g.cmd('?'))   # attaching stops the VM; '?' fetches the stop reply (no ^C needed)
for r in rvas:
    print('Z0', hex(mb + r), g.cmd('Z0,%x,1' % (mb + r)))
mods = modules(kb)


def sym(v):
    for b, s, n in mods:
        if b <= v < b + s:
            return '%s+0x%x' % (n, v - b)


def wstr(a):
    if not a >> 47:
        return None
    try:
        ln, _, buf = struct.unpack('<HHI4xQ', q.read(a, 16))[0], 0, q.q(a + 8)
        if 0 < ln < 0x400 and buf >> 47:
            s = q.read(buf, ln).decode('utf-16-le', 'replace')
            if s.isprintable():
                return 'US:' + s
    except Exception:
        pass
    s = q.read(a, 0x100).decode('utf-16-le', 'replace').split('\0')[0]
    return 'W:' + s if len(s) > 3 and s.isprintable() else None


hits = 0
while time.time() - t0 < secs and hits < 4:
    g._pkt('c')
    try:
        st = g._read(timeout=max(1, secs - (time.time() - t0)))
    except OSError:
        break
    r = g.regs()
    hits += 1
    print('==== HIT %d %.1fs %s  %s' % (hits, time.time() - t0, st, sym(r['rip'])))
    print('  ' + ' '.join('%s=%x' % (k, r[k]) for k in ('rcx', 'rdx', 'r8', 'r9', 'rsp')))
    gs = int(re.search(r'GS\s*=\s*\w+\s+([0-9a-f]+)', q.hmp('info registers')).group(1), 16)
    th = q.q(gs + 0x188); pr = q.q(th + 0xb8) if th else 0
    print('  process', q.read(pr + EP_NAME, 15).split(b'\0')[0] if pr else '?')
    stk = q.read(r['rsp'], 0x400)
    args = struct.unpack_from('<6Q', stk, 0x28)
    print('  stackargs ' + ' '.join('%x' % a for a in args))
    for name, v in list(zip(('rcx', 'rdx', 'r8', 'r9'), (r['rcx'], r['rdx'], r['r8'], r['r9']))) + [('a%d' % i, a) for i, a in enumerate(args, 5)]:
        s = wstr(v)
        if s:
            print('  %s -> %s' % (name, s))
    for i in range(0, 0x400, 8):
        v = struct.unpack_from('<Q', stk, i)[0]; s = sym(v)
        if s:
            print('   rsp+%03x %s' % (i, s))
    sys.stdout.flush()
print('done, hits', hits)
