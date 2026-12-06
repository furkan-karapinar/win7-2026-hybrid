"""N16x: public (SDK-documented) export names = __imp_ symbols of the Windows SDK um\x64 import libraries. Claude, 2026-11-30.
usage: python -I tools/sdkpub.py <sdk um\x64 dir> <out.txt>"""
import os, re, sys
names = set()
for f in os.listdir(sys.argv[1]):
    if f.lower().endswith('.lib'):
        d = open(os.path.join(sys.argv[1], f), 'rb').read()
        names.update(m.decode('latin-1') for m in re.findall(rb'__imp_([A-Za-z_][A-Za-z0-9_@$?]*)', d))
open(sys.argv[2], 'w').write('\n'.join(sorted(names)) + '\n')
print(len(names))
