"""Crop a region of a PICS sheet to PNG: py -3 tools/crop_sheet.py SHEET x y w h out.png [scale]"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from find_pieces import load_sheet
from png import indexed_to_png
rows = load_sheet(sys.argv[1]); x, y, w, h = map(int, sys.argv[2:6])
pix = [rows[j][i] for j in range(y, y + h) for i in range(x, x + w)]
indexed_to_png(sys.argv[6], w, pix, scale=int(sys.argv[7]) if len(sys.argv) > 7 else 4)
