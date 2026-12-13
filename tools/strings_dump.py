"""Dump printable strings from the VIPER load image.

usage: py -3 tools/strings_dump.py [-g regex] [-r START END] [-n MINLEN]
Shows linear address and, inside DGROUP, the DS offset.
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vlib import Image, DGROUP, parse_addr  # noqa: E402


def main():
    im = Image()
    a = sys.argv[1:]
    pat = None
    lo, hi = 0, len(im.img)
    minlen = 4
    if "-g" in a:
        pat = re.compile(a[a.index("-g") + 1], re.I)
    if "-r" in a:
        i = a.index("-r")
        lo, hi = parse_addr(a[i + 1]), parse_addr(a[i + 2])
    if "-n" in a:
        minlen = int(a[a.index("-n") + 1])
    img = im.img
    i = lo
    base = DGROUP * 16
    while i < hi:
        j = i
        while j < hi and (32 <= img[j] < 127 or img[j] in (9, 10, 13)):
            j += 1
        if j - i >= minlen:
            s = img[i:j].decode("latin-1")
            if pat is None or pat.search(s):
                ds = f"DS:0x{i - base:04X}" if i >= base else "          "
                print(f"0x{i:05X} {ds}  {s!r}")
            i = j
        else:
            i += 1


if __name__ == "__main__":
    main()
