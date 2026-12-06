r"""Copy registry keys (recursively, with values) from one offline hive into another, via offreg.dll.
Claude, 2026-11-27. (reg load fails on this host, so we edit hives offline.)

python hive_copy.py <src_hive> <dst_hive> <out_hive> <key> [<key> ...]
  key: path relative to the hive root; 'CCS\' is replaced by each hive's current ControlSet
       (e.g. CCS\Control\Notifications).
The result is written to <out_hive> (Win7 / 6.1 hive format); <dst_hive> is not modified.
Existing values in dst are overwritten, other dst content is kept.
  sd:<key>  copies the key like a plain key and also each key's owner/group/DACL from the source.
"""
import ctypes as C
import os
import struct
import sys
from ctypes import wintypes as W

off = C.WinDLL(r'C:\Windows\System32\offreg.dll')
H = C.c_void_p


def ok(r, what):
    if r != 0:
        raise OSError(r, f'{what}: win32 error {r}')


def open_hive(p):
    h = H()
    ok(off.OROpenHive(C.c_wchar_p(p), C.byref(h)), f'OROpenHive {p}')
    return h


def open_key(h, path):
    k = H()
    r = off.OROpenKey(h, C.c_wchar_p(path), C.byref(k))
    return k if r == 0 else None


def create_key(h, path):
    # ORCreateKey does not create missing intermediate keys: walk the path one level at a time
    cur = h; opened = []
    for part in path.split('\\'):
        k = H(); disp = W.DWORD()
        ok(off.ORCreateKey(cur, C.c_wchar_p(part), None, 0, None, C.byref(k), C.byref(disp)), f'ORCreateKey {path} ({part})')
        opened.append(k); cur = k
    for k in opened[:-1]:
        off.ORCloseKey(k)
    return cur


def current_cs(h):
    k = open_key(h, 'Select')
    t = W.DWORD(); d = W.DWORD(); n = W.DWORD(4)
    ok(off.ORGetValue(k, None, C.c_wchar_p('Current'), C.byref(t), C.byref(d), C.byref(n)), 'Select\\Current')
    off.ORCloseKey(k)
    return 'ControlSet%03d' % d.value


def copy_sd(sk, dk):
    # owner + group + DACL as stored in the source (N18 D.4: 19041 MpsSvc keys grant write only to NT SERVICE\MpsSvc)
    n = W.DWORD(0)
    off.ORGetKeySecurity(sk, 7, None, C.byref(n))
    buf = C.create_string_buffer(n.value)
    ok(off.ORGetKeySecurity(sk, 7, buf, C.byref(n)), 'ORGetKeySecurity')
    ok(off.ORSetKeySecurity(dk, 7, buf), 'ORSetKeySecurity')


def copy_key(sk, dk, sd=False):
    if sd:
        copy_sd(sk, dk)
    i = 0; nvals = 0
    while True:
        name = C.create_unicode_buffer(16384); nl = W.DWORD(16384)
        t = W.DWORD(); dl = W.DWORD(0)
        r = off.OREnumValue(sk, i, name, C.byref(nl), C.byref(t), None, C.byref(dl))
        if r == 259:   # ERROR_NO_MORE_ITEMS
            break
        buf = (C.c_ubyte * max(dl.value, 1))(); nl = W.DWORD(16384)
        ok(off.OREnumValue(sk, i, name, C.byref(nl), C.byref(t), buf, C.byref(dl)), 'OREnumValue')
        ok(off.ORSetValue(dk, name, t, buf, dl), f'ORSetValue {name.value}')
        i += 1; nvals += 1
    j = 0; nkeys = 0
    while True:
        name = C.create_unicode_buffer(512); nl = W.DWORD(512)
        r = off.OREnumKey(sk, j, name, C.byref(nl), None, None, None)
        if r == 259:
            break
        ok(r, 'OREnumKey')
        s2 = open_key(sk, name.value); d2 = create_key(dk, name.value)
        a, b = copy_key(s2, d2, sd)
        nvals += a; nkeys += 1 + b
        off.ORCloseKey(s2); off.ORCloseKey(d2)
        j += 1
    return nvals, nkeys


def subkeys(k):
    out = []; j = 0
    while True:
        name = C.create_unicode_buffer(512); nl = W.DWORD(512)
        r = off.OREnumKey(k, j, name, C.byref(nl), None, None, None)
        if r == 259:
            return out
        ok(r, 'OREnumKey')
        out.append(name.value); j += 1


def delete_tree(parent, name):
    k = open_key(parent, name)
    if k:
        for s in subkeys(k):
            delete_tree(k, s)
        off.ORCloseKey(k)
    ok(off.ORDeleteKey(parent, C.c_wchar_p(name)), f'ORDeleteKey {name}')


def main():
    src, dst, out, keys = sys.argv[1], sys.argv[2], sys.argv[3], []
    for a in sys.argv[4:]:   # @file: one key per line (N17f: 600+ keys overflow the 32K Windows command line)
        keys += [l for l in open(a[1:], encoding='utf-8-sig').read().splitlines() if l.strip()] if a.startswith('@') else [a]
    hs, hd = open_hive(src), open_hive(dst)
    # SOFTWARE etc. have no Select key: only resolve the ControlSet when a key uses CCS\
    cs_s = cs_d = 'ControlSet001'
    if any('CCS\\' in k for k in keys):
        cs_s, cs_d = current_cs(hs), current_cs(hd)
    for key in keys:
        if key.startswith('dup:'):   # dup:CCS\From\Key=>CCS\To\Key   (copy a key inside dst)
            a, b = key[4:].split('=>', 1)
            a = a.replace('CCS\\', cs_d + '\\'); b = b.replace('CCS\\', cs_d + '\\')
            sk = open_key(hd, a)
            if not sk:
                raise OSError(2, f'dup: {a} not in dst')
            dk = create_key(hd, b)
            v, n = copy_key(sk, dk)
            print(f'> {a} -> {b}: {v} values, {n} subkeys')
            off.ORCloseKey(sk); off.ORCloseKey(dk)
            continue
        if key.startswith('delkeys:'):   # delkeys:CCS\Parent\PREFIX*   (delete dst subkeys of Parent whose name starts
            parent, pat = key[8:].replace('CCS\\', cs_d + '\\').rsplit('\\', 1)   # with PREFIX, recursively; N18 F.7)
            pk = open_key(hd, parent); n = 0
            if pk:
                for name in [s for s in subkeys(pk) if s.upper().startswith(pat.rstrip('*').upper())]:
                    delete_tree(pk, name); n += 1
                off.ORCloseKey(pk)
            print(f'- {parent}\\{pat}: {n} keys')
            continue
        if key.startswith('del:'):   # del:CCS\Some\Key\ValueName   (delete a value in dst; missing is fine)
            kpath, vname = key[4:].replace('CCS\\', cs_d + '\\').rsplit('\\', 1)
            dk = open_key(hd, kpath)
            if dk:
                r = off.ORDeleteValue(dk, C.c_wchar_p(vname))
                off.ORCloseKey(dk)
                print(f'- {kpath}\\{vname}' + ('' if r == 0 else f' (win32 {r})'))
            continue
        if key.startswith('set:'):   # set:CCS\Some\Key\ValueName=dword:N   (applied to dst)
            path, val = key[4:].split('=', 1)
            path = path.replace('CCS\\', cs_d + '\\')
            kpath, vname = path.rsplit('\\', 1)
            typ, num = val.split(':', 1)
            dk = create_key(hd, kpath)
            if typ == 'dword':
                raw = struct.pack('<I', int(num, 0)); rt = 4
            elif typ == 'sz':          # set:Key\Value=sz:text
                raw = (num + '\0').encode('utf-16-le'); rt = 1
            elif typ == 'msz':         # set:Key\Value=msz:a;b;c   (REG_MULTI_SZ)
                raw = (''.join(s + '\0' for s in num.split(';')) + '\0').encode('utf-16-le'); rt = 7
            elif typ == 'bin':         # set:Key\Value=bin:0011aa...   (REG_BINARY, hex; empty allowed)
                raw = bytes.fromhex(num); rt = 3
            elif typ == 'raw':         # set:Key\Value=raw:ffff0007:hex   (any value type, e.g. DEVPROP 0xFFFF00xx;
                t, h = num.split(':', 1)   # a path ending in '\' = the key's default value)
                raw = bytes.fromhex(h); rt = int(t, 16)
            else:
                raise ValueError(typ)
            data = (C.c_ubyte * len(raw))(*raw)
            ok(off.ORSetValue(dk, C.c_wchar_p(vname), rt, data, len(raw)), f'ORSetValue {path}')
            off.ORCloseKey(dk)
            print(f'= {path} = {num}')
            continue
        sd = key.startswith('sd:')   # sd:CCS\Key   (copy like a plain key, plus each key's security descriptor)
        if sd:
            key = key[3:]
        ks = key.replace('CCS\\', cs_s + '\\'); kd = key.replace('CCS\\', cs_d + '\\')
        sk = open_key(hs, ks)
        if not sk:
            print(f'! {ks}: not in source'); continue
        dk = create_key(hd, kd)
        v, n = copy_key(sk, dk, sd)
        print(f'+ {kd}: {v} values, {n} subkeys' + (' (+SD)' if sd else ''))
        off.ORCloseKey(sk); off.ORCloseKey(dk)
    if os.path.exists(out):
        os.remove(out)
    ok(off.ORSaveHive(hd, C.c_wchar_p(out), 6, 1), 'ORSaveHive')
    off.ORCloseHive(hs); off.ORCloseHive(hd)
    print(f'saved {out} ({os.path.getsize(out)} bytes)')


if __name__ == '__main__':
    main()
