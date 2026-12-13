"""Shared helpers: load VIPER image, relocations, code segments, labels.

Address conventions (see CLAUDE.md):
  linear  0xLLLLL  = offset into the load image (seg*16+off, load segment 0)
  SSSS:OOOO        = image-relative segment:offset (as in the relocation table)
  DS:0xXXXX        = offset in DGROUP (DS = 0x18D4 -> linear 0x18D40 + X)
"""
import csv
import os
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
from mzinfo import mz_header, relocs as mz_relocs  # noqa: E402

BINARY = os.path.join(ROOT, "bin", "viper_orig.exe")
DGROUP = 0x18D4


class Image:
    def __init__(self, path=BINARY):
        self.path = path
        data = open(path, "rb").read()
        self.h = mz_header(data)
        self.img = data[self.h["hdr_size"]: self.h["image_end"]]
        self.relocs = mz_relocs(data, self.h)
        # linear positions of relocated words
        self.reloc_pos = set(seg * 16 + off for seg, off in self.relocs)
        self.segs = self._code_segments()
        self.labels, self.ds_labels, self.comments = load_labels()

    def u16(self, lin):
        return struct.unpack_from("<H", self.img, lin)[0]

    def _code_segments(self):
        segs = set()
        segs.add(self.h["cs"])
        for p in self.reloc_pos:
            # far call/jmp: 9A/EA off16 seg16 -> reloc at p, opcode at p-3
            if p >= 3 and self.img[p - 3] in (0x9A, 0xEA):
                segs.add(self.u16(p))
        return sorted(segs)

    def seg_of(self, lin):
        best = 0
        for s in self.segs:
            if s * 16 <= lin and lin - s * 16 < 0x10000:
                best = s
        return best

    def name(self, lin):
        return self.labels.get(lin)

    def ds_name(self, off):
        return self.ds_labels.get(off)


def parse_addr(s, image=None):
    """Return linear address for '0xLLLLL', 'SSSS:OOOO' or 'DS:0xXXXX'."""
    s = s.strip()
    if s.upper().startswith("DS:"):
        return DGROUP * 16 + int(s[3:], 16)
    if ":" in s:
        a, b = s.split(":")
        return int(a, 16) * 16 + int(b, 16)
    if image is not None and not s.lower().startswith("0x"):
        for lin, n in image.labels.items():
            if n == s:
                return lin
    return int(s, 16)


def load_labels():
    labels, ds_labels, comments = {}, {}, {}
    path = os.path.join(ROOT, "labels.csv")
    if not os.path.exists(path):
        return labels, ds_labels, comments
    with open(path, newline="", encoding="utf-8") as f:
        for row in csv.reader(f):
            if not row or row[0].startswith("#") or row[0] == "addr":
                continue
            addr = row[0].strip()
            name = row[1].strip() if len(row) > 1 else ""
            com = row[2].strip() if len(row) > 2 else ""
            if addr.upper().startswith("DS:"):
                off = int(addr[3:], 16)
                ds_labels[off] = name
                if com:
                    comments[("ds", off)] = com
            else:
                lin = parse_addr(addr)
                if name:
                    labels[lin] = name
                if com:
                    comments[lin] = com
    return labels, ds_labels, comments
