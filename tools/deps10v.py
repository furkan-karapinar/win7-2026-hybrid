r"""Version-aware import closure of 19041 images against a staged (mixed Win7/19041) System32. Claude, 2026-11-28.
python -I deps10v.py <19041 System32> <staged System32> seed [seed ...]
Follows static and delay imports (api sets resolved through the 19041 schema) of the 19041 copies, recursively.
Prints every dependency whose staged copy is missing or not a 10.0 file: these are what must be staged from 19041
(deps10.py only compares names, so a Win7 file of the same name looked "staged").
"""
import os, struct, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ntdll_gap import PE

wim, stg, seeds = sys.argv[1], sys.argv[2], [s.lower() for s in sys.argv[3:]]
out = subprocess.run([sys.executable, '-I', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'apiset_dump.py'),
                      os.path.join(wim, 'apisetschema.dll')], capture_output=True, text=True).stdout
amap = {}
for l in out.splitlines():
    p = l.split(None, 1)
    if p:
        amap[p[0].lower().rsplit('-', 1)[0]] = (p[1].split(',')[0].split('->')[-1].strip().lower() if len(p) > 1 else '')


def resolve(n):
    if n.startswith(('api-ms-', 'ext-ms-')):
        return amap.get(n[:-4].rsplit('-', 1)[0] if n.endswith('.dll') else n.rsplit('-', 1)[0], '')
    return n


def imports(pe):
    res = []
    for idx in (1, 13):
        rva, size = pe.dirs[idx]
        if not rva:
            continue
        o = pe.off(rva)
        while o is not None:
            v = struct.unpack_from('<IIIII' if idx == 1 else '<IIIIIIII', pe.d, o)
            name = v[3] if idx == 1 else v[1]
            if not name:
                break
            res.append((pe.cstr(name).lower(), idx == 13))
            o += 20 if idx == 1 else 32
    return res


def ver(p):
    d = open(p, 'rb').read()
    i = d.find(b'\xbd\x04\xef\xfe')
    if i < 0:
        return '?'
    ms, ls = struct.unpack_from('<II', d, i + 8)
    return '%d.%d.%d' % (ms >> 16, ms & 0xffff, ls >> 16)


def find(root, n):
    for p in (os.path.join(root, n), os.path.join(root, 'drivers', n)):
        if os.path.exists(p):
            return p


seen, todo = {}, [(s, False, '(seed)') for s in seeds]
while todo:
    n, delay, by = todo.pop()
    n = resolve(n)
    if not n or n in seen:
        if n in seen and not delay:
            seen[n][0] = False
        continue
    seen[n] = [delay, by]
    p = find(wim, n)
    if p:
        for dep, dl in imports(PE(p)):
            todo.append((dep, delay or dl, n))
for n in sorted(seen):
    s = find(stg, n)
    v = ver(s) if s else 'MISSING'
    if not v.startswith('10.0'):
        print('%-28s %-12s %-6s from %s%s' % (n, v, '' if find(wim, n) else 'NOWIM', seen[n][1], '  (delay)' if seen[n][0] else ''))
