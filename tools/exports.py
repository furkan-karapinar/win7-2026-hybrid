"""PE export tablosu parser + iki ntoskrnl arasinda delta raporu."""
import struct, sys

def load(path):
    with open(path, 'rb') as f:
        return f.read()

def r2o(data, secs, rva):
    for va, vsz, raw in secs:
        if va <= rva < va + vsz:
            return rva - va + raw
    raise ValueError(f'rva {rva:#x} yok')

def exports(path):
    data = load(path)
    e_lfanew = struct.unpack_from('<I', data, 0x3C)[0]
    nsec = struct.unpack_from('<H', data, e_lfanew + 6)[0]
    opt_size = struct.unpack_from('<H', data, e_lfanew + 20)[0]
    opt_off = e_lfanew + 24
    sec_off = opt_off + opt_size
    secs = []
    for i in range(nsec):
        base = sec_off + i * 40
        vsz = struct.unpack_from('<I', data, base + 8)[0]
        va = struct.unpack_from('<I', data, base + 12)[0]
        raw = struct.unpack_from('<I', data, base + 20)[0]
        secs.append((va, vsz, raw))
    exp_rva, exp_size = struct.unpack_from('<II', data, opt_off + (0x70 if struct.unpack_from('<H', data, opt_off)[0] == 0x20b else 0x60) + 0)
    # export dir is data directory index 0 (right after opt header start+112 for PE32+)
    dd_off = opt_off + 112  # PE32+ data directory start
    exp_rva, exp_size = struct.unpack_from('<II', data, dd_off)
    if not exp_rva:
        return {}
    eo = r2o(data, secs, exp_rva)
    nnames = struct.unpack_from('<I', data, eo + 24)[0]
    names_rva = struct.unpack_from('<I', data, eo + 32)[0]
    ord_rva = struct.unpack_from('<I', data, eo + 36)[0]
    names_off = r2o(data, secs, names_rva)
    out = {}
    for i in range(nnames):
        nrva = struct.unpack_from('<I', data, names_off + i * 4)[0]
        no = r2o(data, secs, nrva)
        end = data.index(b'\0', no)
        out[data[no:end].decode()] = i
    return out

if __name__ == '__main__':
    old = exports(sys.argv[1])
    new = exports(sys.argv[2])
    only_old = sorted(set(old) - set(new))
    only_new = sorted(set(new) - set(old))
    common = sorted(set(old) & set(new))
    print(f"6.1 export sayisi: {len(old)} | 19041 export sayisi: {len(new)} | ortak: {len(common)}")
    print(f"\n== 6.1'de olup 19041'de YOK ({len(only_old)}) ==")
    for n in only_old: print(n)
    print(f"\n== 19041'de yeni ({len(only_new)}) ==")
    for n in only_new: print(n)
