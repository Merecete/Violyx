#!/usr/bin/env python3
"""Creates build/font.h from a CP437 BDF font (8x16): VX-16, fonts/vx-16-cp437.bdf."""

import sys

g = {}
enc = None
rows = None
for l in open(sys.argv[1], errors="replace"):
    p = l.split()
    if not p:
        continue
    if p[0] == "ENCODING":
        enc = int(p[1])
    elif p[0] == "BITMAP":
        rows = []
    elif p[0] == "ENDCHAR":
        if enc is not None and 0 <= enc < 256:
            g[enc] = rows
        rows = None
    elif rows is not None:
        rows.append(int(p[0], 16))
with open(sys.argv[2], "w") as o:
    o.write(
        "/* VX-16, the system font of Violyx (fonts/vx-16-cp437.bdf) */\nstatic const u8 font[256][16]={\n"
    )
    for c in range(256):
        r = (g.get(c) or [0] * 16) + [0] * 16
        o.write("{" + ",".join(str(x) for x in r[:16]) + "},\n")
    o.write("};\n")
print(len(g), "Zeichen")
