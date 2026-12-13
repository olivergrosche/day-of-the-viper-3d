"""Microsoft EXEPACK unpacker (Ph2).

The original VIPER.EXE (shipped as ENEMY.PE in the eXoDOS set) is EXEPACKed.
This rebuilds a plain MZ executable with a normal relocation table.

usage: py -3 tools/decompress.py <packed.exe> <out.exe>
"""
import struct
import sys

sys.path.insert(0, __file__.rsplit("\\", 1)[0].rsplit("/", 1)[0])
from mzinfo import mz_header  # noqa: E402

ERRSTR = b"Packed file is corrupt"


def unpack(data):
    h = mz_header(data)
    img = bytearray(data[h["hdr_size"]: h["image_end"]])
    hdr_off = h["cs"] * 16
    fields = struct.unpack_from("<9H", img, hdr_off)
    if h["ip"] == 0x12:
        real_ip, real_cs, mem_start, exe_size, real_sp, real_ss, dest_len, skip_len, sig = fields
    else:
        real_ip, real_cs, mem_start, exe_size, real_sp, real_ss, dest_len, sig = fields[:8]
        skip_len = 1
    if sig != 0x4252:  # 'RB'
        raise ValueError(f"no RB signature (got {sig:04X})")
    info = dict(real_ip=real_ip, real_cs=real_cs, real_sp=real_sp, real_ss=real_ss,
                dest_len=dest_len, exepack_size=exe_size, skip_len=skip_len)

    packed_len = hdr_off - (skip_len - 1) * 16
    out = bytearray(max(dest_len * 16, packed_len))
    out[:packed_len] = img[:packed_len]
    src = packed_len
    # strip 0xFF padding (at most 15 bytes)
    for _ in range(16):
        if out[src - 1] != 0xFF:
            break
        src -= 1
    dst = dest_len * 16
    while True:
        cmd = out[src - 1]
        length = out[src - 2] << 8 | out[src - 3]
        src -= 3
        op = cmd & 0xFE
        if op == 0xB0:
            fill = out[src - 1]
            src -= 1
            dst -= length
            out[dst: dst + length] = bytes([fill]) * length
        elif op == 0xB2:
            dst -= length
            src -= length
            out[dst: dst + length] = out[src: src + length]
        else:
            raise ValueError(f"bad command {cmd:02X} at src={src:X} dst={dst:X}")
        if cmd & 1:
            break
    out = out[: dest_len * 16]

    # relocation table after the error string
    e = img.find(ERRSTR, hdr_off)
    if e < 0:
        raise ValueError("error string not found")
    p = e + len(ERRSTR)
    relocs = []
    for segi in range(16):
        (count,) = struct.unpack_from("<H", img, p)
        p += 2
        for _ in range(count):
            (off,) = struct.unpack_from("<H", img, p)
            p += 2
            relocs.append((off, segi * 0x1000))
    info["nrelocs"] = len(relocs)
    return bytes(out), relocs, info, h


def build_mz(image, relocs, info, orig_h):
    hdr_len = 0x1C + 4 * len(relocs)
    hdr_paras = (hdr_len + 15) // 16
    hdr_len = hdr_paras * 16
    total = hdr_len + len(image)
    pages = (total + 511) // 512
    last = total % 512
    # keep the program's memory needs: packed minalloc counted from the packed image
    packed_need = orig_h["load_size"] + orig_h["minalloc"] * 16
    minalloc = max(0, (packed_need - len(image) + 15) // 16)
    hdr = struct.pack("<2s13H", b"MZ", last, pages, len(relocs), hdr_paras,
                      minalloc, 0xFFFF, info["real_ss"], info["real_sp"], 0,
                      info["real_ip"], info["real_cs"], 0x1C, 0)
    body = bytearray(hdr)
    for off, seg in relocs:
        body += struct.pack("<HH", off, seg)
    body += b"\0" * (hdr_len - len(body))
    return bytes(body) + image


def main():
    data = open(sys.argv[1], "rb").read()
    image, relocs, info, h = unpack(data)
    for k, v in info.items():
        print(f"{k:13} {v} (0x{v:X})")
    print(f"unpacked image {len(image)} bytes")
    open(sys.argv[2], "wb").write(build_mz(image, relocs, info, h))
    print(f"wrote {sys.argv[2]}")


if __name__ == "__main__":
    main()
