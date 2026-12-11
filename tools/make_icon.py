"""Draws panel/icon.png (256x256): an open hand in FrameFX's palette. No dependencies."""
import math, struct, sys, zlib

N, SS = 256, 4
BG, ACC, WHITE = (23, 25, 30), (26, 159, 255), (240, 244, 248)

def inside_rounded(x, y, r=56):
    cx = min(max(x, r), N - r); cy = min(max(y, r), N - r)
    return (x - cx) ** 2 + (y - cy) ** 2 <= r * r

def capsule(x, y, ax, ay, bx, by, r):
    vx, vy = bx - ax, by - ay
    t = max(0.0, min(1.0, ((x - ax) * vx + (y - ay) * vy) / (vx * vx + vy * vy)))
    return (x - ax - t * vx) ** 2 + (y - ay - t * vy) ** 2 <= r * r

def hand(x, y):
    # An open palm: four fingers, a thumb and the palm, in the accent colour.
    fingers = [(96, 78, 98, 136, 12), (123, 56, 124, 134, 12.5), (150, 62, 150, 136, 12), (176, 86, 174, 142, 11)]
    for ax, ay, bx, by, r in fingers:
        if capsule(x, y, ax, ay, bx, by, r):
            return ACC
    if capsule(x, y, 66, 138, 96, 172, 12):
        return ACC
    if 84 <= x <= 186 and 130 <= y <= 186 and capsule(x, y, 120, 150, 150, 150, 52):
        return ACC
    if capsule(x, y, 104, 178, 160, 178, 24):
        return ACC
    return None

rows = []
for py in range(N):
    row = bytearray([0])
    for px in range(N):
        acc = [0.0, 0.0, 0.0, 0.0]
        for sy in range(SS):
            for sx in range(SS):
                x = px + (sx + 0.5) / SS; y = py + (sy + 0.5) / SS
                if not inside_rounded(x, y):
                    continue
                c = hand(x, y) or BG
                acc[0] += c[0]; acc[1] += c[1]; acc[2] += c[2]; acc[3] += 255
        n = SS * SS
        a = acc[3] / n
        if a > 0:
            row += bytes([int(acc[0] / (acc[3] / 255)), int(acc[1] / (acc[3] / 255)), int(acc[2] / (acc[3] / 255)), int(a)])
        else:
            row += bytes([0, 0, 0, 0])
    rows.append(bytes(row))

def chunk(t, d):
    return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)

png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", N, N, 8, 6, 0, 0, 0)) \
    + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b"")
open(sys.argv[1] if len(sys.argv) > 1 else "panel/icon.png", "wb").write(png)
