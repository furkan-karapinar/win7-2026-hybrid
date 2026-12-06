r"""N18a: Win7 DWM port map, user-mode layer. Claude, 2026-11-30.

python -I tools/dwmmap.py <Win7 dir> <Win10 System32> <out dir>

For every module of the Win7 DWM stack (dwm.exe, uDWM.dll, dwmcore.dll, dwmredir.dll, dwmapi.dll) lists every static
and delay import and checks it against the 19041 System32:
  ok        same name exported by the 19041 DLL (or, for api-ms-win-* sets, by one of the 19041 core hosts)
  missing   name not exported by the 19041 DLL (the loader would fail: C0000139 static / failure at first call delay)
  ordinal   import by ordinal: needs a semantic check (Win7 and 19041 can put different functions on one ordinal)
  nodll     the 19041 System32 has no such DLL at all
Also writes, for the Win7 private user32/gdi32 entry points the stack uses, the system-call index read from the Win7
stub (mov r10,rcx; mov eax,imm32; syscall), so tools\dwmsys.ps1 can name the win32k service behind each one.
Writes: imports.tsv, gaps.tsv, w7stubs.tsv, summary.md
"""
import os, struct, sys
from collections import defaultdict
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sysmap import PE

W7, W10, OUT = sys.argv[1], sys.argv[2], sys.argv[3]
os.makedirs(OUT, exist_ok=True)
STACK = ['dwm.exe', 'uDWM.dll', 'dwmcore.dll', 'dwmredir.dll', 'dwmapi.dll']
HOSTS = ['kernelbase.dll', 'kernel32.dll', 'ntdll.dll', 'advapi32.dll', 'sechost.dll', 'msvcrt.dll', 'ucrtbase.dll',
         'combase.dll', 'rpcrt4.dll', 'user32.dll', 'gdi32.dll', 'gdi32full.dll', 'shlwapi.dll', 'shcore.dll']
_cache = {}


def exp_table(pe):
    """{name: rva}, {ordinal: rva}, {ordinal: name}"""
    rva, size = pe.dir(0)
    nm, od, on = {}, {}, {}
    o = pe.off(rva) if rva else None
    if o is None:
        return nm, od, on
    base, nf, nn, af, an, ao = struct.unpack_from('<IIIIII', pe.d, o + 16)
    fo, no, oo = pe.off(af), pe.off(an), pe.off(ao)
    funcs = [struct.unpack_from('<I', pe.d, fo + 4 * i)[0] for i in range(nf)] if fo is not None else []
    for i, r in enumerate(funcs):
        if r: od[base + i] = r
    for i in range(nn if no is not None and oo is not None else 0):
        n = pe.cstr(struct.unpack_from('<I', pe.d, no + 4 * i)[0]); idx = struct.unpack_from('<H', pe.d, oo + 2 * i)[0]
        if idx < len(funcs):
            nm[n] = funcs[idx]; on[base + idx] = n
    return nm, od, on


def exports(d, name):
    k = (d, name.lower())
    if k not in _cache:
        p = os.path.join(d, name)
        try:
            pe = PE(p) if os.path.exists(p) else None
            _cache[k] = (pe, exp_table(pe)) if pe else None
        except Exception:
            _cache[k] = None
    return _cache[k]


def names_of(ex):
    nm, od, on = ex
    return set(nm), {o: on.get(o) for o in od}

def w10_has(dll, sym):
    dl = dll.lower()
    if dl.startswith('api-ms-win-') or dl.startswith('ext-ms-win-'):
        for h in HOSTS:
            r = exports(W10, h)
            if r and sym in names_of(r[1])[0]:
                return 'ok', h
        return 'missing', 'apiset-hosts'
    r = exports(W10, dll)
    if not r:
        return 'nodll', ''
    return ('ok' if sym in names_of(r[1])[0] else 'missing'), dll


def stub_index(dll, sym):
    """Win7 x64 syscall stub: 4C 8B D1 B8 imm32 0F 05 -> service index"""
    r = exports(W7, dll)
    if not r or sym not in r[1][0]:
        return None
    pe = r[0]; o = pe.off(r[1][0][sym])
    b = pe.d[o:o + 12] if o is not None else b''
    if b[:4] == b'\x4c\x8b\xd1\xb8' and b[8:10] == b'\x0f\x05':
        return struct.unpack_from('<I', b, 4)[0]
    return None

rows, gaps, stubs = [], [], []
for m in STACK:
    p = os.path.join(W7, m)
    if not os.path.exists(p):
        print('skip', m); continue
    pe = PE(p)
    imps = pe.imports()
    for ent in imps:
        # sysmap PE.imports() -> (dll, sym_or_#ord, delay?) tuples
        kind, dll, (tk, tv) = ent
        delay = kind != 'static'
        sym = tv
        if tk == '#':
            o = tv
            st, host = 'ordinal', dll
            r7 = exports(W7, dll); r10 = exports(W10, dll)
            n7 = names_of(r7[1])[1].get(o) if r7 else None
            n10 = names_of(r10[1])[1].get(o) if r10 else None
            sym = '#%d (w7:%s w10:%s)' % (o, n7 or '-', n10 or ('-' if r10 else 'nodll'))
            if r10 is None:
                st = 'nodll'
            elif o not in names_of(r10[1])[1]:
                st = 'missing'
        else:
            st, host = w10_has(dll, sym)
        rows.append((m, dll, sym, 'delay' if delay else 'static', st, host))
        if st != 'ok':
            gaps.append(rows[-1])
        if dll.lower() in ('user32.dll', 'gdi32.dll') and isinstance(sym, str) and not sym.startswith('#'):
            ix = stub_index(dll, sym)
            if ix is not None:
                stubs.append((m, dll, sym, '%#x' % ix))

with open(os.path.join(OUT, 'imports.tsv'), 'w', encoding='utf-8') as f:
    f.write('module\tdll\tsymbol\tkind\tw10\thost\n')
    for r in rows: f.write('\t'.join(r) + '\n')
with open(os.path.join(OUT, 'gaps.tsv'), 'w', encoding='utf-8') as f:
    f.write('module\tdll\tsymbol\tkind\tw10\thost\n')
    for r in gaps: f.write('\t'.join(r) + '\n')
with open(os.path.join(OUT, 'w7stubs.tsv'), 'w', encoding='utf-8') as f:
    f.write('module\tdll\tsymbol\tw7_service_index\n')
    for r in stubs: f.write('\t'.join(r) + '\n')
cnt = defaultdict(lambda: defaultdict(int))
for r in rows: cnt[r[0]][r[4]] += 1
with open(os.path.join(OUT, 'summary.md'), 'w', encoding='utf-8') as f:
    f.write('| module | imports | ok | missing | ordinal | nodll |\n|---|---|---|---|---|---|\n')
    for m in STACK:
        c = cnt[m]
        f.write('| %s | %d | %d | %d | %d | %d |\n' % (m, sum(c.values()), c['ok'], c['missing'], c['ordinal'], c['nodll']))
print(open(os.path.join(OUT, 'summary.md')).read())
print('gaps', len(gaps), 'direct win32k stubs', len(stubs))
