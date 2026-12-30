#!/usr/bin/env python3
"""Write a synthetic BREW .bar (no game data) for the archive tests."""
import gzip
import random
import struct
import sys

rnd = random.Random(1)


def gz(data):
    return gzip.compress(data, mtime=0)


def named(data):  # gzip with FNAME, like the game's archive
    g = gz(data)
    return g[:3] + bytes([g[3] | 8]) + g[4:10] + b"file.bin\0" + g[10:]


blobs = [b"", b"x", bytes(5000), rnd.randbytes(70000), b"hello world " * 9000,
         bytes(rnd.choice(b"abcd") for _ in range(120000))]
data = []
for i, b in enumerate(blobs * 3):
    payload = b if i < 6 else gz(b) if i < 12 else named(b)
    mime = b"application/octet-stream\0"
    data.append(struct.pack("<H", len(mime) + 2) + mime + payload)
strings = [b"\xff176", b"\xff", b"\xffFrames 8"]
items = data[:9] + strings + data[9:]  # split so types have separate ranges
dirs = [(6, 5000, 8, 0), (1, 1, 2, 9), (6, 6000, 8, 12)]
typedir = 0x20
table = typedir + 8 * len(dirs)
end = table + 4 * len(items)
offsets, pos = [], end
for it in items:
    offsets.append(pos)
    pos += len(it)
head = bytearray(0x20)
struct.pack_into("<HHHH", head, 0, 0x11, 0, 0, len(dirs))
struct.pack_into("<I", head, 0x08, typedir)
struct.pack_into("<I", head, 0x10, table)
struct.pack_into("<I", head, 0x18, end)
with open(sys.argv[1], "wb") as f:
    f.write(head)
    for d in dirs:
        f.write(struct.pack("<4H", *d))
    f.write(struct.pack(f"<{len(offsets)}I", *offsets))
    for it in items:
        f.write(it)
