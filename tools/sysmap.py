r"""System-wide Win7/Win10 module + export/import map of a staged (mixed) System32. Claude, 2026-11-29.

python -I sysmap.py <staged System32> <Win7 System32> <Win10 System32> <out dir>

For every user-mode PE directly in the staged System32:
  * origin: '10' (byte-identical to the 19041 file), '7' (identical to the pristine Win7 file), 'compat' (neither:
    our own or patched module);
  * every static and delay import (by name / ordinal), resolved the way the loader does it: api-set names through the
    staged apisetschema.dll, export forwarders followed;
  * every export of the Win7 and Win10 versions of the same file name.
Writes:
  modules.tsv        module, origin, #static/#delay imports, #unresolved static/delay, missing DLLs
  unresolved.tsv     every import that cannot be bound (static -> C0000135/C0000139/C0000138 at load, delay -> failure
                     at first call)
  worklist.tsv       unresolved imports grouped by (host DLL, symbol): what a compat layer must provide, ranked by
                     number of importing modules
  export_loss.tsv    for files present in both Win7 and Win10: exports one version has and the other lacks, and which
                     staged modules actually import them
  summary.md         counts + top of the worklist
"""
import hashlib, os, struct, subprocess, sys
from collections import defaultdict

KMODE = {'ntoskrnl.exe', 'hal.dll', 'win32k.sys', 'videoprt.sys', 'win32kbase.sys', 'win32kfull.sys', 'ndis.sys'}
EXTS = ('.dll', '.exe', '.cpl', '.ocx', '.drv', '.ax', '.tsp', '.ime', '.acm', '.scr', '.efi', '.tlb', '.rs', '.so')


class PE:
    def __init__(self, path):
        self.path = path
        with open(path, 'rb') as f:
            self.d = d = f.read()
        if d[:2] != b'MZ':
            raise ValueError('not MZ')
        e = struct.unpack_from('<I', d, 0x3C)[0]
        if d[e:e + 4] != b'PE\0\0':
            raise ValueError('not PE')
        self.machine, nsec = struct.unpack_from('<HH', d, e + 4)
        osz = struct.unpack_from('<H', d, e + 20)[0]
        o = e + 24
        magic = struct.unpack_from('<H', d, o)[0]
        self.pe64 = magic == 0x20b
        nd_off = o + (108 if self.pe64 else 92)
        nd = struct.unpack_from('<I', d, nd_off)[0]
        self.dirs = [struct.unpack_from('<II', d, nd_off + 4 + 8 * i) for i in range(min(nd, 16))]
        self.secs = []
        so = o + osz
        for i in range(nsec):
            vs, va, rs, ro = struct.unpack_from('<IIII', d, so + 40 * i + 8)
            self.secs.append((va, max(vs, rs), ro, rs))

    def off(self, rva):
        for va, sz, ro, rs in self.secs:
            if va <= rva < va + sz:
                if rva - va >= rs:
                    return None
                return rva - va + ro
        return None

    def cstr(self, rva):
        o = self.off(rva)
        if o is None:
            return ''
        z = self.d.find(b'\0', o)
        return self.d[o:z].decode('latin-1')

    def dir(self, i):
        return self.dirs[i] if i < len(self.dirs) else (0, 0)

    def exports(self):
        """{name: fwd_or_None}, {ordinal: fwd_or_None}"""
        rva, size = self.dir(0)
        names, ords = {}, {}
        if not rva:
            return names, ords
        o = self.off(rva)
        if o is None:
            return names, ords
        base, nf, nn, af, an, ao = struct.unpack_from('<IIIIII', self.d, o + 16)
        fo = self.off(af)
        funcs = []
        for i in range(nf):
            r = struct.unpack_from('<I', self.d, fo + 4 * i)[0] if fo is not None else 0
            fwd = self.cstr(r) if rva <= r < rva + size else None
            funcs.append((r, fwd))
            if r:
                ords[base + i] = fwd
        no, oo = self.off(an), self.off(ao)
        for i in range(nn if no is not None and oo is not None else 0):
            n = self.cstr(struct.unpack_from('<I', self.d, no + 4 * i)[0])
            idx = struct.unpack_from('<H', self.d, oo + 2 * i)[0]
            if idx < len(funcs):
                names[n] = funcs[idx][1]
        return names, ords

    def _thunks(self, rva):
        o = self.off(rva) if rva else None
        w, flag = (8, 1 << 63) if self.pe64 else (4, 1 << 31)
        while o is not None and o + w <= len(self.d):
            v = struct.unpack_from('<Q' if self.pe64 else '<I', self.d, o)[0]
            if not v:
                break
            if v & flag:
                yield ('#', v & 0xffff)
            else:
                yield ('n', self.cstr((v & 0x7fffffff) + 2))
            o += w

    def imports(self):
        """[(kind, dll, ('n', name) | ('#', ord))]"""
        res = []
        rva, _ = self.dir(1)
        o = self.off(rva) if rva else None
        while o is not None:
            oft, _, _, name, ft = struct.unpack_from('<IIIII', self.d, o)
            if not name and not ft:
                break
            dll = self.cstr(name)
            for t in self._thunks(oft or ft):
                res.append(('static', dll, t))
            o += 20
        rva, _ = self.dir(13)
        o = self.off(rva) if rva else None
        while o is not None:
            attr, name, hmod, iat, intr, _, _, _ = struct.unpack_from('<IIIIIIII', self.d, o)
            if not name:
                break
            # attr bit0 = RVA based (always on x64); old VA-based descriptors on x86 only
            dll = self.cstr(name)
            for t in self._thunks(intr):
                res.append(('delay', dll, t))
            o += 32
        return res


def sha1(p):
    h = hashlib.sha1()
    with open(p, 'rb') as f:
        for b in iter(lambda: f.read(1 << 20), b''):
            h.update(b)
    return h.hexdigest()


def same(a, b):
    try:
        return os.path.getsize(a) == os.path.getsize(b) and sha1(a) == sha1(b)
    except OSError:
        return False


def main():
    staged, w7, w10, out = sys.argv[1:5]
    os.makedirs(out, exist_ok=True)
    here = os.path.dirname(os.path.abspath(__file__))
    dump = subprocess.run([sys.executable, '-I', os.path.join(here, 'apiset_dump.py'), os.path.join(staged, 'apisetschema.dll')],
                          capture_output=True, text=True).stdout
    amap = {}  # api-set prefix -> (default host, {importing module: host})
    for l in dump.splitlines():
        p = l.split(None, 1)
        if not p:
            continue
        dflt, exc = '', {}
        for v in (p[1].split(',') if len(p) > 1 else []):
            v = v.strip().lower()
            if '->' in v:
                a, b = v.split('->', 1)
                exc[a.strip()] = b.strip()
            elif v:
                dflt = v
        amap[p[0].lower().rsplit('-', 1)[0]] = (dflt, exc)
    if not amap:
        sys.exit('apiset schema dump empty')

    def resolve(n, importer=''):
        n = n.lower()
        if n.startswith(('api-', 'ext-')):
            k = n[:-4] if n.endswith('.dll') else n
            dflt, exc = amap.get(k.rsplit('-', 1)[0], ('', {}))
            return exc.get(importer.lower(), dflt), True
        if '.' not in n:
            n += '.dll'
        return n, False

    files = {f.lower(): f for f in os.listdir(staged)}
    cache = {}

    def load(n):
        if n not in cache:
            cache[n] = None
            if n in files:
                try:
                    p = PE(os.path.join(staged, files[n]))
                    cache[n] = (p, *p.exports())
                except Exception:
                    pass
        return cache[n]

    sxs = {}  # side-by-side assemblies the Win7 manifests select (newest version dir of each)
    wsx = os.path.join(os.path.dirname(os.path.abspath(staged)), 'WinSxS')
    for pre, dll in (('amd64_microsoft.windows.gdiplus_', 'gdiplus.dll'), ('amd64_microsoft.windows.common-controls_', 'comctl32.dll'),
                     ('amd64_microsoft.vc80.crt_', 'msvcr80.dll'), ('amd64_microsoft.vc80.crt_', 'msvcp80.dll'),
                     ('amd64_microsoft.vc90.crt_', 'msvcr90.dll'), ('amd64_microsoft.vc90.crt_', 'msvcp90.dll')):
        ds = sorted(d for d in os.listdir(wsx) if d.lower().startswith(pre)) if os.path.isdir(wsx) else []
        if ds:
            sxs[dll] = os.path.join(wsx, ds[-1], dll)

    def load_sxs(n):
        k = 'sxs:' + n
        if k not in cache:
            cache[k] = None
            if n in sxs and os.path.isfile(sxs[n]):
                p = PE(sxs[n]); cache[k] = (p, *p.exports())
        return cache[k]

    final = {}  # N16x: last (host, symbol) reached by the most recent successful bind()

    def bind(dll, sym, depth=0, importer=''):
        """-> (ok, host, reason)"""
        host, api = resolve(dll, importer)
        if api and not host:
            return False, dll, 'apiset-unmapped'
        if host in sxs:
            e = load_sxs(host)
            if e is not None and ((sym[0] == 'n' and sym[1] in e[1]) or (sym[0] == '#' and sym[1] in e[2])):
                final['v'] = ('sxs:' + host, sym)
                return True, host, ''
        e = load(host)
        if e is None:
            return False, host, 'no-dll' if host not in files else 'bad-pe'
        _, names, ords = e
        if sym[0] == 'n':
            if sym[1] not in names:
                return False, host, 'no-export'
            fwd = names[sym[1]]
        else:
            if sym[1] not in ords:
                return False, host, 'no-ordinal'
            fwd = ords[sym[1]]
        if fwd is None:
            final['v'] = (host, sym)
            return True, host, ''
        if depth > 10:
            return False, host, 'fwd-loop'
        tdll, _, tsym = fwd.rpartition('.')
        t = ('#', int(tsym[1:])) if tsym.startswith('#') and tsym[1:].isdigit() else ('n', tsym)
        ok, h2, why = bind(tdll, t, depth + 1, host)
        return ok, h2, (why and f'fwd:{fwd}:{why}')

    if len(sys.argv) > 5:
        # check mode: bind the given extra images (e.g. a Win7 DLL to be shipped side by side) against the staged set
        for path in sys.argv[5:]:
            bad = [(k, d, sym, *bind(d, sym, 0, os.path.basename(path))) for k, d, sym in PE(path).imports()]
            bad = [b for b in bad if not b[3]]
            print(f'{path}: {len(bad)} unresolved')
            for k, d, sym, _, host, why in bad:
                print(f'   {k:6} {d} -> {host} {sym[1] if sym[0] == "n" else "#%d" % sym[1]} [{why}]')
        return

    mods, unres, bound = [], [], []
    origin_of = {}
    for low in sorted(files):
        if not low.endswith(EXTS):
            continue
        sp = os.path.join(staged, files[low])
        if not os.path.isfile(sp):
            continue
        try:
            pe = PE(sp)
        except Exception:
            continue
        if pe.machine != 0x8664:
            continue
        p10, p7 = os.path.join(w10, files[low]), os.path.join(w7, files[low])
        origin = '10' if same(sp, p10) else '7' if same(sp, p7) else 'compat'
        try:
            imps = pe.imports()
        except Exception:
            imps = []
        if any(d.lower() in KMODE or d.lower().endswith('.sys') for _, d, _ in imps):
            continue  # kernel-mode image (display/printer driver dll etc.)
        ns = nd = us = ud = 0
        miss = set()
        for kind, dll, sym in imps:
            if kind == 'static':
                ns += 1
            else:
                nd += 1
            ok, host, why = bind(dll, sym, 0, files[low])
            if ok:
                fh, fs = final['v']
                bound.append((files[low], origin, kind, dll, fh, fs[1] if fs[0] == 'n' else f'#{fs[1]}'))
            if not ok:
                if kind == 'static':
                    us += 1
                else:
                    ud += 1
                if why == 'no-dll':
                    miss.add(host)
                unres.append((files[low], origin, kind, dll, host, sym[1] if sym[0] == 'n' else f'#{sym[1]}', why))
        mods.append((files[low], origin, ns, nd, us, ud, ','.join(sorted(miss))))
        origin_of[low] = origin

    with open(os.path.join(out, 'modules.tsv'), 'w', encoding='utf-8') as f:
        f.write('module\torigin\tstatic\tdelay\tunres_static\tunres_delay\tmissing_dlls\n')
        for m in mods:
            f.write('\t'.join(map(str, m)) + '\n')
    with open(os.path.join(out, 'bound.tsv'), 'w', encoding='utf-8') as f:   # N16x: input of sigdiff.py
        f.write('module\torigin\tkind\timport_dll\tfinal_host\thost_origin\tfinal_symbol\n')
        for m, o, kind, dll, fh, fs in bound:
            f.write(f'{m}\t{o}\t{kind}\t{dll}\t{fh}\t{origin_of.get(fh.lower(), "?")}\t{fs}\n')
    with open(os.path.join(out, 'unresolved.tsv'), 'w', encoding='utf-8') as f:
        f.write('module\torigin\tkind\timport_dll\thost\tsymbol\treason\n')
        for u in unres:
            f.write('\t'.join(u) + '\n')
    work = defaultdict(lambda: [set(), set(), set()])  # (host, sym) -> static importers, delay importers, reasons
    for m, o, kind, dll, host, sym, why in unres:
        w = work[(host, sym)]
        w[0 if kind == 'static' else 1].add(f'{m}({o})')
        w[2].add(why.split(':')[0] if not why.startswith('fwd') else why)
    ranked = sorted(work.items(), key=lambda kv: (-len(kv[1][0]), -len(kv[1][1]), kv[0]))
    with open(os.path.join(out, 'worklist.tsv'), 'w', encoding='utf-8') as f:
        f.write('host\tsymbol\tn_static\tn_delay\treason\tstatic_importers\tdelay_importers\n')
        for (h, s), (st, de, why) in ranked:
            f.write(f'{h}\t{s}\t{len(st)}\t{len(de)}\t{";".join(sorted(why))}\t{",".join(sorted(st))}\t{",".join(sorted(de))}\n')

    # export loss between the Win7 and Win10 builds of the same file
    imp_index = defaultdict(set)  # (host, name) -> modules (all imports, bound or not)
    for m, *_ in mods:
        try:
            for kind, dll, sym in PE(os.path.join(staged, m)).imports():
                if sym[0] == 'n':
                    imp_index[(resolve(dll)[0], sym[1])].add(m)
        except Exception:
            pass
    n_loss = 0
    with open(os.path.join(out, 'export_loss.tsv'), 'w', encoding='utf-8') as f:
        f.write('file\tdirection\tsymbol\tstaged_importers\n')
        for low in sorted(files):
            if not low.endswith('.dll'):
                continue
            a, b = os.path.join(w7, files[low]), os.path.join(w10, files[low])
            if not (os.path.isfile(a) and os.path.isfile(b)):
                continue
            try:
                e7, e10 = set(PE(a).exports()[0]), set(PE(b).exports()[0])
            except Exception:
                continue
            for d, syms in (('only7', e7 - e10), ('only10', e10 - e7)):
                for s in sorted(syms):
                    n_loss += 1
                    f.write(f'{files[low]}\t{d}\t{s}\t{",".join(sorted(imp_index.get((low, s), ())))}\n')

    org = defaultdict(int)
    for m in mods:
        org[m[1]] += 1
    bad_static = [m for m in mods if m[4]]
    with open(os.path.join(out, 'summary.md'), 'w', encoding='utf-8') as f:
        f.write(f'# sysmap: {staged}\n\n')
        f.write(f'- x64 modules: {len(mods)} (origin: ' + ', '.join(f'{k}={v}' for k, v in sorted(org.items())) + ')\n')
        f.write(f'- unresolved imports: {len(unres)} (static {sum(m[4] for m in mods)}, delay {sum(m[5] for m in mods)})\n')
        f.write(f'- modules that cannot load (unresolved static import): {len(bad_static)}\n')
        f.write(f'- distinct missing (host, symbol): {len(work)}\n- Win7/Win10 export differences: {n_loss}\n\n')
        f.write('## Top of the worklist (static importers first)\n\n| host | symbol | static | delay | reason |\n|---|---|---|---|---|\n')
        for (h, s), (st, de, why) in ranked[:60]:
            f.write(f'| {h} | {s} | {len(st)} | {len(de)} | {";".join(sorted(why))} |\n')
    print(open(os.path.join(out, 'summary.md'), encoding='utf-8').read())


if __name__ == '__main__':
    main()
