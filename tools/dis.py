"""Targeted 8086 disassembler for VIPER (auto-loads labels.csv).

usage:
  py -3 tools/dis.py <addr> [lines]        linear 0xLLLLL, SSSS:OOOO or label name
  py -3 tools/dis.py <addr> --func         until the function's last ret
  options: --seg SSSS  force code segment
"""
import sys
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vlib import Image, parse_addr, DGROUP  # noqa: E402
from instruction_set import decode  # noqa: E402


def annotate(im, ins, seg):
    notes = []
    base = seg * 16
    if ins.flow in ("call", "jmp", "jcc") and ins.target is not None:
        lin = base + ins.target
        n = im.name(lin)
        if n:
            notes.append(n)
        elif ins.flow == "call":
            notes.append(f"-> 0x{lin:05X}")
    if ins.flow in ("callf", "jmpf"):
        s, o = ins.target
        lin = s * 16 + o
        n = im.name(lin)
        notes.append(n if n else f"-> 0x{lin:05X}")
    for (mseg, basereg, disp) in ins.mem:
        if mseg == "ds" and basereg == "" and im.ds_name(disp & 0xFFFF):
            notes.append(f"{im.ds_name(disp & 0xFFFF)}")
        elif mseg == "ds" and basereg == "" :
            pass
    # relocated immediates = segment constants
    for i in range(ins.pos + 1, ins.pos + ins.length - 1):
        if i in im.reloc_pos and ins.flow not in ("callf", "jmpf"):
            v = im.u16(i)
            notes.append("seg DGROUP" if v == DGROUP else f"seg 0x{v:04X}")
    c = im.comments.get(ins.pos)
    if c:
        notes.append(c)
    return notes


def disasm(im, lin, lines=40, func=False, seg=None):
    seg = im.seg_of(lin) if seg is None else seg
    out = []
    pos = lin
    maxt = lin
    n = 0
    while pos < len(im.img):
        ip = pos - seg * 16
        ins = decode(im.img, pos, ip)
        lab = im.name(pos)
        if lab:
            out.append(f"{lab}:")
        notes = annotate(im, ins, seg)
        hexb = ins.raw.hex(" ")
        if len(hexb) > 23:
            hexb = hexb[:21] + ".."
        line = f"  {seg:04X}:{ip:04X} {pos:05X}  {hexb:23}  {ins.text()}"
        if notes:
            line = f"{line:70} ; " + "; ".join(notes)
        out.append(line)
        n += 1
        if ins.flow in ("jcc", "jmp") and ins.target is not None:
            t = seg * 16 + ins.target
            if t > maxt:
                maxt = t
        pos += max(1, ins.length)
        if func:
            if ins.flow in ("ret", "retf", "iret", "jmp", "jmpi", "jmpf") and pos > maxt:
                break
            if n > 3000:
                break
        elif n >= lines:
            break
    return "\n".join(out)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    im = Image()
    seg = None
    if "--seg" in sys.argv:
        seg = int(sys.argv[sys.argv.index("--seg") + 1], 16)
        args = [a for a in args if a != sys.argv[sys.argv.index("--seg") + 1]]
    lin = parse_addr(args[0], im)
    lines = int(args[1]) if len(args) > 1 else 40
    print(disasm(im, lin, lines, "--func" in sys.argv, seg))


if __name__ == "__main__":
    main()
