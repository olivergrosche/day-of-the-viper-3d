"""Minimal PNG writer (no third-party deps)."""
import struct
import zlib


def write_png(path, width, height, rows_rgb):
    """rows_rgb: list of bytes objects, each width*3 long (RGB)."""
    raw = b"".join(b"\0" + bytes(r) for r in rows_rgb)

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


# EGA default palette (16 colours)
EGA = [
    (0x00, 0x00, 0x00), (0x00, 0x00, 0xAA), (0x00, 0xAA, 0x00), (0x00, 0xAA, 0xAA),
    (0xAA, 0x00, 0x00), (0xAA, 0x00, 0xAA), (0xAA, 0x55, 0x00), (0xAA, 0xAA, 0xAA),
    (0x55, 0x55, 0x55), (0x55, 0x55, 0xFF), (0x55, 0xFF, 0x55), (0x55, 0xFF, 0xFF),
    (0xFF, 0x55, 0x55), (0xFF, 0x55, 0xFF), (0xFF, 0xFF, 0x55), (0xFF, 0xFF, 0xFF),
]


def indexed_to_png(path, width, pixels, palette=EGA, scale=1):
    height = len(pixels) // width
    rows = []
    for y in range(height):
        row = bytearray()
        for x in range(width):
            c = palette[pixels[y * width + x] & 0x0F]
            row += bytes(c) * scale
        for _ in range(scale):
            rows.append(bytes(row))
    write_png(path, width * scale, height * scale, rows)
