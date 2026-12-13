"""Which way do the start directions of the maze scripts face?
For each maze: start cell, start dir (1..4) and which neighbours are open (not wall) in the template.
usage: py -3 -I tools/check_start_dir.py"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vlib import Image, DGROUP

GAME = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "orig", "game", "dayviper", "MAZES")
im = Image()
ds = DGROUP * 16


def start_of(maze):
    q, seen = ds + 0x515E, 0
    while seen != maze:
        if im.u16(q) == 0xFFFF:
            seen += 1
        q += 2
    w = im.u16(q)
    w = w - 0x10000 if w >= 0x8000 else w
    y = int(w / 128)
    return (w - y * 128) // 2, y, im.u16(q + 2)


tally = {}
for maze in range(25):
    d = open(os.path.join(GAME, f"MAZE{maze}.SDW"), "rb").read()
    cell = lambda x, y: (d[(y * 39 + x) * 2] << 8 | d[(y * 39 + x) * 2 + 1]) if 0 <= x < 39 and 0 <= y < 21 else 1
    x, y, dr = start_of(maze)
    opn = {n: (cell(x + dx, y + dy) & 15) not in (0, 1) for n, (dx, dy) in
           {"N": (0, -1), "E": (1, 0), "S": (0, 1), "W": (-1, 0)}.items()}
    print(f"MAZE{maze:<2} start ({x:2},{y:2}) dir {dr}  open " + " ".join(k for k, v in opn.items() if v))
    for k, v in opn.items():
        tally.setdefault(dr, {}).setdefault(k, 0)
        tally[dr][k] += v
for dr in sorted(tally):
    print(f"dir {dr}: open counts {tally[dr]}")
