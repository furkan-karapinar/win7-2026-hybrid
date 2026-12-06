# QMP "mini debugger": read guest kernel memory through the QEMU monitor (no kd needed) and list the threads of
# processes matching a name, with a raw kernel-stack scan for return addresses inside loaded modules.
# Use when kd cannot break in (idle guest, reconnect fails). 19041 offsets. Claude, 2026-11-28.
#   python -I qmp_threads.py <qmp_port> <kernel_base_hex> <procname> [procname...]
import json, re, socket, struct, sys

EP_PID, EP_LINKS, EP_NAME, EP_THREADS = 0x440, 0x448, 0x5a8, 0x5e0
ET_CID, ET_LINK = 0x478, 0x4e8
KT_INITSTK, KT_LIMIT, KT_KSTACK, KT_TRAP, KT_TEB, KT_STATE, KT_WAITR = 0x28, 0x30, 0x58, 0x90, 0xf0, 0x184, 0x283
TF_RIP, TF_RSP = 0x168, 0x180
PS_ACTIVE, PS_MODULES = 0xc1df60, 0xc2a270
LDR_BASE, LDR_SIZE, LDR_NAME = 0x30, 0x40, 0x58


class Qmp:
    def __init__(self, port):
        self.s = socket.create_connection(('127.0.0.1', port))
        self.f = self.s.makefile('rw', encoding='utf-8', newline='\n')
        self.f.readline()
        self.cmd({'execute': 'qmp_capabilities'})

    def cmd(self, o):
        self.f.write(json.dumps(o) + '\n'); self.f.flush()
        while True:
            r = json.loads(self.f.readline())
            if 'return' in r or 'error' in r:
                return r

    def hmp(self, line):
        r = self.cmd({'execute': 'human-monitor-command', 'arguments': {'command-line': line}})
        return r.get('return', '')

    def read(self, addr, n):
        q = (n + 7) // 8
        out = {}
        for ln in self.hmp('x /%dgx 0x%x' % (q, addr)).splitlines():
            m = re.match(r'([0-9a-f]+):\s+(.*)', ln.strip())
            if not m:
                continue
            a = int(m.group(1), 16)
            for i, v in enumerate(m.group(2).split()):
                try:
                    out[a + 8 * i] = int(v, 16)
                except ValueError:  # "Cannot access memory": unmapped page reads as zero
                    break
        b = b''.join(struct.pack('<Q', out.get(addr + 8 * i, 0)) for i in range(q))
        return b[:n]

    def q(self, addr):
        return struct.unpack('<Q', self.read(addr, 8))[0]


def ustr(m, addr):
    ln = struct.unpack('<H', m.read(addr, 2))[0]
    buf = m.q(addr + 8)
    return m.read(buf, ln).decode('utf-16-le', 'replace') if ln and buf else ''


def main():
    port, kbase, names = int(sys.argv[1]), int(sys.argv[2], 16), [n.lower() for n in sys.argv[3:]]
    m = Qmp(port)
    mods = []
    head = kbase + PS_MODULES
    e = m.q(head)
    while e and e != head and len(mods) < 400:
        mods.append((m.q(e + LDR_BASE), struct.unpack('<I', m.read(e + LDR_SIZE, 4))[0], ustr(m, e + LDR_NAME)))
        e = m.q(e)
    print('modules: %d' % len(mods))

    def sym(v):
        for b, s, n in mods:
            if b <= v < b + s:
                return '%s+0x%x' % (n, v - b)
        return None

    head = kbase + PS_ACTIVE
    e = m.q(head)
    while e and e != head:
        ep = e - EP_LINKS
        name = m.read(ep + EP_NAME, 15).split(b'\0')[0].decode('ascii', 'replace')
        pid = m.q(ep + EP_PID)
        print('PROCESS %x pid %d %s' % (ep, pid, name))
        if name.lower() in names:
            th = ep + EP_THREADS
            t = m.q(th)
            while t and t != th:
                et = t - ET_LINK
                tid = m.q(et + ET_CID + 8)
                st = m.read(et + KT_STATE, 1)[0]; wr = m.read(et + KT_WAITR, 1)[0]
                ks, init = m.q(et + KT_KSTACK), m.q(et + KT_INITSTK)
                trap = m.q(et + KT_TRAP)
                urip = m.q(trap + TF_RIP) if trap else 0
                print('  THREAD %x tid %d state %d waitreason %d kstack %x init %x trap %x userRip %x' %
                      (et, tid, st, wr, ks, init, trap, urip))
                if ks and init and 0 < init - ks < 0x8000:
                    data = m.read(ks, init - ks)
                    for i in range(0, len(data) - 7, 8):
                        v = struct.unpack_from('<Q', data, i)[0]
                        s = sym(v)
                        if s:
                            print('     %x: %s' % (ks + i, s))
                t = m.q(t)
        e = m.q(e)


if __name__ == '__main__':
    main()
