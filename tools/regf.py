r"""Minimal read-only registry hive (regf) parser. Claude, 2026-11-26.
(reg load of the Win7 SYSTEM hive fails on this host with "file name too long", so we parse it directly.)

python regf.py <hive> services            # boot/system-start drivers: name start group imagepath
python regf.py <hive> dump <key\path>     # values of one key
"""
import struct, sys

REG_SZ, REG_EXPAND_SZ, REG_BINARY, REG_DWORD, REG_MULTI_SZ = 1, 2, 3, 4, 7


class Hive:
    def __init__(self, path):
        self.d = open(path, 'rb').read()
        assert self.d[:4] == b'regf'
        self.root = struct.unpack_from('<I', self.d, 0x24)[0]

    def cell(self, off):
        return 0x1000 + off + 4  # skip cell size

    def key(self, off):
        o = self.cell(off)
        assert self.d[o:o + 2] == b'nk', hex(off)
        flags, = struct.unpack_from('<H', self.d, o + 2)
        nsub, = struct.unpack_from('<I', self.d, o + 0x14)
        subl, = struct.unpack_from('<I', self.d, o + 0x1c)
        nval, vlist = struct.unpack_from('<II', self.d, o + 0x24)
        nlen, = struct.unpack_from('<H', self.d, o + 0x48)
        raw = self.d[o + 0x4c:o + 0x4c + nlen]
        name = raw.decode('latin1') if flags & 0x20 else raw.decode('utf-16le')
        return dict(name=name, nsub=nsub, subl=subl, nval=nval, vlist=vlist)

    def subkeys(self, k):
        out = []
        def walk(lo):
            o = self.cell(lo)
            sig = self.d[o:o + 2]
            n, = struct.unpack_from('<H', self.d, o + 2)
            if sig in (b'lf', b'lh'):
                out.extend(struct.unpack_from('<I', self.d, o + 4 + 8 * i)[0] for i in range(n))
            elif sig == b'li':
                out.extend(struct.unpack_from('<I', self.d, o + 4 + 4 * i)[0] for i in range(n))
            elif sig == b'ri':
                for i in range(n):
                    walk(struct.unpack_from('<I', self.d, o + 4 + 4 * i)[0])
        if k['nsub'] and k['subl'] != 0xffffffff:
            walk(k['subl'])
        return [self.key(x) for x in out]

    def values(self, k):
        res = {}
        if not k['nval'] or k['vlist'] == 0xffffffff:
            return res
        lo = self.cell(k['vlist'])
        for i in range(k['nval']):
            vo = self.cell(struct.unpack_from('<I', self.d, lo + 4 * i)[0])
            if self.d[vo:vo + 2] != b'vk':
                continue
            nlen, dlen, doff, typ, flags = struct.unpack_from('<HIIIH', self.d, vo + 2)
            raw = self.d[vo + 0x14:vo + 0x14 + nlen]
            name = (raw.decode('latin1') if flags & 1 else raw.decode('utf-16le')) or '(default)'
            inline = dlen & 0x80000000
            dlen &= 0x7fffffff
            if inline:
                data = struct.pack('<I', doff)[:dlen]
            elif dlen > 16344:   # big data (db) - not needed for our purposes
                data = b''
            else:
                data = self.d[self.cell(doff):self.cell(doff) + dlen]
            if typ == REG_DWORD and len(data) >= 4:
                v = struct.unpack_from('<I', data)[0]
            elif typ in (REG_SZ, REG_EXPAND_SZ):
                v = data.decode('utf-16le', 'replace').split('\0')[0]
            elif typ == REG_MULTI_SZ:
                v = [x for x in data.decode('utf-16le', 'replace').split('\0') if x]
            else:
                v = data
            res[name] = v
        return res

    def open(self, path):
        k = self.key(self.root)
        for part in [p for p in path.split('\\') if p]:
            k = next((s for s in self.subkeys(k) if s['name'].lower() == part.lower()), None)
            if k is None:
                raise KeyError(path)
        return k

    def current_controlset(self):
        return 'ControlSet%03d' % self.values(self.open('Select')).get('Current', 1)


def main():
    h = Hive(sys.argv[1])
    if sys.argv[2] == 'services':
        cs = h.current_controlset()
        rows = []
        for s in h.subkeys(h.open(cs + '\\Services')):
            v = h.values(s)
            if v.get('Type', 0) in (1, 2) and v.get('Start', 9) <= 1:
                rows.append((v['Start'], v.get('Group', ''), s['name'], v.get('ImagePath', '')))
        for r in sorted(rows, key=lambda r: (r[0], r[1].lower(), r[2].lower())):
            print('start=%d  %-28s %-20s %s' % r)
    elif sys.argv[2] == 'dump':
        for n, v in h.values(h.open(sys.argv[3])).items():
            print(f'{n} = {v!r}')


if __name__ == '__main__':
    main()
