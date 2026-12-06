r"""N18b: win32k -> DWM LPC protocol map, Win7 win32k.sys vs 19041 win32kfull/win32kbase. Claude, 2026-11-30.

python -I tools/dwmproto.py <Win7 win32k.sys> <19041 win32kfull.sys> <19041 win32kbase.sys> <out dir>

Both kernels send window-manager events to the DWM over the DwmApiPort (LPC): each DwmAsync*/DwmSync* routine
zero-fills a PORT_MESSAGE + payload (memset size), stores a message type constant (0x4000xxxx async / others) and
sends it. For every such routine this reads (cdb uf, PDB symbols): the memset size and the message-type immediates.
Writes dwmproto.tsv: routine, w7 type, w7 size, 19041 type, 19041 size, status (same / renumbered / resized / w7only /
w10only).
"""
import os, re, subprocess, sys, glob

W7K, W10F, W10B, OUT = sys.argv[1:5]
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SYM = 'srv*%s*https://msdl.microsoft.com/download/symbols' % os.path.join(ROOT, 'bin', 'symcache')
CDB = sorted(glob.glob(r'C:\Program Files\WindowsApps\Microsoft.WinDbg_*\amd64\cdb.exe'))[-1]


def cdb(img, cmds):
    script = os.path.join(OUT, '_cdbp.txt')
    with open(script, 'w') as f:
        f.write('.reload /f %s\n' % os.path.basename(img))
        for c in cmds: f.write(c + '\n')
        f.write('q\n')
    return subprocess.run([CDB, '-z', os.path.abspath(img), '-y', SYM, '-cf', script], capture_output=True,
                          text=True, errors='replace').stdout


def scan(img):
    mod = os.path.splitext(os.path.basename(img))[0]
    out = cdb(img, ['x %s!DwmAsync*' % mod, 'x %s!DwmSync*' % mod])
    names = sorted({m.group(1) for m in re.finditer(r'%s!(Dwm(?:Async|Sync)\w+)' % mod, out)})
    names = [n for n in names if not re.search(r'(Supported|Wrap|Begin|End)$', n)]
    res = {}
    for i in range(0, len(names), 40):
        chunk = names[i:i + 40]
        o = cdb(img, ['.echo @@F %s; uf %s!%s' % (n, mod, n) for n in chunk])
        cur, last_r8 = None, None
        for ln in o.splitlines():
            m = re.match(r'@@F (\S+)', ln)
            if m: cur = m.group(1); res[cur] = {'types': [], 'size': None}; last_r8 = None; continue
            if not cur: continue
            m = re.search(r'(?:mov|lea)\s+r8d?,(?:\[rdx\+)?([0-9a-f]+)h?\]?', ln)
            if m: last_r8 = int(m.group(1), 16)
            if 'call' in ln and '!memset' in ln and res[cur]['size'] is None and last_r8:
                res[cur]['size'] = last_r8
            for t in re.findall(r',(?:0)?([48]00000[0-9a-f]{2})h', ln):
                v = int(t, 16)
                if v not in res[cur]['types']: res[cur]['types'].append(v)
    return res


w7 = scan(W7K)
w10 = scan(W10F)
for k, v in scan(W10B).items():
    w10.setdefault(k, v)
rows = []
for n in sorted(set(w7) | set(w10)):
    a, b = w7.get(n), w10.get(n)
    fa = lambda r: ','.join('%#x' % t for t in r['types']) if r else ''
    sa = lambda r: ('%#x' % r['size']) if r and r['size'] else ''
    if a and not b: st = 'w7only'
    elif b and not a: st = 'w10only'
    elif a['types'] == b['types'] and a['size'] == b['size']: st = 'same'
    elif a['types'] == b['types']: st = 'resized'
    else: st = 'renumbered' + ('+resized' if a['size'] != b['size'] else '')
    rows.append((n, fa(a), sa(a), fa(b), sa(b), st))
with open(os.path.join(OUT, 'dwmproto.tsv'), 'w', encoding='utf-8') as f:
    f.write('routine\tw7_type\tw7_size\tw10_type\tw10_size\tstatus\n')
    for r in rows: f.write('\t'.join(r) + '\n')
from collections import Counter
print(Counter(r[5] for r in rows))
