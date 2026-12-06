r"""Patch the Win7 winlogon.exe so it statically loads compat\wlumfd (N14). Claude, 2026-11-28.
   python -I patch_winlogon.py <win7 winlogon.exe> <out.exe>
 - renames the import descriptor name "WINSTA.dll" -> "WLUMFD.dll" (same length; wlumfd forwards those imports
   to winsta.dll)
 - clears the bound-import directory (it names WINSTA.dll with stale timestamps)
 - recomputes the PE checksum. The Authenticode signature no longer matches (user-mode image, no UMCI for it).
"""
import struct, sys

OLD, NEW = b'WINSTA.dll\0', b'WLUMFD.dll\0'


def main():
    src, dst = sys.argv[1], sys.argv[2]
    b = bytearray(open(src, 'rb').read())
    pe = struct.unpack_from('<I', b, 0x3c)[0]
    assert b[pe:pe + 4] == b'PE\0\0'
    nsec = struct.unpack_from('<H', b, pe + 6)[0]
    opt = pe + 24
    assert struct.unpack_from('<H', b, opt)[0] == 0x20b, 'PE32+ expected'
    ddir = opt + 112
    secs = [struct.unpack_from('<8sIIII', b, opt + struct.unpack_from('<H', b, pe + 20)[0] + 40 * i)
            for i in range(nsec)]

    def off(rva):
        for _, vsz, va, rsz, raw in secs:
            if va <= rva < va + max(vsz, rsz):
                return rva - va + raw
        raise ValueError(hex(rva))

    imp_rva = struct.unpack_from('<I', b, ddir + 8)[0]
    p, hits = off(imp_rva), 0
    while True:
        oft, ts, fwd, name, ft = struct.unpack_from('<5I', b, p)
        if not name:
            break
        n = off(name)
        if bytes(b[n:n + len(OLD)]).lower() == OLD.lower():
            b[n:n + len(NEW)] = NEW
            struct.pack_into('<II', b, p + 4, 0, 0)   # TimeDateStamp / ForwarderChain: not bound
            hits += 1
        p += 20
    assert hits == 1, 'WINSTA.dll import not found exactly once (%d)' % hits
    struct.pack_into('<II', b, ddir + 11 * 8, 0, 0)    # IMAGE_DIRECTORY_ENTRY_BOUND_IMPORT
    # PE checksum
    ck = opt + 64
    struct.pack_into('<I', b, ck, 0)
    s = 0
    data = bytes(b) + b'\0' * (len(b) & 1)
    for (w,) in struct.iter_unpack('<H', data):
        s += w
        s = (s & 0xffff) + (s >> 16)
    s = (s & 0xffff) + (s >> 16)
    struct.pack_into('<I', b, ck, (s + len(b)) & 0xffffffff)
    open(dst, 'wb').write(b)
    print('patched %s -> %s' % (src, dst))


if __name__ == '__main__':
    main()
