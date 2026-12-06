# Scan all present user pages of a process for a byte pattern (VM must be STOPPED). Claude, 2026-11-28.
#   python -I procscan.py <qmp_port> <kernel_base_hex> <procname> <utf16-text | hex:..> [ctx_bytes] [skip_images]
# Prints every hit VA and a hex/qword dump around it. Reads go through QMP pmemsave (fast, physical).
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import qmp_threads as q, qmp_ustack as u

port, kb, pname, pat = int(sys.argv[1]), int(sys.argv[2], 16), sys.argv[3].lower(), sys.argv[4]
ctx = int(sys.argv[5], 0) if len(sys.argv) > 5 else 0x40
pat = bytes.fromhex(pat[4:]) if pat.startswith('hex:') else pat.encode('utf-16-le')
m = q.Qmp(port)
tmp = os.path.join(os.environ.get('TEMP', '.'), 'procscan_pm.bin')


def pread(pa, n):
    r = m.cmd({'execute': 'pmemsave', 'arguments': {'val': pa, 'size': n, 'filename': tmp}})
    if 'error' in r:
        return None
    with open(tmp, 'rb') as f:
        return f.read(n)


def entries(pa):
    d = pread(pa & 0xffffffffff000, 0x1000)
    return struct.unpack('<512Q', d) if d else [0] * 512


head = kb + q.PS_ACTIVE; e = m.q(head); procs = []
while e and e != head:
    ep = e - q.EP_LINKS
    if m.read(ep + q.EP_NAME, 15).split(b'\0')[0].decode('ascii', 'replace').lower() == pname:
        procs.append(m.q(ep + u.KP_DTB))
    e = m.q(e)

for dtb in procs:
    pages = []   # (va, pa, size)
    for i4, e4 in enumerate(entries(dtb)[:256]):
        if not e4 & 1: continue
        for i3, e3 in enumerate(entries(e4)):
            if not e3 & 1: continue
            va3 = (i4 << 39) | (i3 << 30)
            if e3 & 0x80: pages.append((va3, e3 & 0xfffffc0000000, 1 << 30)); continue
            for i2, e2 in enumerate(entries(e3)):
                if not e2 & 1: continue
                va2 = va3 | (i2 << 21)
                if e2 & 0x80: pages.append((va2, e2 & 0xfffffffe00000, 1 << 21)); continue
                for i1, e1 in enumerate(entries(e2)):
                    # present, or transition (bit 11 set, prototype bit 10 clear: page still in RAM)
                    if e1 & 1 or (e1 & 0xc00) == 0x800:
                        pages.append((va2 | (i1 << 12), e1 & 0xffffffffff000, 0x1000))
    print('dtb %x: %d present pages' % (dtb, len(pages)), flush=True)
    vm = u.VM(u.Phys(m), dtb)
    for va, pa, sz in pages:
        d = pread(pa, sz)
        if not d: continue
        o = d.find(pat)
        while o >= 0:
            hva = va + o
            print('HIT %x' % hva)
            base = (hva - ctx) & ~7
            blob = vm.read(base, 2 * ctx)
            for k in range(0, len(blob), 16):
                a, b = struct.unpack('<QQ', blob[k:k + 16])
                txt = ''.join(chr(c) if 32 <= c < 127 else '.' for c in blob[k:k + 16])
                print('   %x: %016x %016x  %s' % (base + k, a, b, txt))
            o = d.find(pat, o + 1)
