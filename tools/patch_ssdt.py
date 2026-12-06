"""Renumber the 10.0 ntoskrnl native syscall table into Win7 (6.1.7601) order.
Claude, 2026-11-26.

Why: Win7 ntdll.dll issues `syscall` with 6.1 numbers. The 10.0 kernel numbers them differently.
Instead of touching userland we permute the kernel's own table:
  new slot i (0..400)   = 10.0 function that the 6.1 syscall #i maps to (reports/ssdt-map-6.1-to-19041.tsv)
  new slots 401..       = remaining 10.0-only syscalls (so kernel-internal Zw* calls still work)
  KiArgumentTable is permuted the same way, and every Zw* stub's `mov eax, imm32` is renumbered.
Slots with no 10.0 equivalent point at a function that returns STATUS_NOT_IMPLEMENTED.

python patch_ssdt.py <in ntoskrnl.exe> <pdbdir> <map.tsv> <out ntoskrnl.exe>
"""
import ctypes, os, struct, sys
sys.path.insert(0, os.path.dirname(__file__))
import ssdt

src, pdbdir, mapf, dst = sys.argv[1:5]
img = os.path.abspath(src)
d = bytearray(open(img, "rb").read())
base, size, secs = ssdt.pe_info(bytes(d))
dh, hp = ssdt.dbghelp, ssdt.hp
dh.SymSetOptions(0x2 | 0x40 | 0x800)
dh.SymInitializeW(hp, os.path.abspath(pdbdir), False)
dh.SymLoadModuleExW.restype = ctypes.c_ulonglong
assert dh.SymLoadModuleExW(hp, None, img, None, ctypes.c_ulonglong(base), size, None, 0)


def sym(name):
    s = ssdt.SI(); s.SizeOfStruct = 88; s.MaxNameLen = 1000
    if not dh.SymFromName(hp, name.encode(), ctypes.byref(s)):
        raise KeyError(name)
    return s.Address - base


def off(rva):
    return ssdt.rva2off(secs, rva)


tbl, limv, argt = sym("KiServiceTable"), sym("KiServiceLimit"), sym("KiArgumentTable")
n10 = struct.unpack_from("<I", d, off(limv))[0]
old_fn = [struct.unpack_from("<I", d, off(tbl) + 4 * i)[0] for i in range(n10)]
old_arg = [d[off(argt) + i] for i in range(n10)]
idx_of_fn = {}
for i, f in enumerate(old_fn):
    idx_of_fn.setdefault(f, i)

# STATUS_NOT_IMPLEMENTED stub: find `mov eax,0C0000002h ; ret` that starts a symbol
text = [s for s in secs if s[0] <= sym("KiSystemCall64") < s[0] + s[1]][0]
pat = bytes.fromhex("B8020000C0C3")
stub = None
p = text[2]
while True:
    p = bytes(d).find(pat, p, text[2] + text[3])
    if p < 0:
        break
    rva = text[0] + (p - text[2])
    s = ssdt.SI(); s.SizeOfStruct = 88; s.MaxNameLen = 1000
    disp = ctypes.c_ulonglong()
    if dh.SymFromAddr(hp, ctypes.c_ulonglong(base + rva), ctypes.byref(disp), ctypes.byref(s)) and disp.value == 0:
        stub = rva
        sys.stderr.write("not-implemented stub: %s @0x%x\n" % (s.Name.decode(), rva))
        break
    p += 1
assert stub, "no STATUS_NOT_IMPLEMENTED stub found"

rows = [l.rstrip("\n").split("\t") for l in open(mapf, encoding="utf-8-sig") if l.strip()]
new_from_old = {}          # 10.0 index -> new index
new_fn, new_arg = [], []
for idx61, name, i10, _ in rows:
    assert int(idx61) == len(new_fn)
    i10 = int(i10)
    if i10 >= 0:
        new_fn.append(old_fn[i10]); new_arg.append(old_arg[i10])
        new_from_old.setdefault(i10, int(idx61))
    else:
        new_fn.append(stub); new_arg.append(0)
        sys.stderr.write("slot %s %s -> NOT_IMPLEMENTED\n" % (idx61, name))
slot_of_fn = {}
for i, f in enumerate(new_fn):
    slot_of_fn.setdefault(f, i)
for i10 in range(n10):
    if i10 in new_from_old:
        continue
    f = old_fn[i10]
    if f in slot_of_fn:  # same (possibly COMDAT-folded) function already has a slot
        new_from_old[i10] = slot_of_fn[f]
        continue
    new_from_old[i10] = slot_of_fn[f] = len(new_fn)
    new_fn.append(f); new_arg.append(old_arg[i10])
assert len(new_fn) <= n10, "table grew: %d > %d" % (len(new_fn), n10)
while len(new_fn) < n10:  # pad with the stub so the limit stays valid
    new_fn.append(stub); new_arg.append(0)

for i in range(n10):
    struct.pack_into("<I", d, off(tbl) + 4 * i, new_fn[i])
    d[off(argt) + i] = new_arg[i]

# Renumber Zw* stubs: pattern `B8 imm32 E9 rel32` where the jmp lands on KiServiceInternal
ksi = sym("KiServiceInternal")
patched = 0
p = text[2]
end = text[2] + text[3]
while True:
    p = bytes(d).find(b"\xB8", p, end)
    if p < 0 or p + 10 > end:
        break
    if d[p + 5] == 0xE9:
        imm = struct.unpack_from("<I", d, p + 1)[0]
        rel = struct.unpack_from("<i", d, p + 6)[0]
        tgt = text[0] + (p + 10 - text[2]) + rel
        if tgt == ksi and imm < n10:
            struct.pack_into("<I", d, p + 1, new_from_old[imm])
            patched += 1
            p += 10
            continue
    p += 1
sys.stderr.write("Zw stubs renumbered: %d (table %d entries)\n" % (patched, n10))

# PE checksum
pe = struct.unpack_from("<I", d, 0x3C)[0]
ck_off = pe + 24 + 64
struct.pack_into("<I", d, ck_off, 0)
s = 0
for i in range(0, len(d) - len(d) % 2, 2):
    s += d[i] | (d[i + 1] << 8)
    s = (s & 0xFFFF) + (s >> 16)
if len(d) % 2:
    s += d[-1]; s = (s & 0xFFFF) + (s >> 16)
s = (s & 0xFFFF) + (s >> 16)
struct.pack_into("<I", d, ck_off, (s + len(d)) & 0xFFFFFFFF)
open(dst, "wb").write(d)
sys.stderr.write("written %s\n" % dst)
