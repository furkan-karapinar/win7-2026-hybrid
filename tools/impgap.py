r"""Unresolvable named imports in a mixed System32 (Win7 modules on 19041 core DLLs). Claude, 2026-11-28.
python -I impgap.py <System32> <apisetschema.dll> module [module ...]
For each module: every static import by name whose target DLL (api sets resolved through the 19041 schema) does not
export that name, following export forwarders. These are what the loader reports as C0000139 (hard error).
"""
import os, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ntdll_gap import PE
S32, schema = sys.argv[1], sys.argv[2]
out = subprocess.run([sys.executable, '-I', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'apiset_dump.py'), schema],
                     capture_output=True, text=True).stdout
amap = {}
for l in out.splitlines():
    p = l.split(None, 1)
    amap[p[0].lower().rsplit('-', 1)[0]] = (p[1].split(',')[0].split('->')[-1].strip().lower() if len(p) > 1 else '')
cache = {}


def resolve(n):
    n = n.lower()
    if n.startswith(('api-ms-', 'ext-ms-')):
        n = amap.get(n[:-4].rsplit('-', 1)[0] if n.endswith('.dll') else n.rsplit('-', 1)[0], '')
    return n


def pe(n):
    if n not in cache:
        p = os.path.join(S32, n)
        cache[n] = PE(p) if n and os.path.exists(p) else None
    return cache[n]


DELAY = bool(os.environ.get('DELAY'))   # DELAY=1: check the delay-import directory instead (a missing name makes the
# delay-load helper fail that call with ERROR_PROC_NOT_FOUND / 0x8007007F at run time, not at load)
DIR, STEP = (13, 32) if DELAY else (1, 20)


def desc(m, o):   # -> (dll name rva, name table rva)
    import struct
    if DELAY:
        v = struct.unpack_from('<8I', m.d, o); return v[1], v[4]
    v = struct.unpack_from('<5I', m.d, o); return v[3], v[0] or v[4]


def dll_names(m):
    rva, _ = m.dirs[DIR]; o = m.off(rva) if rva else None
    while o is not None:
        name = desc(m, o)[0]
        if not name:
            break
        yield m.cstr(name)
        o += STEP


def imports(m, dn):
    import struct
    names, ords = set(), set()
    rva, _ = m.dirs[DIR]; o = m.off(rva)
    while o is not None:
        name, olt = desc(m, o)
        if not name:
            break
        if m.cstr(name).lower() == dn.lower():
            t = m.off(olt)
            step, flag = (8, 1 << 63) if m.pe64 else (4, 1 << 31)
            while True:
                v = struct.unpack_from('<Q' if m.pe64 else '<I', m.d, t)[0]
                if not v:
                    break
                if v & flag:
                    ords.add(v & 0xffff)
                else:
                    names.add(m.cstr((v & 0x7FFFFFFF) + 2))
                t += step
        o += STEP
    return names, ords


def export_ords(p):
    import struct
    rva, _ = p.dirs[0]
    if not rva:
        return set()
    o = p.off(rva)
    base, nf = struct.unpack_from('<II', p.d, o + 16)
    fa = p.off(struct.unpack_from('<I', p.d, o + 28)[0])
    return {base + i for i in range(nf) if struct.unpack_from('<I', p.d, fa + 4 * i)[0]}


for mod in sys.argv[3:]:
    m = pe(mod.lower())
    if not m:
        print('%s: not found' % mod); continue
    for dn in dll_names(m):
        tgt = resolve(dn)
        t = pe(tgt)
        if not t:
            print('%s: %s -> %s NOT PRESENT' % (mod, dn, tgt or '?')); continue
        ex = t.exports()
        names, ords = imports(m, dn)
        for f in sorted(names):
            if f not in ex:
                print('%s: %s!%s  (%s)' % (mod, dn, f, tgt))
        have = export_ords(t)
        for o in sorted(ords):
            if o not in have:
                print('%s: %s!#%d  (%s)' % (mod, dn, o, tgt))

