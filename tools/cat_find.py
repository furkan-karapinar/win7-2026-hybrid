r"""N16y: which catalog signs a PE file? Claude, 2026-11-30.
Computes the Authenticode SHA1/SHA256 image hash of each file (PE minus CheckSum, the security directory entry and
the certificate table) and searches the raw .cat files of a CatRoot folder for those digests.
Embedded-signed files (security directory present) are reported as such.
usage: python -I tools/cat_find.py <catroot_dir> <file> [file ...]
"""
import glob, hashlib, os, struct, sys


def authenticode(p):
    d = open(p, 'rb').read()
    pe = struct.unpack_from('<I', d, 0x3c)[0]
    opt = pe + 24
    magic = struct.unpack_from('<H', d, opt)[0]
    dd = opt + (96 if magic == 0x10b else 112)
    sec = dd + 4 * 8
    cs = opt + 64
    soh = struct.unpack_from('<I', d, opt + 60)[0]
    sva, ssz = struct.unpack_from('<II', d, sec)
    end = sva if ssz else len(d)
    out = {}
    for name in ('sha1', 'sha256'):
        h = hashlib.new(name)
        h.update(d[:cs]); h.update(d[cs + 4:sec]); h.update(d[sec + 8:soh])
        # sections in file order (the usual layout is contiguous, so hash the rest up to the cert table)
        h.update(d[soh:end])
        out[name] = h.digest()
    return out, ssz


cats = {c: open(c, 'rb').read() for c in glob.glob(os.path.join(sys.argv[1], '*.cat'))}
print('%d catalogs' % len(cats))
for f in sys.argv[2:]:
    try:
        hs, ssz = authenticode(f)
    except OSError as e:
        print('%-40s unreadable (%s)' % (os.path.basename(f), e.strerror)); continue
    hit = [os.path.basename(c) for c, b in cats.items() if hs['sha256'] in b or hs['sha1'] in b]
    print('%-40s embedded=%-5s cats=%s' % (os.path.basename(f), bool(ssz), ', '.join(hit) or '-'))
