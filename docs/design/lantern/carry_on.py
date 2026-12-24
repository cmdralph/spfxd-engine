#!/usr/bin/env python3
"""Carries the sky and the hills of Lantern Hollow on sideways: python3 carry_on.py <folder of the project>

Both reach from 24 m left of the origin to 38 m right of it. The ground ends there at the right and 2 m earlier at the
left. What was there before stays as it is, pixel by pixel, because the game's camera shows that part. Needs nothing
but Python. It has been run: a picture that is wide enough already is left alone.
"""
import pathlib
import random
import struct
import sys
import zlib

LEFT, RIGHT, METRES = -24, 38, 62


def read(path):
    """The size, the bytes of a pixel and the rows of a PNG with 8 bits a channel, without interlacing."""
    data = path.read_bytes()
    width, height, depth, kind = struct.unpack(">IIBB", data[16:26])
    if depth != 8 or kind not in (2, 6) or data[28]:
        sys.exit(f"{path} isn't a plain RGB or RGBA picture.")
    at, packed, size = 8, b"", 3 if kind == 2 else 4
    while at < len(data):
        length, = struct.unpack(">I", data[at:at + 4])
        if data[at + 4:at + 8] == b"IDAT":
            packed += data[at + 8:at + 8 + length]
        at += length + 12
    raw, row_size, rows, above = zlib.decompress(packed), width * size, [], bytearray(width * size)
    for y in range(height):
        start = y * (row_size + 1)
        how, row = raw[start], bytearray(raw[start + 1:start + 1 + row_size])
        for x in range(row_size):
            a, b, c = (row[x - size] if x >= size else 0), above[x], (above[x - size] if x >= size else 0)
            near = min((a, b, c), key=lambda v: (abs(a + b - c - v), (a, b, c).index(v)))
            row[x] = (row[x] + (0, a, b, (a + b) >> 1, near)[how]) & 255
        rows.append(bytes(row))
        above = row
    return width, height, size, rows


def write(path, width, size, rows):
    def chunk(name, body):
        return struct.pack(">I", len(body)) + name + body + struct.pack(">I", zlib.crc32(name + body))

    def smallest(row, above):
        beside = row[:size] + bytes((a - b) & 255 for a, b in zip(row[size:], row))
        up = bytes((a - b) & 255 for a, b in zip(row, above))
        return min((b"\0" + row, b"\1" + beside, b"\2" + up), key=lambda f: sum(min(v, 256 - v) for v in f[1:]))

    raw = b"".join(smallest(row, above) for row, above in zip(rows, [bytes(width * size)] + rows))
    head = struct.pack(">IIBBBBB", width, len(rows), 8, 2 if size == 3 else 6, 0, 0, 0)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", head) + chunk(b"IDAT", zlib.compress(raw, 9))
                     + chunk(b"IEND", b""))


def hills(path):
    """They repeat after 32 m, and stand with their left end where it was."""
    width, _, size, rows = read(path)
    new, period = METRES * 64, 32 * 64
    if width >= new:
        return
    write(path, new, size, [(row + row[(width - period) * size:] * 2)[:new * size] for row in rows])


def sky(path):
    """The same shades from top to bottom, whose fine pattern repeats every 4 pixels, and as many stars again."""
    width, height, size, rows = read(path)
    new, before = METRES * 56, (-18 - LEFT) * 56  # It was 32 m wide, from 18 m left of the origin.
    if width >= new:
        return
    out = []
    for row in rows:
        shades = []
        for column in range(4):
            seen = [row[x:x + size] for x in range(column * size, len(row), 4 * size)]
            shades.append(max(sorted(set(seen)), key=seen.count))
        out.append(bytearray(b"".join(shades) * (new // 4)))
    rng = random.Random(47)
    for x0, x1 in ((0, before), (before + width, new)):
        for _ in range(240 * (x1 - x0) // width):
            star(out, size, rng.uniform(x0 + 4, x1 - 4), 900 * rng.random() ** 1.2, rng)
    for y in range(height):
        out[y][before * size:(before + width) * size] = rows[y]
    write(path, new, size, [bytes(row) for row in out])


def star(out, size, cx, cy, rng):
    radius, strength = rng.choice((.9, .9, 1.2, 1.8)), rng.uniform(.3, .9) * (1 - cy / 1000)
    for y in range(max(0, int(cy) - 3), min(len(out), int(cy) + 4)):
        for x in range(int(cx) - 3, int(cx) + 4):
            inside = sum((x + (i + .5) / 8 - cx) ** 2 + (y + (j + .5) / 8 - cy) ** 2 <= radius ** 2
                         for i in range(8) for j in range(8)) / 64 * strength
            for k, color in enumerate((0xDC, 0xE0, 0xF5)):
                was = out[y][x * size + k]
                out[y][x * size + k] = round(was + (color - was) * inside)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    art = pathlib.Path(sys.argv[1]) / "art"
    sky(art / "sky.png")
    hills(art / "hills.png")
