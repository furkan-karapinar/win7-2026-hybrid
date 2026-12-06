r"""Mixed 19041/Win7 System32 import check. Claude, 2026-11-28.
python -I mixcheck.py <wim System32> <apisetschema.dll> <win7 System32> <staged-list.txt> seed [seed ...]
--rev also walks the remaining Win7 modules and checks their imports against the staged 19041 exports.
Walks the static+delay import closure of the seeds over the STAGED 19041 files (names in staged-list.txt). Every
import whose (apiset-resolved) host is NOT staged is looked up in the Win7 System32 copy: missing DLL or missing
named export is printed (these become C0000135/C0000139 or delay-load C06D007E/C06D007F at run time).
"""
import os, struct, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ntdll_gap import PE
W, schema, W7, lst = sys.argv[1:5]
REV = '--rev' in sys.argv
seeds = [s.lower() for s in sys.argv[5:] if s != '--rev']
staged = {l.strip().lower() for l in open(lst) if l.strip()}
out = subprocess.run([sys.executable, '-I', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'apiset_dump.py'), schema],
                     capture_output=True, text=True).stdout
amap = {}
for l in out.splitlines():
    p = l.split(None, 1)
    amap[p[0].lower().rsplit('-', 1)[0]] = (p[1].split(',')[0].split('->')[-1].strip().lower() if len(p) > 1 else '')
def resolve(n):
    if n.startswith(('api-ms-', 'ext-ms-')):
        return amap.get((n[:-4] if n.endswith('.dll') else n).rsplit('-', 1)[0], '')
    return n
def imports(pe):
    """yield (dll, delay, set(names))"""
    for idx in (1, 13):
        rva, _ = pe.dirs[idx]
        if not rva: continue
        o = pe.off(rva)
        while o is not None:
            if idx == 1:
                olt, _, _, nm, ft = struct.unpack_from('<IIIII', pe.d, o); step = 20
            else:
                v = struct.unpack_from('<IIIIIIII', pe.d, o); nm, ft, olt = v[1], v[3], v[4]; step = 32
            if not nm: break
            names = set(); t = pe.off(olt or ft)
            while t is not None:
                x = struct.unpack_from('<Q', pe.d, t)[0]
                if not x: break
                if not x & (1 << 63): names.add(pe.cstr((x & 0x7FFFFFFF) + 2))
                t += 8
            yield pe.cstr(nm).lower(), idx == 13, names
            o += step

def expmap(path):
    """name -> forwarder string ('' if not forwarded)"""
    pe = PE(path); rva, sz = pe.dirs[0]; out = {}
    if not rva: return out
    o = pe.off(rva)
    v = struct.unpack_from('<IIHHIIIIIII', pe.d, o); nn, af, an, ao = v[7], v[8], v[9], v[10]
    for i in range(nn):
        nm = pe.cstr(struct.unpack_from('<I', pe.d, pe.off(an) + 4 * i)[0])
        fr = struct.unpack_from('<I', pe.d, pe.off(af) + 4 * struct.unpack_from('<H', pe.d, pe.off(ao) + 2 * i)[0])[0]
        out[nm] = pe.cstr(fr) if rva <= fr < rva + sz else ''
    return out
EMAP = {}
def emap(host):
    """export map of the file the guest really has for host (staged -> 19041, else Win7); None if missing"""
    if host not in EMAP:
        f = os.path.join(W, host) if host in staged else os.path.join(W7, host)
        EMAP[host] = expmap(f) if os.path.exists(f) else None
    return EMAP[host]
def fwdbad(host, name, depth=0):
    """follow forwarders: return a problem string or ''"""
    em = emap(host)
    if em is None: return f'{host} missing'
    if name not in em: return f'{host}!{name} missing'
    fw = em[name]
    if not fw or depth > 6 or fw.startswith('#') or '.#' in fw: return ''
    d, fn = fw.rsplit('.', 1)
    d = d.lower() + '.dll'
    r = resolve(d)
    if not r: return f'{host}!{name} -> {fw}: apiset unresolved'
    b = fwdbad(r, fn, depth + 1)
    return f'{host}!{name} -> {fw}: {b}' if b else ''
w7exp, w10exp = {}, {}
FWD = []
seen, todo, bad = set(), list(seeds), []
while todo:
    n = todo.pop()
    if n in seen: continue
    seen.add(n)
    w7mod = n not in staged
    p = os.path.join(W7 if w7mod else W, n)
    if not os.path.exists(p) or (w7mod and not REV): continue
    for dep, dl, names in imports(PE(p)):
        r = resolve(dep)
        if not r: continue
        for nm in names:
            if emap(r) is not None and nm in emap(r) and emap(r)[nm]:
                b = fwdbad(r, nm)
                if b: FWD.append(f'{n:22s} {"delay" if dl else "STATIC"} {dep}: FWD {b}')
        if r in staged:
            todo.append(r)
            if w7mod:   # reverse direction: Win7 module importing from a staged 19041 module
                if r not in w10exp: w10exp[r] = PE(os.path.join(W, r)).exports()
                miss = sorted(names - w10exp[r])
                if miss:
                    bad.append(f'{n:22s} {"delay" if dl else "STATIC"} {dep} -> {r} (19041): ' + ' '.join(miss[:12]))
            continue
        if REV: todo.append(r)
        q = os.path.join(W7, r)
        if not os.path.exists(q):
            bad.append(f'{n:22s} {"delay" if dl else "STATIC"} {dep} -> {r}: DLL not in Win7'); continue
        if r not in w7exp: w7exp[r] = PE(q).exports()
        miss = sorted(names - w7exp[r])
        if miss:
            bad.append(f'{n:22s} {"delay" if dl else "STATIC"} {dep} -> {r} (Win7): ' + ' '.join(miss[:12]) + (' ...' if len(miss) > 12 else ''))
print('\n'.join(bad) or 'clean')
print('\n'.join(sorted(set(FWD))) or 'forwarders clean')
