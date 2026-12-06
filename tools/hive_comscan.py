r"""N17: list the registry keys an offline SOFTWARE hive holds for a set of DLLs, as hive_copy.py key arguments:
  Classes\CLSID\{x}           InProcServer32 points at one of the DLLs
  Classes\Interface\{iid}     ProxyStubClsid32 is one of those CLSIDs
  Microsoft\WindowsRuntime\ActivatableClassId\<name>   DllPath is one of the DLLs
Claude, 2026-11-30.
python -I hive_comscan.py <SOFTWARE hive> dll [dll ...]   -> one key per line on stdout
"""
import ctypes as C, os, sys
from ctypes import wintypes as W
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hive_copy as hc

WINRT_ONLY = len(sys.argv) > 2 and sys.argv[2] == '--winrt'   # only ActivatableClassId (e.g. combase-hosted classes,
if WINRT_ONLY:                                                  # whose Win7 COM CLSIDs must stay on ole32)
    del sys.argv[2]
h = hc.open_hive(sys.argv[1]); dlls = {d.lower() for d in sys.argv[2:]}


def subkeys(k):
    j = 0
    while True:
        name = C.create_unicode_buffer(512); nl = W.DWORD(512)
        if hc.off.OREnumKey(k, j, name, C.byref(nl), None, None, None) != 0:
            return
        yield name.value; j += 1


def val(k, name):
    t = W.DWORD(); n = W.DWORD(0)
    if hc.off.ORGetValue(k, None, C.c_wchar_p(name), C.byref(t), None, C.byref(n)) != 0:
        return None
    b = (C.c_ubyte * max(n.value, 2))()
    hc.off.ORGetValue(k, None, C.c_wchar_p(name), C.byref(t), b, C.byref(n))
    return bytes(b)[:n.value].decode('utf-16-le', 'replace').rstrip('\0')


def base(p):
    return os.path.basename((p or '').replace('"', '')).lower()


fixes = []   # the wim's offline hive has some paths as X:\Windows\... (setup-time drive): emit hive_copy set: fixes


def fix(path, key, name):
    if path and path[:3].upper() == 'X:\\':
        fixes.append('set:%s\\%s=sz:C:%s' % (key, name, path[2:]))


clsids = set()
root = hc.open_key(h, r'Classes\CLSID')
for c in ([] if WINRT_ONLY else subkeys(root)):
    k = hc.open_key(root, c + r'\InProcServer32')
    if k:
        p = val(k, None)
        if base(p) in dlls:
            clsids.add(c.lower()); print(r'Classes\CLSID\%s' % c)
            fix(p, r'Classes\CLSID\%s\InProcServer32' % c, '')
        hc.off.ORCloseKey(k)
root = hc.open_key(h, r'Classes\Interface')
for i in subkeys(root):
    k = hc.open_key(root, i + r'\ProxyStubClsid32')
    if k:
        if (val(k, None) or '').lower() in clsids:
            print(r'Classes\Interface\%s' % i)
        hc.off.ORCloseKey(k)
root = hc.open_key(h, r'Microsoft\WindowsRuntime\ActivatableClassId')
for a in subkeys(root):
    k = hc.open_key(root, a)
    p = val(k, 'DllPath')
    if base(p) in dlls:
        print(r'Microsoft\WindowsRuntime\ActivatableClassId\%s' % a)
        fix(p, r'Microsoft\WindowsRuntime\ActivatableClassId\%s' % a, 'DllPath')
    hc.off.ORCloseKey(k)
for f in fixes:   # after the copies, so hive_copy applies them on top
    print(f)
