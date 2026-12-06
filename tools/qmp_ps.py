# List guest processes (pid, parent, session, name) over QMP, no kd. 19041 offsets. Claude, 2026-11-30.
#   python -I qmp_ps.py <qmp_port>      (finds the nt base from IDT #PF like qmp_bcwatch.py)
import re, struct, sys
sys.path.insert(0, __file__.rsplit('\\', 1)[0])
from qmp_threads import Qmp, EP_PID, EP_LINKS, EP_NAME, PS_ACTIVE

EP_PPID, EP_SESSION, EP_EXIT = 0x540, 0x558, 0x7d4   # InheritedFromUniqueProcessId, Session (MM_SESSION_SPACE*), ExitStatus
q = Qmp(int(sys.argv[1]))
idt = int(re.search(r'IDT=\s*([0-9a-f]+)', q.hmp('info registers')).group(1), 16)
e0 = q.read(idt + 0x0e * 16, 16)
kb = (struct.unpack_from('<H', e0, 0)[0] | (struct.unpack_from('<H', e0, 6)[0] << 16) | (struct.unpack_from('<I', e0, 8)[0] << 32)) - 0x405000
h = kb + PS_ACTIVE; e = q.q(h); n = 0
while e and e != h and n < 300:
    ep = e - EP_LINKS
    nm = q.read(ep + EP_NAME, 15).split(b'\0')[0].decode('ascii', 'replace')
    ss = q.q(ep + EP_SESSION)
    sid = struct.unpack('<I', q.read(ss + 8, 4))[0] if ss >> 47 else -1
    print('%5x %5x s%-2d %-16s exit=%08x' % (q.q(ep + EP_PID), q.q(ep + EP_PPID), sid, nm,
                                            struct.unpack('<I', q.read(ep + EP_EXIT, 4))[0]))
    e = q.q(e); n += 1
