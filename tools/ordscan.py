r"""Find ordinal imports that may silently bind to a different function. Claude, 2026-11-29.
python -I ordscan.py <staged System32> <Win7 System32>
Lists (dll, ordinals, importers) where a staged module identical to its Win7 copy imports by ordinal from a DLL whose
staged copy is NOT the Win7 one (replaced by 19041 or compat). Feed each line to ordmap.py to compare meanings.
"""
import hashlib, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sysmap import PE

st, w7 = sys.argv[1], sys.argv[2]
def h(p):
    try:
        with open(p, 'rb') as f: return hashlib.sha1(f.read()).hexdigest()
    except OSError: return None
names = {n.lower(): n for n in os.listdir(st)}
same = {}
res = {}
for low, n in names.items():
    if not low.endswith(('.dll', '.exe', '.cpl', '.tsp', '.ocx', '.drv')): continue
    p = os.path.join(st, n)
    if h(p) is None or h(p) != h(os.path.join(w7, n)): continue
    try: imps = PE(p).imports()
    except Exception: continue
    for kind, d, sym in imps:
        if sym[0] != '#': continue
        dl = d.lower()
        if dl not in same:
            same[dl] = dl in names and h(os.path.join(st, names[dl])) == h(os.path.join(w7, names[dl]))
        if not same[dl] and dl in names:
            r = res.setdefault(dl, {})
            r.setdefault(n, set()).add(sym[1])
for dl in sorted(res):
    ords = sorted(set().union(*res[dl].values()))
    print(f'{dl}\t{len(res[dl])} importers\tords={ords[:20]}{"..." if len(ords) > 20 else ""}\t{" ".join(sorted(res[dl]))[:300]}')
