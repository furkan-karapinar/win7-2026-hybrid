r"""Dump an apisetschema.dll (.apiset section, schema v6) as contract -> host(s). Claude, 2026-11-28.
python -I apiset_dump.py <apisetschema.dll> [substring ...]
"""
import struct, sys
d = open(sys.argv[1], 'rb').read()
pe = struct.unpack_from('<I', d, 0x3C)[0]
nsec = struct.unpack_from('<H', d, pe + 6)[0]; so = pe + 24 + struct.unpack_from('<H', d, pe + 20)[0]
for i in range(nsec):
    name, vs, va, rs, raw = struct.unpack_from('<8sIIII', d, so + 40 * i)
    if name.rstrip(b'\0') == b'.apiset': base = raw
s = d[base:]
ver, size, flags, count, eoff, hoff, mult = struct.unpack_from('<7I', s, 0)
assert ver == 6, ver
def u(o, n): return s[o:o + n].decode('utf-16-le')
filt = [a.lower() for a in sys.argv[2:]]
for i in range(count):
    fl, no, nl, hl, vo, vc = struct.unpack_from('<6I', s, eoff + 24 * i)
    name = u(no, nl)
    if filt and not any(f in name.lower() for f in filt): continue
    hosts = []
    for j in range(vc):
        f2, ino, inl, vno, vnl = struct.unpack_from('<5I', s, vo + 20 * j)
        hosts.append((u(ino, inl) + '->' if inl else '') + u(vno, vnl))
    print(f'{name:55s} {", ".join(hosts)}')
