"""PE debug dizininden RSDS PDB GUID+Age cikarir (x64 PE, COFF)."""
import struct, sys, os

def pdb_info(path):
    with open(path, 'rb') as f:
        data = f.read()
    e_lfanew = struct.unpack_from('<I', data, 0x3C)[0]
    # COFF header at e_lfanew+4 (after PE\0\0 sig)
    nsec = struct.unpack_from('<H', data, e_lfanew + 6)[0]
    opt_size = struct.unpack_from('<H', data, e_lfanew + 20)[0]
    opt_off = e_lfanew + 24
    magic = struct.unpack_from('<H', data, opt_off)[0]
    assert magic in (0x20b, 0x10b), hex(magic)
    dd_off = opt_off + (0x70 if magic == 0x20b else 0x60)
    # Debug directory = data directory index 6
    dd_rva, dd_size = struct.unpack_from('<II', data, dd_off + 6 * 8)
    if not dd_rva:
        return None
    # section table to map RVA->file offset
    sec_off = opt_off + opt_size
    secs = []
    for i in range(nsec):
        base = sec_off + i * 40
        va = struct.unpack_from('<I', data, base + 12)[0]
        vsz = struct.unpack_from('<I', data, base + 8)[0]
        raw = struct.unpack_from('<I', data, base + 20)[0]
        secs.append((va, vsz, raw))
    def r2o(rva):
        for va, vsz, raw in secs:
            if va <= rva < va + vsz:
                return rva - va + raw
        raise ValueError(f'rva {rva:#x} yok')
    off = r2o(dd_rva)
    n = dd_size // 28
    for i in range(n):
        e = off + i * 28
        typ = struct.unpack_from('<I', data, e + 12)[0]
        if typ != 2:  # IMAGE_DEBUG_TYPE_CODEVIEW
            continue
        size = struct.unpack_from('<I', data, e + 16)[0]
        fo = struct.unpack_from('<I', data, e + 24)[0]  # PointerToRawData (dosya offset'i)
        cv = data[fo: fo + size]
        assert cv[:4] == b'RSDS', cv[:4]
        guid = cv[4:20]
        age = struct.unpack_from('<I', cv[20:24])[0]
        name = cv[24:].split(b'\0')[0].decode()
        g = guid.hex().upper()
        guidd = (g[6:8]+g[4:6]+g[2:4]+g[0:2] + g[10:12]+g[8:10] + g[14:16]+g[12:14] + g[16:])
        return name, guidd, age
    return None

for p in sys.argv[1:]:
    info = pdb_info(p)
    if info:
        name, guid, age = info
        print(f"{os.path.basename(p)}|{name}|{guid}|{age}|https://msdl.microsoft.com/download/symbols/{name}/{guid}{age}/{name}")
    else:
        print(f"{os.path.basename(p)}|PDB yok")
