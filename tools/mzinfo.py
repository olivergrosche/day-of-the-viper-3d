"""MZ header / relocation / overlay info for DOS executables.

usage: py -3 tools/mzinfo.py <file.exe> [--relocs]
"""
import struct
import sys


def mz_header(data):
    if data[:2] not in (b"MZ", b"ZM"):
        raise ValueError("not an MZ file")
    f = struct.unpack_from("<14H", data, 0)
    h = dict(
        sig=data[:2], last_page=f[1], pages=f[2], nrelocs=f[3], hdr_paras=f[4],
        minalloc=f[5], maxalloc=f[6], ss=f[7], sp=f[8], csum=f[9], ip=f[10],
        cs=f[11], reloc_off=f[12], ovl=f[13],
    )
    size = h["pages"] * 512 - ((512 - h["last_page"]) if h["last_page"] else 0)
    h["image_end"] = size
    h["hdr_size"] = h["hdr_paras"] * 16
    h["load_size"] = size - h["hdr_size"]
    h["entry_file"] = h["hdr_size"] + h["cs"] * 16 + h["ip"]
    return h


def relocs(data, h):
    out = []
    for i in range(h["nrelocs"]):
        off, seg = struct.unpack_from("<HH", data, h["reloc_off"] + 4 * i)
        out.append((seg, off))
    return out


def main():
    path = sys.argv[1]
    data = open(path, "rb").read()
    h = mz_header(data)
    print(f"file          {path}  ({len(data)} bytes)")
    for k in ("sig", "pages", "last_page", "image_end", "hdr_size", "load_size",
              "nrelocs", "reloc_off", "minalloc", "maxalloc", "ss", "sp",
              "cs", "ip", "entry_file", "ovl"):
        v = h[k]
        print(f"{k:13} {v!r}" if isinstance(v, bytes) else f"{k:13} {v} (0x{v:X})")
    if len(data) > h["image_end"]:
        print(f"overlay/extra {len(data) - h['image_end']} bytes after image")
    e = h["entry_file"]
    print("entry bytes  ", data[e:e + 32].hex(" "))
    # known packer signatures
    tail = data[h["hdr_size"]:]
    for sig in (b"RB", b"Packed file is corrupt", b"LZ91", b"LZ09", b"PKLITE",
                b"Turbo C", b"Borland", b"Microsoft", b"MS Run-Time", b"Copyright"):
        i = data.find(sig)
        if i >= 0:
            print(f"found {sig!r} at 0x{i:X}: {data[max(0,i-8):i+48]!r}")
    if "--relocs" in sys.argv:
        segs = {}
        for seg, off in relocs(data, h):
            segs.setdefault(seg, 0)
            segs[seg] += 1
        print("reloc segments:", " ".join(f"{s:04X}:{n}" for s, n in sorted(segs.items())))


if __name__ == "__main__":
    main()
