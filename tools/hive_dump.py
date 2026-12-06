r"""Dump a key (values + subkeys, recursive) of an offline hive via offreg.dll.  Claude, 2026-11-28.
python -I hive_dump.py <hive> <key> [depth]     ('CCS\' -> current ControlSet)
"""
import ctypes as C, struct, sys
from ctypes import wintypes as W
sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
import hive_copy as hc


def fmt(t, b):
    if t in (1, 2):
        return b.decode('utf-16-le', 'replace').rstrip('\0')
    if t == 7:
        return ';'.join(s for s in b.decode('utf-16-le', 'replace').split('\0') if s)
    if t == 4 and len(b) >= 4:
        return '0x%x' % struct.unpack('<I', b[:4])[0]
    return b[:32].hex()


def dump(k, ind, depth):
    i = 0
    while True:
        name = C.create_unicode_buffer(16384); nl = W.DWORD(16384); t = W.DWORD(); dl = W.DWORD(0)
        if hc.off.OREnumValue(k, i, name, C.byref(nl), C.byref(t), None, C.byref(dl)) == 259:
            break
        buf = (C.c_ubyte * max(dl.value, 1))(); nl = W.DWORD(16384)
        hc.off.OREnumValue(k, i, name, C.byref(nl), C.byref(t), buf, C.byref(dl))
        print('%s%s [%d] = %s' % (ind, name.value or '@', t.value, fmt(t.value, bytes(buf)[:dl.value])))
        i += 1
    j = 0
    while True:
        name = C.create_unicode_buffer(512); nl = W.DWORD(512)
        if hc.off.OREnumKey(k, j, name, C.byref(nl), None, None, None) == 259:
            break
        print('%s[%s]' % (ind, name.value))
        if depth > 0:
            s = hc.open_key(k, name.value); dump(s, ind + '  ', depth - 1); hc.off.ORCloseKey(s)
        j += 1


h = hc.open_hive(sys.argv[1]); key = sys.argv[2]
if 'CCS\\' in key:
    key = key.replace('CCS\\', hc.current_cs(h) + '\\')
k = hc.open_key(h, key)
if not k:
    sys.exit('not found: ' + key)
dump(k, '', int(sys.argv[3]) if len(sys.argv) > 3 else 2)
