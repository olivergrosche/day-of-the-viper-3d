"""Compare the load images (after MZ header) of two DOS executables.

Prints header differences, relocation set differences and byte-diff runs.

usage: py -3 tools/cmp_images.py <a.exe> <b.exe> [maxruns]
"""
import sys

sys.path.insert(0, __file__.rsplit("\\", 1)[0].rsplit("/", 1)[0])
from mzinfo import mz_header, relocs  # noqa: E402


def image(path):
    d = open(path, "rb").read()
    h = mz_header(d)
    return d[h["hdr_size"]: h["image_end"]], h, set(relocs(d, h)), d


def main():
    a, ha, ra, da = image(sys.argv[1])
    b, hb, rb, db = image(sys.argv[2])
    maxruns = int(sys.argv[3]) if len(sys.argv) > 3 else 60
    for k in ("cs", "ip", "ss", "sp", "minalloc", "nrelocs", "load_size"):
        mark = "" if ha[k] == hb[k] else "   <-- differs"
        print(f"{k:10} {ha[k]:6X} {hb[k]:6X}{mark}")
    print(f"relocs only in A: {len(ra - rb)}, only in B: {len(rb - ra)}")
    for seg, off in sorted(ra - rb)[:20]:
        print(f"   A only {seg:04X}:{off:04X}")
    for seg, off in sorted(rb - ra)[:20]:
        print(f"   B only {seg:04X}:{off:04X}")
    n = min(len(a), len(b))
    runs = []
    i = 0
    while i < n:
        if a[i] != b[i]:
            j = i
            while j < n and (a[j] != b[j] or (j + 1 < n and a[j + 1] != b[j + 1])):
                j += 1
            runs.append((i, j))
            i = j
        else:
            i += 1
    print(f"image sizes {len(a)} / {len(b)}; {len(runs)} differing runs in common part")
    for s, e in runs[:maxruns]:
        print(f"  img 0x{s:05X}-0x{e:05X} ({e - s:4} B)  A: {a[s:min(e, s + 24)].hex(' ')}")
        print(f"  {'':27}  B: {b[s:min(e, s + 24)].hex(' ')}")
    if len(a) != len(b):
        tail = a[n:] if len(a) > n else b[n:]
        print(f"tail of longer image: {len(tail)} bytes, nonzero: {sum(1 for x in tail if x)}")


if __name__ == "__main__":
    main()
