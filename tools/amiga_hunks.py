"""Amiga hunk executable: list hunks, relocations and symbols; optionally write a flat image with all
CODE/DATA/BSS hunks placed at 0x10000 steps... usage: py -3 -I tools/amiga_hunks.py EXE [--flat OUT BASE]
The flat image lays hunks out back to back from BASE (4-byte aligned) and applies the 32-bit relocations,
so it can be loaded into Ghidra as raw 68000 code at BASE. Prints 'hunk n: base size type'."""
import struct
import sys


def L(d, o):
    return struct.unpack_from('>I', d, o)[0]


def parse(d):
    assert L(d, 0) == 0x3F3
    p = 4
    while L(d, p):
        p += 4 + 4 * L(d, p)
    p += 4
    first, last = L(d, p + 4), L(d, p + 8)
    p += 12
    sizes = [(L(d, p + 4 * i) & 0x3FFFFFFF) * 4 for i in range(last - first + 1)]
    p += 4 * len(sizes)
    hunks = []
    cur = None
    while p < len(d):
        t = L(d, p) & 0x3FFFFFFF
        p += 4
        if t in (0x3E9, 0x3EA):
            n = L(d, p) * 4
            p += 4
            cur = {'type': 'CODE' if t == 0x3E9 else 'DATA', 'data': d[p:p + n], 'size': sizes[len(hunks)],
                   'relocs': [], 'syms': []}
            hunks.append(cur)
            p += n
        elif t == 0x3EB:
            n = L(d, p) * 4
            p += 4
            cur = {'type': 'BSS', 'data': b'', 'size': max(n, sizes[len(hunks)]), 'relocs': [], 'syms': []}
            hunks.append(cur)
        elif t == 0x3EC:
            while True:
                n = L(d, p)
                p += 4
                if n == 0:
                    break
                target = L(d, p)
                p += 4
                for i in range(n):
                    cur['relocs'].append((L(d, p + 4 * i), target))
                p += 4 * n
        elif t == 0x3F0:
            while True:
                n = L(d, p)
                p += 4
                if n == 0:
                    break
                name = d[p:p + 4 * n].rstrip(b'\0').decode('latin-1')
                p += 4 * n
                cur['syms'].append((L(d, p), name))
                p += 4
        elif t == 0x3F1:
            n = L(d, p)
            p += 4 + 4 * n
        elif t == 0x3F2:
            pass
        else:
            raise SystemExit('unknown hunk type %x at %d' % (t, p - 4))
    return hunks


def main():
    d = open(sys.argv[1], 'rb').read()
    hunks = parse(d)
    flat = '--flat' in sys.argv
    base = int(sys.argv[sys.argv.index('--flat') + 2], 0) if flat else 0x10000
    addr = base
    for h in hunks:
        h['base'] = addr
        addr += (h['size'] + 3) & ~3
    for i, h in enumerate(hunks):
        print('hunk %d: %s base 0x%X size %d relocs %d syms %d' % (i, h['type'], h['base'], h['size'],
                                                                   len(h['relocs']), len(h['syms'])))
        for v, n in h['syms']:
            print('    %08X %s' % (h['base'] + v, n))
    if flat:
        img = bytearray(addr - base)
        for h in hunks:
            o = h['base'] - base
            img[o:o + len(h['data'])] = h['data']
        for h in hunks:
            for off, target in h['relocs']:
                o = h['base'] - base + off
                v = L(img, o) + hunks[target]['base']
                struct.pack_into('>I', img, o, v & 0xFFFFFFFF)
        out = sys.argv[sys.argv.index('--flat') + 1]
        open(out, 'wb').write(img)
        print('flat image %s: base 0x%X, %d bytes' % (out, base, len(img)))


if __name__ == '__main__':
    main()
