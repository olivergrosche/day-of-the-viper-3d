"""Decode the per-maze setup scripts at DS:0x515E (interpreted by run_maze_script 0x03876).
Record per maze: pos(start) dir, then ops until -1. pos word = y*128 + x*2.
  0 pos type        set cell type
  1 n code*n        items on random floor/room cells without content
  2 n               n random room items (room_item_table) into empty inventory slots
  3                 hide a random 10x10 area (bit 0x800) = hide_area 0x0371E
  4 n (type pos)*n  robots at fixed positions (load guard type into a slot)
  5 n type          n robots of one type on random floor cells
  6 n code*n        items on random floor cells without content
  7 n code*n        given items into empty inventory slots
  8 n code pos*n    item code at fixed positions
usage: py -3 -I tools/dump_scripts.py [--raw]"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vlib import Image, DGROUP

im = Image()
ds = DGROUP * 16
p = ds + 0x515E
names = {}
for code in range(0x57):
    rec = 0x17750 + 0x07B4 + code * 10
    q = ds + im.u16(rec)
    s = bytearray()
    while 32 <= im.img[q + len(s)] < 127 and len(s) < 40:
        s.append(im.img[q + len(s)])
    names[code] = s.decode() or f"#{code:02X}"


def w():
    global p
    v = im.u16(p)
    p += 2
    return v - 0x10000 if v >= 0x8000 else v


def pos(v):
    y = int(v / 128)
    return f"({(v - y * 128) // 2},{y})"


def item(c):
    return names.get(c if c <= 0x51 else 0x0B, f"#{c:02X}")


def record_start(maze):
    # like the original: skip words until <maze> words equal to -1 were passed
    q, seen = ds + 0x515E, 0
    while seen != maze:
        if im.u16(q) == 0xFFFF:
            seen += 1
        q += 2
    return q


for maze in range(25):
    p = record_start(maze)
    start = p
    st = w()
    d = w()
    print(f"MAZE{maze:<2} @DS:0x{start - ds:04X} start {pos(st)} dir {d}")
    while True:
        op = w()
        if op == -1:
            break
        if op == 0:
            a, t = w(), w()
            print(f"   0 cell {pos(a)} type {t}")
        elif op in (1, 6, 7):
            n = w()
            cs = [w() for _ in range(n)]
            what = {1: "floor/room", 6: "floor", 7: "inventory"}[op]
            print(f"   {op} {n} items -> {what}: " + ", ".join(item(c) for c in cs))
        elif op == 2:
            print(f"   2 {w()} random room items -> inventory")
        elif op == 3:
            print("   3 hide area")
        elif op == 4:
            n = w()
            rs = [(w(), w()) for _ in range(n)]
            print(f"   4 {n} robots fixed: " + ", ".join(f"type {t} at {pos(a)}" for t, a in rs))
        elif op == 5:
            n, t = w(), w()
            print(f"   5 {n} robots of type {t} random")
        elif op == 8:
            n, c = w(), w()
            ps = [w() for _ in range(n)]
            print(f"   8 {item(c)} at " + " ".join(pos(a) for a in ps))
        else:
            # the original skips unknown words (loop just reads the next op)
            print(f"   (skipped word {op} at DS:0x{p - 2 - ds:04X})")
    if p - ds > (record_start(maze + 1) - ds if maze < 24 else 0x66FE):
        print(f"   !! ran past the end of its record into the next one (original data bug)")
print(f"last record ends DS:0x{p - ds:04X}")
