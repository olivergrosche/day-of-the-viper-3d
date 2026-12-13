"""Upscale a guard sprite PNG region for inspection: py -3 tools/zoom_png.py GUARDn scale"""
import os, sys, struct
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from extract_guards import decode_guard
from png import write_png, EGA
from vlib import ROOT
n, s = sys.argv[1], int(sys.argv[2])
w, h, pix, _ = decode_guard(open(os.path.join(ROOT, f"orig/game/dayviper/GUARDS/{n}.SDW"), "rb").read())
rows = []
for y in range(h):
    row = b"".join((bytes((80, 0, 80)) if pix[y*w+x] == 0 else bytes(EGA[pix[y*w+x]])) * s for x in range(w))
    rows += [row] * s
write_png(os.path.join(ROOT, "gfx", "guards", f"{n}_zoom.png"), w * s, h * s, rows)
