r"""Which ntdll exports do Win7 user-mode binaries import that a given ntdll does not export? Claude, 2026-11-28.
python -I ntdll_gap.py <new ntdll.dll> <dir with Win7 binaries> [<dir> ...]
Minimal PE32/PE32+ parser (no pefile). Prints missing names with the binaries that import them.
"""
import os
import struct
import sys
from collections import defaultdict


class PE:
    def __init__(self, path):
        self.d = open(path, 'rb').read()
        d = self.d
        pe = struct.unpack_from('<I', d, 0x3C)[0]
        assert d[pe:pe + 4] == b'PE\0\0'
        nsec = struct.unpack_from('<H', d, pe + 6)[0]
        optsz = struct.unpack_from('<H', d, pe + 20)[0]
        opt = pe + 24
        magic = struct.unpack_from('<H', d, opt)[0]
        self.pe64 = magic == 0x20B
        dd = opt + (112 if self.pe64 else 96)
        self.dirs = [struct.unpack_from('<II', d, dd + 8 * i) for i in range(16)]
        so = opt + optsz
        self.secs = [struct.unpack_from('<IIII', d, so + 40 * i + 8) for i in range(nsec)]  # vsize, va, rawsize, raw

    def off(self, rva):
        for vs, va, rs, raw in self.secs:
            if va <= rva < va + max(vs, rs):
                return rva - va + raw
        return None

    def cstr(self, rva):
        o = self.off(rva)
        return self.d[o:self.d.index(b'\0', o)].decode('latin1')

    def exports(self):
        rva, size = self.dirs[0]
        if not rva:
            return set()
        o = self.off(rva)
        n = struct.unpack_from('<I', self.d, o + 24)[0]
        names = struct.unpack_from('<I', self.d, o + 32)[0]
        no = self.off(names)
        return {self.cstr(struct.unpack_from('<I', self.d, no + 4 * i)[0]) for i in range(n)}

    def imports_from(self, dll):
        out = set()
        rva, size = self.dirs[1]
        if not rva:
            return out
        o = self.off(rva)
        while o is not None:
            olt, _, _, name, ft = struct.unpack_from('<IIIII', self.d, o)
            if not name:
                break
            if self.cstr(name).lower() == dll:
                t = self.off(olt or ft)
                step, flag = (8, 1 << 63) if self.pe64 else (4, 1 << 31)
                while True:
                    v = struct.unpack_from('<Q' if self.pe64 else '<I', self.d, t)[0]
                    if not v:
                        break
                    if not v & flag:
                        out.add(self.cstr((v & 0x7FFFFFFF) + 2))
                    t += step
            o += 20
        return out


def main():
    have = PE(sys.argv[1]).exports()
    missing = defaultdict(list)
    nfiles = 0
    for d in sys.argv[2:]:
        for f in os.listdir(d):
            if not f.lower().endswith(('.dll', '.exe', '.sys', '.cpl', '.drv')):
                continue
            p = os.path.join(d, f)
            try:
                imps = PE(p).imports_from('ntdll.dll')
            except Exception:
                continue
            if imps:
                nfiles += 1
            for n in imps - have:
                missing[n].append(f)
    print(f'{len(have)} exports in new ntdll; {nfiles} binaries import ntdll; {len(missing)} names missing')
    for n, users in sorted(missing.items(), key=lambda x: -len(x[1])):
        print(f'{n:40s} {len(users):4d}  {", ".join(sorted(users)[:6])}')


if __name__ == '__main__':
    main()
