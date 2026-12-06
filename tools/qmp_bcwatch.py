# Poll a booting guest over QMP until KiBugCheckData is set (or timeout); print code/params, the crashing
# thread's module return addresses and a screenshot. 19041.1288 offsets. Claude, 2026-11-30.
#   python -I qmp_bcwatch.py <qmp_port> <seconds> <shot.png>
import re, socket, struct, sys, time
sys.path.insert(0, __file__.rsplit('\\', 1)[0])
from qmp_threads import Qmp, ustr, PS_MODULES, LDR_BASE, LDR_SIZE, LDR_NAME, KT_INITSTK, KT_LIMIT

BCDATA = 0xc2b2e0
port, secs, shot = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3]
t0 = time.time()
m = None
while time.time() - t0 < 20:
    try:
        m = Qmp(port); break
    except OSError:
        time.sleep(1)
kb = None
while time.time() - t0 < secs:
    time.sleep(4)
    regs = m.hmp('info registers')
    mg = re.search(r'GS\s*=\s*\w+\s+([0-9a-f]+)', regs)
    if not mg:   # HMP occasionally returns a partial/other reply while the guest is busy
        continue
    gs = int(mg.group(1), 16)
    if gs >> 47 and kb is None:
        idt = int(re.search(r'IDT=\s*([0-9a-f]+)', regs).group(1), 16)
        e0 = m.read(idt + 0x0e * 16, 16)  # #PF -> KiPageFault (nt+0x405000)
        lo, mid, hi = struct.unpack_from('<H', e0, 0)[0], struct.unpack_from('<H', e0, 6)[0], struct.unpack_from('<I', e0, 8)[0]
        kpf = lo | (mid << 16) | (hi << 32)
        cand = kpf - 0x405000
        if m.read(cand, 2) == b'MZ':
            kb = cand
            print('%5.1fs nt base %x' % (time.time() - t0, kb), flush=True)
    if kb:
        code = m.q(kb + BCDATA)
        if code:
            p = [m.q(kb + BCDATA + 8 * i) for i in range(1, 5)]
            print('%5.1fs BUGCHECK %x %s' % (time.time() - t0, code, ' '.join('%x' % x for x in p)), flush=True)
            time.sleep(3)
            m.cmd({'execute': 'screendump', 'arguments': {'filename': shot, 'format': 'png'}})
            mods = []; h = kb + PS_MODULES; e = m.q(h)
            while e and e != h and len(mods) < 400:
                mods.append((m.q(e + LDR_BASE), struct.unpack('<I', m.read(e + LDR_SIZE, 4))[0], ustr(m, e + LDR_NAME))); e = m.q(e)
            th = m.q(gs + 0x188)
            init, lim = m.q(th + KT_INITSTK), m.q(th + KT_LIMIT)
            print('thread %x stack %x-%x' % (th, lim, init))
            a = lim
            while lim and a < init:
                d = m.read(a, 0x1000)
                for i in range(0, len(d) - 7, 8):
                    v = struct.unpack_from('<Q', d, i)[0]
                    for b, s, nm in mods:
                        if b <= v < b + s:
                            print('  %x: %s+0x%x' % (a + i, nm, v - b)); break
                a += 0x1000
            sys.exit(0)
m.cmd({'execute': 'screendump', 'arguments': {'filename': shot, 'format': 'png'}})
print('no bugcheck in %ds' % secs)
