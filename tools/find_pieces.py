"""Find bounding boxes of non-black connected pieces in a decoded PICS sheet.

usage: py -3 tools/find_pieces.py HALL1 [--bg N] [--min N]
Coordinates are top-down (after the bottom-up flip), in 320x200 pixels.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from extract_pics import decode  # noqa: E402
from vlib import ROOT  # noqa: E402


def load_sheet(name):
    data = open(os.path.join(ROOT, f"orig/game/dayviper/PICS/{name}.SDW"), "rb").read()
    pix = decode(data, 320, 1)[: 320 * 200]
    rows = [pix[y * 320:(y + 1) * 320] for y in range(200)]
    rows.reverse()
    return rows


def boxes(rows, bg=0, minpix=20):
    h, w = len(rows), len(rows[0])
    seen = [[False] * w for _ in range(h)]
    out = []
    for y in range(h):
        for x in range(w):
            if rows[y][x] != bg and not seen[y][x]:
                stack = [(x, y)]
                seen[y][x] = True
                x0 = x1 = x
                y0 = y1 = y
                n = 0
                while stack:
                    cx, cy = stack.pop()
                    n += 1
                    x0, x1, y0, y1 = min(x0, cx), max(x1, cx), min(y0, cy), max(y1, cy)
                    for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                        nx, ny = cx + dx, cy + dy
                        if 0 <= nx < w and 0 <= ny < h and not seen[ny][nx] and rows[ny][nx] != bg:
                            seen[ny][nx] = True
                            stack.append((nx, ny))
                if n >= minpix:
                    out.append((x0, y0, x1 - x0 + 1, y1 - y0 + 1, n))
    return sorted(out, key=lambda b: (b[1] // 20, b[0]))


def main():
    name = sys.argv[1]
    bg = int(sys.argv[sys.argv.index("--bg") + 1]) if "--bg" in sys.argv else 0
    mn = int(sys.argv[sys.argv.index("--min") + 1]) if "--min" in sys.argv else 20
    for (x, y, w, h, n) in boxes(load_sheet(name), bg, mn):
        print(f"x={x:3} y={y:3} w={w:3} h={h:3}  pixels={n}")


if __name__ == "__main__":
    main()
