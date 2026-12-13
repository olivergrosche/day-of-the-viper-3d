"""Dump the screen hotspot table in the far data segment 1775 (records of 5 words:
x0 y0 x1 y1 name, name = near pointer into DGROUP). Scans for the run of valid records.
usage: py -3 -I tools/dump_hotspots.py [start_off end_off]   (offsets in segment 1775)"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vlib import Image, DGROUP

im = Image()
FAR, DS = 0x17750, DGROUP * 16


def name(ptr):
    s = bytearray()
    while len(s) < 60 and 32 <= im.img[DS + ptr + len(s)] < 127:
        s.append(im.img[DS + ptr + len(s)])
    return s.decode()


def valid(off):
    x0, y0, x1, y1, p = [im.u16(FAR + off + 2 * k) for k in range(5)]
    return x0 <= x1 <= 319 and y0 <= y1 <= 199 and 0x100 <= p < 0x8000 and len(name(p)) >= 3


start = int(sys.argv[1], 0) if len(sys.argv) > 2 else None
end = int(sys.argv[2], 0) if len(sys.argv) > 2 else None
if start is None:
    # find the longest run of valid 10-byte records
    best = (0, 0)
    for s0 in range(0, 0x7B4, 2):
        n = 0
        while s0 + n * 10 < 0x7B4 and valid(s0 + n * 10):
            n += 1
        if n > best[1]:
            best = (s0, n)
    start, end = best[0], best[0] + best[1] * 10
for off in range(start, end, 10):
    x0, y0, x1, y1, p = [im.u16(FAR + off + 2 * k) for k in range(5)]
    print(f"1775:{off:04X}  ({x0:3},{y0:3})-({x1:3},{y1:3})  {x1 - x0 + 1:3}x{y1 - y0 + 1:<3} DS:0x{p:04X} {name(p)}")
