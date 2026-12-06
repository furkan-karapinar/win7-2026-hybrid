# Raw stack scan of the CPU that is sitting in KeBugCheckEx (BSOD with AutoReboot=0), via QMP only.
# Prints RIP/RSP and every qword on the stack that falls inside a loaded module. 19041.1288 offsets.
# Claude, 2026-11-30.   python -I qmp_bcstack.py <qmp_port> <kernel_base_hex> [bytes]
import re, struct, sys
sys.path.insert(0, __file__.rsplit('\\', 1)[0])
from qmp_threads import Qmp, ustr, PS_MODULES, LDR_BASE, LDR_SIZE, LDR_NAME

port, kbase = int(sys.argv[1]), int(sys.argv[2], 16)
n = int(sys.argv[3], 0) if len(sys.argv) > 3 else 0x2000
m = Qmp(port)
regs = m.hmp('info registers')
rip = int(re.search(r'RIP=([0-9a-f]+)', regs).group(1), 16)
rsp = int(re.search(r'RSP=([0-9a-f]+)', regs).group(1), 16)
gs = re.search(r'GS\s*=\s*\w+\s+([0-9a-f]+)', regs)
mods = []
head = kbase + PS_MODULES
e = m.q(head)
while e and e != head and len(mods) < 400:
    mods.append((m.q(e + LDR_BASE), struct.unpack('<I', m.read(e + LDR_SIZE, 4))[0], ustr(m, e + LDR_NAME)))
    e = m.q(e)


def sym(v):
    for b, s, nm in mods:
        if b <= v < b + s:
            return '%s+0x%x' % (nm, v - b)
    return None


print('modules %d  RIP %x (%s)  RSP %x  GS %s' % (len(mods), rip, sym(rip), rsp, gs.group(1) if gs else '?'))
data = m.read(rsp, n)
for i in range(0, len(data) - 7, 8):
    v = struct.unpack_from('<Q', data, i)[0]
    s = sym(v)
    if s:
        print('  %x: %016x %s' % (rsp + i, v, s))
