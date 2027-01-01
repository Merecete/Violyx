#!/usr/bin/env python3
"""Builds the small FAT12 image that a UEFI firmware starts from a CD (El Torito): it holds only
/EFI/BOOT/BOOTX64.EFI. Used for Boot-Cat, the boot loader of Violyx.

Copyright (c) 2026-2027, Merecete
SPDX-License-Identifier: BSD-3-Clause

mkefiimg.py BOOTX64.EFI OUT.img [EFI/BOOT/BOOTX64.EFI]   (the third: another place, for tests)
"""

import struct, sys

efi, out = sys.argv[1:3]
dest = (sys.argv[3] if len(sys.argv) > 3 else "EFI/BOOT/BOOTX64.EFI").upper().split("/")
data = open(efi, "rb").read()
SEC = 512
# 1440 KB as a minimum, more when Boot-Cat should ever grow
total = max(2880, (len(data) // SEC + 64 + 1023) // 1024 * 1024)
res, nfat, rootn, spc = 1, 2, 224, 1
clusters = total  # upper bound for the FAT size
fsz = (clusters * 3 // 2 + SEC - 1) // SEC + 1
rootsec = rootn * 32 // SEC
datasec = res + nfat * fsz + rootsec
img = bytearray(total * SEC)

bs = bytearray(SEC)
bs[0:3] = b"\xEB\x3C\x90"
bs[3:11] = b"BOOTCAT "
struct.pack_into("<HBHBHHBHHHII", bs, 11, SEC, spc, res, nfat, rootn, total if total < 65536 else 0,
                 0xF0, fsz, 18, 2, 0, total if total >= 65536 else 0)
bs[36] = 0
bs[38] = 0x29
struct.pack_into("<I", bs, 39, 0x0B0C47A7)
bs[43:54] = b"BOOT-CAT   "
bs[54:62] = b"FAT12   "
bs[510:512] = b"\x55\xAA"
img[0:SEC] = bs

fat = {0: 0xFF0, 1: 0xFFF}
nxt = [2]


def alloc(b):
    n = max(1, (len(b) + SEC * spc - 1) // (SEC * spc))
    first = nxt[0]
    for i in range(n):
        fat[first + i] = first + i + 1 if i < n - 1 else 0xFFF
    o = (datasec + (first - 2) * spc) * SEC
    img[o:o + len(b)] = b
    nxt[0] += n
    return first


def dirent(name, attr, cl, size):
    n, _, e = name.partition(".")
    r = bytearray(32)
    r[0:8] = n[:8].ljust(8).encode()
    r[8:11] = e[:3].ljust(3).encode()
    r[11] = attr
    struct.pack_into("<H", r, 26, cl)
    struct.pack_into("<I", r, 28, size)
    return bytes(r)


# one directory of one cluster per level, the file in the last one
dirs = []
for _ in dest[:-1]:
    fat[nxt[0]] = 0xFFF
    dirs.append(nxt[0])
    nxt[0] += 1
file_cl = alloc(data)
root = (datasec - rootsec) * SEC
img[root:root + 32] = dirent(dest[0], 0x10, dirs[0], 0) if dirs else dirent(dest[0], 0x20, file_cl, len(data))
for i, c in enumerate(dirs):
    o = (datasec + (c - 2) * spc) * SEC
    parent = dirs[i - 1] if i else 0
    last = i == len(dirs) - 1
    child = dirent(dest[i + 1], 0x20, file_cl, len(data)) if last else dirent(dest[i + 1], 0x10, dirs[i + 1], 0)
    img[o:o + 96] = dirent(".", 0x10, c, 0) + dirent("..", 0x10, parent, 0) + child

ft = bytearray(fsz * SEC)
for c, v in fat.items():
    i = c * 3 // 2
    if c & 1:
        ft[i] = (ft[i] & 0x0F) | ((v << 4) & 0xF0)
        ft[i + 1] = (v >> 4) & 0xFF
    else:
        ft[i] = v & 0xFF
        ft[i + 1] = (ft[i + 1] & 0xF0) | ((v >> 8) & 0x0F)
for k in range(nfat):
    img[(res + k * fsz) * SEC:(res + (k + 1) * fsz) * SEC] = ft
assert nxt[0] - 2 < 4085, "too big for FAT12"
open(out, "wb").write(img)
