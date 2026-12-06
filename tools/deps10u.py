r"""Apiset-aware import closure of 19041 user-mode images. Claude, 2026-11-28.
python -I deps10u.py <wim System32> <apisetschema.dll> seed [seed ...]
Lists each module in the closure (ntdll excluded from recursion) with the 19041 file it maps to.
"""
import os, struct, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ntdll_gap import PE
W, schema, seeds = sys.argv[1], sys.argv[2], [s.lower() for s in sys.argv[3:]]
out = subprocess.run([sys.executable, '-I', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'apiset_dump.py'), schema],
                     capture_output=True, text=True).stdout
amap = {}
for l in out.splitlines():
    p = l.split(None, 1)
    amap[p[0].lower().rsplit('-', 1)[0]] = (p[1].split(',')[0].split('->')[-1].strip().lower() if len(p) > 1 else '')
def resolve(n):
    if n.startswith(('api-ms-', 'ext-ms-')):
        k = (n[:-4] if n.endswith('.dll') else n).rsplit('-', 1)[0]
        return amap.get(k, '')
    return n
def imports(pe):
    res = []
    for idx, step in ((1, 20), (13, 32)):
        rva, _ = pe.dirs[idx]
        if not rva: continue
        o = pe.off(rva)
        while o is not None:
            v = struct.unpack_from('<IIIII' if idx == 1 else '<IIIIIIII', pe.d, o)
            nm = v[3] if idx == 1 else v[1]
            if not nm: break
            res.append((pe.cstr(nm).lower(), idx == 13)); o += step
    return res
seen, delayed, todo = {}, set(), list(seeds)
while todo:
    n = todo.pop()
    if n in seen or not n: continue
    p = os.path.join(W, n); seen[n] = p if os.path.exists(p) else None
    if not seen[n] or n == 'ntdll.dll': continue
    for dep, dl in imports(PE(p)):
        r = resolve(dep)
        if not r: continue
        if dl: delayed.add(r)
        elif r not in seen: todo.append(r)
for n in sorted(seen): print(f'{n:24s} {"ok" if seen[n] else "MISSING"}')
print('delay-only:', ' '.join(sorted(delayed - set(seen))))
