"""Decode GUARDS/GUARDn.SDW enemy sprites to PNG (+ one contact sheet).

Format (load_guard 0x00C96, draw 0x12071):
  u16le npairs, u16le width, then npairs x [colour, count] runs,
  horizontal, wrapping at width, rows bottom-up.

usage: py -3 tools/extract_guards.py
"""
import glob
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from png import indexed_to_png, EGA, write_png  # noqa: E402
from vlib import ROOT  # noqa: E402


def decode_guard(data):
    npairs, width = struct.unpack_from("<HH", data, 0)
    pix = []
    for i in range(npairs):
        c, n = data[4 + 2 * i], data[5 + 2 * i]
        pix += [c] * n
    h = (len(pix) + width - 1) // width
    pix += [0] * (h * width - len(pix))
    rows = [pix[y * width:(y + 1) * width] for y in range(h)]
    rows.reverse()
    return width, h, [p for r in rows for p in r], npairs


def main():
    files = sorted(glob.glob(os.path.join(ROOT, "orig/game/dayviper/GUARDS/*.SDW")),
                   key=lambda f: int(re.findall(r"\d+", os.path.basename(f))[0]))
    out = os.path.join(ROOT, "gfx", "guards")
    os.makedirs(out, exist_ok=True)
    sprites = []
    for f in files:
        data = open(f, "rb").read()
        w, h, pix, npairs = decode_guard(data)
        name = os.path.splitext(os.path.basename(f))[0]
        indexed_to_png(os.path.join(out, name + ".png"), w, pix, scale=2)
        extra = len(data) - 4 - 2 * npairs
        cols = sorted(set(pix))
        print(f"{name:8} {len(data):5} B  {w}x{h}  pairs {npairs}  extra {extra}  colours {cols}")
        sprites.append((name, w, h, pix))
    # contact sheet: 6 per row, magenta background so colour 0 is visible
    cw = max(s[1] for s in sprites) + 4
    ch = max(s[2] for s in sprites) + 4
    per = 6
    W, H = cw * per, ch * ((len(sprites) + per - 1) // per)
    canvas = [[(80, 0, 80)] * W for _ in range(H)]
    for i, (name, w, h, pix) in enumerate(sprites):
        ox, oy = (i % per) * cw + 2, (i // per) * ch + 2
        for y in range(h):
            for x in range(w):
                canvas[oy + y][ox + x] = EGA[pix[y * w + x] & 15]
    write_png(os.path.join(out, "_sheet.png"), W, H,
              [b"".join(bytes(c) for c in row) for row in canvas])
    print("sheet:", os.path.join(out, "_sheet.png"))


if __name__ == "__main__":
    main()
