"""Decode Day of the Viper .SDW pictures (PICS/*.SDW) to PNG.

Format (from loader 0x11A18 / decoder 0x11C30, mode 1 = flag bit0 set):
  stream of triplets [c1c2, n1, n2]: hi nibble c1 drawn n1 pixels, lo nibble c2 drawn n2 pixels.
  Runs are horizontal, wrap at the picture width (320); a run count of 0 draws nothing.
Mode 0 (flag even, decoder 0x11BE7): pairs [colour, count].

usage: py -3 tools/extract_pics.py [file.SDW ...] [--mode 0|1] [--width N] [--noflip]
       (no files: all of orig/game/dayviper/PICS -> gfx/pics/)
"""
import glob
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from png import indexed_to_png  # noqa: E402
from vlib import ROOT  # noqa: E402


def decode(data, width=320, mode=1):
    pix = []
    i = 0
    n = len(data)
    if mode == 1:
        while i + 2 < n + 1 and i < n:
            b = data[i]
            n1 = data[i + 1] if i + 1 < n else 0
            n2 = data[i + 2] if i + 2 < n else 0
            pix += [b >> 4] * n1 + [b & 15] * n2
            i += 3
    else:
        while i + 1 < n:
            pix += [data[i]] * data[i + 1]
            i += 2
    return pix


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    mode = 1
    width = 320
    if "--mode" in sys.argv:
        mode = int(sys.argv[sys.argv.index("--mode") + 1])
        args = [a for a in args if a != str(mode)]
    if "--width" in sys.argv:
        width = int(sys.argv[sys.argv.index("--width") + 1])
        args = [a for a in args if a != str(width)]
    files = args or sorted(glob.glob(os.path.join(ROOT, "orig/game/dayviper/PICS/*.SDW")))
    out = os.path.join(ROOT, "gfx", "pics")
    os.makedirs(out, exist_ok=True)
    for f in files:
        data = open(f, "rb").read()
        pix = decode(data, width, mode)
        h = len(pix) // width
        rest = len(pix) - h * width
        pix = pix[: h * width]
        if "--noflip" not in sys.argv:  # stored bottom-up (decoder decrements y)
            rows = [pix[y * width:(y + 1) * width] for y in range(h)]
            pix = [p for r in reversed(rows) for p in r]
        name = os.path.splitext(os.path.basename(f))[0]
        dst = os.path.join(out, name + ".png")
        if h:
            indexed_to_png(dst, width, pix, scale=2)
        print(f"{name:10} {len(data):6} B -> {width}x{h} (+{rest} px)  {dst if h else ''}")


if __name__ == "__main__":
    main()
