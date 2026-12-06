# QMP user-mode stack scanner (no kd): for processes matching a name, walk the process page tables (KPROCESS.
# DirectoryTableBase) through QMP physical reads, list the PEB loader modules and, for every thread, scan the
# user stack from the trap-frame RSP for return addresses that fall inside loaded user modules. 19041 offsets.
# Claude, 2026-11-28.   python -I qmp_ustack.py <qmp_port> <kernel_base_hex> <procname> [procname...]
import re, struct, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import qmp_threads as q

KP_DTB, EP_PEB = 0x28, 0x550
PEB_LDR, LDR_LOAD = 0x18, 0x10


class Phys:
    def __init__(self, m):
        self.m = m

    def read(self, pa, n):
        qn = (n + 7) // 8
        out = {}
        for ln in self.m.hmp('xp /%dgx 0x%x' % (qn, pa)).splitlines():
            mm = re.match(r'([0-9a-f]+):\s+(.*)', ln.strip())
            if mm:
                a = int(mm.group(1), 16)
                for i, v in enumerate(mm.group(2).split()):
                    out[a + 8 * i] = int(v, 16)
        return b''.join(struct.pack('<Q', out.get(pa + 8 * i, 0)) for i in range(qn))[:n]

    def q(self, pa):
        return struct.unpack('<Q', self.read(pa, 8))[0]


class VM:
    """virtual reads in one address space (dtb)"""
    def __init__(self, phys, dtb):
        self.p, self.dtb, self.cache = phys, dtb & ~0xfff, {}

    def v2p(self, va):
        e = self.dtb
        for shift in (39, 30, 21, 12):
            ent = self.p.q((e & 0xffffffffff000) + ((va >> shift) & 0x1ff) * 8)
            if not ent & 1:
                return None
            if shift in (30, 21) and ent & 0x80:
                return (ent & 0xffffffffff000 & ~((1 << shift) - 1)) | (va & ((1 << shift) - 1))
            e = ent
        return (e & 0xffffffffff000) | (va & 0xfff)

    def read(self, va, n):
        b = b''
        while n > 0:
            chunk = min(n, 0x1000 - (va & 0xfff))
            pg = va & ~0xfff
            if pg not in self.cache:
                pa = self.v2p(pg)
                self.cache[pg] = self.p.read(pa, 0x1000) if pa is not None else None
            d = self.cache[pg]
            b += d[va & 0xfff:(va & 0xfff) + chunk] if d else b'\0' * chunk
            va += chunk; n -= chunk
        return b

    def q(self, va):
        return struct.unpack('<Q', self.read(va, 8))[0]

    def ustr(self, a):
        ln = struct.unpack('<H', self.read(a, 2))[0]
        return self.read(self.q(a + 8), ln).decode('utf-16-le', 'replace') if ln else ''


def main():
    below = 0
    if sys.argv[1].startswith('--below='):
        below = int(sys.argv.pop(1).split('=')[1], 16)   # also scan this many bytes below RSP (stale frames)
    port, kb, names = int(sys.argv[1]), int(sys.argv[2], 16), [n.lower() for n in sys.argv[3:]]
    m = q.Qmp(port); ph = Phys(m)
    head = kb + q.PS_ACTIVE; e = m.q(head)
    while e and e != head:
        ep = e - q.EP_LINKS
        name = m.read(ep + q.EP_NAME, 15).split(b'\0')[0].decode('ascii', 'replace')
        if name.lower() in names:
            dtb = m.q(ep + KP_DTB); peb = m.q(ep + EP_PEB)
            vm = VM(ph, dtb)
            print('PROCESS %s dtb %x peb %x' % (name, dtb, peb))
            mods = []
            ldr = vm.q(peb + PEB_LDR); lh = ldr + LDR_LOAD; le = vm.q(lh)
            while le and le != lh and len(mods) < 300:
                mods.append((vm.q(le + 0x30), struct.unpack('<I', vm.read(le + 0x40, 4))[0], vm.ustr(le + 0x58)))
                le = vm.q(le)
            for b, s, n in mods:
                print('  MOD %x %6x %s' % (b, s, n))

            def sym(v):
                for b, s, n in mods:
                    if b <= v < b + s:
                        return '%s+0x%x' % (n, v - b)
            th = ep + q.EP_THREADS; t = m.q(th)
            while t and t != th:
                et = t - q.ET_LINK
                tid = m.q(et + q.ET_CID + 8); trap = m.q(et + q.KT_TRAP)
                st = m.read(et + q.KT_STATE, 1)[0]; wr = m.read(et + q.KT_WAITR, 1)[0]
                rip = m.q(trap + q.TF_RIP) if trap else 0; rsp = m.q(trap + q.TF_RSP) if trap else 0
                print('  THREAD tid %d state %d wr %d rip %s rsp %x' % (tid, st, wr, sym(rip) or hex(rip), rsp))
                if rsp and rsp < 0x800000000000:
                    base = rsp - below
                    d = vm.read(base, 0x1800 + below)
                    for i in range(0, len(d), 8):
                        v = struct.unpack_from('<Q', d, i)[0]
                        s = sym(v)
                        if s:
                            print('     %s%x: %s' % ('-' if base + i < rsp else ' ', base + i, s))
                t = m.q(t)
        e = m.q(e)


if __name__ == '__main__':
    main()
