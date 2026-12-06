r"""Drop the 'Windows signing level required' flag from PspLocateSystemDll (19041 ntoskrnl). Claude, 2026-11-28.

Why: the 10.0 kernel maps ntdll.dll with MmCreateSpecialImageSection(..., flags | 2). Flag 2 makes CI demand a
Windows-level signature; Win7's ntdll is only catalog-signed (SHA1, Win7 nt5.cat) -> C0000428 ->
bugcheck 0x6B (C0000428, 3, 0, 0).
Patch: `or esi,2` (83 CE 02) -> `or esi,0` (83 CE 00), located by a unique byte pattern.

python patch_sysdll.py <in ntoskrnl.exe> <out ntoskrnl.exe>      (re-sign the output afterwards)
"""
import struct
import sys

src, dst = sys.argv[1:3]
d = bytearray(open(src, 'rb').read())
# or esi,2 ; mov [rbp+0Fh],r14 ; mov [rsp+28h],esi ; lea rcx,[rbp+77h] ; mov r9b,0
pat = bytes.fromhex('83ce02 4c89750f 89742428 488d4d77 41b100'.replace(' ', ''))
hits = []
i = d.find(pat)
while i >= 0:
    hits.append(i); i = d.find(pat, i + 1)
assert len(hits) == 1, f'pattern hits: {hits}'
d[hits[0] + 2] = 0x00
print(f'patched or esi,2 -> or esi,0 at file offset {hits[0]:#x}')

# PE checksum
pe = struct.unpack_from('<I', d, 0x3C)[0]
ck = pe + 0x58
struct.pack_into('<I', d, ck, 0)
s = 0
for i in range(0, len(d) - (len(d) % 2), 2):
    if ck <= i < ck + 4:
        continue
    s += d[i] | (d[i + 1] << 8)
    s = (s & 0xFFFF) + (s >> 16)
if len(d) % 2:
    s += d[-1]; s = (s & 0xFFFF) + (s >> 16)
s = (s & 0xFFFF) + (s >> 16)
struct.pack_into('<I', d, ck, (s + len(d)) & 0xFFFFFFFF)
open(dst, 'wb').write(d)
print(f'saved {dst}')
