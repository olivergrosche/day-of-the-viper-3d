"""Find grid lines of a given colour in a PICS sheet: py -3 tools/grid_lines.py ROOMS 14"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from find_pieces import load_sheet
rows = load_sheet(sys.argv[1]); c = int(sys.argv[2])
# horizontal runs of colour c with length >= 20
for y, r in enumerate(rows):
    runs, x = [], 0
    while x < 320:
        if r[x] == c:
            s = x
            while x < 320 and r[x] == c: x += 1
            if x - s >= 20: runs.append((s, x - 1))
        else: x += 1
    if runs: print("y", y, runs)
