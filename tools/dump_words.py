"""Dump 16-bit words from the unpacked image.
usage: py -3 -I tools/dump_words.py <addr> <count> [--signed]
addr: linear 0xLLLLL, SSSS:OOOO or DS:0xXXXX (see CLAUDE.md)"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vlib import Image, parse_addr

im = Image()
lin = parse_addr(sys.argv[1], im)
n = int(sys.argv[2], 0)
signed = "--signed" in sys.argv
vals = []
for i in range(n):
    w = im.u16(lin + 2 * i)
    if signed and w >= 0x8000:
        w -= 0x10000
    vals.append(w)
for i in range(0, n, 8):
    row = vals[i:i + 8]
    txt = " ".join(f"{v:6d}" if signed else f"0x{v:04X}" for v in row)
    print(f"0x{lin + 2 * i:05X} [{i:3d}]  {txt}")
