"""Extract all files of an Amiga OFS/FFS floppy image (ADF, 880 KB).
usage: py -3 -I tools/adf_extract.py DISK.adf OUTDIR [--list]
Root block 880; header blocks: hash table at +24 (72 longs), name at +432 (BCPL), size at +324,
data block table at +24 (stored last-to-first), extension at +504, hash chain at +496; secondary type at
+508: 1 root, 2 directory, -3 file. OFS data blocks carry a 24-byte header (data size at +12)."""
import os
import struct
import sys

BS = 512


def main():
    img = open(sys.argv[1], 'rb').read()
    out = sys.argv[2]
    only_list = '--list' in sys.argv
    ffs = img[3] & 1
    blk = lambda n: img[n * BS:(n + 1) * BS]
    L = lambda b, o: struct.unpack_from('>I', b, o)[0]
    sl = lambda b, o: struct.unpack_from('>i', b, o)[0]

    def name_of(b):
        n = b[432]
        return b[433:433 + n].decode('latin-1')

    def read_file(hb):
        size = L(hb, 324)
        blocks = []
        b = hb
        while True:
            table = [L(b, 24 + 4 * i) for i in range(72)][::-1]
            blocks += [t for t in table if t]
            ext = L(b, 504)
            if not ext:
                break
            b = blk(ext)
        data = bytearray()
        for n in blocks:
            d = blk(n)
            if ffs:
                data += d
            else:
                data += d[24:24 + L(d, 12)]
        return bytes(data[:size])

    def walk(b, path):
        for i in range(72):
            n = L(b, 24 + 4 * i)
            while n:
                hb = blk(n)
                st = sl(hb, 508)
                nm = name_of(hb)
                p = os.path.join(path, nm)
                if st == 2:
                    print('%-40s <dir>' % p)
                    if not only_list:
                        os.makedirs(os.path.join(out, p), exist_ok=True)
                    walk(hb, p)
                elif st == -3:
                    data = read_file(hb)
                    print('%-40s %7d' % (p, len(data)))
                    if not only_list:
                        os.makedirs(os.path.dirname(os.path.join(out, p)) or out, exist_ok=True)
                        open(os.path.join(out, p), 'wb').write(data)
                n = L(hb, 496)

    root = blk(880)
    print('disk "%s", %s' % (name_of(root), 'FFS' if ffs else 'OFS'))
    walk(root, '')


if __name__ == '__main__':
    main()
