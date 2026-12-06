"""N16x: boot timeline over QMP, no kernel debugger. Claude, 2026-11-30.
Polls the guest every <step> s: kernel base (IDT[0] handler -> scan back to the nt 'MZ'), then the
PsActiveProcessHead list (19041 offsets from qmp_threads). Prints the first time each process (name, pid) is seen,
when it disappears, and saves a screendump at given marks.
usage: python -I tools/boottime.py <qmp_port> <seconds> <out_prefix> [step]
"""
import os, re, sys, time, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import qmp_threads as q


def kernel_base(m):
    regs = m.hmp('info registers')
    mm = re.search(r'IDT=\s*([0-9a-f]+)\s+([0-9a-f]+)', regs)
    if not mm:
        return None
    idt = int(mm.group(1), 16)
    if idt < 0xffff800000000000:
        return None
    e = m.read(idt, 16)
    lo, sel, _, mid, hi = struct.unpack('<HHHHI', e[:12])
    h = lo | (mid << 16) | (hi << 32)
    if h < 0xffff800000000000:
        return None
    a = h & ~0xfff
    for _ in range(0x2000):                                     # <= 32 MB back
        if m.read(a, 2) == b'MZ':
            e_lfanew = struct.unpack('<I', m.read(a + 0x3c, 4))[0]
            if e_lfanew < 0x1000 and m.read(a + e_lfanew, 4) == b'PE\0\0':
                return a
        a -= 0x1000
    return None


def procs(m, kbase):
    head = kbase + q.PS_ACTIVE
    e = m.q(head)
    out, n = [], 0
    while e and e != head and n < 400:
        ep = e - q.EP_LINKS
        name = m.read(ep + q.EP_NAME, 15).split(b'\0')[0].decode('ascii', 'replace')
        out.append((m.q(ep + q.EP_PID), name))
        e = m.q(e); n += 1
    return out


def main():
    port, secs, pre = int(sys.argv[1]), float(sys.argv[2]), sys.argv[3]
    step = float(sys.argv[4]) if len(sys.argv) > 4 else 2.0
    t0 = time.time()
    m = None
    while m is None and time.time() - t0 < 30:
        try:
            m = q.Qmp(port)
        except OSError:
            time.sleep(0.5)
    kbase, seen, alive = None, {}, set()
    shots = {30, 60, 90, 120, 180, 240, 300, 420, 600}
    while time.time() - t0 < secs:
        t = time.time() - t0
        try:
            if kbase is None:
                kbase = kernel_base(m)
                if kbase:
                    print(f'{t:7.1f}s  nt base {kbase:x}', flush=True)
            if kbase:
                cur = set(procs(m, kbase))
                for p in sorted(cur - alive):
                    if p not in seen:
                        seen[p] = t
                    print(f'{t:7.1f}s  + {p[1]:<16} pid {p[0]}', flush=True)
                for p in sorted(alive - cur):
                    print(f'{t:7.1f}s  - {p[1]:<16} pid {p[0]} (exited after {t - seen.get(p, 0):.0f}s)', flush=True)
                alive = cur
        except Exception as ex:                                  # guest in transition: keep polling
            print(f'{t:7.1f}s  ! {type(ex).__name__}: {ex}', flush=True)
            try:
                m = q.Qmp(port)
            except OSError:
                break
        for s in sorted(shots):
            if t >= s:
                shots.discard(s)
                m.cmd({'execute': 'screendump', 'arguments': {'filename': os.path.abspath(f'{pre}_{s}s.png'), 'format': 'png'}})
        ex_t = [v for (pid, nm), v in seen.items() if nm.lower() == 'explorer.exe']
        if ex_t and t > min(ex_t) + 30:
            m.cmd({'execute': 'screendump', 'arguments': {'filename': os.path.abspath(f'{pre}_desk.png'), 'format': 'png'}})
            break
        time.sleep(step)
    print(f'{time.time() - t0:7.1f}s  end; {len(alive)} processes alive', flush=True)


if __name__ == '__main__':
    main()
