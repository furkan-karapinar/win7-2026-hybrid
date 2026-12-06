r"""Rename static import DLL names in a PE (same length only), so the image binds to a compat forwarder DLL.
Claude, 2026-11-28.
   python -I patch_import.py <in.exe/dll> <out> OLD.dll=NEW.dll [OLD=NEW ...] [wstr:OLD=NEW ...]
 - renames matching import and delay-import descriptor names (case-insensitive match, NEW written as given)
 - wstr:OLD=NEW (any lengths): every x64 RIP-relative `lea reg,[L"OLD"]` is pointed at a new L"NEW" written into
   int3 padding of the code section (bn102: Win7 comctl32 v6 GetModuleHandleW(L"LPK") -> L"GDI32", as 19041 does)
 - clears the bound-import directory (stale names/timestamps)
 - recomputes the PE checksum. The Authenticode/catalog signature no longer matches: only for images that no
   protected process loads (no UMCI for them); kernel code integrity is untouched.
Exit code 2 when none of the names is imported (nothing written).
"""
import struct, sys


def wstr(b, secs, o, n):
    """Re-point RIP-relative lea instructions that load L"o" to a fresh L"n" in code-section int3 padding."""
    want = o.encode('utf-16-le') + b'\0\0'
    rvas = set()
    i = b.find(want)
    while i >= 0:
        if i % 2 == 0:
            for vsz, va, rsz, raw in secs:
                if raw <= i < raw + rsz:
                    rvas.add(i - raw + va)
        i = b.find(want, i + 1)
    vsz, va, rsz, raw = secs[0]                            # .text
    fixes = []
    for j in range(raw, raw + min(vsz, rsz) - 7):
        if b[j] in (0x48, 0x4c) and b[j + 1] == 0x8d and (b[j + 2] & 0xc7) == 0x05:
            if j - raw + va + 7 + struct.unpack_from('<i', b, j + 3)[0] in rvas:
                fixes.append(j)
    if not fixes:
        return []
    new = n.encode('utf-16-le') + b'\0\0'
    k = b.find(b'\xcc' * (len(new) + 4), raw, raw + rsz)
    if k < 0 and len(new) == len(want):
        # N18 Faz C.8b (Win7 shell32: no int3 run long enough): same length -> overwrite L"OLD" in place, but only
        # if nothing else can reach it - no absolute pointer (reloc'd VA) to it anywhere in the image; every lea to
        # it is in `fixes` anyway (all of them would be re-pointed).
        pe = struct.unpack_from('<I', b, 0x3c)[0]
        ib = struct.unpack_from('<Q', b, pe + 24 + 24)[0]
        for r in rvas:
            assert b.find(struct.pack('<Q', ib + r)) < 0, 'L"%s" at rva %x has an absolute reference' % (o, r)
        for r in rvas:
            for vsz2, va2, rsz2, raw2 in secs:
                if va2 <= r < va2 + rsz2:
                    b[r - va2 + raw2:r - va2 + raw2 + len(new)] = new
        return ['L"%s"->L"%s" in place x%d strings (%d lea)' % (o, n, len(rvas), len(fixes))]
    assert k >= 0, 'no int3 padding for the new string'
    k += 2 + (k & 1)                                       # keep a cc before it, 2-byte aligned
    b[k:k + len(new)] = new
    for j in fixes:
        struct.pack_into('<i', b, j + 3, (k - raw + va) - (j - raw + va + 7))
    return ['L"%s"->L"%s" x%d' % (o, n, len(fixes))]


def patch(b, pairs, wpairs=()):
    pe = struct.unpack_from('<I', b, 0x3c)[0]
    assert b[pe:pe + 4] == b'PE\0\0'
    nsec = struct.unpack_from('<H', b, pe + 6)[0]
    opt = pe + 24
    pe64 = struct.unpack_from('<H', b, opt)[0] == 0x20b
    ddir = opt + (112 if pe64 else 96)
    so = opt + struct.unpack_from('<H', b, pe + 20)[0]
    secs = [struct.unpack_from('<IIII', b, so + 40 * i + 8) for i in range(nsec)]

    def off(rva):
        for vsz, va, rsz, raw in secs:
            if va <= rva < va + max(vsz, rsz):
                return rva - va + raw
        raise ValueError(hex(rva))

    hits = []
    p = off(struct.unpack_from('<I', b, ddir + 8)[0])
    while True:
        name = struct.unpack_from('<5I', b, p)[3]
        if not name:
            break
        n = off(name)
        cur = bytes(b[n:b.index(b'\0', n)])
        for old, new in pairs:
            if cur.lower() == old.lower():
                b[n:n + len(new)] = new
                struct.pack_into('<II', b, p + 4, 0, 0)    # not bound
                hits.append(cur.decode())
        p += 20
    # delay-load descriptors (N16n: themeui/userinit import uxtheme/dwmapi ordinals delay-loaded); x64 attr=1 (RVAs)
    drva = struct.unpack_from('<I', b, ddir + 13 * 8)[0]
    p = off(drva) if drva else None
    while p is not None:
        attr, name = struct.unpack_from('<II', b, p)
        if not name:
            break
        n = off(name if attr & 1 else name - struct.unpack_from('<Q' if pe64 else '<I', b, opt + 24)[0])
        cur = bytes(b[n:b.index(b'\0', n)])
        for old, new in pairs:
            if cur.lower() == old.lower():
                b[n:n + len(new)] = new
                hits.append(cur.decode() + '(delay)')
        p += 32
    for o, n in wpairs:
        hits += wstr(b, secs, o, n)
    if not hits:
        return hits
    struct.pack_into('<II', b, ddir + 11 * 8, 0, 0)       # IMAGE_DIRECTORY_ENTRY_BOUND_IMPORT
    ck = opt + 64
    struct.pack_into('<I', b, ck, 0)
    s = 0
    for (w,) in struct.iter_unpack('<H', bytes(b) + b'\0' * (len(b) & 1)):
        s += w
        s = (s & 0xffff) + (s >> 16)
    s = (s & 0xffff) + (s >> 16)
    struct.pack_into('<I', b, ck, (s + len(b)) & 0xffffffff)
    return hits


def main():
    src, dst = sys.argv[1], sys.argv[2]
    pairs, wpairs = [], []
    for a in sys.argv[3:]:
        if a.startswith('wstr:'):
            wpairs.append(tuple(a[5:].split('=')))
            continue
        o, n = a.split('=')
        assert len(o) == len(n), 'same length required: %s %s' % (o, n)
        pairs.append((o.encode(), n.encode()))
    b = bytearray(open(src, 'rb').read())
    hits = patch(b, pairs, wpairs)
    if not hits:
        print('%s: no matching import' % src)
        sys.exit(2)
    open(dst, 'wb').write(b)
    print('%s: %s' % (dst, ', '.join(hits)))


if __name__ == '__main__':
    main()
