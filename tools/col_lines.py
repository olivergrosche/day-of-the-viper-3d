"""Columns where colour c spans >= minlen vertically: py -3 tools/col_lines.py ROOMS 14 y0 y1"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from find_pieces import load_sheet
rows = load_sheet(sys.argv[1]); c = int(sys.argv[2]); y0, y1 = int(sys.argv[3]), int(sys.argv[4])
print([x for x in range(320) if all(rows[y][x] == c for y in range(y0, y1))])
