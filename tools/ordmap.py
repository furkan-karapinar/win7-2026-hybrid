r"""Ordinal meaning check between two builds of a DLL. Claude, 2026-11-29.

python -I ordmap.py <old dll> <new dll> <importer> [importer ...]

An importer that binds by ordinal is only correct when the ordinal names the same function in the DLL it actually
loads. sysmap.py only checks that the ordinal exists. This maps each ordinal imported from the DLL to its PDB public
symbol in both builds (cdb + Microsoft symbol server) and flags the ones that differ.
"""
import glob, os, re, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from sysmap import PE

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SYM = 'srv*' + os.path.join(ROOT, 'bin', 'symcache') + '*https://msdl.microsoft.com/download/symbols'


def cdb():
    d = sorted(glob.glob(r'C:\Program Files\WindowsApps\Microsoft.WinDbg_*'))[-1]
    return os.path.join(d, 'amd64', 'cdb.exe')


def symbols(path):
    """rva -> symbol name (PDB publics)"""
    mod = os.path.splitext(os.path.basename(path))[0]
    out = subprocess.run([cdb(), '-z', os.path.abspath(path), '-y', SYM, '-c', f'lm m {mod}; x {mod}!*; q'],
                         capture_output=True, text=True, errors='replace').stdout
    m = re.search(r'^([0-9a-f`]+)\s+[0-9a-f`]+\s+' + re.escape(mod), out, re.I | re.M)
    base = int(m.group(1).replace('`', ''), 16) if m else 0x180000000
    res = {}
    for l in out.splitlines():
        m = re.match(r'^([0-9a-f]{8}`[0-9a-f]{8})\s+\S+!(\S+)', l)
        if m:
            res.setdefault(int(m.group(1).replace('`', ''), 16) - base, m.group(2))
    return res


def ord_rvas(pe):
    import struct
    rva, size = pe.dir(0)
    o = pe.off(rva)
    base, nf = struct.unpack_from('<II', pe.d, o + 16)
    af = struct.unpack_from('<I', pe.d, o + 28)[0]
    fo = pe.off(af)
    names = {}
    nn, an, ao = struct.unpack_from('<III', pe.d, o + 24)[0], *struct.unpack_from('<II', pe.d, o + 32)
    for i in range(nn):
        n = pe.cstr(struct.unpack_from('<I', pe.d, pe.off(an) + 4 * i)[0])
        names[struct.unpack_from('<H', pe.d, pe.off(ao) + 2 * i)[0]] = n
    return {base + i: (struct.unpack_from('<I', pe.d, fo + 4 * i)[0], names.get(i)) for i in range(nf)}


def main():
    old, new, importers = sys.argv[1], sys.argv[2], sys.argv[3:]
    dll = os.path.basename(new).lower()
    want = {}
    for imp in importers:
        for kind, d, sym in PE(imp).imports():
            if d.lower() == dll and sym[0] == '#':
                want.setdefault(sym[1], []).append(f'{os.path.basename(imp)}({kind})')
    po, pn = PE(old), PE(new)
    eo, en = ord_rvas(po), ord_rvas(pn)
    so, sn = symbols(old), symbols(new)
    bad = 0
    print(f'{"ord":>5}  {"old":45} {"new":45} importers')
    for o in sorted(want):
        a = eo.get(o); b = en.get(o)
        na = (a[1] or so.get(a[0], f'rva {a[0]:#x}')) if a else '-'
        nb = (b[1] or sn.get(b[0], f'rva {b[0]:#x}')) if b else '-'
        flag = '' if na == nb else '  <-- DIFFERENT'
        bad += bool(flag)
        print(f'{o:>5}  {na:45} {nb:45} {",".join(want[o])}{flag}')
    print(f'\n{len(want)} ordinals imported, {bad} bind to a different function in {new}')


if __name__ == '__main__':
    main()
