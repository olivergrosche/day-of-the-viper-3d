"""Show 8-byte bitmap glyphs (1 byte per row, MSB left) from the image as ASCII art.
usage: py -3 -I tools/show_glyphs.py <addr> <count> [bytes_per_glyph] [first_code]"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vlib import Image, parse_addr

im = Image()
lin = parse_addr(sys.argv[1], im)
n = int(sys.argv[2], 0)
bpg = int(sys.argv[3], 0) if len(sys.argv) > 3 else 8
first = int(sys.argv[4], 0) if len(sys.argv) > 4 else 0
per_line = 12
for g0 in range(0, n, per_line):
    gs = range(g0, min(n, g0 + per_line))
    print("   ".join(f"{first + g:<8}"[:8] for g in gs))
    for row in range(bpg):
        line = []
        for g in gs:
            b = im.img[lin + g * bpg + row]
            line.append("".join("#" if b & (0x80 >> k) else "." for k in range(8)))
        print("   ".join(line))
    print()
