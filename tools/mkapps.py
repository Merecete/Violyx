#!/usr/bin/env python3
"""Embeds finished .vpk packages in the kernel: mkapps.py OUTPUT.h OUTPUT.s NAME=FILE ...
The header declares the packages with their sizes (pkg_NAME), the assembly brings their bytes in
with .incbin: big C arrays would be slow to compile, above all for cc inside Violyx."""

import os, sys

h = ["/* made by tools/mkapps.py: the built-in packages, their bytes come from apps.s */"]
s = ["# made by tools/mkapps.py: the bytes of the built-in packages", ".section .rodata"]
for a in sys.argv[3:]:
    n, f = a.split("=")
    size = os.path.getsize(f)
    h.append(f"extern const unsigned char pkg_{n}[{size}];")
    s += [".balign 16", f".globl pkg_{n}", f"pkg_{n}:", f'    .incbin "{f}"']
s.append('.section .note.GNU-stack,"",@progbits')
open(sys.argv[1], "w").write("\n".join(h) + "\n")
open(sys.argv[2], "w").write("\n".join(s) + "\n")
