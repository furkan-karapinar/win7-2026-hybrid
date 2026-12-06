# Dump the 19041 lsasrv LsapSetErrorInfo log from a live guest through QMP (no kd).  Claude, 2026-11-28.
#   python -I lsa_errinfo.py <qmp_port> <kernel_base_hex>
# lsasrv.dll 10.0.19041.1288: array ptr at lsasrv+0x185d40 (16-byte entries {NTSTATUS, PWSTR step}), count at +0x185d48.
import sys, struct, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import qmp_threads as q, qmp_ustack as u
ARR, CNT = 0x185d40, 0x185d48
port, kb = int(sys.argv[1]), int(sys.argv[2], 16)
m = q.Qmp(port); ph = u.Phys(m)
head = kb + q.PS_ACTIVE; e = m.q(head)
while e and e != head:
    ep = e - q.EP_LINKS
    if m.read(ep + q.EP_NAME, 15).split(b'\0')[0] == b'lsass.exe':
        vm = u.VM(ph, m.q(ep + u.KP_DTB)); peb = m.q(ep + u.EP_PEB)
        lh = vm.q(peb + 0x18) + 0x10; le = vm.q(lh); base = 0
        while le and le != lh:
            if vm.ustr(le + 0x58).lower() == 'lsasrv.dll':
                base = vm.q(le + 0x30)
            le = vm.q(le)
        arr = vm.q(base + ARR); n = struct.unpack('<I', vm.read(base + CNT, 4))[0]
        print('lsasrv %x errinfo %x count %d' % (base, arr, n))
        for i in range(min(n, 50)):
            st, p = struct.unpack('<I4xQ', vm.read(arr + 16 * i, 16))
            s = vm.read(p, 160).decode('utf-16-le', 'replace').split('\0')[0] if p else ''
            print('  %2d  %08x  %s' % (i, st, s))
        break
    e = m.q(e)
