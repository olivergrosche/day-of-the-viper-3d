"""Compare MAZEn.SDW template with a runtime save (MAZE0.SAV, little-endian).
usage: py -3 tools/cmp_maze_sav.py MAZE0.SDW MAZE0.SAV"""
import os, struct, sys
from collections import Counter
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vlib import ROOT
d = os.path.join(ROOT, "orig/game/dayviper/MAZES")
a = open(os.path.join(d, sys.argv[1]), "rb").read()
b = open(os.path.join(d, sys.argv[2]), "rb").read()
print(len(a), len(b))
ta = struct.unpack(">819H", a[:1638])
tb = struct.unpack("<%dH" % (len(b) // 2), b[: len(b) // 2 * 2])
diff = Counter()
for i in range(819):
    if ta[i] != tb[i]:
        diff[(ta[i], tb[i])] += 1
for (x, y), n in sorted(diff.items()):
    print(f"  template {x} -> save 0x{y:04X} ({y:5}) lo=0x{y & 0xFF:02X} hi=0x{y >> 8:02X}  x{n}")
print("extra words after 819:", [hex(v) for v in tb[819:]])
