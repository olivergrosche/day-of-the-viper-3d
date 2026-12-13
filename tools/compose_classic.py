"""compose_classic.py OUT.png : the original corridor view (0x03F1E) composed from HALL1 for a few cases,
to check the piece anchoring (bottom-left) used by the classic mode of the port."""
import sys
sys.path.insert(0, 'tools')
from extract_pics import decode
from png import write_png, EGA
from vlib import Image
im = Image()
F = 0x17750
W, H = 320, 200
raw = decode(open('orig/game/dayviper/PICS/HALL1.SDW', 'rb').read())
def pix(x, y): return raw[(H - 1 - y) * W + x]           # stored bottom-up
rects = [[im.u16(F + 0xDAC + k * 8 + 2 * j) for j in range(4)] for k in range(17)]
def compose(front, d2, l1, r1, ln, rn):
    scr = [[0] * W for _ in range(H)]
    def blit(x, y, k):
        x0, y0, x1, y1 = rects[k]; h = y1 - y0 + 1
        for yy in range(y0, y1 + 1):
            for xx in range(x0, x1 + 1):
                c = pix(xx, yy)
                sx = x + (xx - x0); sy = y - h + 1 + (yy - y0)
                if c and 184 <= sx <= 313 and 41 <= sy <= 116: scr[sy][sx] = c
    if front == 'open':
        blit(240, 97, 15 - d2); blit(216, 97, 9 - l1); blit(256, 97, 12 - r1)
    elif front == 'door': blit(216, 116, 15)
    else: blit(216, 97, 16)
    blit(184, 116, 3 - ln); blit(280, 116, 6 - rn)
    return scr
cases = [('open', 1, 1, 1, 1, 1), ('open', 2, 2, 1, 2, 1), ('wall', 0, 0, 0, 1, 1), ('door', 0, 0, 0, 3, 1), ('open', 3, 1, 3, 1, 2)]
views = [compose(*c) for c in cases]
S = 3
rows = []
for y in range(41, 117):
    r = bytearray()
    for v in views:
        for x in range(184, 314):
            r += bytes(EGA[v[y][x]]) * S
        r += bytes((255, 255, 255)) * 6 * S
    for _ in range(S): rows.append(bytes(r))
write_png(sys.argv[1], len(rows[0]) // 3, len(rows), rows)
