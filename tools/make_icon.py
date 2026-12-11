"""Draws panel/icon.png (256x256): an open hand with its tracked fingertips, in FrameAwake's and FrameFX's palette.
No dependencies."""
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

def rounded_rect(x, y, x0, y0, x1, y1, r):
    cx = min(max(x, x0 + r), x1 - r); cy = min(max(y, y0 + r), y1 - r)
    return (x - cx) ** 2 + (y - cy) ** 2 <= r * r and x0 <= x <= x1 and y0 <= y <= y1

DX = 8  # the thumb sticks out left: move the hand right so it sits in the middle
# An open hand, fingers slightly spread: (base x, top x, top y, radius); the bases sit inside the palm.
FINGERS = [(95, 89, 76, 10.5), (117, 115, 60, 11), (139, 141, 66, 10.5), (160, 166, 86, 9.5)]
THUMB = ((96, 172), (60, 134), 11.5)

def hand(x, y):
    # The tracked points: a white dot at each fingertip, as hand tracking sees them.
    x -= DX
    for _, tx, ty, r in FINGERS:
        if (x - tx) ** 2 + (y - ty) ** 2 <= 5.2 ** 2:
            return WHITE
    (ax, ay), (bx, by), r = THUMB
    if (x - bx) ** 2 + (y - by) ** 2 <= 5.2 ** 2:
        return WHITE
    for bx_, tx, ty, r in FINGERS:
        if capsule(x, y, bx_, 140, tx, ty, r):
            return ACC
    if capsule(x, y, ax, ay, bx, by, r):
        return ACC
    if rounded_rect(x, y, 84, 124, 172, 200, 28):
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
