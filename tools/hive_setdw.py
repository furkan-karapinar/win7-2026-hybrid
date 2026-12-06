r"""Set DWORD values in an offline hive with offreg and save it as <hive>.new. Claude, 2026-11-30.
python -I hive_setdw.py <hive> <out> <key\path> <name>=<value> [<key\path> <name>=<value> ...]
Key paths are relative to the hive root; 'CurrentControlSet' is mapped through Select\Current."""
import ctypes as C
import struct
import sys
from ctypes import wintypes as W

off = C.WinDLL(r'C:\Windows\System32\offreg.dll')
H = C.c_void_p
h = H()
r = off.OROpenHive(C.c_wchar_p(sys.argv[1]), C.byref(h))
assert r == 0, f'OROpenHive {r}'


def cur():
    k = H()
    assert off.OROpenKey(h, C.c_wchar_p('Select'), C.byref(k)) == 0
    b = (C.c_ubyte * 4)(); n = W.DWORD(4); t = W.DWORD()
    assert off.ORGetValue(k, None, C.c_wchar_p('Current'), C.byref(t), b, C.byref(n)) == 0
    off.ORCloseKey(k)
    return struct.unpack('<I', bytes(b))[0]


args = sys.argv[3:]
for i in range(0, len(args), 2):
    path = args[i].replace('CurrentControlSet', 'ControlSet%03d' % cur())
    name, val = args[i + 1].split('=')
    k = H()
    r = off.ORCreateKey(h, C.c_wchar_p(path), None, 0, None, C.byref(k), None)
    assert r == 0, f'ORCreateKey {path} {r}'
    data = struct.pack('<I', int(val, 0))
    r = off.ORSetValue(k, C.c_wchar_p(name), 4, data, 4)
    assert r == 0, f'ORSetValue {name} {r}'
    off.ORCloseKey(k)
    print(f'{path}\\{name} = {int(val, 0):#x}')
r = off.ORSaveHive(h, C.c_wchar_p(sys.argv[2]), 6, 1)
assert r == 0, f'ORSaveHive {r}'
off.ORCloseHive(h)
print('saved', sys.argv[2])
