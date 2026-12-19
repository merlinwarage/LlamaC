"""Writes kanban.ico: the board badge that gfx.c make_app_icon draws at runtime (same geometry, 32-unit grid),
with the dark theme's accent. Pure Python (no Pillow). Run from anywhere: python kanban/res/make_icon.py"""
import os
import struct
import zlib

ACCENT = (99, 102, 241)  # gui.c, dark theme T.accent
SIZES = (16, 18, 20, 24, 32, 40, 48, 64, 256)
SS = 4  # supersampling per axis


def rr_inside(x, y, x0, y0, x1, y1, r):
    """1 when (x, y) lies in the rounded rectangle."""
    if x < x0 or x > x1 or y < y0 or y > y1:
        return 0
    cx = min(max(x, x0 + r), x1 - r)
    cy = min(max(y, y0 + r), y1 - r)
    return 1 if (x - cx) ** 2 + (y - cy) ** 2 <= r * r else 0


# (x0, y0, x1, y1, radius, alpha of white) on the 32 grid, as in make_app_icon
CARDS = ((7, 8, 12, 24, 1.5, 1.0), (13.5, 8, 18.5, 19, 1.5, 0.85), (20, 8, 25, 14, 1.5, 0.7))


def render(size):
    """Rows top-down of (r, g, b, a), straight (not premultiplied) alpha."""
    k = size / 32.0
    rows = []
    for py in range(size):
        row = []
        for px in range(size):
            acc = [0.0, 0.0, 0.0, 0.0]
            for sy in range(SS):
                for sx in range(SS):
                    x = (px + (sx + 0.5) / SS) / k
                    y = (py + (sy + 0.5) / SS) / k
                    if not rr_inside(x, y, 1, 1, 31, 31, 7):
                        continue
                    c = list(ACCENT)
                    for x0, y0, x1, y1, r, a in CARDS:
                        if rr_inside(x, y, x0, y0, x1, y1, r):
                            c = [c[i] + (255 - c[i]) * a for i in range(3)]
                    for i in range(3):
                        acc[i] += c[i]
                    acc[3] += 1
            n = acc[3]
            if n:
                row.append((round(acc[0] / n), round(acc[1] / n), round(acc[2] / n), round(255 * n / (SS * SS))))
            else:
                row.append((0, 0, 0, 0))
        rows.append(row)
    return rows


def bmp_entry(size, rows):
    """32-bit DIB for an ICO entry: header with doubled height, BGRA bottom-up, then the AND mask."""
    hdr = struct.pack("<IiiHHIIiiII", 40, size, size * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    px = b"".join(bytes((b, g, r, a)) for row in reversed(rows) for (r, g, b, a) in row)
    stride = ((size + 31) // 32) * 4
    mask = bytearray()
    for row in reversed(rows):
        line = bytearray(stride)
        for x, p in enumerate(row):
            if p[3] == 0:
                line[x // 8] |= 0x80 >> (x % 8)
        mask += line
    return hdr + px + bytes(mask)


def png_entry(size, rows):
    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

    raw = b"".join(b"\0" + b"".join(bytes(p) for p in row) for row in rows)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def main():
    images = []
    for s in SIZES:
        rows = render(s)
        images.append((s, png_entry(s, rows) if s >= 256 else bmp_entry(s, rows)))
    out = struct.pack("<HHH", 0, 1, len(images))
    off = 6 + 16 * len(images)
    for s, data in images:
        out += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(data), off)
        off += len(data)
    out += b"".join(d for _, d in images)
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "kanban.ico")
    with open(path, "wb") as f:
        f.write(out)
    print("wrote", path, len(out), "bytes")


if __name__ == "__main__":
    main()
