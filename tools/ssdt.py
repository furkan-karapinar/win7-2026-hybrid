"""Dump the native syscall table (KiServiceTable) of an x64 ntoskrnl with names from its PDB.
Claude, 2026-11-26.

python ssdt.py <ntoskrnl.exe> <dir-with-ntkrnlmp.pdb>  > out.tsv
Output: index<TAB>name<TAB>stack-arg-count<TAB>rva
"""
import ctypes, ctypes.wintypes as wt, os, struct, sys

dbghelp = ctypes.WinDLL("dbghelp.dll")
k32 = ctypes.WinDLL("kernel32.dll")
hp = ctypes.c_void_p(k32.GetCurrentProcess())


class SI(ctypes.Structure):
    _fields_ = [("SizeOfStruct", wt.ULONG), ("TypeIndex", wt.ULONG), ("Reserved", ctypes.c_ulonglong * 2),
                ("Index", wt.ULONG), ("Size", wt.ULONG), ("ModBase", ctypes.c_ulonglong), ("Flags", wt.ULONG),
                ("Value", ctypes.c_ulonglong), ("Address", ctypes.c_ulonglong), ("Register", wt.ULONG),
                ("Scope", wt.ULONG), ("Tag", wt.ULONG), ("NameLen", wt.ULONG), ("MaxNameLen", wt.ULONG),
                ("Name", ctypes.c_char * 1024)]


def pe_info(d):
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    nsec = struct.unpack_from("<H", d, pe + 6)[0]
    opt = pe + 24
    base = struct.unpack_from("<Q", d, opt + 24)[0]
    size = struct.unpack_from("<I", d, opt + 56)[0]
    sec = opt + struct.unpack_from("<H", d, pe + 20)[0]
    secs = []
    for i in range(nsec):
        o = sec + 40 * i
        va, vsz = struct.unpack_from("<II", d, o + 12)[1], struct.unpack_from("<I", d, o + 8)[0]
        raw, rawp = struct.unpack_from("<II", d, o + 16)
        secs.append((struct.unpack_from("<I", d, o + 12)[0], vsz, rawp, raw))
    return base, size, secs


def rva2off(secs, rva):
    for va, vsz, rawp, raw in secs:
        if va <= rva < va + max(vsz, raw):
            return rawp + (rva - va)
    raise ValueError(hex(rva))


def main():
    img, pdbdir = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])
    d = open(img, "rb").read()
    base, size, secs = pe_info(d)
    dbghelp.SymSetOptions(0x2 | 0x40 | 0x800)
    dbghelp.SymInitializeW(hp, pdbdir, False)
    dbghelp.SymLoadModuleExW.restype = ctypes.c_ulonglong
    mb = dbghelp.SymLoadModuleExW(hp, None, img, None, ctypes.c_ulonglong(base), size, None, 0)
    if not mb:
        sys.exit("SymLoadModuleExW failed")

    def addr(name):
        s = SI(); s.SizeOfStruct = 88; s.MaxNameLen = 1000
        if not dbghelp.SymFromName(hp, name.encode(), ctypes.byref(s)):
            sys.exit("symbol not found: " + name)
        return s.Address

    def name_at(a):
        s = SI(); s.SizeOfStruct = 88; s.MaxNameLen = 1000
        disp = ctypes.c_ulonglong()
        if dbghelp.SymFromAddr(hp, ctypes.c_ulonglong(a), ctypes.byref(disp), ctypes.byref(s)):
            n = s.Name.decode()
            return n if disp.value == 0 else "%s+0x%x" % (n, disp.value)
        return "?"

    tbl = addr("KiServiceTable")
    lim = struct.unpack_from("<I", d, rva2off(secs, addr("KiServiceLimit") - base))[0]
    off = rva2off(secs, tbl - base)
    first = struct.unpack_from("<Q", d, off)[0]
    wide = base <= first < base + size
    cands = []
    if wide:  # 6.1: absolute 64-bit VAs, compacted at boot (KeCompactServiceTable)
        cands.append(("va64", lambda i: struct.unpack_from("<Q", d, off + 8 * i)[0]))
    else:     # 10.0: 32-bit entries already on disk
        cands.append(("rva32", lambda i: base + struct.unpack_from("<I", d, off + 4 * i)[0]))
        cands.append(("rel>>4", lambda i: tbl + (struct.unpack_from("<i", d, off + 4 * i)[0] >> 4)))
    best = min(cands, key=lambda c: sum(name_at(c[1](i)) == "?" or "+0x" in name_at(c[1](i)) for i in range(0, lim, 25)))
    sys.stderr.write("table format: %s\n" % best[0])
    for i in range(lim):
        fn = best[1](i)
        print("%d\t%s\t0x%x" % (i, name_at(fn), fn - base))


if __name__ == "__main__":
    main()


