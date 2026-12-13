"""8086/80186 (+x87 and MSC INT 34h-3Dh FP-emulator) instruction decoder.

decode(buf, pos, ip) -> Insn
  buf  : bytes of the load image
  pos  : linear offset of the instruction in buf
  ip   : IP value of the instruction (offset inside its code segment)

Insn fields:
  length, mnem, ops (list of operand strings), prefix (str)
  flow   : None | 'jmp' | 'jcc' | 'call' | 'ret' | 'retf' | 'iret' | 'jmpi' | 'calli'
           | 'callf' | 'jmpf' | 'int' | 'hlt'
  target : near IP target (int) for jmp/jcc/call, (seg, off) for callf/jmpf
  mem    : list of (seg_override or default seg, base-regs-string, disp) for memory operands
  imm    : immediate values (list of ints)
  bad    : True if the bytes don't decode
"""
import struct

R8 = ["al", "cl", "dl", "bl", "ah", "ch", "dh", "bh"]
R16 = ["ax", "cx", "dx", "bx", "sp", "bp", "si", "di"]
SR = ["es", "cs", "ss", "ds", "?s4", "?s5", "?s6", "?s7"]
RM16 = ["bx+si", "bx+di", "bp+si", "bp+di", "si", "di", "bp", "bx"]
ALU = ["add", "or", "adc", "sbb", "and", "sub", "xor", "cmp"]
SHF = ["rol", "ror", "rcl", "rcr", "shl", "shr", "sal", "sar"]
JCC = ["jo", "jno", "jb", "jae", "jz", "jnz", "jbe", "ja",
       "js", "jns", "jp", "jnp", "jl", "jge", "jle", "jg"]

# x87 tables (memory forms), index [esc-0xD8][reg]
FPU_MEM = [
    ["fadd dword", "fmul dword", "fcom dword", "fcomp dword", "fsub dword", "fsubr dword", "fdiv dword", "fdivr dword"],
    ["fld dword", "?", "fst dword", "fstp dword", "fldenv", "fldcw", "fstenv", "fstcw"],
    ["fiadd dword", "fimul dword", "ficom dword", "ficomp dword", "fisub dword", "fisubr dword", "fidiv dword", "fidivr dword"],
    ["fild dword", "?", "fist dword", "fistp dword", "?", "fld tbyte", "?", "fstp tbyte"],
    ["fadd qword", "fmul qword", "fcom qword", "fcomp qword", "fsub qword", "fsubr qword", "fdiv qword", "fdivr qword"],
    ["fld qword", "?", "fst qword", "fstp qword", "frstor", "?", "fsave", "fstsw"],
    ["fiadd word", "fimul word", "ficom word", "ficomp word", "fisub word", "fisubr word", "fidiv word", "fidivr word"],
    ["fild word", "?", "fist word", "fistp word", "fbld", "fild qword", "fbstp", "fistp qword"],
]
FPU_REG = {
    0xD8: ["fadd", "fmul", "fcom", "fcomp", "fsub", "fsubr", "fdiv", "fdivr"],
    0xD9: ["fld", "fxch", None, "fstp1", None, None, None, None],
    0xDC: ["fadd>", "fmul>", "fcom2", "fcomp3", "fsubr>", "fsub>", "fdivr>", "fdiv>"],
    0xDD: ["ffree", "fxch4", "fst", "fstp", "fucom", "fucomp", None, None],
    0xDE: ["faddp", "fmulp", "fcomp5", None, "fsubrp", "fsubp", "fdivrp", "fdivp"],
    0xDF: ["ffreep", "fxch7", "fstp8", "fstp9", None, None, None, None],
}
FPU_D9_SPECIAL = {
    0xD0: "fnop", 0xE0: "fchs", 0xE1: "fabs", 0xE4: "ftst", 0xE5: "fxam",
    0xE8: "fld1", 0xE9: "fldl2t", 0xEA: "fldl2e", 0xEB: "fldpi", 0xEC: "fldlg2",
    0xED: "fldln2", 0xEE: "fldz", 0xF0: "f2xm1", 0xF1: "fyl2x", 0xF2: "fptan",
    0xF3: "fpatan", 0xF4: "fxtract", 0xF5: "fprem1", 0xF6: "fdecstp", 0xF7: "fincstp",
    0xF8: "fprem", 0xF9: "fyl2xp1", 0xFA: "fsqrt", 0xFB: "fsincos", 0xFC: "frndint",
    0xFD: "fscale", 0xFE: "fsin", 0xFF: "fcos",
}
FPU_DB_SPECIAL = {0xE0: "fneni", 0xE1: "fndisi", 0xE2: "fnclex", 0xE3: "fninit", 0xE4: "fnsetpm"}


class Insn:
    __slots__ = ("pos", "ip", "length", "mnem", "ops", "prefix", "flow", "target",
                 "mem", "imm", "bad", "raw")

    def __init__(self, pos, ip):
        self.pos = pos
        self.ip = ip
        self.length = 0
        self.mnem = "?"
        self.ops = []
        self.prefix = ""
        self.flow = None
        self.target = None
        self.mem = []
        self.imm = []
        self.bad = False
        self.raw = b""

    def text(self):
        s = (self.prefix + " " if self.prefix else "") + self.mnem
        if self.ops:
            s += " " + ", ".join(self.ops)
        return s


def _s8(v):
    return v - 0x100 if v & 0x80 else v


def _s16(v):
    return v - 0x10000 if v & 0x8000 else v


class _Reader:
    def __init__(self, buf, pos):
        self.buf = buf
        self.p = pos

    def u8(self):
        if self.p >= len(self.buf):
            raise IndexError
        v = self.buf[self.p]
        self.p += 1
        return v

    def u16(self):
        if self.p + 1 >= len(self.buf):
            raise IndexError
        v = self.buf[self.p] | self.buf[self.p + 1] << 8
        self.p += 2
        return v


def _modrm(rd, ins, seg, size):
    """Return (mod, reg, rm, operand-string for E operand)."""
    m = rd.u8()
    mod, reg, rm = m >> 6, (m >> 3) & 7, m & 7
    if mod == 3:
        regs = R8 if size == 1 else R16
        return mod, reg, rm, regs[rm]
    if mod == 0 and rm == 6:
        disp = rd.u16()
        base = ""
        dseg = "ds"
        txt = f"[0x{disp:04X}]"
    else:
        base = RM16[rm]
        disp = 0
        if mod == 1:
            disp = _s8(rd.u8())
        elif mod == 2:
            disp = _s16(rd.u16())
        dseg = "ss" if "bp" in base else "ds"
        if disp:
            txt = f"[{base}{'+' if disp > 0 else '-'}0x{abs(disp):X}]"
        else:
            txt = f"[{base}]"
    effseg = seg or dseg
    if seg:
        txt = f"{seg}:{txt}"
    sz = {1: "byte ", 2: "word ", 4: "dword ", 0: ""}.get(size, "")
    ins.mem.append((effseg, base, disp))
    return mod, reg, rm, sz + txt


def decode(buf, pos, ip):
    ins = Insn(pos, ip)
    rd = _Reader(buf, pos)
    seg = None
    prefixes = []
    try:
        while True:
            b = rd.u8()
            if b in (0x26, 0x2E, 0x36, 0x3E):
                seg = {0x26: "es", 0x2E: "cs", 0x36: "ss", 0x3E: "ds"}[b]
                continue
            if b in (0xF0, 0xF2, 0xF3):
                prefixes.append({0xF0: "lock", 0xF2: "repne", 0xF3: "rep"}[b])
                continue
            break
        _decode_op(b, rd, ins, seg)
    except IndexError:
        ins.bad = True
        ins.mnem = "(eof)"
        rd.p = max(rd.p, pos + 1)
    if prefixes:
        ins.prefix = " ".join(prefixes)
        if ins.mnem in ("cmpsb", "cmpsw", "scasb", "scasw") and "rep" in prefixes:
            ins.prefix = ins.prefix.replace("rep", "repe") if "repne" not in prefixes else ins.prefix
    ins.length = rd.p - pos
    ins.raw = bytes(buf[pos:rd.p])
    return ins


def _decode_op(b, rd, ins, seg):
    start = ins.pos
    S = lambda size: _modrm(rd, ins, seg, size)  # noqa: E731

    if b < 0x40 and (b & 7) < 6:
        op = ALU[b >> 3]
        form = b & 7
        ins.mnem = op
        if form == 0:
            _, reg, _, e = S(1); ins.ops = [e, R8[reg]]
        elif form == 1:
            _, reg, _, e = S(2); ins.ops = [e, R16[reg]]
        elif form == 2:
            _, reg, _, e = S(1); ins.ops = [R8[reg], e]
        elif form == 3:
            _, reg, _, e = S(2); ins.ops = [R16[reg], e]
        elif form == 4:
            v = rd.u8(); ins.imm = [v]; ins.ops = ["al", f"0x{v:X}"]
        else:
            v = rd.u16(); ins.imm = [v]; ins.ops = ["ax", f"0x{v:X}"]
        return
    simple = {
        0x06: ("push", ["es"]), 0x07: ("pop", ["es"]), 0x0E: ("push", ["cs"]),
        0x16: ("push", ["ss"]), 0x17: ("pop", ["ss"]), 0x1E: ("push", ["ds"]),
        0x1F: ("pop", ["ds"]), 0x27: ("daa", []), 0x2F: ("das", []), 0x37: ("aaa", []),
        0x3F: ("aas", []), 0x60: ("pusha", []), 0x61: ("popa", []), 0x6C: ("insb", []),
        0x6D: ("insw", []), 0x6E: ("outsb", []), 0x6F: ("outsw", []), 0x90: ("nop", []),
        0x98: ("cbw", []), 0x99: ("cwd", []), 0x9B: ("wait", []), 0x9C: ("pushf", []),
        0x9D: ("popf", []), 0x9E: ("sahf", []), 0x9F: ("lahf", []), 0xA4: ("movsb", []),
        0xA5: ("movsw", []), 0xA6: ("cmpsb", []), 0xA7: ("cmpsw", []), 0xAA: ("stosb", []),
        0xAB: ("stosw", []), 0xAC: ("lodsb", []), 0xAD: ("lodsw", []), 0xAE: ("scasb", []),
        0xAF: ("scasw", []), 0xC9: ("leave", []), 0xCC: ("int3", []), 0xCE: ("into", []),
        0xD6: ("salc", []), 0xD7: ("xlat", []), 0xEC: ("in", ["al", "dx"]),
        0xED: ("in", ["ax", "dx"]), 0xEE: ("out", ["dx", "al"]), 0xEF: ("out", ["dx", "ax"]),
        0xF4: ("hlt", []), 0xF5: ("cmc", []), 0xF8: ("clc", []), 0xF9: ("stc", []),
        0xFA: ("cli", []), 0xFB: ("sti", []), 0xFC: ("cld", []), 0xFD: ("std", []),
    }
    if b in simple:
        ins.mnem, ins.ops = simple[b][0], list(simple[b][1])
        if seg and b in (0xA4, 0xA5, 0xA6, 0xA7, 0xAC, 0xAD, 0x6E, 0x6F, 0xD7):
            ins.ops = [f"{seg}:"]
        if b == 0xF4:
            ins.flow = "hlt"
        return
    if 0x40 <= b <= 0x5F:
        ins.mnem = ["inc", "dec", "push", "pop"][(b - 0x40) >> 3]
        ins.ops = [R16[b & 7]]
        return
    if b == 0x62:
        _, reg, _, e = S(4); ins.mnem = "bound"; ins.ops = [R16[reg], e]; return
    if b == 0x68:
        v = rd.u16(); ins.mnem = "push"; ins.imm = [v]; ins.ops = [f"0x{v:X}"]; return
    if b == 0x6A:
        v = _s8(rd.u8()) & 0xFFFF; ins.mnem = "push"; ins.imm = [v]; ins.ops = [f"0x{v:X}"]; return
    if b in (0x69, 0x6B):
        _, reg, _, e = S(2)
        v = rd.u16() if b == 0x69 else _s8(rd.u8()) & 0xFFFF
        ins.mnem = "imul"; ins.imm = [v]; ins.ops = [R16[reg], e, f"0x{v:X}"]; return
    if 0x70 <= b <= 0x7F:
        rel = _s8(rd.u8())
        ins.mnem = JCC[b - 0x70]; ins.flow = "jcc"
        ins.target = (ins.ip + (rd.p - start) + rel) & 0xFFFF
        ins.ops = [f"0x{ins.target:04X}"]
        return
    if 0x80 <= b <= 0x83:
        size = 1 if b in (0x80, 0x82) else 2
        _, reg, _, e = S(size)
        if b == 0x81:
            v = rd.u16()
        elif b == 0x83:
            v = _s8(rd.u8()) & 0xFFFF
        else:
            v = rd.u8()
        ins.mnem = ALU[reg]; ins.imm = [v]; ins.ops = [e, f"0x{v:X}"]
        return
    if b in (0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x8B):
        size = 1 if b % 2 == 0 else 2
        _, reg, _, e = S(size)
        r = (R8 if size == 1 else R16)[reg]
        ins.mnem = {0x84: "test", 0x85: "test", 0x86: "xchg", 0x87: "xchg"}.get(b, "mov")
        ins.ops = [r, e] if b in (0x8A, 0x8B) else [e, r]
        return
    if b == 0x8C:
        _, reg, _, e = S(2); ins.mnem = "mov"; ins.ops = [e, SR[reg]]; return
    if b == 0x8D:
        _, reg, _, e = S(0); ins.mnem = "lea"; ins.ops = [R16[reg], e]; return
    if b == 0x8E:
        _, reg, _, e = S(2); ins.mnem = "mov"; ins.ops = [SR[reg], e]; return
    if b == 0x8F:
        _, reg, _, e = S(2); ins.mnem = "pop"; ins.ops = [e]; return
    if 0x91 <= b <= 0x97:
        ins.mnem = "xchg"; ins.ops = ["ax", R16[b & 7]]; return
    if b in (0x9A, 0xEA):
        off = rd.u16(); sg = rd.u16()
        ins.mnem = "call" if b == 0x9A else "jmp"
        ins.flow = "callf" if b == 0x9A else "jmpf"
        ins.target = (sg, off)
        ins.ops = [f"far 0x{sg:04X}:0x{off:04X}"]
        return
    if 0xA0 <= b <= 0xA3:
        addr = rd.u16()
        s = seg or "ds"
        m = (f"{seg}:" if seg else "") + f"[0x{addr:04X}]"
        ins.mem.append((s, "", addr))
        r = "al" if b in (0xA0, 0xA2) else "ax"
        ins.mnem = "mov"
        ins.ops = [r, m] if b < 0xA2 else [m, r]
        return
    if b == 0xA8:
        v = rd.u8(); ins.mnem = "test"; ins.imm = [v]; ins.ops = ["al", f"0x{v:X}"]; return
    if b == 0xA9:
        v = rd.u16(); ins.mnem = "test"; ins.imm = [v]; ins.ops = ["ax", f"0x{v:X}"]; return
    if 0xB0 <= b <= 0xB7:
        v = rd.u8(); ins.mnem = "mov"; ins.imm = [v]; ins.ops = [R8[b & 7], f"0x{v:X}"]; return
    if 0xB8 <= b <= 0xBF:
        v = rd.u16(); ins.mnem = "mov"; ins.imm = [v]; ins.ops = [R16[b & 7], f"0x{v:X}"]; return
    if b in (0xC0, 0xC1, 0xD0, 0xD1, 0xD2, 0xD3):
        size = 1 if b in (0xC0, 0xD0, 0xD2) else 2
        _, reg, _, e = S(size)
        if b in (0xC0, 0xC1):
            v = rd.u8(); cnt = f"0x{v:X}"; ins.imm = [v]
        elif b in (0xD0, 0xD1):
            cnt = "1"
        else:
            cnt = "cl"
        ins.mnem = SHF[reg]; ins.ops = [e, cnt]
        return
    if b in (0xC2, 0xCA):
        v = rd.u16(); ins.mnem = "ret" if b == 0xC2 else "retf"; ins.imm = [v]
        ins.ops = [f"0x{v:X}"]; ins.flow = "ret" if b == 0xC2 else "retf"; return
    if b in (0xC3, 0xCB):
        ins.mnem = "ret" if b == 0xC3 else "retf"; ins.flow = ins.mnem; return
    if b == 0xCF:
        ins.mnem = "iret"; ins.flow = "iret"; return
    if b in (0xC4, 0xC5):
        _, reg, _, e = S(4); ins.mnem = "les" if b == 0xC4 else "lds"; ins.ops = [R16[reg], e]; return
    if b == 0xC6:
        _, reg, _, e = S(1); v = rd.u8(); ins.mnem = "mov"; ins.imm = [v]; ins.ops = [e, f"0x{v:X}"]; return
    if b == 0xC7:
        _, reg, _, e = S(2); v = rd.u16(); ins.mnem = "mov"; ins.imm = [v]; ins.ops = [e, f"0x{v:X}"]; return
    if b == 0xC8:
        a = rd.u16(); c = rd.u8(); ins.mnem = "enter"; ins.imm = [a, c]; ins.ops = [f"0x{a:X}", f"{c}"]; return
    if b == 0xCD:
        v = rd.u8()
        ins.imm = [v]
        if 0x34 <= v <= 0x3B:
            # MSC/Borland FP emulator: int 34h..3Bh == ESC D8..DF + modrm
            _fpu(0xD8 + v - 0x34, rd, ins, seg, emu=True)
            return
        if v == 0x3C:
            # segment-override form: next byte = seg selector variant, then ESC body
            sb = rd.u8()
            esc = (sb & 0x07) | 0xD8 if (sb & 0xC0) else 0xD8
            sg = {0x00: "es", 0x40: "cs", 0x80: "ss", 0xC0: "ds"}.get(sb & 0xC0, "ds")
            # common MSC encoding: byte = (seg<<6 ...) | esc-low-bits; keep it readable
            _fpu(0xD8 | (sb & 7), rd, ins, sg, emu=True)
            ins.mnem = ins.mnem + " ;int3C"
            return
        if v == 0x3D:
            ins.mnem = "fwait"; ins.ops = []; ins.prefix = ""; ins.mnem = "fwait ;emu"; return
        ins.mnem = "int"; ins.ops = [f"0x{v:02X}"]; ins.flow = "int"
        return
    if b in (0xD4, 0xD5):
        v = rd.u8(); ins.mnem = "aam" if b == 0xD4 else "aad"; ins.imm = [v]
        ins.ops = [] if v == 10 else [f"0x{v:X}"]; return
    if 0xD8 <= b <= 0xDF:
        _fpu(b, rd, ins, seg)
        return
    if 0xE0 <= b <= 0xE3 or b == 0xEB:
        rel = _s8(rd.u8())
        ins.mnem = {0xE0: "loopnz", 0xE1: "loopz", 0xE2: "loop", 0xE3: "jcxz", 0xEB: "jmp short"}[b]
        ins.flow = "jmp" if b == 0xEB else "jcc"
        ins.target = (ins.ip + (rd.p - start) + rel) & 0xFFFF
        ins.ops = [f"0x{ins.target:04X}"]
        return
    if b in (0xE4, 0xE5, 0xE6, 0xE7):
        v = rd.u8(); r = "al" if b % 2 == 0 else "ax"; ins.imm = [v]
        ins.mnem = "in" if b < 0xE6 else "out"
        ins.ops = [r, f"0x{v:X}"] if b < 0xE6 else [f"0x{v:X}", r]
        return
    if b in (0xE8, 0xE9):
        rel = _s16(rd.u16())
        ins.mnem = "call" if b == 0xE8 else "jmp"
        ins.flow = "call" if b == 0xE8 else "jmp"
        ins.target = (ins.ip + (rd.p - start) + rel) & 0xFFFF
        ins.ops = [f"0x{ins.target:04X}"]
        return
    if b in (0xF6, 0xF7):
        size = 1 if b == 0xF6 else 2
        _, reg, _, e = S(size)
        ins.mnem = ["test", "test?", "not", "neg", "mul", "imul", "div", "idiv"][reg]
        ins.ops = [e]
        if reg in (0, 1):
            v = rd.u8() if size == 1 else rd.u16()
            ins.imm = [v]; ins.ops.append(f"0x{v:X}")
        return
    if b == 0xFE:
        _, reg, _, e = S(1)
        ins.mnem = ["inc", "dec"][reg] if reg < 2 else "?fe"
        ins.ops = [e]; ins.bad = reg >= 2
        return
    if b == 0xFF:
        m = rd.buf[rd.p] if rd.p < len(rd.buf) else 0
        reg = (m >> 3) & 7
        size = 4 if reg in (3, 5) else 2
        _, reg, _, e = S(size)
        ins.mnem = ["inc", "dec", "call", "call far", "jmp", "jmp far", "push", "?ff"][reg]
        ins.ops = [e]
        ins.flow = {2: "calli", 3: "calli", 4: "jmpi", 5: "jmpi"}.get(reg)
        ins.bad = reg == 7
        return
    if b == 0x0F:
        ins.mnem = "(0f)"; ins.bad = True; return
    ins.mnem = f"db 0x{b:02X}"
    ins.bad = True


def _fpu(esc, rd, ins, seg, emu=False):
    m = rd.buf[rd.p]
    mod, reg, rm = m >> 6, (m >> 3) & 7, m & 7
    tag = " ;emu" if emu else ""
    if mod != 3:
        _, reg, _, e = _modrm(rd, ins, seg, 0)
        ins.mnem = FPU_MEM[esc - 0xD8][reg] + tag
        ins.ops = [e]
        return
    rd.u8()
    if esc == 0xD9 and m in FPU_D9_SPECIAL:
        ins.mnem = FPU_D9_SPECIAL[m] + tag; return
    if esc == 0xDB and m in FPU_DB_SPECIAL:
        ins.mnem = FPU_DB_SPECIAL[m] + tag; return
    if esc == 0xDE and m == 0xD9:
        ins.mnem = "fcompp" + tag; return
    if esc == 0xDF and m == 0xE0:
        ins.mnem = "fnstsw" + tag; ins.ops = ["ax"]; return
    names = FPU_REG.get(esc)
    n = names[reg] if names else None
    if n is None:
        ins.mnem = f"fpu{esc:02X}/{m:02X}" + tag
        return
    if n.endswith(">"):
        ins.mnem = n[:-1] + tag; ins.ops = [f"st({rm})", "st"]
    elif esc == 0xD8:
        ins.mnem = n + tag; ins.ops = ["st", f"st({rm})"]
    else:
        ins.mnem = n.rstrip("0123456789") + tag; ins.ops = [f"st({rm})"]
