r"""Static bind check of a staged Windows volume. Claude, 2026-11-26.

python check_bind.py <V:\Windows\System32> [--only a.sys,b.sys] [--alt <dir>]
For every kernel-side PE (System32\drivers\*.sys plus the kernel/hal/boot DLLs) resolve each import
(module + name/ordinal) against the exports of the module found on that volume, following forwarders.
Prints one line per PE with unresolved imports. --alt <dir> (e.g. the mounted 19041 wim System32):
for each broken Win7 driver, also say whether the 10.0 build of the same file exists there.
"""
import os, struct, sys

KERNEL_DLLS = ['ntoskrnl.exe', 'hal.dll', 'kdcom.dll', 'kdstub.dll', 'bootvid.dll', 'pshed.dll', 'ci.dll',
               'clfs.sys', 'tm.sys', 'msrpc.sys', 'werkernel.sys', 'ntosext.sys', 'cng.sys', 'ksecdd.sys']


class PE:
    def __init__(self, path):
        self.path = path
        d = self.d = open(path, 'rb').read()
        e = struct.unpack_from('<I', d, 0x3C)[0]
        nsec, = struct.unpack_from('<H', d, e + 6)
        osz, = struct.unpack_from('<H', d, e + 20)
        opt = e + 24
        self.pe64 = struct.unpack_from('<H', d, opt)[0] == 0x20b
        dd = opt + (112 if self.pe64 else 96)
        self.exp_rva, self.exp_sz, self.imp_rva = struct.unpack_from('<III', d, dd)
        self.secs = [struct.unpack_from('<IIII', d, opt + osz + i * 40 + 8)[0:4] for i in range(nsec)]

    def o(self, rva):
        for vsz, va, rsz, raw in self.secs:
            if va <= rva < va + max(vsz, rsz):
                return rva - va + raw
        raise ValueError(hex(rva))

    def s(self, rva):
        o = self.o(rva)
        return self.d[o:self.d.index(b'\0', o)].decode('latin1')

    def imports(self):
        out = {}
        if not self.imp_rva:
            return out
        o = self.o(self.imp_rva)
        tsz = 8 if self.pe64 else 4
        flag = 1 << (63 if self.pe64 else 31)
        while True:
            oft, _, _, nrva, ft = struct.unpack_from('<IIIII', self.d, o)
            if nrva == 0:
                break
            fs, t = [], self.o(oft or ft)
            while True:
                th = int.from_bytes(self.d[t:t + tsz], 'little')
                if th == 0:
                    break
                fs.append(('#', th & 0xffff) if th & flag else self.s((th & 0x7fffffff) + 2))
                t += tsz
            out.setdefault(self.s(nrva), []).extend(fs)
            o += 20
        return out

    def exports(self):
        """name -> forwarder string or None; ('#', ord) -> same"""
        out = {}
        if not self.exp_rva:
            return out
        o = self.o(self.exp_rva)
        base, nf, nn, af, an, ao = struct.unpack_from('<IIIIII', self.d, o + 16)
        funcs = [struct.unpack_from('<I', self.d, self.o(af) + 4 * i)[0] for i in range(nf)]
        def fwd(rva):
            return self.s(rva) if self.exp_rva <= rva < self.exp_rva + self.exp_sz else None
        for i, rva in enumerate(funcs):
            if rva:
                out[('#', base + i)] = fwd(rva)
        for i in range(nn):
            nr, = struct.unpack_from('<I', self.d, self.o(an) + 4 * i)
            idx, = struct.unpack_from('<H', self.d, self.o(ao) + 2 * i)
            out[self.s(nr)] = fwd(funcs[idx])
        return out


def main():
    s32 = sys.argv[1]
    only = alt = None
    if '--only' in sys.argv:
        only = {x.lower() for x in sys.argv[sys.argv.index('--only') + 1].split(',')}
    if '--alt' in sys.argv:
        alt = sys.argv[sys.argv.index('--alt') + 1]
    drv = os.path.join(s32, 'drivers')
    idx = {}
    for d in (s32, drv):
        for f in os.listdir(d):
            p = os.path.join(d, f)
            if os.path.isfile(p) and f.lower().endswith(('.sys', '.dll', '.exe')):
                idx.setdefault(f.lower(), p)   # System32 first, then drivers
    for f in os.listdir(drv):
        if f.lower().endswith('.sys'):
            idx[f.lower()] = os.path.join(drv, f)
    cache = {}
    def exp(mod):
        m = mod.lower()
        if not m.endswith(('.sys', '.dll', '.exe')):
            m = next((m + x for x in ('.dll', '.exe', '.sys') if m + x in idx), m + '.dll')
        if m not in cache:
            try:
                cache[m] = PE(idx[m]).exports() if m in idx else None
            except Exception:
                cache[m] = None
        return cache[m]
    def resolve(mod, fn, depth=0):
        e = exp(mod)
        if e is None:
            return 'no-module'
        if fn not in e:
            # 10.0: hal.dll is a stub, the loader binds HAL imports to ntoskrnl exports
            if mod.lower() in ('hal', 'hal.dll') and fn in (exp('ntoskrnl.exe') or {}):
                return None
            return 'missing'
        f = e[fn]
        if f and depth < 4 and '.' in f:
            m2, n2 = f.split('.', 1)
            if m2.lower().startswith(('api-ms-', 'ext-ms-')):
                return None
            return resolve(m2, ('#', int(n2[1:])) if n2.startswith('#') else n2, depth + 1)
        return None
    targets = [p for f, p in idx.items() if os.path.dirname(p) == drv or f in KERNEL_DLLS]
    bad = 0
    for p in sorted(targets):
        name = os.path.basename(p).lower()
        if only and name not in only:
            continue
        try:
            imps = PE(p).imports()
        except Exception as ex:
            print(f'?? {name}: {ex}'); continue
        probs = []
        for mod, fns in imps.items():
            if mod.lower().startswith(('api-ms-', 'ext-ms-')):
                continue
            if exp(mod) is None:
                probs.append(f'{mod}:<module missing>'); continue
            for fn in fns:
                r = resolve(mod, fn)
                if r:
                    probs.append(f'{mod}!{fn if isinstance(fn, str) else "#%d" % fn[1]}')
        if probs:
            bad += 1
            tag = ''
            if alt:
                tag = ' [10.0 available]' if (os.path.isfile(os.path.join(alt, 'drivers', name)) or
                                              os.path.isfile(os.path.join(alt, name))) else ' [no 10.0 build]'
            print(f'{name}{tag}: {len(probs)} -> ' + ', '.join(probs[:6]) + (' ...' if len(probs) > 6 else ''))
    print(f'== {bad} of {len(targets)} PEs have unresolved imports')


if __name__ == '__main__':
    main()

