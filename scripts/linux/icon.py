"""The AppImage's icon (our own drawing, nothing from the game): python3 icon.py <out.png>"""
import math
import struct
import sys
import zlib

N = 256


def arc(x, y, cx, cy, r, a0, a1):
    """Distance to a part of a circle (degrees, clockwise from the right)."""
    a = math.degrees(math.atan2(y - cy, x - cx)) % 360
    if (a - a0) % 360 <= (a1 - a0) % 360:
        return abs(math.hypot(x - cx, y - cy) - r)
    return min(math.hypot(x - cx - r * math.cos(math.radians(t)), y - cy - r * math.sin(math.radians(t))) for t in (a0, a1))


def cover(d):
    return max(0.0, min(1.0, 0.5 - d))


rows = bytearray()
for j in range(N):
    rows.append(0)
    for i in range(N):
        x, y = i + 0.5, j + 0.5
        qx, qy = abs(x - 128) - 78, abs(y - 128) - 78     # a rounded square
        sq = math.hypot(max(qx, 0), max(qy, 0)) + min(max(qx, qy), 0) - 42
        k = y / N
        c = [30 + 18 * k, 38 + 30 * k, 52 + 52 * k]
        t = cover(min(arc(x, y, 124, 92, 36, 200, 90), arc(x, y, 124, 164, 36, 270, 160)) - 11)   # a "3"
        c = [v + (w - v) * t for v, w in zip(c, (240, 146, 54))]
        rows += bytes([int(v) for v in c] + [int(255 * cover(sq))])


def chunk(k, d):
    return struct.pack(">I", len(d)) + k + d + struct.pack(">I", zlib.crc32(k + d))


open(sys.argv[1], "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", N, N, 8, 6, 0, 0, 0)) +
                              chunk(b"IDAT", zlib.compress(bytes(rows), 9)) + chunk(b"IEND", b""))
