"""Dump a Day of the Viper maze file as an ASCII grid.

MAZEn.SDW: 1638 bytes = 819 big-endian u16 (Amiga byte order).
MAZE0.SAV / SAVEGAME: written by the DOS game, little-endian.

usage: py -3 tools/dump_maze.py <file> [width] [--le] [--hist]
"""
import struct
import sys
from collections import Counter

CH = "0#.+-|abcdefghijklmnopqrstuvwxyz"


def load(path, le=False):
    data = open(path, "rb").read()
    n = len(data) // 2
    return list(struct.unpack(("<" if le else ">") + f"{n}H", data[: 2 * n]))


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    le = "--le" in sys.argv
    words = load(args[0], le)
    w = int(args[1]) if len(args) > 1 else 39
    print(f"{len(words)} words, width {w}, rows {len(words) / w:.2f}")
    if "--hist" in sys.argv:
        for v, c in sorted(Counter(words).items()):
            print(f"  0x{v:04X} ({v:5}) x{c}")
    for r in range(0, len(words), w):
        row = words[r : r + w]
        print("".join(CH[v] if v < len(CH) else "?" for v in row))


if __name__ == "__main__":
    main()
