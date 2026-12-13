"""Decode the Amiga room animations (graphics/Animations, VX2 0x1ECEC): per animation k (offsets at VX2
0x23F1A) frames of [long length][long back length] + records [word offset][word n-1][n words XORed down a
column, 40 bytes per row]; frame 0 draws the picture onto the black monitor, later frames are deltas, the
loop restarts at frame 1. Screen = 5 planes x 8000 bytes. usage: amiga_anim.py OUTDIR [k...]"""
import sys, struct, os
sys.path.insert(0, 'tools')
from amiga_gfx import decode
from png import write_png
d = open('orig/amiga/files/graphics/Animations', 'rb').read()
v = open('orig/amiga/vx2.bin', 'rb').read(); B = 0x10000
offs = struct.unpack('>17H', v[0x23F1A - B:0x23F1A - B + 34])
pal = decode(open('orig/amiga/files/graphics/Misc.gfx', 'rb').read(), 320)[0]
def rgb(c): return (((c >> 8) & 15) * 17, ((c >> 4) & 15) * 17, (c & 15) * 17)
def frames(k):
    p, end, out = offs[k], offs[k + 1], []
    while p < end:
        ln = struct.unpack('>I', d[p:p + 4])[0]
        if ln == 0: break
        out.append((p, p + ln)); p += ln
    return out
def apply(scr, a, b):
    q = a + 8; ptr = 0
    while q < b:
        off = struct.unpack('>h', d[q:q + 2])[0]; ptr += off
        n = struct.unpack('>H', d[q + 2:q + 4])[0] + 1; q += 4
        for i in range(n):
            w = struct.unpack('>H', d[q:q + 2])[0]; q += 2
            if 0 <= ptr < len(scr) - 1:
                scr[ptr] ^= w >> 8; scr[ptr + 1] ^= w & 255
            ptr += 40
        ptr += 40
def pixel(scr, x, y):
    c = 0
    for pl in range(5):
        if scr[pl * 8000 + y * 40 + x // 8] & (0x80 >> (x & 7)): c |= 1 << pl
    return c
if __name__ == '__main__':
    out = sys.argv[1]; os.makedirs(out, exist_ok=True)
    ks = [int(a) for a in sys.argv[2:]] or range(16)
    for k in ks:
        fr = frames(k)
        scr = bytearray(40000)
        apply(scr, *fr[0])
        xs = [x for y in range(200) for x in range(320) if pixel(scr, x, y)]
        ys = [y for y in range(200) for x in range(320) if pixel(scr, x, y)]
        bbox = (min(xs), min(ys), max(xs), max(ys)) if xs else None
        print(k, 'frames', len(fr), 'bbox', bbox)
        rows = []
        for y in range(200):
            rows.append(b''.join(bytes(rgb(pal[pixel(scr, x, y)])) for x in range(320)))
        write_png(os.path.join(out, 'anim%02d.png' % k), 320, 200, rows)
