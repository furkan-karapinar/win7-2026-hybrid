"""N16y: trace entry -> return value of kernel-module functions on a non-debug boot (QEMU gdbstub, TCG). Claude, 2026-11-30.
Like gdbci.py, but every <rva>=<label> breakpoint also plants a one-shot breakpoint on its return address, so each
call prints 'label(rcx,rdx,r8,r9) -> rax'. Only calls made while one of <proc,proc..> is current are reported.
usage: python -I tools/gdbret.py <inst> <seconds> <module.dll> <process> <rva>=<label> [...]
"""
import re, struct, sys, time
sys.stdout.reconfigure(encoding='utf-8', errors='backslashreplace')
sys.path.insert(0, __file__.rsplit('\\', 1)[0])
from qmp_threads import Qmp, ustr, PS_MODULES, LDR_BASE, LDR_SIZE, LDR_NAME, EP_NAME
from gdbwl import Rsp

inst, secs, modname, proc = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3].lower(), set(sys.argv[4].encode().split(b','))
fns = {int(a, 16): l for a, l in (x.split('=') for x in sys.argv[5:])}
t0 = time.time()
q = Qmp(4444 + inst)


def modules(kb):
    out = []; h = kb + PS_MODULES; e = q.q(h)
    while e and e != h and len(out) < 400:
        out.append((q.q(e + LDR_BASE), struct.unpack('<I', q.read(e + LDR_SIZE, 4))[0], ustr(q, e + LDR_NAME))); e = q.q(e)
    return out


kb = mb = None
while time.time() - t0 < secs and mb is None:
    time.sleep(2)
    m = re.search(r'IDT=\s*([0-9a-f]+)', q.hmp('info registers'))
    if not m or not int(m.group(1), 16) >> 47:
        continue
    if kb is None:
        e0 = q.read(int(m.group(1), 16) + 0x0e * 16, 16)
        kpf = struct.unpack_from('<H', e0, 0)[0] | (struct.unpack_from('<H', e0, 6)[0] << 16) | (struct.unpack_from('<I', e0, 8)[0] << 32)
        if q.read(kpf - 0x405000, 2) == b'MZ':
            kb = kpf - 0x405000
    if kb:
        for b, s, n in modules(kb):
            if n.lower() == modname:
                mb = b
if mb is None:
    sys.exit('module not found')
print('%5.1fs %s %x' % (time.time() - t0, modname, mb), flush=True)
g = Rsp(1234 + inst)
g.cmd('?')
entry = {mb + r: l for r, l in fns.items()}
for a in entry:
    g.cmd('Z0,%x,1' % a)
rets = {}   # (retaddr, rsp_after_ret) -> (label, args, depth)


def curproc():
    gs = int(re.search(r'GS\s*=\s*\w+\s+([0-9a-f]+)', q.hmp('info registers')).group(1), 16)
    th = q.q(gs + 0x188); pr = q.q(th + 0xb8) if th else 0
    return q.read(pr + EP_NAME, 15).split(b'\0')[0] if pr else b'?'


n = 0
while time.time() - t0 < secs and n < 300:
    g._pkt('c')
    try:
        g._read(timeout=max(1, secs - (time.time() - t0)))
    except OSError:
        break
    r = g.regs(); rip = r['rip']
    key = (rip, r['rsp'])
    if key in rets:
        lab, args = rets.pop(key)
        if not any(k[0] == rip for k in rets):
            g.cmd('z0,%x,1' % rip)
        print('%6.1fs %-26s -> %08x   (%s)' % (time.time() - t0, lab, r['rax'] & 0xffffffff, args), flush=True)
        n += 1
        continue
    if rip in entry and entry[rip].startswith('#'):   # N17h probe: mid-function address, dump regs + NtCreateUserProcess frame
        if curproc() in proc:
            rb = r['rbp']; s = ' '.join('%s=%x' % (k, r[k]) for k in ('rax', 'rbx', 'rsi', 'rdi', 'r12', 'r13', 'r15'))
            try:
                s += ' [rbp+1a4]=%08x [rbp+1a8]=%04x [rbp+40]=%x [rbp+80]=%x [rbp+4..7]=%s' % (
                    struct.unpack('<I', q.read(rb + 0x1a4, 4))[0], struct.unpack('<H', q.read(rb + 0x1a8, 2))[0],
                    q.q(rb + 0x40), q.q(rb + 0x80), q.read(rb + 4, 4).hex())
                if r['r13'] >> 47:
                    s += ' r13:878=%s name=%s' % (q.read(r['r13'] + 0x878, 3).hex(), q.read(r['r13'] + EP_NAME, 15).split(b'\0')[0].decode())
            except Exception as ex:
                s += ' ?%s' % ex
            print('%6.1fs %-26s %s' % (time.time() - t0, entry[rip], s), flush=True); n += 1
        g.cmd('z0,%x,1' % rip); g.cmd('s'); g.cmd('Z0,%x,1' % rip)
        continue
    if rip in entry:
        if curproc() in proc:
            ra = q.q(r['rsp'])
            info = ' '.join('%x' % r[k] for k in ('rcx', 'rdx', 'r8', 'r9'))
            try:   # rcx = FILE_OBJECT for CI's image-validation entry points: add FileName (+0x58)
                ln = struct.unpack('<H', q.read(r['rcx'] + 0x58, 2))[0]; buf = q.q(r['rcx'] + 0x60)
                if 0 < ln < 0x200 and buf >> 47:
                    info += ' ' + q.read(buf, ln).decode('utf-16-le', 'replace')
            except Exception:
                pass
            rets[(ra, r['rsp'] + 8)] = (entry[rip], info)
            g.cmd('Z0,%x,1' % ra)
        # step off the entry breakpoint
        g.cmd('z0,%x,1' % rip); g.cmd('s'); g.cmd('Z0,%x,1' % rip)
        continue
    # a return breakpoint hit by another frame/thread: step over it
    g.cmd('z0,%x,1' % rip); g.cmd('s'); g.cmd('Z0,%x,1' % rip)
print('done', n)

