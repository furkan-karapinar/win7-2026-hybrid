r"""Offline: for every Net-class adapter in a SYSTEM hive that has a NetCfgInstanceId but no
NetworkSetup2\Interfaces\{guid} property bag, print hive_copy.py 'set:' arguments that create the bag
(same layout as tools\netif_reg.py; see there why: 19041 ndis.sys builds its interface list from these
bags at boot and fails AddDevice with code 31 without one, and NetSetupSvc, which normally writes them,
is never triggered here).  Claude, 2026-12-05 (N18 E.9c).
usage: python -I netif_offline.py <SYSTEM hive> <args-out.txt>      (then: hive_copy.py hive hive out @args-out.txt)
"""
import ctypes as C, struct, sys, os
from ctypes import wintypes as W
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hive_copy as hc

NET = '{4d36e972-e325-11ce-bfc1-08002be10318}'
P = '{a111f%s-5923-47c0-9a68-d0bafb577901}'


def val(k, name):
    t = W.DWORD(); n = W.DWORD(0)
    if hc.off.ORGetValue(k, None, C.c_wchar_p(name), C.byref(t), None, C.byref(n)) != 0:
        return None
    b = (C.c_ubyte * max(n.value, 1))()
    hc.off.ORGetValue(k, None, C.c_wchar_p(name), C.byref(t), b, C.byref(n))
    raw = bytes(b)[:n.value]
    if t.value == 4:
        return struct.unpack('<I', raw[:4])[0]
    if t.value in (1, 2):
        return raw.decode('utf-16-le').rstrip('\0')
    return raw


def subkeys(k):
    j = 0
    while True:
        name = C.create_unicode_buffer(512); nl = W.DWORD(512)
        if hc.off.OREnumKey(k, j, name, C.byref(nl), None, None, None) != 0:
            return
        yield name.value
        j += 1


def ws(s):
    return (s + '\0').encode('utf-16-le').hex()


hive, out = sys.argv[1], sys.argv[2]
h = hc.open_hive(hive)
cs = hc.current_cs(h)
cls = hc.open_key(h, cs + '\\Control\\Class\\' + NET)
args, used = [], set()
ifs = hc.open_key(h, cs + '\\Control\\NetworkSetup2\\Interfaces')
existing = set(s.upper() for s in subkeys(ifs)) if ifs else set()
for sub in list(subkeys(cls)):
    if not sub.isdigit():
        continue
    k = hc.open_key(cls, sub)
    guid, luid = val(k, 'NetCfgInstanceId'), val(k, 'NetLuidIndex')
    inst = val(k, 'DeviceInstanceID') or ''
    used.add(luid)
    if not guid or luid is None or not inst.upper().startswith(('PCI\\', 'USB\\')):
        continue
    iftype = val(k, '*IfType') or 6
    pmt = val(k, '*PhysicalMediaType') or 0
    descr = (val(k, 'DriverDesc') or 'Network adapter').replace(';', ',')
    if guid.upper() in existing:
        print('has bag:', sub, guid, descr)
        continue
    alias = 'Ethernet %s' % sub.lstrip('0') if iftype == 6 else 'Wi-Fi %s' % sub.lstrip('0')
    B = 'CCS\\Control\\NetworkSetup2\\Interfaces\\' + guid.upper()
    args += ['set:%s\\Kernel\\IfType=dword:%d' % (B, iftype), 'set:%s\\Kernel\\MediaType=dword:0' % B,
             'set:%s\\Kernel\\PhysicalMediaType=dword:%d' % (B, pmt), 'set:%s\\Kernel\\Characteristics=dword:132' % B,
             'set:%s\\Kernel\\NetLuidIndex=dword:%d' % (B, luid), 'set:%s\\Kernel\\IfAlias=sz:%s' % (B, alias),
             'set:%s\\Kernel\\IfDescr=sz:%s' % (B, descr), 'set:%s\\Kernel\\ProtocolList=msz:Tcpip;Tcpip6;rspndr;lltdio' % B]

    def prop(grp, pid, typ, data):
        args.append('set:%s\\Properties\\%s\\%04x\\=raw:ffff%04x:%s' % (B, P % grp, pid, typ, data))
    prop('1f0', 0x14, 0x11, '00')
    prop('1f4', 0x04, 0x09, struct.pack('<Q', (iftype << 48) | (luid << 24)).hex())
    prop('1f4', 0x0a, 0x07, struct.pack('<I', iftype).hex())
    prop('1f4', 0x0c, 0x07, '00000000')
    prop('1f4', 0x0e, 0x07, struct.pack('<I', pmt).hex())
    prop('1f4', 0x10, 0x12, ws(alias))
    prop('1f4', 0x12, 0x12, ws(descr))
    for pid in (0x1e, 0x20, 0x22):
        prop('1f4', pid, 0x11, '00')
    prop('200', 0x06, 0x07, '00000000')
    print('bag:', sub, guid, 'luid', luid, 'type', iftype, descr)
open(out, 'w', encoding='utf-8').write('\n'.join(args) + '\n')
print(len(args), 'args ->', out)
