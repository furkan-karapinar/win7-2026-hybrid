r"""Static import closure of seed DLLs in the mixed System32: prints each module once, with where it comes from
(19041 = staged from the wim, Win7 = left from the Win7 base). Delay imports are skipped. Claude, 2026-11-28.
python -I closure.py <wim System32> <apisetschema.dll> <win7 System32> <staged-list.txt> seed [seed ...]
"""
import os, struct, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ntdll_gap import PE
W, schema, W7, lst = sys.argv[1:5]
seeds = [s.lower() for s in sys.argv[5:]]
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


def static_imports(pe):
    rva, _ = pe.dirs[1]
    o = pe.off(rva) if rva else None
    while o is not None:
        nm = struct.unpack_from('<IIIII', pe.d, o)[3]
        if not nm: break
        yield pe.cstr(nm).lower(); o += 20


seen = {}; q = [(s, '-') for s in seeds]
while q:
    m, frm = q.pop(0)
    if m in seen or not m: continue
    if m in staged:
        path, src = os.path.join(W, m), '19041'
    elif os.path.exists(os.path.join(W7, m)):
        path, src = os.path.join(W7, m), 'Win7'
    else:
        path, src = None, 'MISSING'
    seen[m] = src
    print('%-8s %-28s <- %s' % (src, m, frm))
    if path and os.path.exists(path):
        for d in static_imports(PE(path)):
            q.append((resolve(d), m))
