"""Decode the Amiga version's graphics/*.gfx: 32 palette words (0x0RGB), then one 'VDAT' chunk per bitplane
(vertical word RLE as in Deluxe Paint ST ILBM: WORD cmdcount+2, cmd bytes, data words; cmd 0: n=next word,
n literal words; cmd 1: n=next word, next word repeated n times; cmd<0: -cmd literal words; cmd>=2: next word
repeated cmd times; words fill column by column, 16 px wide columns, top to bottom).
usage: py -3 -I tools/amiga_gfx.py FILE.gfx OUT.png [width]"""
import struct
import sys

sys.path.insert(0, __import__('os').path.dirname(__file__))
from png import write_png


def decode(data, width=320):
    pal = [struct.unpack_from('>H', data, 2 * i)[0] for i in range(32)]
    planes = []
    p = 64
    while p + 8 <= len(data) and data[p:p + 4] == b'VDAT':
        n = struct.unpack_from('>I', data, p + 4)[0]
        ch = data[p + 8:p + 8 + n]
        cnt = struct.unpack_from('>H', ch, 0)[0]
        cmds = ch[2:cnt]
        words = [struct.unpack_from('>H', ch, cnt + 2 * i)[0] for i in range((len(ch) - cnt) // 2)]
        out = []
        wi = 0
        for c in cmds:
            if wi >= len(words):
                break                                   # a padding command byte at the end
            c = c - 256 if c > 127 else c
            if c == 1 and wi + 1 >= len(words):
                break
            if c == 0:
                k = words[wi]; wi += 1
                out += words[wi:wi + k]; wi += k
            elif c == 1:
                k = words[wi]; v = words[wi + 1]; wi += 2
                out += [v] * k
            elif c < 0:
                out += words[wi:wi - c]; wi += -c
            else:
                out += [words[wi]] * c; wi += 1
        planes.append(out)
        p += 8 + n + (n & 1)
    cols = width // 16
    height = len(planes[0]) // cols if planes else 0
    pix = [[0] * width for _ in range(height)]
    for b, pl in enumerate(planes):
        for i, w in enumerate(pl[:cols * height]):
            x, y = (i // height) * 16, i % height
            for k in range(16):
                if w & (0x8000 >> k):
                    pix[y][x + k] |= 1 << b
    return pal, pix, len(planes)


def rgb(c):
    return bytes((((c >> 8) & 15) * 17, ((c >> 4) & 15) * 17, (c & 15) * 17))


if __name__ == '__main__':
    data = open(sys.argv[1], 'rb').read()
    width = int(sys.argv[3]) if len(sys.argv) > 3 else 320
    pal, pix, np_ = decode(data, width)
    print('%s: %d planes, %dx%d' % (sys.argv[1], np_, width, len(pix)))
    s = 2
    rows = []
    for row in pix:
        line = b''.join(rgb(pal[c]) * s for c in row)
        rows += [line] * s
    write_png(sys.argv[2], width * s, len(pix) * s, rows)
