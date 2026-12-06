"""N17i: taskbar flicker meter. Takes <n> QMP screendumps as fast as possible, crops a region (default: the
taskbar, bottom 40 px of 1024x768) and prints a per-frame signature (mean RGB + hash), so frames that differ
(flicker) are visible. Distinct frames are saved as <prefix>_<i>.png. Claude, 2026-11-30.
usage: python -I tools/qmp_burst.py <qmp_port> <n> <prefix> [x0 y0 x1 y1]
"""
import hashlib, os, sys, time
sys.path.insert(0, __file__.rsplit('\\', 1)[0])
from qmp_threads import Qmp
from PIL import Image

port, n, prefix = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3]
box = tuple(int(v) for v in sys.argv[4:8]) if len(sys.argv) >= 8 else (0, 728, 1024, 768)
m = Qmp(port)
tmp = os.path.abspath(prefix + '_tmp.png')
seen = {}; t0 = time.time(); seq = []
print('epoch %.2f' % t0, flush=True)
for i in range(n):
    m.cmd({'execute': 'screendump', 'arguments': {'filename': tmp, 'format': 'png'}})
    im = Image.open(tmp).convert('RGB'); im.load()
    c = im.crop(box); h = hashlib.md5(c.tobytes()).hexdigest()[:8]
    px = list(c.getdata()); mean = tuple(sum(p[k] for p in px) // len(px) for k in range(3))
    if h not in seen:
        seen[h] = i; im.save('%s_%02d.png' % (prefix, i))
    seq.append(h)
    bal = im.crop((850, 676, 950, 724)).convert('L')   # N17i: tray balloon area (white when the wlrmdr balloon shows)
    white = sum(1 for p in bal.getdata() if p > 240) * 100 // (100 * 48)
    print('%5.2fs #%02d %s mean=%s balloon=%d%%%s' % (time.time() - t0, i, h, mean, white, ' NEW' if seen[h] == i else ''), flush=True)
os.remove(tmp)
ch = sum(1 for a, b in zip(seq, seq[1:]) if a != b)
print('frames=%d distinct=%d changes=%d' % (n, len(seen), ch))
