r"""Quick PE summary: imports per module (count + sample), export count, version. Claude, 2026-11-27.
python pe_info.py <file>... [--exports] [--imports-full]
"""
import os, sys
sys.path.insert(0, os.path.dirname(__file__))
from check_bind import PE


def main():
    files = [a for a in sys.argv[1:] if not a.startswith('--')]
    for f in files:
        p = PE(f)
        imps = p.imports()
        exps = p.exports()
        names = sorted(k for k in exps if isinstance(k, str))
        fwd = sum(1 for k in names if exps[k])
        print(f'=== {os.path.basename(f)}  pe64={p.pe64}  exports={len(names)} (forwarders {fwd})')
        for mod, fns in imps.items():
            s = [x if isinstance(x, str) else '#%d' % x[1] for x in fns]
            if '--imports-full' in sys.argv:
                print(f'  {mod} ({len(s)}): ' + ', '.join(s))
            else:
                print(f'  {mod} ({len(s)}): ' + ', '.join(s[:8]) + (' ...' if len(s) > 8 else ''))
        if '--exports' in sys.argv:
            for n in names:
                print(f'    E {n}' + (f' -> {exps[n]}' if exps[n] else ''))


if __name__ == '__main__':
    main()
