# Watch lsass through QMP while the guest boots: as soon as lsasrv's LsapSetErrorInfo log gets an entry (or lsass
# starts exiting) STOP the VM, dump the log and the lsass user stacks (qmp_ustack --below).  Claude, 2026-11-28.
#   python -I lsawatch.py <qmp_port> <kernel_base_hex> [timeout_s]
# All reads while the guest runs go through QMP pmemsave (physical, no vCPU state sync): HMP x/xp synchronise the
# WHPX vCPU state on every call and corrupted a running guest (bugcheck 0x50 at address -8, bn75/bn76).
import os, struct, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import qmp_threads as q, qmp_ustack as u
ARR, CNT, EP_EXIT = 0x185d40, 0x185d48, 0x7d4
port, kb = int(sys.argv[1]), int(sys.argv[2], 16)
tmo = float(sys.argv[3]) if len(sys.argv) > 3 else 110
m = q.Qmp(port)
Z = bytes(1)


class PPhys(u.Phys):
    tmp = os.path.join(os.environ.get('TEMP', '.'), 'lsawatch_pm.bin')

    def read(self, pa, n):
        if pa is None:
            return Z * n
        r = self.m.cmd({'execute': 'pmemsave', 'arguments': {'val': pa, 'size': n, 'filename': self.tmp}})
        if 'error' in r:
            return Z * n
        with open(self.tmp, 'rb') as f:
            return f.read(n).ljust(n, Z)


ph = PPhys(m)
m.cmd({'execute': 'stop'})                       # kernel CR3 = System DirectoryTableBase, read once while stopped
kdtb = m.q(m.q(kb + q.PS_ACTIVE) - q.EP_LINKS + u.KP_DTB)
m.cmd({'execute': 'cont'})


class TVM(u.VM):
    """translation-cached VM: page tables are walked once per page, data is re-read every time"""
    def __init__(self, phys, dtb):
        super().__init__(phys, dtb); self.tc = {}

    def read(self, va, n):
        b = b''
        while n > 0:
            chunk = min(n, 0x1000 - (va & 0xfff)); pg = va & ~0xfff
            pa = self.tc.get(pg)
            if pa is None:
                pa = self.v2p(pg)
                if pa is not None:
                    self.tc[pg] = pa
            b += self.p.read(pa + (va & 0xfff), chunk) if pa is not None else Z * chunk
            va += chunk; n -= chunk
        return b


kv = TVM(ph, kdtb)
print('kernel dtb %x' % kdtb, flush=True)


def kread(a, n):
    return kv.read(a, n)


def kq(a):
    return struct.unpack('<Q', kread(a, 8))[0]


def find():
    ep = kq(kb + q.PS_ACTIVE + 8) - q.EP_LINKS          # newest process = list tail
    if kread(ep + q.EP_NAME, 15).split(Z)[0] == b'lsass.exe':
        return ep


def find_all():
    head = kb + q.PS_ACTIVE; e = kq(head); n = 0
    while e and e != head and n < 500:
        ep = e - q.EP_LINKS
        if kread(ep + q.EP_NAME, 15).split(Z)[0] == b'lsass.exe':
            return ep
        e = kq(e); n += 1


vm = None; last = 0; t0 = time.time(); ep = None; base = 0; why = 'timeout'
while time.time() - t0 < tmo:
    ep = ep or find()
    if not ep:
        time.sleep(0.02); continue
    st = struct.unpack('<I', kread(ep + EP_EXIT, 4))[0]
    if st != 0x103:
        why = 'exit %x' % st; break
    if not vm:
        vm = TVM(ph, kq(ep + u.KP_DTB)); peb = kq(ep + u.EP_PEB); print('  lsass found t=%.2f' % (time.time() - t0), flush=True)
    if not base and peb:
        ldr = vm.q(peb + 0x18); lh = ldr + 0x10; le = vm.q(lh) if ldr else 0; n = 0; names = []
        while le and le != lh and n < 300:
            nm = vm.ustr(le + 0x58); names.append(nm)
            if nm.lower() == 'lsasrv.dll':
                base = vm.q(le + 0x30)
            le = vm.q(le); n += 1
        if time.time() - last > 0.5:
            last = time.time(); print('  t=%.0f peb %x ldr %x mods %d %s' % (last - t0, peb, ldr, n, names[-4:]), flush=True)
    if base and struct.unpack('<I', vm.read(base + CNT, 4))[0]:
        why = 'errinfo'; break
m.cmd({'execute': 'stop'})
ep = ep or find_all()
print('STOPPED (%s) after %.1fs, lsass %s lsasrv %x' % (why, time.time() - t0, hex(ep or 0), base))
if ep and base:
    arr = vm.q(base + ARR); n = struct.unpack('<I', vm.read(base + CNT, 4))[0]
    for i in range(min(n, 50)):
        s, p = struct.unpack('<I4xQ', vm.read(arr + 16 * i, 16))
        print('  ERR %2d  %08x  %s' % (i, s, vm.read(p, 160).decode('utf-16-le', 'replace').split('\x00')[0] if p else ''))
m.s.close()
sys.stdout.flush()
subprocess.run([sys.executable, '-I', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'qmp_ustack.py'),
                '--below=2000', str(port), '%x' % kb, 'lsass.exe'])
