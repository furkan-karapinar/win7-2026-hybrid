"""PE import tablosu listesi: Kullanim: imports.py <exe> [dll-regex]"""
import struct, sys, re

def imports(path):
    data = open(path, 'rb').read()
    e_lfanew = struct.unpack_from('<I', data, 0x3C)[0]
    nsec = struct.unpack_from('<H', data, e_lfanew + 6)[0]
    opt_size = struct.unpack_from('<H', data, e_lfanew + 20)[0]
    opt_off = e_lfanew + 24
    magic = struct.unpack_from('<H', data, opt_off)[0]
    dd_off = opt_off + (112 if magic == 0x20b else 96)
    imp_rva = struct.unpack_from('<I', data, dd_off + 8)[0]  # index 1 = import
    if not imp_rva:
        return {}
    secs = []
    sec_off = opt_off + opt_size
    for i in range(nsec):
        base = sec_off + i * 40
        vsz = struct.unpack_from('<I', data, base + 8)[0]
        va = struct.unpack_from('<I', data, base + 12)[0]
        raw = struct.unpack_from('<I', data, base + 20)[0]
        secs.append((va, vsz, raw))
    def r2o(rva):
        for va, vsz, raw in secs:
            if va <= rva < va + vsz:
                return rva - va + raw
        raise ValueError(f'rva {rva:#x}')
    out = {}
    o = r2o(imp_rva)
    while True:
        oft, tds, fwd, name_rva, ft = struct.unpack_from('<IIIII', data, o)
        if name_rva == 0:
            break
        no = r2o(name_rva)
        dll = data[no:data.index(b'\0', no)].decode()
        funcs = []
        t = r2o(oft if oft else ft)
        while True:
            th = struct.unpack_from('<I', data, t)[0]
            if th == 0:
                break
            if th & 0x80000000:
                funcs.append(f'#{th & 0xffff}')
            else:
                fo = r2o(th & 0x7fffffff)
                funcs.append(data[fo + 2:data.index(b'\0', fo + 2)].decode())
            t += 4
        out[dll] = funcs
        o += 20
    return out

if __name__ == '__main__':
    imps = imports(sys.argv[1])
    filt = re.compile(sys.argv[2], re.I) if len(sys.argv) > 2 else None
    for dll, funcs in imps.items():
        if filt and not filt.search(dll):
            continue
        print(f'== {dll} ({len(funcs)}) ==')
        for f in funcs:
            print(f'  {f}')
