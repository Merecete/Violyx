#!/usr/bin/env python3
"""Packs the base image compactly for the installer.
Format: "VIOINST1", u64 sectors, u32 records, u32 0, then per record (u64 lba, u32 count, u32 kind), then the data.
Kind 0 = zero the range, kind 1 = data."""

import struct, sys

src, out = sys.argv[1:3]
d = open(src, "rb").read()
S = 512
n = len(d) // S
START = 2048
ESP = 128 * 1024
FS = START + ESP
# Every sector from the boot partition on is written, the empty ones as zeros: a disk that held
# Violyx (or anything) before still has the old bytes there, and a file with an empty sector in it
# (the kernel has many) would keep them. Zero records cost no room in this file.
recs = []
zero = lambda k: d[k * S : (k + 1) * S].strip(b"\0") == b""
i = 0
while i < n:
    z = zero(i)
    if z and i < START:  # the partition tables: written by the installer itself
        i += 1
        continue
    j = i
    while j < n and j - i < 4096 and zero(j) == z and (not z or j >= START):
        j += 1
    recs.append((i, j - i, 0 if z else 1, b"" if z else d[i * S : j * S]))
    i = j
with open(out, "wb") as o:
    o.write(b"VIOINST1" + struct.pack("<QII", n, len(recs), 0))
    for l, c, k, _ in recs:
        o.write(struct.pack("<QII", l, c, k))
    for r in recs:
        o.write(r[3])
print(out, sum(r[1] for r in recs if r[2]) * S // 1024, "KiB Daten in", len(recs), "Abschnitten")
