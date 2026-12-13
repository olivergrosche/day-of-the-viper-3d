"""Recursive-descent code map for VIPER.

Seeds: program entry, all far-call/jmp targets (relocated 9A/EA), near call targets,
switch jump tables (jmp cs:[bx+tbl]). Results cached in bin/codemap.pkl.
--funcs: function list, --gaps: unreached ranges, --switches: jump tables with targets.

usage:
  py -3 tools/codemap.py            rebuild + summary
  py -3 tools/codemap.py --funcs    list functions (addr, size, callers, name)
  py -3 tools/codemap.py --gaps     list unexplored byte ranges below DGROUP
"""
import os
import pickle
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vlib import Image, ROOT, DGROUP  # noqa: E402
from instruction_set import decode  # noqa: E402

CACHE = os.path.join(ROOT, "bin", "codemap.pkl")
CODE_END = DGROUP * 16


class CodeMap:
    def __init__(self, im):
        self.im = im
        self.insns = {}      # pos -> (length, flow, target_linear, text, mem, imm)
        self.funcs = {}      # start linear -> dict(seg, end, callers=set(), calls=set())
        self.xrefs = {}      # target linear -> set of (from_pos, kind)
        self.owner = {}      # pos -> function start
        self.tables = {}     # table linear -> (count, func)

    def add_xref(self, tgt, frm, kind):
        self.xrefs.setdefault(tgt, set()).add((frm, kind))

    def build(self):
        im = self.im
        todo = [(im.h["cs"] * 16 + im.h["ip"], im.h["cs"])]
        for p in sorted(im.reloc_pos):
            if p >= 3 and im.img[p - 3] in (0x9A, 0xEA) and p - 3 < CODE_END:
                s = im.u16(p)
                o = im.u16(p - 2)
                todo.append((s * 16 + o, s))
        # far function pointers stored in data: relocated seg word preceded by an offset
        segset = set(im.segs)
        for p in sorted(im.reloc_pos):
            if p >= CODE_END and im.u16(p) in segset:
                s = im.u16(p)
                o = im.u16(p - 2)
                if s * 16 + o < CODE_END:
                    todo.append((s * 16 + o, s))
                    self.add_xref(s * 16 + o, p - 2, "farptr")
        seen = set()
        self._run(todo, seen)
        # second pass: MSC prologues (push bp; mov bp,sp) in unexplored ranges
        for _ in range(3):
            extra = []
            cov = bytearray(CODE_END)
            for p, v in self.insns.items():
                cov[p:p + v[0]] = b"\1" * v[0]
            img = im.img
            i = img.find(b"\x55\x8b\xec", 0, CODE_END)
            while i >= 0:
                if not cov[i]:
                    extra.append((i, im.seg_of(i)))
                i = img.find(b"\x55\x8b\xec", i + 1, CODE_END)
            if not extra:
                break
            self._run(extra, seen)
        return self

    def _run(self, todo, seen):
        while todo:
            start, seg = todo.pop()
            if start in seen or start >= CODE_END:
                continue
            seen.add(start)
            f = self.funcs.setdefault(start, dict(seg=seg, end=start, calls=set()))
            new = self._trace(start, seg, f)
            todo.extend(new)

    def _trace(self, start, seg, f):
        im = self.im
        base = seg * 16
        work = [start]
        newfuncs = []
        recent = []
        while work:
            pos = work.pop()
            recent = []
            while 0 <= pos < CODE_END:
                if pos in self.insns:
                    break
                ins = decode(im.img, pos, pos - base)
                if ins.bad:
                    break
                tl = None
                if ins.flow in ("jmp", "jcc", "call") and ins.target is not None:
                    tl = base + ins.target
                elif ins.flow in ("callf", "jmpf"):
                    tl = ins.target[0] * 16 + ins.target[1]
                self.insns[pos] = (ins.length, ins.flow, tl, ins.text(), ins.mem, ins.imm)
                self.owner[pos] = start
                f["end"] = max(f["end"], pos + ins.length)
                recent.append(ins)
                recent = recent[-8:]
                nxt = pos + ins.length
                if ins.flow == "call":
                    self.add_xref(tl, pos, "call")
                    f["calls"].add(tl)
                    newfuncs.append((tl, seg))
                elif ins.flow == "callf":
                    self.add_xref(tl, pos, "callf")
                    f["calls"].add(tl)
                    newfuncs.append((tl, ins.target[0]))
                elif ins.flow == "jcc":
                    self.add_xref(tl, pos, "jcc")
                    work.append(tl)
                elif ins.flow == "jmp":
                    self.add_xref(tl, pos, "jmp")
                    work.append(tl)
                    break
                elif ins.flow == "jmpf":
                    self.add_xref(tl, pos, "jmpf")
                    newfuncs.append((tl, ins.target[0]))
                    break
                elif ins.flow == "jmpi":
                    for t in self._jump_table(ins, recent, base, start, pos):
                        self.add_xref(t, pos, "switch")
                        work.append(t)
                    break
                elif ins.flow in ("ret", "retf", "iret", "hlt"):
                    break
                elif ins.flow == "int" and ins.imm and ins.imm[0] == 0x20:
                    break
                elif ins.flow == "int" and ins.imm and ins.imm[0] == 0x21 and self._is_exit(recent):
                    break
                pos = nxt
        return newfuncs

    def _is_exit(self, recent):
        # mov ah,4Ch / mov ax,4Cxx before int 21h
        for ins in reversed(recent[:-1][-3:]):
            t = ins.text()
            if t.startswith("mov ah, 0x4C") or t.startswith("mov ax, 0x4C"):
                return True
        return False

    def _jump_table(self, ins, recent, base, func, jpos=None):
        """MSC switch: jmp word cs:[bx+tbl] ; count from preceding cmp reg, N."""
        if not ins.mem:
            return []
        seg, breg, disp = ins.mem[0]
        if seg != "cs" or breg not in ("bx", "si", "di"):
            return []
        count = None
        for r in reversed(recent[:-1]):
            t = r.text()
            if t.startswith("cmp ") and r.imm:
                count = r.imm[-1] + 1
                break
        if count is None and jpos is not None:
            # MSC: "cmp ax,N / jbe ok / jmp default / ok: add ax,ax / xchg ax,bx / jmp cs:[bx+tbl]":
            # the cmp sits before a jump, so it is not in this run of instructions
            b = self.im.img
            for back in range(6, 20):
                q = jpos - back
                if b[q] == 0x3D and b[q + 3] in (0x76, 0x77):
                    count = (b[q + 1] | b[q + 2] << 8) + 1
                    break
                if b[q] == 0x83 and b[q + 1] == 0xF8 and b[q + 3] in (0x76, 0x77):
                    count = b[q + 2] + 1
                    break
        if count is None or count > 256:
            count = 0
        tbl = base + (disp & 0xFFFF)
        out = []
        for i in range(count):
            p = tbl + 2 * i
            if p + 1 >= len(self.im.img):
                break
            out.append(base + self.im.u16(p))
        self.tables[tbl] = (count, func, jpos, out)
        return out

    def func_of(self, pos):
        return self.owner.get(pos)

    def save(self):
        with open(CACHE, "wb") as fh:
            pickle.dump((self.insns, self.funcs, self.xrefs, self.owner, self.tables), fh)


def load(im=None):
    im = im or Image()
    cm = CodeMap(im)
    if os.path.exists(CACHE) and os.path.getmtime(CACHE) > os.path.getmtime(im.path):
        with open(CACHE, "rb") as fh:
            cm.insns, cm.funcs, cm.xrefs, cm.owner, cm.tables = pickle.load(fh)
    else:
        cm.build()
        cm.save()
    return cm


def main():
    im = Image()
    if "--switches" in sys.argv:
        # jmp instruction, table, count, targets (for ghidra/scripts/ViperPre.java)
        cm = load(im)
        for tbl in sorted(cm.tables):
            count, func, jpos, out = cm.tables[tbl]
            if jpos is None or not out:
                continue
            print(f"0x{jpos:05X} 0x{tbl:05X} {count} " + " ".join(f"0x{t:05X}" for t in out))
        return
    if "--funcs" in sys.argv or "--gaps" in sys.argv:
        cm = load(im)
    else:
        cm = CodeMap(im).build()
        cm.save()
    covered = sum(v[0] for v in cm.insns.values())
    if "--funcs" in sys.argv:
        for s in sorted(cm.funcs):
            f = cm.funcs[s]
            callers = len([x for x in cm.xrefs.get(s, ()) if x[1] in ("call", "callf")])
            n = im.name(s) or ""
            print(f"0x{s:05X} {f['seg']:04X}:{s - f['seg'] * 16:04X} size {f['end'] - s:5} callers {callers:3}  {n}")
        return
    if "--gaps" in sys.argv:
        pos = 0
        cov = sorted((p, p + v[0]) for p, v in cm.insns.items())
        last = 0
        for a, b in cov:
            if a > last + 8:
                print(f"gap 0x{last:05X}-0x{a:05X} ({a - last} B)")
            last = max(last, b)
        if CODE_END > last:
            print(f"gap 0x{last:05X}-0x{CODE_END:05X} ({CODE_END - last} B)")
        return
    print(f"functions: {len(cm.funcs)}  instructions: {len(cm.insns)}  "
          f"code bytes covered: {covered} of {CODE_END} ({100 * covered / CODE_END:.1f}%)")
    print(f"code segments: {len(im.segs)}: " + " ".join(f"{s:04X}" for s in im.segs))
    print(f"switch tables: {len(cm.tables)}")


if __name__ == "__main__":
    main()
