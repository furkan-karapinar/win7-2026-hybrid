"""winload.exe'ye shim enjekte eder.

Yontem: .shim bolumu eklenir; bolum sonuna stub yazilir:
    call ShimTransform ; mov rcx,rax ; <orijinal ilk 5 bayt> ; jmp <orig+5>
Cagri yerine (OslArchTransferToKernel girisi) `jmp stub` yazilir.

Kullanim: patch_winload.py <winload.exe> <shim.dll> <cikti.exe> <hedef_rva_hex>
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
    """PE basligi checksum'ini hesaplar (CheckSum alani hariç)."""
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
    src, shim_path, dst, target_hex = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
    patch_len = int(sys.argv[5]) if len(sys.argv) > 5 else 5
    target_rva = int(target_hex, 16)
    data = bytearray(open(src, 'rb').read())
    shim = bytearray(open(shim_path, 'rb').read())
    entry_rva = export_rva(shim, 'ShimTransform')

    secs = pe_sections(data)
    last = max(secs, key=lambda s: s['va'])
    new_va = align(last['va'] + max(last['vsz'], last['rawsz']), 0x1000)
    new_raw = align(len(data), 0x200)
    data += b'\0' * (new_raw - len(data))

    # hedef dosya offseti
    t_off = None
    for s in secs:
        if s['va'] <= target_rva < s['va'] + s['rawsz']:
            t_off = target_rva - s['va'] + s['raw']
            break
    if t_off is None:
        raise SystemExit('hedef rva bir section icinde degil')
    orig5 = bytes(data[t_off:t_off + patch_len])

    # stub: call Transform ; mov rcx,rax ; <orijinal baytlar> ; jmp orig+len
    stub_off_in_sec = align(len(shim), 0x10)
    stub_rva = new_va + stub_off_in_sec
    rel_call = (new_va + entry_rva) - (stub_rva + 5)
    stub = bytearray(b'\xe8' + struct.pack('<i', rel_call) + b'\x48\x89\xc1' + orig5)
    rel_jmp = (target_rva + patch_len) - (stub_rva + len(stub) + 5)
    stub += b'\xe9' + struct.pack('<i', rel_jmp)
    shim += b'\0' * (stub_off_in_sec - len(shim)) + stub

    # section header
    pe_h = struct.unpack_from('<I', data, 0x3c)[0]
    nsec = struct.unpack_from('<H', data, pe_h + 6)[0]
    opt_size = struct.unpack_from('<H', data, pe_h + 20)[0]
    hdr_off = pe_h + 24 + opt_size + nsec * 40
    if bytes(data[hdr_off:hdr_off + 8]).strip(b'\0'):
        raise SystemExit('section header yeri dolu')
    struct.pack_into('<8sIIIIIIHHI', data, hdr_off, b'.shim\0\0\0', len(shim), new_va,
                     len(shim), new_raw, 0, 0, 0, 0, 0xE0000020)
    struct.pack_into('<H', data, pe_h + 6, nsec + 1)
    opt = pe_h + 24
    struct.pack_into('<I', data, opt + 56, align(new_va + len(shim), 0x1000))  # SizeOfImage
    data += shim

    # cagri yerini jmp stub yap (kalan baytlar NOP)
    rel = stub_rva - (target_rva + 5)
    patch = b'\xe9' + struct.pack('<i', rel) + b'\x90' * (patch_len - 5)
    data[t_off:t_off + patch_len] = patch

    # PE checksum guncelle
    ck = pe_checksum(data, opt)
    struct.pack_into('<I', data, opt + 64, ck)
    open(dst, 'wb').write(data)
    print(f'OK {dst}\n  .shim rva {new_va:#x} boyut {len(shim):#x}\n  stub rva {stub_rva:#x}\n  orig5 {orig5.hex()}\n  patch @ {target_rva:#x}')

if __name__ == '__main__':
    main()
