"""N17c: trace user-mode API entry -> return in one guest process on a non-debug boot (QEMU gdbstub, TCG).
User-mode sibling of gdbret.py. Waits for <anchor> process (e.g. winlogon.exe), reads its PEB module list for the
shared system DLL bases, then breaks on <dll>!<rva> and reports calls made while <proc> is current:
  label(rcx rdx r8 r9) [arg decode] -> rax
Arg decoders: clsid:<argN>  (16-byte GUID at argN), hstr:<argN> (HSTRING), wstr:<argN> (PCWSTR).
usage: python -I tools/gdbuser.py <inst> <seconds> <anchor.exe> <proc.exe> <dll>!<rva>=<label>[@dec] [...]
Claude, 2026-11-30.
"""
import re, struct, sys, time, uuid
sys.stdout.reconfigure(encoding='utf-8', errors='backslashreplace')
sys.path.insert(0, __file__.rsplit('\\', 1)[0])
import qmp_threads as q
from qmp_ustack import Phys, VM, KP_DTB, EP_PEB, PEB_LDR, LDR_LOAD
from gdbwl import Rsp

inst, secs, anchor, proc = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3].lower(), sys.argv[4].lower().encode()
specs = []
for a in sys.argv[5:]:
    lhs, lab = a.split('=', 1)
    dll, rva = lhs.split('!')
    lab, dec = (lab.split('@', 1) + [''])[:2]
    specs.append((dll.lower(), int(rva, 16), lab, dec))
EARLY = {'ntdll.dll', 'kernelbase.dll', 'kernel32.dll', 'combase.dll', 'rpcrt4.dll', 'user32.dll', 'advapi32.dll', 'sechost.dll', 'sspicli.dll'}
# any other <dll> is 'late': its breakpoints are planted when a traced LoadLibraryExW (wstr:0) returns its base
t0 = time.time()
m = q.Qmp(4444 + inst); ph = Phys(m)


def kbase():
    mm = re.search(r'IDT=\s*([0-9a-f]+)', m.hmp('info registers'))
    if not mm or not int(mm.group(1), 16) >> 47:
        return None
    e0 = m.read(int(mm.group(1), 16) + 0x0e * 16, 16)
    kpf = struct.unpack_from('<H', e0, 0)[0] | (struct.unpack_from('<H', e0, 6)[0] << 16) | (struct.unpack_from('<I', e0, 8)[0] << 32)
    return kpf - 0x405000 if m.read(kpf - 0x405000, 2) == b'MZ' else None


def find_mods(kb):
    head = kb + q.PS_ACTIVE; e = m.q(head)
    while e and e != head:
        ep = e - q.EP_LINKS
        if m.read(ep + q.EP_NAME, 15).split(b'\0')[0].decode('ascii', 'replace').lower() == anchor:
            vm = VM(ph, m.q(ep + KP_DTB)); peb = m.q(ep + EP_PEB)
            ldr = vm.q(peb + PEB_LDR); lh = ldr + LDR_LOAD; le = vm.q(lh); out = {}
            while le and le != lh and len(out) < 300:
                out[vm.ustr(le + 0x58).lower()] = vm.q(le + 0x30); le = vm.q(le)
            return out
        e = m.q(e)


mods = None
while time.time() - t0 < secs and not mods:
    time.sleep(1)
    kb = kbase()
    if kb:
        md = find_mods(kb)
        if md and all(s[0] in md for s in specs if s[0] in EARLY):
            mods = md
if not mods:
    sys.exit('anchor/modules not found')
EARLY = EARLY | set(mods)   # N17i: any DLL already loaded in the anchor (e.g. explorer's uxtheme/dwmapi) is planted now
print('epoch %.2f' % t0)   # N17i: align with qmp_burst.py's epoch
print('%5.1fs %s' % (time.time() - t0, ' '.join('%s=%x' % (d, mods[d]) for d in sorted({s[0] for s in specs if s[0] in EARLY}))), flush=True)
g = Rsp(1234 + inst)
g.cmd('?')
entry = {mods[d] + r: (lab, dec) for d, r, lab, dec in specs if d in EARLY}
late = {}
for d, r, lab, dec in specs:
    if d not in EARLY:
        late.setdefault(d, []).append((r, lab, dec))
for a in entry:
    g.cmd('Z0,%x,1' % a)


cr3map = {}
KB = kbase()


def curproc():   # by CR3 (this QEMU's 'info registers' has no KernelGSbase): KPROCESS DirectoryTableBase/UserDTB
    cr3 = int(re.search(r'CR3=([0-9a-f]+)', m.hmp('info registers')).group(1), 16) & 0xffffffffff000
    if cr3 not in cr3map:
        head = KB + q.PS_ACTIVE; e = m.q(head)
        while e and e != head:
            ep = e - q.EP_LINKS
            nm = m.read(ep + q.EP_NAME, 15).split(b'\0')[0].lower()
            for off in (KP_DTB, 0x388):
                cr3map[m.q(ep + off) & 0xffffffffff000] = nm
            e = m.q(e)
        cr3map.setdefault(cr3, b'?')
    return cr3map[cr3]


def decode(dec, r):
    out = []
    for d in filter(None, dec.split(',')):
        kind, n = d.split(':'); n = int(n)
        v = r[('rcx', 'rdx', 'r8', 'r9')[n]] if n < 4 else struct.unpack('<Q', g.mem(r['rsp'] + 8 * (n + 1), 8))[0]
        try:
            if kind == 'psattr':   # PS_ATTRIBUTE_LIST (NtCreateUserProcess arg 10): attr/size/value [+8 value bytes]
                tl = struct.unpack('<Q', g.mem(v, 8))[0]; ents = []
                for i in range(min((tl - 8) // 32, 16)):
                    a, sz, val, _ = struct.unpack('<4Q', g.mem(v + 8 + 32 * i, 32))
                    extra = g.mem(val, min(sz, 16)).hex() if sz and sz <= 64 and val > 0x10000 else ''
                    ents.append('%x/%x=%x%s' % (a, sz, val, (':' + extra) if extra else ''))
                out.append(' '.join(ents))
            elif kind == 'ra':     # N17i: caller = return address as module+rva (anchor's module list)
                ra = struct.unpack('<Q', g.mem(r['rsp'], 8))[0]
                b = max((x for x in mods.items() if x[1] <= ra), key=lambda x: x[1], default=None)
                out.append('<%s+%x>' % (b[0], ra - b[1]) if b else '<%x>' % ra)
            elif kind == 'wca':    # N17i: WINDOWCOMPOSITIONATTRIBDATA {DWORD Attrib; PVOID pvData; SIZE_T cbData}
                at, pv, cb = struct.unpack('<I4xQQ', g.mem(v, 24))
                out.append('attr=%d cb=%d data=%s' % (at, cb, g.mem(pv, min(cb, 24)).hex() if pv and cb else '-'))
            elif kind == 'mem':    # first 0x58 bytes at argN (e.g. PS_CREATE_INFO = NtCreateUserProcess arg 9)
                out.append(g.mem(v, 0x58).hex())
            elif kind == 'hex':
                out.append('%x' % v)
            elif kind == 'clsid':
                out.append(str(uuid.UUID(bytes_le=g.mem(v, 16))))
            elif kind == 'wstr':
                out.append(g.mem(v, 160).decode('utf-16-le', 'replace').split('\0')[0])
            elif kind == 'hstr':   # HSTRING_HEADER: flags(4) len(4) pad(8) buffer ptr(8) at +0x10
                ln = struct.unpack('<I', g.mem(v + 4, 4))[0]; buf = struct.unpack('<Q', g.mem(v + 0x10, 8))[0]
                out.append(g.mem(buf, min(ln, 120) * 2).decode('utf-16-le', 'replace'))
        except Exception as ex:
            out.append('?%s' % ex)
    return ' '.join(out)


rets = {}
n = 0
while time.time() - t0 < secs and n < 400:
    g._pkt('c')
    try:
        g._read(timeout=max(1, secs - (time.time() - t0)))
    except OSError:
        break
    r = g.regs(); rip = r['rip']
    key = (rip, r['rsp'])
    if key in rets:
        lab, info = rets.pop(key)
        if not any(k[0] == rip for k in rets):
            g.cmd('z0,%x,1' % rip)
        print('%6.1fs %-22s -> %08x  %s' % (time.time() - t0, lab, r['rax'] & 0xffffffff, info), flush=True)
        if lab == 'LoadLibraryExW' and r['rax']:
            bn = info.replace('/', '\\').rsplit('\\', 1)[-1].lower()
            for rv, l2, d2 in late.pop(bn, []):
                entry[r['rax'] + rv] = (l2, d2); g.cmd('Z0,%x,1' % (r['rax'] + rv))
                print('        planted %s at %x' % (l2, r['rax'] + rv), flush=True)
        n += 1
        continue
    if rip in entry:
        if curproc() == proc:
            lab, dec = entry[rip]
            if lab.startswith('!'):   # N17i probe: mid-function address, print regs/args now, no return tracking
                print('%6.1fs %-22s rax=%x rbx=%x rsi=%x  %s' % (time.time() - t0, lab, r['rax'], r['rbx'], r['rsi'], decode(dec, r)), flush=True)
                n += 1
                g.cmd('z0,%x,1' % rip); g.cmd('s'); g.cmd('Z0,%x,1' % rip)
                continue
            ra = struct.unpack('<Q', g.mem(r['rsp'], 8))[0]
            rets[(ra, r['rsp'] + 8)] = (lab, decode(dec, r))
            g.cmd('Z0,%x,1' % ra)
    g.cmd('z0,%x,1' % rip); g.cmd('s'); g.cmd('Z0,%x,1' % rip) if rip in entry or any(k[0] == rip for k in rets) else None
print('done', n)
