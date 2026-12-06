r"""N17: static import closure (incl. delay imports) of seed modules as the *19041* binaries need them, compared with
what the staged guest System32 currently holds. For every module: 19041 (guest file == 19041 file), WIN7 (guest has a
different/older file) or MISSING. Claude, 2026-11-30.
python -I closure_guest.py <19041 System32> <guest System32> seed [seed ...]
"""
import hashlib, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
W10, G = sys.argv[1:3]
seeds = [s.lower() for s in sys.argv[3:]]


def sect(d):
    pe = struct.unpack_from('<I', d, 0x3c)[0]
    ns = struct.unpack_from('<H', d, pe + 6)[0]; so = struct.unpack_from('<H', d, pe + 20)[0]
    opt = pe + 24; magic = struct.unpack_from('<H', d, opt)[0]
    dd = opt + (96 if magic == 0x10b else 112)
    secs = [struct.unpack_from('<IIII', d, opt + so + 40 * i + 8) for i in range(ns)]   # vsize, va, rawsize, rawptr
    def off(rva):
        for vs, va, rs, rp in secs:
            if va <= rva < va + max(vs, rs):
                return rva - va + rp
        return None
    return dd, off


def cstr(d, o):
    return d[o:d.index(b'\0', o)].decode('ascii', 'replace').lower()


def imports(p):
    d = open(p, 'rb').read()
    dd, off = sect(d)
    out = set()
    for idx, step, nameoff in ((1, 20, 12), (13, 32, 4))[:1 if os.environ.get('NODELAY') else 2]:   # import dir, delay import dir
        rva, size = struct.unpack_from('<II', d, dd + 8 * idx)
        o = off(rva) if rva else None
        while o is not None:
            n = struct.unpack_from('<I', d, o + nameoff)[0]
            if not n:
                break
            no = off(n)
            if no is None:
                break
            out.add(cstr(d, no)); o += step
    return out


# api set map from the 19041 schema
import subprocess
amap = {}
for l in subprocess.run([sys.executable, '-I', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'apiset_dump.py'),
                         os.path.join(W10, 'apisetschema.dll')], capture_output=True, text=True).stdout.splitlines():
    p = l.split(None, 1)
    if p:
        amap[p[0].lower().rsplit('-', 1)[0]] = (p[1].split(',')[0].split('->')[-1].strip().lower() if len(p) > 1 else '')


def resolve(n):
    if n.startswith(('api-ms-', 'ext-ms-')):
        return amap.get((n[:-4] if n.endswith('.dll') else n).rsplit('-', 1)[0], '')
    return n


h = lambda p: hashlib.sha1(open(p, 'rb').read()).hexdigest()
seen, todo, res = set(), list(seeds), {}
while todo:
    m = todo.pop()
    if not m or m in seen:
        continue
    seen.add(m)
    p10, pg = os.path.join(W10, m), os.path.join(G, m)
    if not os.path.exists(p10):
        res[m] = 'no19041' + (' guest' if os.path.exists(pg) else ''); continue
    res[m] = 'MISSING' if not os.path.exists(pg) else ('19041' if h(p10) == h(pg) else 'WIN7')
    for i in imports(p10):
        todo.append(resolve(i))
for k in ('MISSING', 'WIN7', 'no19041', 'no19041 guest', '19041'):
    l = sorted(m for m, v in res.items() if v == k)
    print('%-14s %3d  %s' % (k, len(l), ' '.join(l)))

