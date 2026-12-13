"""Find where a rectangle of one SDW picture appears (pixel-exact) in another, near a given point.
usage: py -3 -I tools/find_sprite_in.py SRC.SDW x0 y0 x1 y1 DST.SDW near_x near_y [radius]
Coordinates top-down (as in the PNGs)."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from extract_pics import decode  # noqa: E402


def decode_sdw(data, width=320):
    pix = decode(data, width, 1)
    h = len(pix) // width
    rows = [pix[y * width:(y + 1) * width] for y in range(h)]
    return list(reversed(rows))          # top-down like the PNGs


def main():
    src = decode_sdw(open(sys.argv[1], "rb").read())
    x0, y0, x1, y1 = map(int, sys.argv[2:6])
    dst = decode_sdw(open(sys.argv[6], "rb").read())
    nx, ny = int(sys.argv[7]), int(sys.argv[8])
    rad = int(sys.argv[9]) if len(sys.argv) > 9 else 24
    w, h = x1 - x0 + 1, y1 - y0 + 1
    sw = len(src[0])
    hits = []
    for dy in range(-rad, rad + 1):
        for dx in range(-rad, rad + 1):
            X, Y = nx + dx, ny + dy
            if X < 0 or Y < 0 or Y + h > len(dst) or X + w > len(dst[0]):
                continue
            same = sum(src[y0 + j][x0 + i] == dst[Y + j][X + i] for j in range(h) for i in range(w))
            hits.append((same, X, Y))
    hits.sort(reverse=True)
    for same, X, Y in hits[:5]:
        print(f"at ({X},{Y}) {same}/{w * h} pixels equal")


if __name__ == "__main__":
    main()
