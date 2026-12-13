"""Side by side: DOS item icon (OBJS, T_ITEMREC) and the Amiga Objects slot under a slot hypothesis.
usage: amiga_cmp_icons.py OUT.png [colmajor|rowmajor] [offset]"""
import sys
sys.path.insert(0, 'tools')
from amiga_gfx import decode
from extract_pics import decode as sdw_decode
from png import write_png
from vlib import Image
im = Image(); F = 0x17750; DS = 0x18D40
out = sys.argv[1]; mode = sys.argv[2] if len(sys.argv) > 2 else 'colmajor'; off = int(sys.argv[3]) if len(sys.argv) > 3 else 1
apal, apix, _ = decode(open('orig/amiga/files/graphics/Objects.gfx', 'rb').read(), 320)
raw = sdw_decode(open('orig/game/dayviper/PICS/OBJS.SDW', 'rb').read())
W = 320; H = len(raw) // W
rows = [raw[y * W:(y + 1) * W] for y in range(H)][::-1]
# game palette DS:0x4E80 (EGA register values, 200-line interpretation)
def ega(v):
    i = 0x55 if v & 0x10 else 0
    r = (0xAA if v & 4 else 0) + i; g = (0xAA if v & 2 else 0) + i; b = (0xAA if v & 1 else 0) + i
    if v & 6 == 6 and not v & 1 and not v & 0x10: g = 0x55
    return (min(r, 255), min(g, 255), min(b, 255))
dpal = [ega(im.img[DS + 0x4E80 + k]) for k in range(16)]
def arg(c): return (((c >> 8) & 15) * 17, ((c >> 4) & 15) * 17, (c & 15) * 17)
S = 3; CW = 22 * 2 + 6; CH = 17 + 4
codes = list(range(1, 0x57))
ncol = 10; nrow = (len(codes) + ncol - 1) // ncol
img = [[(40, 40, 40)] * (ncol * CW) for _ in range(nrow * CH)]
for i, code in enumerate(codes):
    gx, gy = (i % ncol) * CW, (i // ncol) * CH
    r = F + 0x7AC + code * 10
    x0, y0 = im.u16(r), im.u16(r + 2)
    s = code - off
    if mode == 'colmajor': c, rr = s // 11, s % 11
    else: c, rr = s % 8, s // 8
    ax, ay = 10 + 32 * c, 1 + 18 * rr
    for y in range(17):
        for x in range(22):
            if y0 + y < H and x0 + x < W: img[gy + y][gx + x] = dpal[rows[y0 + y][x0 + x]]
            if 0 <= s < 88 and ay + y < 200: img[gy + y][gx + 24 + x] = arg(apal[apix[ay + y][ax + x]])
big = []
for row in img:
    r2 = b''.join(bytes(p) * S for p in row)
    big += [r2] * S
write_png(out, len(img[0]) * S, len(img) * S, big)
print('ok', out)
