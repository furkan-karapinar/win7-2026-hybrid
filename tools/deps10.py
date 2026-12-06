r"""Import closure of 19041 images (from install.wim mount) to see which Win7 files they would pull in. Claude, 2026-11-28.
python -I deps10.py <wim System32> <win10set System32> seed.dll [seed ...]
Prints every non-apiset dependency and whether it comes from win10set (already staged) or would still be Win7.
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ntdll_gap import PE
import struct

def imports(pe):
    out = []
    for idx in (1, 13):  # import + delay-import
        rva, size = pe.dirs[idx]
        if not rva: continue
        o = pe.off(rva)
        step = 20 if idx == 1 else 32
        while o is not None:
            vals = struct.unpack_from('<IIIII' if idx == 1 else '<IIIIIIII', pe.d, o)
            name = vals[3] if idx == 1 else vals[1]
            if not name: break
            out.append((pe.cstr(name).lower(), idx == 13))
            o += step
    return out

wim, w10, seeds = sys.argv[1], sys.argv[2], [s.lower() for s in sys.argv[3:]]
def find(root, n):
    for p in (os.path.join(root, n), os.path.join(root, 'drivers', n)):
        if os.path.exists(p): return p
seen, todo = {}, list(seeds)
while todo:
    n = todo.pop()
    if n in seen: continue
    p = find(wim, n)
    seen[n] = p
    if not p: continue
    for dep, delay in imports(PE(p)):
        if dep.startswith(('api-ms-', 'ext-ms-')): continue
        if dep not in seen and not delay: todo.append(dep)
        if delay and dep not in seen: seen.setdefault('(delay) ' + dep, None)
for n in sorted(seen):
    src = 'w10set' if find(w10, n.replace('(delay) ', '')) else ('wim' if seen[n] else 'MISSING')
    print(f'{n:32s} {src}')
