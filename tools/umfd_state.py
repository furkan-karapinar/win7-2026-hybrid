r"""Dump the 19041 win32kfull UmfdHostLifeTimeManager session globals of the session a process lives in, through QMP
physical reads (VM stopped). Claude, 2026-11-28.
   python -I umfd_state.py <qmp_port> <kernel_base_hex> <procname in the session>
Offsets: win32kfull.sys 10.0.19041 (cdb `x win32kfull!UmfdHostLifeTimeManager::*`).
"""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import qmp_threads as q
from qmp_ustack import Phys, VM

G = [('s_SessionRasterizerInitializedEvent', 0x33ba00, 'ev'), ('s_SessionRasterizerInitialized', 0x33ba08, 'b'),
     ('s_InitialFontsAddedEvent', 0x33ba10, 'ev'), ('s_SessionRasterizerOnHostReadyEvent', 0x33ba18, 'ev'),
     ('s_WinlogonCallbackEvent', 0x33ba20, 'ev'), ('s_Ready', 0x33ba28, 'b'), ('s_Launched', 0x33ba29, 'b'),
     ('s_UmfdHostProcess', 0x33ba38, 'q'), ('s_UmfdHostGenerationId', 0x33ba40, 'q'),
     ('s_CsrssAddInitialFontsThread', 0x33d8b8, 'q'), ('gppfeMapperDefault', 0x33c078, 'q')]


def main():
    port, kb, pname = int(sys.argv[1]), int(sys.argv[2], 16), sys.argv[3].lower()
    m = q.Qmp(port)
    w32 = None
    head = kb + q.PS_MODULES; e = m.q(head)
    while e and e != head:
        if q.ustr(m, e + q.LDR_NAME).lower() == 'win32kfull.sys':
            w32 = m.q(e + q.LDR_BASE)
        e = m.q(e)
    head = kb + q.PS_ACTIVE; e = m.q(head); ep = None
    while e and e != head:
        cand = e - q.EP_LINKS
        if m.read(cand + q.EP_NAME, 15).split(b'\0')[0].decode('ascii', 'replace').lower() == pname[:14]:
            ep = cand
        e = m.q(e)
    if not ep or not w32:
        sys.exit('process or win32kfull not found')
    vm = VM(Phys(m), m.q(ep + 0x28))
    print('win32kfull %x  process %x' % (w32, ep))
    for name, off, kind in G:
        a = w32 + off
        if kind == 'b':
            print('%-38s %d' % (name, vm.read(a, 1)[0]))
        elif kind == 'q':
            print('%-38s %x' % (name, vm.q(a)))
        else:
            p = vm.q(a)
            sig = struct.unpack('<i', vm.read(p + 4, 4))[0] if p else None
            print('%-38s %x  SignalState=%s' % (name, p, sig))


if __name__ == '__main__':
    main()
