"""Hex dump of DGROUP memory: py -3 tools/ds_dump.py DS:0xXXXX nbytes"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vlib import Image, parse_addr, DGROUP
im = Image()
lin = parse_addr(sys.argv[1], im); n = int(sys.argv[2], 0)
for i in range(0, n, 16):
    p = lin + i
    b = im.img[p:p + min(16, n - i)]
    print(f"DS:0x{p - DGROUP * 16:04X}  {b.hex(' '):48}  {''.join(chr(c) if 32 <= c < 127 else '.' for c in b)}")
