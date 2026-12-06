"""N16x: same-name, different-signature finder (Win7 importer -> 19041 host). Claude, 2026-11-30.

Input : reports/sysmap/bound.tsv (tools/sysmap.py), staged System32 (19041 hosts as they run), Win7 System32.
Method: for every (Win7 importer, import dll, function) that binds to an origin-10 host, locate the implementation in
        the 19041 host and in the Win7 build (export forwarders + `jmp [IAT]` thunks followed), disassemble both with
        cdb `uf`, and estimate the arity: x64 arg registers rcx/rdx/r8/r9 (or xmm0-3) read before written, plus reads
        of caller stack slots (arg 5+ at entry rsp+28h+8k, through rsp or an rbp frame).
Output: reports/sysmap/sigdiff.tsv  - every pair with both estimates
        reports/sysmap/sigdiff_flag.tsv - 19041 reads more args than Win7 provides (strong / weak), by importer count
usage : python -I tools/sigdiff.py <staged S32> <Win7 S32> [out_dir] [-j N]
Heuristic: linear walk over uf blocks (address order); a call ends register tracking. 'strong' = Win7 provably does
        not use the extra argument (written first, or leaf function never touching it); 'weak' = Win7 may pass it through.
"""
import os, re, sys, struct, shutil, subprocess, tempfile, collections
from concurrent.futures import ThreadPoolExecutor
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sysmap import PE

APISET_HOSTS = ['kernelbase.dll', 'kernel32.dll', 'ntdll.dll', 'advapi32.dll', 'sechost.dll', 'user32.dll', 'gdi32.dll',
                'combase.dll', 'rpcrt4.dll', 'ucrtbase.dll', 'msvcrt.dll', 'shlwapi.dll', 'shcore.dll', 'ole32.dll',
                'oleaut32.dll', 'gdi32full.dll', 'win32u.dll', 'cfgmgr32.dll', 'bcrypt.dll', 'crypt32.dll', 'ws2_32.dll']


class Img(PE):
    def __init__(self, path):
        super().__init__(path)
        self._ex = None
        self._iat = None

    def export_rvas(self):
        """{name: (rva, fwd_or_None)}"""
        if self._ex is not None:
            return self._ex
        self._ex = {}
        rva, size = self.dir(0)
        o = self.off(rva) if rva else None
        if o is None:
            return self._ex
        base, nf, nn, af, an, ao = struct.unpack_from('<IIIIII', self.d, o + 16)
        fo, no, oo = self.off(af), self.off(an), self.off(ao)
        if None in (fo, no, oo):
            return self._ex
        for i in range(nn):
            n = self.cstr(struct.unpack_from('<I', self.d, no + 4 * i)[0])
            idx = struct.unpack_from('<H', self.d, oo + 2 * i)[0]
            if idx >= nf:
                continue
            r = struct.unpack_from('<I', self.d, fo + 4 * idx)[0]
            self._ex[n] = (r, self.cstr(r) if rva <= r < rva + size else None)
        return self._ex

    def iat(self):
        """{iat slot rva: (dll, name)} for static imports"""
        if self._iat is not None:
            return self._iat
        self._iat = {}
        rva, _ = self.dir(1)
        o = self.off(rva) if rva else None
        while o is not None and o + 20 <= len(self.d):
            oft, _, _, name, ft = struct.unpack_from('<IIIII', self.d, o)
            if not (oft or name or ft):
                break
            dll = self.cstr(name).lower()
            src = self.off(oft or ft)
            k = 0
            while src is not None:
                v = struct.unpack_from('<Q', self.d, src + 8 * k)[0]
                if not v:
                    break
                if not v >> 63:
                    self._iat[ft + 8 * k] = (dll, self.cstr((v & 0x7fffffff) + 2))
                k += 1
            o += 20
        return self._iat

    def is_code(self, rva):
        e = struct.unpack_from('<I', self.d, 0x3C)[0]
        nsec = struct.unpack_from('<H', self.d, e + 6)[0]
        so = e + 24 + struct.unpack_from('<H', self.d, e + 20)[0]
        for i in range(nsec):
            vs, va = struct.unpack_from('<II', self.d, so + 40 * i + 8)
            ch = struct.unpack_from('<I', self.d, so + 40 * i + 36)[0]
            if va <= rva < va + max(vs, 1):
                return bool(ch & 0x20000000)
        return False

    def thunk_target(self, rva):
        """jmp qword ptr [rip+d] (FF 25 / 48 FF 25) at rva, through short/near jumps -> (dll, name) or None"""
        for _ in range(4):                                      # Win7 SleepStub: jmp short Sleep; Sleep: jmp [IAT]
            o = self.off(rva)
            if o is None:
                return None
            b = self.d[o:o + 7]
            if b[:1] == b'\xeb':
                rva += 2 + struct.unpack_from('<b', b, 1)[0]
            elif b[:1] == b'\xe9':
                rva += 5 + struct.unpack_from('<i', b, 1)[0]
            else:
                break
        if b[:2] == b'\xff\x25':
            slot = rva + 6 + struct.unpack_from('<i', b, 2)[0]
        elif b[:3] == b'\x48\xff\x25':
            slot = rva + 7 + struct.unpack_from('<i', b, 3)[0]
        else:
            return None
        return self.iat().get(slot)


class Tree:
    def __init__(self, root):
        self.root, self.cache = root, {}

    def img(self, dll):
        dll = dll.lower()
        if dll not in self.cache:
            p = os.path.join(self.root, dll)
            try:
                self.cache[dll] = Img(p) if os.path.isfile(p) else None
            except (OSError, ValueError, struct.error):
                self.cache[dll] = None
        return self.cache[dll]

    def locate(self, dll, name, depth=0):
        """-> (dll, rva) of the implementation, or None"""
        if depth > 6:
            return None
        dll = dll.lower()
        if not dll.endswith('.dll') and '.' not in dll:
            dll += '.dll'
        cands = [dll]
        if dll.startswith(('api-ms-win-', 'ext-ms-win-')):
            cands = APISET_HOSTS
        for c in cands:
            im = self.img(c)
            if im is None:
                continue
            e = im.export_rvas().get(name)
            if e is None:
                continue
            rva, fwd = e
            if fwd:
                d2, _, n2 = fwd.partition('.')
                if n2.startswith('#'):
                    return None
                return self.locate(d2, n2, depth + 1)
            if not im.is_code(rva):
                return None                                     # data export
            t = im.thunk_target(rva)
            if t:
                return self.locate(t[0], t[1], depth + 1)
            return (c, rva)
        return None


# ---------------------------------------------------------------- arity estimation over cdb uf text
REGS = {}
for i, fam in enumerate([('rcx', 'ecx', 'cx', 'cl', 'ch'), ('rdx', 'edx', 'dx', 'dl', 'dh'),
                         ('r8', 'r8d', 'r8w', 'r8b'), ('r9', 'r9d', 'r9w', 'r9b')]):
    for r in fam:
        REGS[r] = i
for i in range(4):
    REGS[f'xmm{i}'] = i
REG_RE = re.compile(r'\b(' + '|'.join(sorted(REGS, key=len, reverse=True)) + r')\b')
MEM_RE = re.compile(r'\[([^\]]*)\]')
WRITE_ONLY = {'mov', 'movzx', 'movsx', 'movsxd', 'lea', 'movss', 'movsd', 'movaps', 'movups', 'movapd', 'movupd',
              'movdqa', 'movdqu', 'movq', 'movd', 'pop', 'cvtsi2sd', 'cvtsi2ss', 'cvttsd2si', 'cvtss2sd', 'cvtsd2ss',
              'bsf', 'bsr', 'tzcnt', 'lzcnt', 'popcnt', 'shlx', 'shrx', 'sarx', 'andn', 'pdep', 'pext', 'bzhi', 'rorx',
              'cvttss2si', 'cvtsd2si', 'cvtss2si', 'sqrtsd', 'sqrtss', 'rdtscp', 'rdpid', 'blsr', 'blsi', 'blsmsk'}
READ_ONLY = {'cmp', 'test', 'bt', 'push', 'comiss', 'comisd', 'ucomiss', 'ucomisd', 'ptest'}
ZERO_IDIOM = {'xor', 'sub', 'sbb', 'pxor', 'xorps', 'xorpd'}
LINE_RE = re.compile(r'^[0-9a-f]{8}`[0-9a-f]{8}\s+[0-9a-f]+\s+(\S+)\s*(.*)$')
PREFIX = {'lock', 'rep', 'repe', 'repne', 'repz', 'repnz'}


def hexnum(s):
    s = s.strip()
    neg = s.startswith('-')
    s = s.lstrip('+-')
    try:
        v = int(s[:-1], 16) if s.endswith('h') else int(s, 16)
    except ValueError:
        return None
    return -v if neg else v


def mem_disp(expr, base):
    """'rsp+90h' -> 0x90 when the address is base+const"""
    m = re.fullmatch(base + r'(?:([+-])([0-9a-fA-F]+h?))?', expr.replace(' ', ''))
    if not m:
        return None
    if not m.group(1):
        return 0
    v = hexnum(m.group(2))
    return None if v is None else (v if m.group(1) == '+' else -v)


def entry_first(lines, rva):
    """uf lists blocks by address; PGO-split functions have cold chunks below the entry -> put the entry block first"""
    blocks, cur = [], []
    for ln in lines:
        if ln.endswith(':') and cur:
            blocks.append(cur); cur = []
        cur.append(ln)
    if cur:
        blocks.append(cur)
    def first_addr(b):
        for ln in b:
            if LINE_RE.match(ln):
                return int(ln.split()[0].replace('`', ''), 16)
        return None
    addrs = [first_addr(b) for b in blocks]
    entry = None
    for a in addrs:
        if a is not None and (a - rva) & 0xffff == 0:
            entry = a
            break
    if entry is None:
        return lines
    hi = [b for b, a in zip(blocks, addrs) if a is not None and a >= entry]
    lo = [b for b, a in zip(blocks, addrs) if a is None or a < entry]
    return [ln for b in hi + lo for ln in b]


def arity(lines, rva=None):
    if rva is not None:
        lines = entry_first(lines, rva)
    ins = [LINE_RE.match(l) for l in lines]
    ins = [(m.group(1), m.group(2)) for m in ins if m]
    if ins and ins[0] == ('mov', 'r10,rcx') and any(i[0] == 'syscall' for i in ins[:6]):
        return 0, 'UUUU', 0, True, len(ins), 0                   # Nt* syscall stub: arity lives in the kernel
    ist = [None] * 4          # integer arg regs: None unseen, 'R' read first, 'W' written first, 'U' unseen at 1st call
    fst = [None] * 4          # xmm0-3
    called = False
    D, Dbody = 0, None        # bytes below entry rsp; Dbody = frame size of the function body
    after_exit = False
    rbp_k = None              # entry offset of rbp
    stack_max = 0
    n = 0
    addrs = {ln.split()[0] for ln in lines if LINE_RE.match(ln)}
    for ln in lines:
        if ln.endswith(':') and after_exit and Dbody is not None:
            D, after_exit = Dbody, False                        # next block: back to the body frame
        m = LINE_RE.match(ln)
        if not m:
            continue
        n += 1
        mn, ops = m.group(1), m.group(2)
        if mn in PREFIX:
            parts = ops.split(None, 1)
            mn, ops = (parts[0], parts[1] if len(parts) > 1 else '') if parts else (mn, '')
        tg = re.search(r'\(([0-9a-f]{8}`[0-9a-f]{8})\)', ops)
        external = bool(tg) and mn.startswith('j') and tg.group(1) not in addrs    # tail jump out of the function
        ops = re.sub(r'\s*\(([0-9a-f`]+)\)\s*', '', ops)
        ops = re.sub(r'(qword|dword|word|byte|xmmword|tbyte|ymmword|oword|fword) ptr ', '', ops)
        opl = [o.strip() for o in ops.split(',')] if ops else []
        # --- frame bookkeeping (rsp-relative)
        if mn == 'push':
            D += 8
        elif mn == 'pop':
            D -= 8
        elif mn in ('sub', 'add') and len(opl) == 2 and opl[0] == 'rsp':
            v = hexnum(opl[1])
            if v is not None:
                D += v if mn == 'sub' else -v
        if mn == 'lea' and len(opl) == 2 and opl[0] == 'rbp':
            mm = MEM_RE.fullmatch(opl[1])
            k = mem_disp(mm.group(1), 'rsp') if mm else None
            if k is not None:
                rbp_k = k - D
        elif mn == 'mov' and opl == ['rbp', 'rsp']:
            rbp_k = -D
        if Dbody is None and (mn == 'call' or (mn.startswith('j') and mn != 'jmp')):
            Dbody = D
        if mn in ('ret', 'jmp') or mn.startswith('int'):
            after_exit = True
        # --- stack argument reads (source memory operands)
        srcs = [] if mn == 'lea' else (opl[1:] if mn in WRITE_ONLY else opl)
        for o in srcs:
            mm = MEM_RE.fullmatch(o)
            if not mm:
                continue
            e = None
            x = mem_disp(mm.group(1), 'rsp')
            if x is not None:
                e = x - D
            else:
                y = mem_disp(mm.group(1), 'rbp')
                if y is not None and rbp_k is not None:
                    e = y + rbp_k
            if e is not None and 0x28 <= e < 0x28 + 8 * 24 and (e - 0x28) % 8 == 0:
                stack_max = max(stack_max, 5 + (e - 0x28) // 8)
        # --- register tracking until the first call / indirect tail jump
        if called:
            continue
        if mn in ('call', 'syscall') or external or (mn == 'jmp' and opl and ('[' in opl[0] or opl[0] in REGS or opl[0] in ('rax', 'r10', 'r11'))):
            for o in opl:
                for r in REG_RE.findall(o):
                    (fst if r.startswith('xmm') else ist)[REGS[r]] = (fst if r.startswith('xmm') else ist)[REGS[r]] or 'R'
            ist = [s or 'U' for s in ist]
            fst = [s or 'U' for s in fst]
            called = True
            continue
        reads, writes = set(), set()                            # ('i'|'f', idx)
        key = lambda r: ('f' if r.startswith('xmm') else 'i', REGS[r])
        for o in opl:
            for mm in MEM_RE.finditer(o):
                reads.update(key(r) for r in REG_RE.findall(mm.group(1)))
        regops = [(key(o) if o in REGS else None) for o in opl]
        if mn == 'mov' and len(opl) == 2 and regops[1] is not None and regops[1][0] == 'i':
            mm = MEM_RE.fullmatch(opl[0])
            x = mem_disp(mm.group(1), 'rsp') if mm else None
            if x is not None and x - D == 8 * (regops[1][1] + 1):
                continue                                        # home-space spill of its own arg reg: neutral
        if len(opl) >= 2 and regops[0] is not None and opl[0] == opl[1] and mn in ZERO_IDIOM:
            writes.add(regops[0])
        elif opl:
            if regops[0] is not None:
                if mn in READ_ONLY:
                    reads.add(regops[0])
                elif mn in WRITE_ONLY or mn.startswith('set'):
                    writes.add(regops[0])
                else:
                    reads.add(regops[0]); writes.add(regops[0])
            for r in regops[1:]:
                if r is not None:
                    reads.add(r)
            if mn in ('xchg', 'xadd', 'cmpxchg') and len(regops) > 1 and regops[1] is not None:
                writes.add(regops[1])
            if mn in ('shl', 'shr', 'sar', 'rol', 'ror', 'shld', 'shrd') and 'cl' in opl[1:]:
                reads.add(('i', 0))
            if mn in ('mul', 'div', 'idiv') or (mn == 'imul' and len(opl) == 1):
                writes.add(('i', 1))                            # rdx:rax (cdb also prints 'mul rax,rcx')
            if mn == 'imul' and len(opl) == 3 and regops[0] is not None:
                reads.discard(regops[0])
            if mn in ('cdq', 'cqo', 'cwd'):
                writes.add(('i', 1))
        if mn in ('cdq', 'cqo', 'cwd'):
            writes.add(('i', 1))
        if mn.startswith(('movs', 'stos', 'scas', 'cmps', 'lods')) and not opl:
            reads.add(('i', 0))
        for t, r in reads:
            a = fst if t == 'f' else ist
            a[r] = a[r] or 'R'
        for t, r in writes:
            a = fst if t == 'f' else ist
            a[r] = a[r] or 'W'
    if not called:
        ist = [s or 'W' for s in ist]
        fst = [s or 'W' for s in fst]
    st = []
    for i in range(4):
        if 'R' in (ist[i], fst[i]):
            st.append('R')
        elif 'U' in (ist[i], fst[i]):
            st.append('U')
        else:
            st.append('W')
    reg_n = max([i + 1 for i, s in enumerate(st) if s == 'R'], default=0)
    lo = max(reg_n, stack_max)
    return lo, ''.join(st), stack_max, called, n, reg_n


def run_cdb(cdb, dll_path, rvas, work):
    """-> {rva: [lines]}"""
    d = tempfile.mkdtemp(dir=work)
    shutil.copyfile(dll_path, os.path.join(d, 'm.dll'))
    scr = os.path.join(d, 's.txt')
    with open(scr, 'w') as f:
        f.write('.symopt+ 0x100\n')
        for r in rvas:
            f.write(f'.echo @@F {r:x}\nuf m+0x{r:x}\n')
        f.write('.echo @@END\nq\n')
    try:
        p = subprocess.run([cdb, '-z', os.path.join(d, 'm.dll'), '-y', '', '-cf', scr], capture_output=True,
                           text=True, errors='replace', timeout=900)
        out = p.stdout
    except subprocess.TimeoutExpired as e:
        out = (e.stdout or b'').decode('latin-1') if isinstance(e.stdout, bytes) else (e.stdout or '')
    res, cur = {}, None
    for ln in out.splitlines():
        if ln.startswith('@@F '):
            cur = int(ln[4:], 16)
            res[cur] = []
        elif ln.startswith('@@END'):
            cur = None
        elif cur is not None:
            res[cur].append(ln)
    shutil.rmtree(d, ignore_errors=True)
    return res


def main():
    args = [a for a in sys.argv[1:]]
    jobs = 4
    if '-j' in args:
        i = args.index('-j'); jobs = int(args[i + 1]); del args[i:i + 2]
    s32, w7, out = args[0], args[1], (args[2] if len(args) > 2 else 'reports/sysmap')
    cdb = os.environ.get('CDB')
    if not cdb:
        wa = r'C:\Program Files\WindowsApps'
        cdb = os.path.join(wa, sorted(x for x in os.listdir(wa) if x.startswith('Microsoft.WinDbg_'))[-1], 'amd64', 'cdb.exe')
    t10, t7 = Tree(s32), Tree(w7)
    pairs = collections.defaultdict(set)      # (import_dll, host10, sym) -> importers
    with open(os.path.join(out, 'bound.tsv'), encoding='utf-8') as f:
        next(f)
        for ln in f:
            m, o, kind, dll, fh, ho, fs = ln.rstrip('\n').split('\t')
            if o != '7' or ho != '10' or fs.startswith('#') or fh.startswith('sxs:'):
                continue
            pairs[(dll.lower(), fh.lower(), fs)].add(m)
    print(f'{len(pairs)} (import dll, host, function) triples', flush=True)
    want = {'10': collections.defaultdict(set), '7': collections.defaultdict(set)}
    loc = {}
    for (dll, fh, fs) in pairs:
        a = t10.locate(fh, fs)
        b = t7.locate(dll, fs)
        loc[(dll, fh, fs)] = (a, b)
        if a and b:
            want['10'][a[0]].add(a[1]); want['7'][b[0]].add(b[1])
    work = tempfile.mkdtemp(prefix='sigdiff_')
    est = {}
    tasks = [(v, dl, sorted(r)) for v in want for dl, r in want[v].items()]
    tasks.sort(key=lambda t: -len(t[2]))

    def job(t):
        v, dl, rv = t
        root = s32 if v == '10' else w7
        res = run_cdb(cdb, os.path.join(root, dl), rv, work)
        return v, dl, {r: arity(res.get(r, []), r) for r in rv}

    done = 0
    with ThreadPoolExecutor(jobs) as ex:
        for v, dl, r in ex.map(job, tasks):
            for rva, a in r.items():
                est[(v, dl, rva)] = a
            done += 1
            print(f'[{done}/{len(tasks)}] {v} {dl} {len(r)}', flush=True)
    shutil.rmtree(work, ignore_errors=True)
    rows = []
    for key, (a, b) in loc.items():
        dll, fh, fs = key
        imps = sorted(pairs[key])
        if not (a and b):
            rows.append((dll, fh, fs, len(imps), '', '', '', '', 'unlocated10' if not a else 'unlocated7', ','.join(imps[:8])))
            continue
        e10, e7 = est.get(('10',) + a), est.get(('7',) + b)
        if not e10 or not e7 or not e10[4] or not e7[4]:
            rows.append((dll, fh, fs, len(imps), f'{a[0]}+{a[1]:x}', f'{b[0]}+{b[1]:x}', '', '', 'nodisasm', ','.join(imps[:8])))
            continue
        lo10, st10, sk10, c10, _, rn10 = e10
        lo7, st7, sk7, c7, _, rn7 = e7
        verdict = ''
        if rn10 > rn7 and sk7 == 0:                             # register args (stack args of Win7 make regs moot)
            extra = range(rn7, rn10)
            if all(st7[i] == 'W' for i in extra):
                verdict = 'strong'                              # Win7 provably does not take the extra argument
            elif all(st7[i] in 'WU' for i in extra) and (rn7 or 'W' in st7):
                verdict = 'weak'                                # Win7 may pass it through untouched
            else:
                verdict = 'opaque7'
        elif sk10 > max(sk7, 4) and sk10 <= 12 and not (c10 and sk10 > lo7 + 4):
            verdict = 'stack?'                                  # more stack args (low confidence)
        rows.append((dll, fh, fs, len(imps), f'{a[0]}+{a[1]:x}', f'{b[0]}+{b[1]:x}',
                     f'{lo10}:{st10}:{sk10}{"c" if c10 else ""}', f'{lo7}:{st7}:{sk7}{"c" if c7 else ""}', verdict,
                     ','.join(imps[:8])))
    hdr = 'import_dll\thost10\tfunction\tn_importers\timpl10\timpl7\tarity10\tarity7\tverdict\timporters\n'
    with open(os.path.join(out, 'sigdiff.tsv'), 'w', encoding='utf-8') as f:
        f.write(hdr)
        for r in sorted(rows, key=lambda r: (r[1], r[2])):
            f.write('\t'.join(map(str, r)) + '\n')
    fl = [r for r in rows if r[8] in ('strong', 'weak', 'stack?')]
    fl.sort(key=lambda r: (['strong', 'weak', 'stack?'].index(r[8]), -r[3]))
    with open(os.path.join(out, 'sigdiff_flag.tsv'), 'w', encoding='utf-8') as f:
        f.write(hdr)
        for r in fl:
            f.write('\t'.join(map(str, r)) + '\n')
    c = collections.Counter(r[8] or 'same/less' for r in rows)
    print(dict(c))


if __name__ == '__main__':
    main()
