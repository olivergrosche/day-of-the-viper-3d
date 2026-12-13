"""Dump the item table in the far data segment 1775: item c = icon rect x0 y0 x1 y1 (in OBJS.SDW) at
1775:07AC + 10c, near pointer to its name at 1775:07B4 + 10c (rect first, then name).
usage: py -3 -I tools/dump_items.py [count]"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vlib import Image, DGROUP

im = Image()
ds = DGROUP * 16
n = int(sys.argv[1], 0) if len(sys.argv) > 1 else 0x80
for code in range(n):
    rec = 0x17750 + 0x07AC + code * 10
    w = [im.u16(rec + 8)] + [im.u16(rec + 2 * k) for k in range(4)]
    p = ds + w[0]
    name = bytearray()
    while 0 < len(name) + 1 < 40 and 32 <= im.img[p + len(name)] < 127:
        name.append(im.img[p + len(name)])
    print(f"0x{code:02X} {code:3d}  name@DS:0x{w[0]:04X} {name.decode():24} " + " ".join(f"{v:04X}" for v in w[1:]))
