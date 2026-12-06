r"""Which ordinal imports of <dll> made by the Win7 modules are absent from the replacement (19041) <dll>?
Claude, 2026-11-28.   python -I ordcheck.py <new dll> <win7 dir> [<win7 dir> ...] --dll dwmapi.dll
"""
import glob, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ntdll_gap import PE
a = sys.argv[1:]; dll = a[a.index('--dll') + 1].lower(); dirs = a[1:a.index('--dll')]
new = PE(a[0])


def export_ords(pe):
    rva, _ = pe.dirs[0]; o = pe.off(rva)
    base, nf = struct.unpack_from('<II', pe.d, o + 16)[0], struct.unpack_from('<I', pe.d, o + 20)[0]
    fa = pe.off(struct.unpack_from('<I', pe.d, o + 28)[0])
    return {base + i for i in range(nf) if struct.unpack_from('<I', pe.d, fa + 4 * i)[0]}


have = export_ords(new)
for d in dirs:
    for f in glob.glob(os.path.join(d, '*.dll')) + glob.glob(os.path.join(d, '*.exe')):
        try:
            pe = PE(f)
        except Exception:
            continue
        for idx, step in ((1, 20), (13, 32)):
            rva, _ = pe.dirs[idx] if len(pe.dirs) > idx else (0, 0)
            o = pe.off(rva) if rva else None
            while o is not None:
                if idx == 1:
                    olt, _, _, nm, ft = struct.unpack_from('<IIIII', pe.d, o)
                else:
                    v = struct.unpack_from('<IIIIIIII', pe.d, o); nm, ft, olt = v[1], v[3], v[4]
                if not nm: break
                if pe.cstr(nm).lower() == dll:
                    t = pe.off(olt or ft); miss = []
                    while t is not None:
                        x = struct.unpack_from('<Q' if pe.pe64 else '<I', pe.d, t)[0]
                        if not x: break
                        flag = 1 << 63 if pe.pe64 else 1 << 31
                        if x & flag and (x & 0xffff) not in have:
                            miss.append(x & 0xffff)
                        t += 8 if pe.pe64 else 4
                    if miss:
                        print('%-24s %s ordinals missing: %s' % (os.path.basename(f), 'delay' if idx == 13 else 'STATIC', miss))
                o += step
