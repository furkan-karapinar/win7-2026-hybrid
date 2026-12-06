"""Build the 6.1 -> 10.0 syscall map by symbol ADDRESS (robust against COMDAT folding of stubs).
Claude, 2026-11-26.
python ssdt_map.py <ssdt-6.1.tsv> <ntoskrnl10.exe> <pdbdir10> > map.tsv
Output: idx61  name  idx10(-1 if none)  rva10-of-function(0 if none)
"""
import sys, os, ctypes
sys.path.insert(0, os.path.dirname(__file__))
import ssdt

rows61 = [l.rstrip("\n").split("\t") for l in open(sys.argv[1], encoding="utf-8-sig") if l.strip()]
img, pdbdir = os.path.abspath(sys.argv[2]), os.path.abspath(sys.argv[3])
d = open(img, "rb").read()
base, size, secs = ssdt.pe_info(d)
dh, hp = ssdt.dbghelp, ssdt.hp
dh.SymSetOptions(0x2 | 0x40 | 0x800)
dh.SymInitializeW(hp, pdbdir, False)
dh.SymLoadModuleExW.restype = ctypes.c_ulonglong
dh.SymLoadModuleExW(hp, None, img, None, ctypes.c_ulonglong(base), size, None, 0)


def addr(name):
    s = ssdt.SI(); s.SizeOfStruct = 88; s.MaxNameLen = 1000
    return s.Address if dh.SymFromName(hp, name.encode(), ctypes.byref(s)) else 0


tbl = addr("KiServiceTable")
lim = int.from_bytes(d[ssdt.rva2off(secs, addr("KiServiceLimit") - base):][:4], "little")
off = ssdt.rva2off(secs, tbl - base)
fn10 = {}
for i in range(lim):
    fn10.setdefault(base + int.from_bytes(d[off + 4 * i: off + 4 * i + 4], "little"), i)
miss = 0
for idx, name, _ in rows61:
    a = addr(name)
    if not a and name.startswith("Nt"):
        a = addr("Zw" + name[2:]) and 0  # Zw stubs are not table targets; keep 0
    i10 = fn10.get(a, -1)
    if i10 < 0:
        miss += 1
    print("%s\t%s\t%d\t0x%x" % (idx, name, i10, (a - base) if a else 0))
sys.stderr.write("6.1 syscalls without a 10.0 table slot: %d\n" % miss)
