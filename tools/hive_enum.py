r"""List Enum buses/devices and setup status keys of an offline SYSTEM hive (offreg). Claude, 2026-11-27.
python -I hive_enum.py <SYSTEM hive>"""
import ctypes as C
import sys
from ctypes import wintypes as W

off = C.WinDLL(r'C:\Windows\System32\offreg.dll')
H = C.c_void_p
h = H()
assert off.OROpenHive(C.c_wchar_p(sys.argv[1]), C.byref(h)) == 0


def sub(path):
    k = H()
    if off.OROpenKey(h, C.c_wchar_p(path), C.byref(k)):
        return None
    out = []; j = 0
    while True:
        b = C.create_unicode_buffer(512); n = W.DWORD(512)
        if off.OREnumKey(k, j, b, C.byref(n), None, None, None):
            break
        out.append(b.value); j += 1
    return out


def vals(path):
    k = H()
    if off.OROpenKey(h, C.c_wchar_p(path), C.byref(k)):
        return None
    out = {}; i = 0
    while True:
        nm = C.create_unicode_buffer(512); nl = W.DWORD(512); t = W.DWORD(); d = W.DWORD(); dl = W.DWORD(4)
        r = off.OREnumValue(k, i, nm, C.byref(nl), C.byref(t), C.byref(d), C.byref(dl))
        if r == 259:
            break
        out[nm.value] = d.value if t.value == 4 else f'type{t.value}'
        i += 1
    return out


for bus in sub(r'ControlSet001\Enum') or []:
    devs = sub('ControlSet001\\Enum\\' + bus) or []
    print(bus, len(devs), devs[:8])
for s in ('Setup\\Status\\SysprepStatus', 'Setup\\Status\\ChildCompletion', 'Setup'):
    print(s, vals(s))
