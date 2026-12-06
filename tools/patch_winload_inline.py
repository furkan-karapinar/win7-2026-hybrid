"""winload.exe'ye shim'i MEVCUT .text bolumunu uzatarak enjekte eder (yeni bolum eklemez).

Kullanim: patch_winload_inline.py <winload.exe> <shim.dll> <cikti.exe> <hedef_rva_hex> <patch_len>
"""
import struct, sys

def pe_sections(data):
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    nsec = struct.unpack_from('<H', data, pe + 6)[0]
    opt_size = struct.unpack_from('<H', data, pe + 20)[0]
    sec_off = pe + 24 + opt_size
    out = []
    for i in range(nsec):
        b = sec_off + i * 40
        name = data[b:b + 8].rstrip(b'\0').decode(errors='replace')
        vsz, va, rawsz, raw = struct.unpack_from('<IIII', data, b + 8)
        out.append(dict(name=name, vsz=vsz, va=va, rawsz=rawsz, raw=raw, hdr=b))
    return out

def align(v, a):
    return (v + a - 1) & ~(a - 1)

def export_rva(img, wanted):
    pe = struct.unpack_from('<I', img, 0x3c)[0]
    opt = pe + 24
    magic = struct.unpack_from('<H', img, opt)[0]
    dd = opt + (112 if magic == 0x20b else 96)
    exp_rva = struct.unpack_from('<I', img, dd)[0]
    secs = pe_sections(img)
    def r2o(rva):
        for s in secs:
            if s['va'] <= rva < s['va'] + max(s['vsz'], s['rawsz']):
                return rva - s['va'] + s['raw']
        raise ValueError(hex(rva))
    eo = r2o(exp_rva)
    nnames = struct.unpack_from('<I', img, eo + 24)[0]
    names_rva = struct.unpack_from('<I', img, eo + 32)[0]
    ord_rva = struct.unpack_from('<I', img, eo + 36)[0]
    funcs_rva = struct.unpack_from('<I', img, eo + 28)[0]
    for i in range(nnames):
        nr = struct.unpack_from('<I', img, r2o(names_rva) + i * 4)[0]
        no = r2o(nr)
        if img[no:img.index(b'\0', no)].decode() == wanted:
            ordi = struct.unpack_from('<H', img, r2o(ord_rva) + i * 2)[0]
            return struct.unpack_from('<I', img, r2o(funcs_rva) + ordi * 4)[0]
    raise SystemExit(f'{wanted} export yok')

def pe_checksum(data, opt_off):
    ck_off = opt_off + 64
    data = bytearray(data)
    data[ck_off:ck_off + 4] = b'\0\0\0\0'
    total = 0
    for i in range(0, len(data) - 1, 2):
        total += data[i] | (data[i + 1] << 8)
        total = (total & 0xFFFF) + (total >> 16)
    if len(data) % 2:
        total += data[-1]
        total = (total & 0xFFFF) + (total >> 16)
    total = (total & 0xFFFF) + (total >> 16)
    return (total + len(data)) & 0xFFFFFFFF

def main():
    src, shim_path, dst, target_hex, plen = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4], int(sys.argv[5])
    target_rva = int(target_hex, 16)
    data = bytearray(open(src, 'rb').read())
    shim = bytearray(open(shim_path, 'rb').read())
    entry_rva = export_rva(shim, 'ShimTransform')

    secs = pe_sections(data)
    text = max(secs, key=lambda s: s['va'])  # en son bolum
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    opt = pe + 24
    # yurutulebilir + kod isaretle
    ch = struct.unpack_from('<I', data, text['hdr'] + 36)[0]
    struct.pack_into('<I', data, text['hdr'] + 36, ch | 0x20000020)

    t_off = None
    for s in secs:
        if s['va'] <= target_rva < s['va'] + s['rawsz']:
            t_off = target_rva - s['va'] + s['raw']
            break
    if t_off is None:
        raise SystemExit('hedef section icinde degil')
    orig = bytes(data[t_off:t_off + plen])

    # .text sonuna hizala ve shim+stub'i ekle
    end_off = text['raw'] + text['rawsz']
    if end_off != len(data):
        raise SystemExit('son bolum dosya sonu degil')
    pad = align(len(data), 0x10) - len(data)
    data += b'\0' * pad
    shim_rva = text['va'] + (len(data) - text['raw'])
    data += shim
    stub_rva = text['va'] + (len(data) - text['raw'])
    rel_call = shim_rva + entry_rva - (stub_rva + 5)
    stub = b'\xe8' + struct.pack('<i', rel_call) + b'\x48\x89\xc1' + orig
    stub += b'\xe9' + struct.pack('<i', (target_rva + plen) - (stub_rva + len(stub) + 5))
    data += stub

    new_rawsz = align(len(data) - text['raw'], 0x200)
    data += b'\0' * (new_rawsz - (len(data) - text['raw']))
    struct.pack_into('<I', data, text['hdr'] + 8, new_rawsz)   # VirtualSize
    struct.pack_into('<I', data, text['hdr'] + 16, new_rawsz)  # SizeOfRawData
    struct.pack_into('<I', data, opt + 56, align(text['va'] + new_rawsz, 0x1000))
    data[t_off:t_off + plen] = b'\xe9' + struct.pack('<i', stub_rva - (target_rva + 5)) + b'\x90' * (plen - 5)
    struct.pack_into('<I', data, opt + 64, pe_checksum(data, opt))
    open(dst, 'wb').write(data)
    print(f'OK {dst} stub_rva={stub_rva:#x} shim_rva={shim_rva:#x} text_new_rawsz={new_rawsz:#x}')

if __name__ == '__main__':
    main()
