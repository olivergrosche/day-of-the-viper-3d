"""Byte-pattern search in the VIPER load image. '??' = wildcard byte.

usage: py -3 tools/search_bytes.py <hex> [--context N] [--disasm [N]]
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vlib import Image, DGROUP  # noqa: E402
from dis import disasm  # noqa: E402


def main():
    args = sys.argv[1:]
    hexs = []
    i = 0
    while i < len(args) and not args[i].startswith("--"):
        hexs.append(args[i])
        i += 1
    pat = "".join(hexs).replace(" ", "")
    rx = b""
    for j in range(0, len(pat), 2):
        h = pat[j:j + 2]
        rx += b"." if h == "??" else re.escape(bytes([int(h, 16)]))
    ctx = int(args[args.index("--context") + 1]) if "--context" in args else 0
    dn = None
    if "--disasm" in args:
        k = args.index("--disasm")
        dn = int(args[k + 1]) if k + 1 < len(args) and args[k + 1].isdigit() else 8
    im = Image()
    n = 0
    for m in re.finditer(rx, im.img, re.S):
        p = m.start()
        ds = f" DS:0x{p - DGROUP * 16:04X}" if p >= DGROUP * 16 else ""
        print(f"0x{p:05X}{ds}  {im.img[max(0, p - ctx):p + len(m.group()) + ctx].hex(' ')}")
        if dn:
            print(disasm(im, p, dn))
        n += 1
    print(f"{n} hits")


if __name__ == "__main__":
    main()
