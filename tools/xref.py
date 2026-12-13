"""Cross references (uses the code map, which understands relocations).

usage:
  py -3 tools/xref.py <addr>          code target: calls/jumps/far pointers to it
  py -3 tools/xref.py DS:0xXXXX       data: memory operands with that disp + immediates
  options: --imm  also list immediate operands equal to the value (for code addrs)
           -c N   show N instructions of context before each hit
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vlib import Image, parse_addr, DGROUP  # noqa: E402
import codemap  # noqa: E402


def fname(im, cm, pos):
    f = cm.func_of(pos)
    if f is None:
        return "?"
    return im.name(f) or f"sub_{f:05X}"


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("-")]
    im = Image()
    cm = codemap.load(im)
    ctx = 0
    if "-c" in sys.argv:
        ctx = int(sys.argv[sys.argv.index("-c") + 1])
        args = [a for a in args if a != str(ctx)]
    a = args[0]
    hits = []
    if a.upper().startswith("DS:"):
        off = int(a[3:], 16)
        for pos, (ln, flow, tl, text, mem, imm) in cm.insns.items():
            for (seg, base, disp) in mem:
                if (disp & 0xFFFF) == off and seg in ("ds", "es", "ss"):
                    hits.append((pos, "mem" + ("" if not base else f"[{base}]"), text))
                    break
            else:
                if off in imm:
                    hits.append((pos, "imm", text))
    else:
        lin = parse_addr(a, im)
        for frm, kind in sorted(cm.xrefs.get(lin, ())):
            t = cm.insns.get(frm, (0, 0, 0, ""))[3] if kind != "farptr" else f"far pointer at 0x{frm:05X}"
            hits.append((frm, kind, t))
        if "--imm" in sys.argv:
            seg = im.seg_of(lin)
            ip = lin - seg * 16
            for pos, (ln, flow, tl, text, mem, imm) in cm.insns.items():
                if ip in imm:
                    hits.append((pos, "imm", text))
    hits.sort()
    for pos, kind, text in hits:
        print(f"0x{pos:05X}  {kind:10} {fname(im, cm, pos):24} {text}")
        if ctx:
            prev = sorted(p for p in cm.insns if pos - 40 <= p < pos)[-ctx:]
            for p in prev:
                print(f"           0x{p:05X} {cm.insns[p][3]}")
    print(f"{len(hits)} refs")


if __name__ == "__main__":
    main()
