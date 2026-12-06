r"""N18 Faz D: plan the move of the Win7 network/SMB kernel stack to 19041. Claude, 2026-12-03.
python -I tools/netstack10.py <19041 Windows dir (install.wim mount)> <drvinv.txt from the guest>
For a seed set of Win7 network/SMB drivers:
  1. which ones exist in 19041 (drivers\ or System32\), case-insensitive;
  2. their static import closure among kernel modules (19041 copies), and every dependency that is still Win7 or
     missing in the guest (from drvinv 'mod'/'svc' lines) -> must be staged too;
  3. embedded signature or not (catalog-signed files need their 19041 catalog in CatRoot; see tools\cat_find.py).
"""
import os, re, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ntdll_gap import PE

win, inv = sys.argv[1], sys.argv[2]
SEED = ('ndis netio tcpip fwpkclnt afd tdi tdx netbt netbios pacer wfplwf wfplwfs nsiproxy tcpipreg lltdio rspndr wanarp '
        'tunnel ndiswan ndistapi raspptp rasl2tp raspppoe rassstp agilevpn ndproxy mpsdrv mup rdbss csc dfsc bowser '
        'mrxsmb mrxsmb10 mrxsmb20 srv srv2 srvnet http ks').split()

files = {}
for d in (os.path.join(win, 'System32', 'drivers'), os.path.join(win, 'System32')):
    for n in os.listdir(d):
        if n.lower().endswith(('.sys', '.dll', '.exe')) and n.lower() not in files:
            files[n.lower()] = os.path.join(d, n)

guest = {}   # base name -> version in guest (loaded modules + services)
for ln in open(inv, encoding='utf-16' if open(inv, 'rb').read(2) == b'\xff\xfe' else 'latin-1', errors='replace'):
    m = re.match(r'mod \S+ (\S+) (.+)$', ln.strip()) or re.match(r'svc \S+ .* (\S+) (\S+)$', ln.strip())
    if m:
        guest.setdefault(os.path.basename(m.group(2)).lower(), m.group(1))


def imports(p):
    pe = PE(p)
    out = set()
    for dll in ('',):
        pass
    d = pe.d
    e_lfanew = struct.unpack_from('<I', d, 0x3c)[0]
    opt = e_lfanew + 24
    magic = struct.unpack_from('<H', d, opt)[0]
    dd = opt + (112 if magic == 0x20b else 96)
    for idx, step in ((1, 20), (13, 32)):
        rva = struct.unpack_from('<I', d, dd + idx * 8)[0]
        if not rva:
            continue
        o = pe.off(rva)
        while True:
            nrva = struct.unpack_from('<I', d, o + (12 if idx == 1 else 4))[0]
            if not nrva:
                break
            out.add(pe.cstr(nrva).lower())
            o += step
    return out


def signed(p):
    d = open(p, 'rb').read()
    e = struct.unpack_from('<I', d, 0x3c)[0]
    opt = e + 24
    dd = opt + (112 if struct.unpack_from('<H', d, opt)[0] == 0x20b else 96)
    return struct.unpack_from('<II', d, dd + 4 * 8)[1] > 0


todo, seen = [s + '.sys' for s in SEED], set()
while todo:
    n = todo.pop()
    if n in seen:
        continue
    seen.add(n)
    if n not in files:
        print('%-16s NOT IN 19041 (guest %s)' % (n, guest.get(n, '-')))
        continue
    imp = sorted(i for i in imports(files[n]) if not i.startswith(('api-ms-', 'ext-ms-')))
    g = guest.get(n, '-')
    print('%-16s guest=%-16s emb_sig=%d imports=%s' % (n, g, signed(files[n]), ' '.join(imp)))
    for i in imp:
        if i not in seen and not guest.get(i, '').startswith('10.0') and i not in ('ntoskrnl.exe', 'hal.dll'):
            todo.append(i)
