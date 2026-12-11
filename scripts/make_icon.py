"""Draws EverCad's program icon (resources/evercad.ico): a shaded box seen from above, with a push/pull
arrow on top, in the toolbar icons' colours. Plain Python (no imaging library): each size is rasterised with
4x4 supersampling and stored as a PNG inside the .ico.

    python scripts/make_icon.py            # writes resources/evercad.ico next to this script's project
"""
import os
import struct
import sys
import zlib

SIZES = [16, 24, 32, 48, 64, 128, 256]
SS = 4  # supersampling per axis

# Shapes on a 256 x 256 canvas: (polygon points, RGBA). Painted in order.
TOP = (226, 196, 140, 255)
LEFT = (176, 142, 92, 255)
RIGHT = (128, 100, 64, 255)
EDGE = (52, 40, 28, 255)
ARROW = (40, 112, 214, 255)


def box():
    c, t = (128, 86), 52   # top face centre and half-height of the diamond
    w, h = 96, 92          # half-width, wall height
    top = [(c[0], c[1] - t), (c[0] + w, c[1]), (c[0], c[1] + t), (c[0] - w, c[1])]
    left = [(c[0] - w, c[1]), (c[0], c[1] + t), (c[0], c[1] + t + h), (c[0] - w, c[1] + h)]
    right = [(c[0], c[1] + t), (c[0] + w, c[1]), (c[0] + w, c[1] + h), (c[0], c[1] + t + h)]
    return top, left, right


def thick_line(a, b, width):
    (x0, y0), (x1, y1) = a, b
    dx, dy = x1 - x0, y1 - y0
    n = (dx * dx + dy * dy) ** 0.5 or 1.0
    ox, oy = -dy / n * width / 2, dx / n * width / 2
    return [(x0 + ox, y0 + oy), (x1 + ox, y1 + oy), (x1 - ox, y1 - oy), (x0 - ox, y0 - oy)]


def shapes():
    top, left, right = box()
    out = [(top, TOP), (left, LEFT), (right, RIGHT)]
    for poly in (top, left, right):
        for i in range(len(poly)):
            out.append((thick_line(poly[i], poly[(i + 1) % len(poly)], 7), EDGE))
    # push/pull arrow rising from the middle of the top face
    cx, base, tip = 128, 92, 30
    out.append((thick_line((cx, base), (cx, tip + 30), 16), ARROW))
    out.append(([(cx, tip), (cx + 30, tip + 38), (cx - 30, tip + 38)], ARROW))
    return out


def inside(poly, x, y):
    hit = False
    j = len(poly) - 1
    for i in range(len(poly)):
        xi, yi = poly[i]
        xj, yj = poly[j]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
            hit = not hit
        j = i
    return hit


def render(size):
    scale = 256.0 / size
    n = size * SS
    shp = shapes()
    rows = []
    for py in range(size):
        row = bytearray()
        for px in range(size):
            acc = [0.0, 0.0, 0.0, 0.0]
            for sy in range(SS):
                for sx in range(SS):
                    x = (px + (sx + 0.5) / SS) * scale
                    y = (py + (sy + 0.5) / SS) * scale
                    col = None
                    for poly, c in shp:
                        if inside(poly, x, y):
                            col = c
                    if col:
                        a = col[3] / 255.0
                        acc[0] += col[0] * a
                        acc[1] += col[1] * a
                        acc[2] += col[2] * a
                        acc[3] += a
            k = SS * SS
            a = acc[3] / k
            if a > 0:
                row += bytes((round(acc[0] / acc[3]), round(acc[1] / acc[3]), round(acc[2] / acc[3]), round(a * 255)))
            else:
                row += b"\0\0\0\0"
        rows.append(bytes(row))
    return rows


def png(size, rows):
    raw = b"".join(b"\0" + r for r in rows)
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "resources", "evercad.ico")
    images = [png(s, render(s)) for s in SIZES]
    header = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    entries = b""
    for s, data in zip(SIZES, images):
        entries += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(data), offset)
        offset += len(data)
    with open(out, "wb") as f:
        f.write(header + entries + b"".join(images))
    print("wrote", out)


if __name__ == "__main__":
    main()
