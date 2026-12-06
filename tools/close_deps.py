r"""Import closure for the 10.0 kernel-side file set. Claude, 2026-11-26.

python close_deps.py <set\Windows\System32> <wim\Windows\System32> [--dry]
Every PE in the set (System32\*.dll/.exe, drivers\*.sys) is scanned; each imported module that is not
in the set is copied from the mounted 19041 install.wim (drivers\ first, then System32\), until closed.
API-set imports (api-ms-* / ext-ms-*) are resolved by the kernel's apiset schema and are skipped.
"""
import os, shutil, sys
sys.path.insert(0, os.path.dirname(__file__))
from imports import imports


def find(root, name):
    for sub in ('drivers', ''):
        p = os.path.join(root, sub, name)
        if os.path.isfile(p):
            return p
    # case-insensitive fallback
    for sub in ('drivers', ''):
        d = os.path.join(root, sub)
        for f in os.listdir(d):
            if f.lower() == name.lower() and os.path.isfile(os.path.join(d, f)):
                return os.path.join(d, f)
    return None


def main():
    s, w = sys.argv[1], sys.argv[2]
    dry = '--dry' in sys.argv
    seen, added, missing = set(), [], []
    work = [os.path.join(s, f) for f in os.listdir(s) if f.lower().endswith(('.dll', '.exe', '.sys'))]
    work += [os.path.join(s, 'drivers', f) for f in os.listdir(os.path.join(s, 'drivers'))]
    while work:
        p = work.pop()
        if p.lower() in seen:
            continue
        seen.add(p.lower())
        try:
            imps = imports(p)
        except Exception as e:
            print(f'skip {p}: {e}'); continue
        for mod in imps:
            if mod.lower().startswith(('api-ms-', 'ext-ms-')):
                continue
            if find(s, mod):
                continue
            src = find(w, mod)
            if not src:
                missing.append((os.path.basename(p), mod)); continue
            sub = 'drivers' if os.path.basename(os.path.dirname(src)).lower() == 'drivers' else ''
            dst = os.path.join(s, sub, os.path.basename(src))
            print(f'+ {os.path.basename(src):24} (needed by {os.path.basename(p)})')
            if not dry:
                shutil.copy2(src, dst)
                work.append(dst)
            added.append(dst)
    for a, m in missing:
        print(f'! {a} imports {m}: not found in wim either')
    print(f'{len(added)} added, {len(missing)} unresolved')


if __name__ == '__main__':
    main()

