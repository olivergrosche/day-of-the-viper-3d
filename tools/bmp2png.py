"""Convert a 24/32-bit BMP to PNG: py -3 tools/bmp2png.py in.bmp out.png"""
import os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from png import write_png
d = open(sys.argv[1], "rb").read()
off = struct.unpack_from("<I", d, 10)[0]
w, h = struct.unpack_from("<ii", d, 18)
bpp = struct.unpack_from("<H", d, 28)[0] // 8
stride = (w * bpp + 3) & ~3
rows = []
for y in range(abs(h)):
    sy = (abs(h) - 1 - y) if h > 0 else y
    r = d[off + sy * stride: off + sy * stride + w * bpp]
    rows.append(b"".join(bytes((r[i + 2], r[i + 1], r[i])) for i in range(0, w * bpp, bpp)))
write_png(sys.argv[2], w, abs(h), rows)
