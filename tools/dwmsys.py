r"""N18a: Win7 DWM port map, kernel layer. Claude, 2026-11-30.

python -I tools/dwmsys.py <Win7 dir> <Win10 System32> <symbols list file> <out dir>

For each Win7 user32/gdi32 entry point the Win7 DWM stack imports (list from dwmmap.py), walks its call graph inside
the Win7 DLL with cdb (uf /c by address, PDB symbols, depth 5) down to the system-call stubs (4C 8B D1 B8 imm32 0F 05),
then:
  * names each Win7 service index from the Win7 win32k.sys service table (on disk W32pServiceTable holds 64-bit
    absolute pointers, so dqs gives the kernel routine name directly),
  * checks whether the 19041 win32u.dll exports a stub of the same name (the 19041 kernel has that service).
Writes: syscalls.tsv (entry point -> stub -> Win7 index -> Win7 kernel routine -> in 19041 win32u), kgaps.tsv
"""
import os, re, struct, subprocess, sys, glob
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sysmap import PE

W7, W10, LST, OUT = sys.argv[1:5]
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SYM = 'srv*%s*https://msdl.microsoft.com/download/symbols' % os.path.join(ROOT, 'bin', 'symcache')
CDB = sorted(glob.glob(r'C:\Program Files\WindowsApps\Microsoft.WinDbg_*\amd64\cdb.exe'))[-1]
STUBRE = re.compile(r'!(Nt|Zw|D3DKMT)', re.I)


def cdb(img, cmds):
    script = os.path.join(OUT, '_cdb.txt')
    with open(script, 'w') as f:
        f.write('.reload /f %s\n' % os.path.basename(img))
        for c in cmds: f.write(c + '\n')
        f.write('q\n')
    r = subprocess.run([CDB, '-z', os.path.abspath(img), '-y', SYM, '-cf', script], capture_output=True, text=True,
                       errors='replace')
    return r.stdout


class Img:
    def __init__(self, path):
        self.pe = PE(path)
        d = self.pe.d
        o = struct.unpack_from('<I', d, 0x3c)[0] + 24
        self.base = struct.unpack_from('<Q', d, o + 24)[0]
        rva, size = self.pe.dir(0); self.exp = {}
        eo = self.pe.off(rva) if rva else None
        if eo is not None:
            b0, nf, nn, af, an, ao = struct.unpack_from('<IIIIII', d, eo + 16)
            fo, no, oo = self.pe.off(af), self.pe.off(an), self.pe.off(ao)
            for i in range(nn):
                n = self.pe.cstr(struct.unpack_from('<I', d, no + 4 * i)[0])
                ix = struct.unpack_from('<H', d, oo + 2 * i)[0]
                self.exp[n] = struct.unpack_from('<I', d, fo + 4 * ix)[0]  # {name: rva}

    def stub(self, va):
        o = self.pe.off(va - self.base)
        b = self.pe.d[o:o + 12] if o is not None else b''
        if b[:4] == b'\x4c\x8b\xd1\xb8' and b[8:10] == b'\x0f\x05':
            return struct.unpack_from('<I', b, 4)[0]
        return None


def resolve(dll, names, img):
    """name -> VA (export RVA when exported by name, else first PDB match)"""
    res = {}
    need = []
    for n in names:
        s = n.split('!')[1]
        if s in img.exp and isinstance(img.exp[s], int):
            res[n] = img.base + img.exp[s]
        else:
            need.append(n)
    if need:
        out = cdb(os.path.join(W7, dll), ['.echo @@X %s; x %s' % (n, n) for n in need])
        cur = None; inu = dead = False
        for ln in out.splitlines():
            m = re.match(r'@@X (\S+)', ln)
            if m: cur = m.group(1); continue
            m = re.match(r'([0-9a-f]{8})`([0-9a-f]{8})\s+\S+!(\S+)', ln)
            if m and cur and cur not in res and m.group(3) == cur.split('!')[1]:
                res[cur] = int(m.group(1) + m.group(2), 16)
    return res


def walk(dll, roots, img):
    """{root: set((stub name, index))}"""
    addr = resolve(dll, roots, img)
    names = {v: k for k, v in addr.items()}
    edges, seen = {}, set()
    todo = sorted(set(addr.values()))
    for depth in range(5):
        todo = [t for t in todo if t not in seen and img.stub(t) is None]
        if not todo: break
        out = cdb(os.path.join(W7, dll), ['.echo @@FN %x; uf /c %x; .echo @@U; u %x L18' % (t, t, t) for t in todo])
        cur = None; inu = dead = False
        for ln in out.splitlines():
            m = re.match(r'@@FN ([0-9a-f]+)', ln)
            if m: cur = int(m.group(1), 16); edges.setdefault(cur, set()); inu = False; continue
            if ln.startswith('@@U'): inu = True; dead = False; continue
            if inu and (dead or re.search(r'\s(ret|int\s+3)\s*$', ln)): dead = True; continue
            m = re.search(r'(?:call to|\sjmp\s+) ?(\S+!\S+) \(([0-9a-f]{8})`([0-9a-f]{8})\)', ln)
            if m and cur is not None:
                va = int(m.group(2) + m.group(3), 16)
                names.setdefault(va, m.group(1))
                if '_imp_' in m.group(1): continue
                edges[cur].add(va)
        seen.update(todo)
        todo = sorted({c for t in todo for c in edges.get(t, ()) if c not in seen})
    res = {}
    for r in roots:
        if r not in addr: res[r] = None; continue
        st, stack, vis = set(), [addr[r]], set()
        while stack:
            x = stack.pop()
            if x in vis: continue
            vis.add(x)
            ix = img.stub(x)
            if ix is not None:
                st.add((names.get(x, '%x' % x).split('!')[-1], ix)); continue
            stack.extend(edges.get(x, ()))
        res[r] = st
    return res


roots = [l.strip() for l in open(LST) if l.strip()]
roots = [r.split('!')[0].lower() + '!' + r.split('!')[1] for r in roots]
by = {}
for r in roots:
    by.setdefault(r.split('!')[0] + '.dll', []).append(r)
stubmap = {}
for dll, rs in by.items():
    stubmap.update(walk(dll, rs, Img(os.path.join(W7, dll))))

# Win7 win32k service routine names by index (on-disk table = absolute pointers)
w7names = {}
out = cdb(os.path.join(W7, 'win32k.sys'), ['dqs win32k!W32pServiceTable L0n900'])
i = 0
for ln in out.splitlines():
    m = re.match(r'fffff[0-9a-f]{3}`[0-9a-f]{8}\s+([0-9a-f]{8})`([0-9a-f]{8})\s*(\S*)', ln)
    if not m: continue
    v = m.group(1)
    if not v.startswith('fffff'): break
    w7names[0x1000 + i] = m.group(3).split('!')[-1] if m.group(3) else '?'
    i += 1
w10n = set(PE(os.path.join(W10, 'win32u.dll')).exports()[0])
g10 = set(PE(os.path.join(W10, 'gdi32.dll')).exports()[0])
rows = []
for r in roots:
    st = stubmap.get(r)
    if st is None:
        rows.append((r, '(unresolved)', '', '', 'n/a')); continue
    if not st:
        rows.append((r, '(no syscall: pure user mode)', '', '', 'n/a')); continue
    for s, ix in sorted(st):
        kname = w7names.get(ix, '') if ix >= 0x1000 else '(ntoskrnl)'
        if kname and not kname.startswith('(') and kname != '?': s = kname  # true service name from the Win7 table
        if s.upper().startswith('D3DKMT') or s.startswith('NtGdiDdDDI'):
            ok = 'yes' if s in w10n or ('D3DKMT' + s[10:]) in g10 or s in g10 else 'no'
        else:
            ok = 'yes' if s in w10n else ('ntdll' if ix < 0x1000 else 'no')
        rows.append((r, s, '%#x' % ix, kname, ok))
with open(os.path.join(OUT, 'syscalls.tsv'), 'w', encoding='utf-8') as f:
    f.write('entry\tstub\tw7_index\tw7_kernel_routine\tin_19041_win32u\n')
    for x in rows: f.write('\t'.join(x) + '\n')
svcs = {}
for x in rows:
    if not x[1].startswith('('): svcs[x[1]] = (x[4], x[3])
with open(os.path.join(OUT, 'kgaps.tsv'), 'w', encoding='utf-8') as f:
    f.write('stub\tin_19041\tw7_kernel_routine\tused_by\n')
    for s, (ok, k) in sorted(svcs.items()):
        if ok not in ('yes', 'ntdll'):
            f.write('%s\t%s\t%s\t%s\n' % (s, ok, k, ','.join(sorted({x[0] for x in rows if x[1] == s}))))
mism = [(s, k) for s, (ok, k) in svcs.items() if k and not k.startswith('(') and k.lstrip('_') not in (s, s[2:])]
print('entries', len(roots), 'pure-user', sum(1 for x in rows if x[1].startswith('(no')),
      'unresolved', sum(1 for x in rows if x[1] == '(unresolved)'), 'services', len(svcs),
      'missing in 19041', sum(1 for v in svcs.values() if v[0] not in ('yes', 'ntdll')),
      'w7 table entries', len(w7names), 'stub/kernel name mismatches', len(mism))
for s, k in mism[:15]: print('  mismatch', s, k)
