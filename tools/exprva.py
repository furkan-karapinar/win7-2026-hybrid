"""Print export RVAs of a PE: python -I tools/exprva.py <pe> name [name ...]  (name or #ordinal). Claude, 2026-11-30."""
import struct, sys
d = open(sys.argv[1], 'rb').read()
pe = struct.unpack_from('<I', d, 0x3c)[0]; ns = struct.unpack_from('<H', d, pe + 6)[0]
oh = pe + 24; so = oh + struct.unpack_from('<H', d, pe + 20)[0]
secs = [struct.unpack_from('<8sIIII', d, so + 40 * i) for i in range(ns)]
off = lambda r: next(ro + r - va for n, vs, va, rs, ro in secs if va <= r < va + max(vs, rs))
erva = struct.unpack_from('<I', d, oh + (112 if struct.unpack_from('<H', d, oh)[0] == 0x20b else 96))[0]
e = off(erva); base, nf, nn, af, nt, ot = struct.unpack_from('<6I', d, e + 16)
funcs = [struct.unpack_from('<I', d, off(af) + 4 * i)[0] for i in range(nf)]
names = {}
for i in range(nn):
    nr = struct.unpack_from('<I', d, off(nt) + 4 * i)[0]; o = off(nr)
    names[d[o:d.index(b'\0', o)].decode()] = struct.unpack_from('<H', d, off(ot) + 2 * i)[0]
for q in sys.argv[2:]:
    idx = int(q[1:]) - base if q.startswith('#') else names.get(q)
    print('%-40s %s' % (q, '%x' % funcs[idx] if idx is not None else 'MISSING'))
