"""Minimal MSF/PDB TPI parser: yapilarin uye offsetlerini cikarir.

Kullanim: pdb_tpi.py <pdb> <Struct1> [Struct2 ...]
"""
import struct, sys

def read_msf_stream(path, want_stream):
    data = open(path, 'rb').read()
    if data[:0x20] != b'Microsoft C/C++ MSF 7.00\r\n\x1aDS\x00\x00\x00':
        raise ValueError('MSF7 imzasi yok')
    (blk, _free, nblk, dirbytes, _x, blockmap) = struct.unpack_from('<IIIIII', data, 0x20)
    if blk not in (512, 1024, 2048, 4096):
        raise ValueError(f'blok boyu tuhaf: {blk}')
    n_dir_blocks = (dirbytes + blk - 1) // blk
    dir_block_ids = struct.unpack_from(f'<{n_dir_blocks}I', data, blockmap * blk)
    directory = b''.join(data[b * blk:(b + 1) * blk] for b in dir_block_ids)[:dirbytes]
    # directory: numStreams, then sizes, then block lists
    nstreams = struct.unpack_from('<I', directory, 0)[0]
    sizes = struct.unpack_from(f'<{nstreams}I', directory, 4)
    off = 4 + nstreams * 4
    blocks = []
    for s in sizes:
        nb = (s + blk - 1) // blk
        ids = struct.unpack_from(f'<{nb}I', directory, off) if nb else ()
        off += nb * 4
        blocks.append(ids)
    if want_stream >= nstreams:
        raise ValueError(f'stream {want_stream} yok (toplam {nstreams})')
    st = blocks[want_stream]
    d = b''.join(data[b * blk:(b + 1) * blk] for b in st)
    return d[:sizes[want_stream]]

LF_NUM_LEAF = {0x8000: 1, 0x8001: 2, 0x8002: 2, 0x8003: 4, 0x8004: 4,
               0x8005: 4, 0x8006: 8, 0x8007: 10, 0x8008: 16, 0x8009: 8, 0x800A: 8,
               0x800B: 8, 0x800C: 8, 0x800D: 8, 0x800E: 4}

def read_numeric(b, i):
    kind = struct.unpack_from('<H', b, i)[0]
    n = LF_NUM_LEAF.get(kind)
    if n is None:
        return 0, i + 2  # LF_NUMERIC dolaysiz deger
    return struct.unpack_from('<i', b, i + 2)[0] if n <= 4 else 0, i + 2 + n

def parse_tpi(stream):
    hsize = struct.unpack_from('<I', stream, 4)[0]
    if not (0 < hsize < 0x1000):
        raise ValueError(f'TPI HeaderSize tuhaf: {hsize:#x}')
    body = stream[hsize:]
    types = {}   # index -> (kind, name, size, members)
    idx = 0x1000
    i = 0
    n = len(body)
    while i + 2 <= n:
        start = i
        leaf = struct.unpack_from('<H', body, i)[0]
        rlen = struct.unpack_from('<H', body, i + 2)[0]
        i += 4
        rec = body[i:i + rlen]
        i += rlen
        idx += 1
        if leaf in (0x1505, 0x1506):  # LF_STRUCTURE / LF_UNION
            cnt = struct.unpack_from('<H', rec, 0)[0]
            prop, fld, _der, _vs = struct.unpack_from('<IIII', rec, 2)
            j = 2 + 16
            z = rec.index(b'\0', j)
            name = rec[j:z].decode('utf-8', 'replace')
            fwd = bool(prop & 0x80)
            types[idx] = ('struct' if leaf == 0x1505 else 'union', name, cnt, fld if not fwd else None)
        elif leaf == 0x1203:  # LF_FIELDLIST
            members = []
            j = 0
            while j + 2 <= len(rec):
                lf = struct.unpack_from('<H', rec, j)[0]
                j += 2
                try:
                    if lf == 0x150D:  # LF_MEMBER
                        j += 2  # attrs
                        _t = struct.unpack_from('<I', rec, j)[0]; j += 4
                        off, j = read_numeric(rec, j)
                        z = rec.index(b'\0', j)
                        members.append((off, rec[j:z].decode('utf-8', 'replace')))
                        j = z + 1
                        while j % 4: j += 1
                    elif lf == 0x150C:  # LF_STMEMBER
                        j += 6
                        z = rec.index(b'\0', j); j = z + 1
                        while j % 4: j += 1
                    elif lf in (0x1404, 0x1400, 0x1401):  # BCLASS/VBCLASS/IVBCLASS
                        j += 8
                        z = rec.index(b'\0', j); j = z + 1
                        while j % 4: j += 1
                    elif lf == 0x1402:  # FRIENDFN
                        j += 4
                        z = rec.index(b'\0', j); j = z + 1
                        while j % 4: j += 1
                    elif lf == 0x1403:  # LF_INDEX (cont)
                        j += 6
                    elif lf == 0x1413:  # LF_ENUMERATE? not common in fieldlist
                        j += 4
                        z = rec.index(b'\0', j); j = z + 1
                        while j % 4: j += 1
                    else:
                        # bilinmeyen: dur
                        break
                except (struct.error, ValueError):
                    break
            types[idx] = ('fieldlist', None, 0, members)
    _ = start
    return types

def main():
    path = sys.argv[1]
    want = set(sys.argv[2:])
    tpi = parse_tpi(read_msf_stream(path, 2))
    for ti, t in tpi.items():
        if t[1] in want and t[0] != 'fieldlist':
            kind, name, cnt, fld = t
            print(f'== {name} ({kind}) uye sayisi {cnt} ==')
            if fld and fld in tpi and tpi[fld][0] == 'fieldlist':
                for off, mname in tpi[fld][3]:
                    print(f'  {off:#06x} {mname}')

if __name__ == '__main__':
    main()
