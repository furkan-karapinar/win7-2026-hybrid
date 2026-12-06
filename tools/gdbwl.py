"""N16x: catch a winload failure status over the QEMU gdbstub (no kernel debugger, BCD unchanged). Claude, 2026-11-30.
Polls RIP until it is inside the loaded winload.exe image (found by scanning back for MZ + the PE TimeDateStamp of the
staged winload), then plants software breakpoints at the given winload RVAs, continues, and on a hit prints the
registers, the return-address chain (winload RVAs) and every UTF-16 path found on the stack.
usage: python -I tools/gdbwl.py <gdb_port> <winload.exe> <rva> [rva ...]      (start qemu with -S, best with -Tcg)
"""
import re, socket, struct, sys, time


class Rsp:
    def __init__(self, port):
        self.s = socket.create_connection(('127.0.0.1', port), timeout=30)
        self.buf = b''

    def _pkt(self, data):
        c = sum(data.encode()) & 0xff
        self.s.sendall(b'$' + data.encode() + b'#%02x' % c)

    def _read(self, timeout=30):
        self.s.settimeout(timeout)
        while True:
            m = re.search(rb'\$([^#]*)#..', self.buf)
            if m:
                self.buf = self.buf[m.end():]
                self.s.sendall(b'+')
                return m.group(1).decode('latin1')
            self.buf += self.s.recv(65536)

    def cmd(self, data, timeout=30):
        self._pkt(data)
        return self._read(timeout)

    def interrupt(self):
        self.s.sendall(b'\x03')
        return self._read()

    def regs(self):
        r = bytes.fromhex(self.cmd('g'))
        q = struct.unpack_from('<17Q', r)          # rax rbx rcx rdx rsi rdi rbp rsp r8..r15 rip
        names = 'rax rbx rcx rdx rsi rdi rbp rsp r8 r9 r10 r11 r12 r13 r14 r15 rip'.split()
        return dict(zip(names, q))

    def mem(self, a, n):
        out = b''
        while n:
            k = min(n, 0x800)
            r = self.cmd('m%x,%x' % (a, k))
            if not r or r.startswith('E'):
                return None
            out += bytes.fromhex(r); a += k; n -= k
        return out


def main():
    port, wl = int(sys.argv[1]), sys.argv[2]
    rvas = [int(x, 16) for x in sys.argv[3:]]
    d = open(wl, 'rb').read()
    e = struct.unpack_from('<I', d, 0x3c)[0]
    tds = struct.unpack_from('<I', d, e + 8)[0]
    size = struct.unpack_from('<I', d, e + 24 + 56)[0]
    csum = struct.unpack_from('<I', d, e + 24 + 64)[0]
    g = None
    t0 = time.time()
    while g is None and time.time() - t0 < 30:
        try:
            g = Rsp(port)
        except OSError:
            time.sleep(0.5)
    g.cmd('?')
    base = None
    while base is None and time.time() - t0 < 400:
        g._pkt('c')
        time.sleep(0.4)
        g.interrupt()
        rip = g.regs()['rip']
        if rip < 0x100000:
            continue
        a = rip & ~0xfff
        for _ in range(0x200):
            h = g.mem(a, 0x200)
            if h is None:
                break
            if h[:2] == b'MZ':
                el = struct.unpack_from('<I', h, 0x3c)[0]
                if el < 0x1c0 and h[el:el + 4] == b'PE\0\0' and struct.unpack_from('<I', h, el + 8)[0] == tds                         and struct.unpack_from('<II', h, el + 24 + 56)[0] == size                         and struct.unpack_from('<I', h, el + 24 + 64)[0] == csum:
                    base = a
                break
            a -= 0x1000
    if base is None:
        print('winload not found'); return
    print(f'{time.time() - t0:6.1f}s winload base {base:x}', flush=True)
    for r in rvas:
        print('Z0', hex(r), g.cmd('Z0,%x,1' % (base + r)))
    for hit in range(4):
        stop = g.cmd('c', timeout=600)
        rg = g.regs()
        print(f'{time.time() - t0:6.1f}s stop {stop} rip=+{rg["rip"] - base:x}')
        print(' '.join(f'{k}={v:x}' for k, v in rg.items()))
        st = g.mem(rg['rsp'], 0x3000) or b''
        for i in range(0, len(st) - 7, 8):
            v = struct.unpack_from('<Q', st, i)[0]
            if base <= v < base + size:
                print(f'  [rsp+{i:x}] winload+{v - base:x}')
        for m in re.finditer(rb'(?:[\x20-\x7e]\x00){6,}', st):
            s = m.group().decode('utf-16le')
            if '\\' in s or '.' in s:
                print(f'  str [rsp+{m.start():x}] {s}')
        for k in ('rcx', 'rdx', 'r8', 'r9', 'rsi', 'rdi', 'r13'):
            b = g.mem(rg[k], 0x100) if rg[k] > 0x1000 else None
            if b:
                for m in re.finditer(rb'(?:[\x20-\x7e]\x00){6,}', b):
                    print(f'  str [{k}+{m.start():x}] {m.group().decode("utf-16le")}')



if __name__ == '__main__':
    main()
