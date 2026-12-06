# Sample guest RIP N times over QMP and attribute to kernel modules / user process. Claude, 2026-11-29.
#   python -I qmp_ripsample.py <qmp_port> <kernel_base_hex> [n]
import collections, os, re, struct, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import qmp_threads as q
m = q.Qmp(int(sys.argv[1])); kb = int(sys.argv[2], 16); n = int(sys.argv[3]) if len(sys.argv) > 3 else 30
mods = []; head = kb + q.PS_MODULES; e = m.q(head)
while e and e != head and len(mods) < 400:
    mods.append((m.q(e + q.LDR_BASE), struct.unpack('<I', m.read(e + q.LDR_SIZE, 4))[0], q.ustr(m, e + q.LDR_NAME))); e = m.q(e)
c = collections.Counter()
for i in range(n):
    r = m.hmp('info registers')
    rip = int(re.search(r'RIP=([0-9a-f]+)', r).group(1), 16)
    gs = int(re.search(r'GS =\S+ ([0-9a-f]+)', r).group(1), 16)
    kgs = int(re.search(r'KernelGSbase=([0-9a-f]+)', r).group(1), 16) if 'KernelGSbase' in r else 0
    prcb = gs if gs >> 63 else kgs
    th = m.q(prcb + 0x188) if prcb else 0          # KPRCB.CurrentThread (KPCR+0x188)
    pr = m.q(th + 0x220) if th else 0               # KTHREAD.Process (ApcState.Process 0x98+0x20 = 0xb8? use Process 0x220)
    name = m.read(pr + q.EP_NAME, 15).split(b'\0')[0].decode('ascii', 'replace') if pr else '?'
    where = 'user'
    for b, s, nm in mods:
        if b <= rip < b + s:
            where = nm; break
    pid = m.q(pr + q.EP_PID) if pr else 0
    c[(name, pid, where, hex(rip) if where == 'user' else '')] += 1
    time.sleep(0.2)
for k, v in c.most_common():
    print(v, k)
