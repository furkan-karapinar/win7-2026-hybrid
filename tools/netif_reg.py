r"""Write the 19041 NetworkSetup2 interface property bag that ndis.sys reads in ndisPnPAddDevice
(ndisIfReadInterfaceAddDeviceParameters -> NetSetupPropertyBag) for one adapter, as a .reg file.
On this hybrid NetSetupSvc is never triggered (19041 SCM triggers need the 19041 UBPM in schedsvc),
so nobody writes this bag and the adapter fails AddDevice with STATUS_UNSUCCESSFUL (code 31).
Layout copied from a bag NetSetupSvc wrote on a real 19041 install.  Claude, 2026-12-05 (N18 E.9c).
usage: python -I netif_reg.py <out.reg> <{NetCfgInstanceId}> <NetLuidIndex> <IfType> <PhysicalMediaType> <IfAlias> <IfDescr> [<driver-key>]
"""
import struct, sys

out, guid, luid, iftype, pmt, alias, descr = sys.argv[1:8]
drvkey = sys.argv[8] if len(sys.argv) > 8 else None
luid, iftype, pmt = int(luid, 0), int(iftype, 0), int(pmt, 0)
B = r'HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Control\NetworkSetup2\Interfaces' + '\\' + guid.upper()
P = '{a111f%s-5923-47c0-9a68-d0bafb577901}'


def hx(b):
    return ','.join('%02x' % c for c in b)


def ws(s):
    return (s + '\0').encode('utf-16-le')


def prop(L, grp, pid, typ, data):
    L += ['', '[%s\\Properties\\%s\\%04x]' % (B, P % grp, pid), '@=hex(ffff%04x):%s' % (typ, hx(data))]


L = ['Windows Registry Editor Version 5.00', '', '[%s\\Kernel]' % B,
     '"IfType"=dword:%08x' % iftype, '"MediaType"=dword:00000000', '"PhysicalMediaType"=dword:%08x' % pmt,
     '"Characteristics"=dword:00000084', '"NetLuidIndex"=dword:%08x' % luid,
     '"IfAlias"="%s"' % alias, '"IfDescr"="%s"' % descr,
     '"ProtocolList"=hex(7):%s' % hx(ws('Tcpip') + ws('Tcpip6') + ws('rspndr') + ws('lltdio') + b'\0\0')]
U32, U64, BOOL, STR = 7, 9, 0x11, 0x12
prop(L, '1f0', 0x14, BOOL, b'\0')
prop(L, '1f4', 0x04, U64, struct.pack('<Q', (iftype << 48) | (luid << 24)))   # NET_LUID
prop(L, '1f4', 0x0a, U32, struct.pack('<I', iftype))
prop(L, '1f4', 0x0c, U32, struct.pack('<I', 0))
prop(L, '1f4', 0x0e, U32, struct.pack('<I', pmt))
prop(L, '1f4', 0x10, STR, ws(alias))
prop(L, '1f4', 0x12, STR, ws(descr))
for pid in (0x1e, 0x20, 0x22):
    prop(L, '1f4', pid, BOOL, b'\0')
prop(L, '200', 0x06, U32, struct.pack('<I', 0))
if drvkey:
    L += ['', '[%s]' % drvkey, '"NetCfgInstanceId"="%s"' % guid.upper()]
open(out, 'w', encoding='utf-16', newline='\r\n').write('\n'.join(L) + '\n')
print(len(L), 'lines ->', out)
