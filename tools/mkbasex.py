#!/usr/bin/env python3
"""Makes two headers from sdk/examples/basic and sdk/examples/home:
  sdk/examples/basic_help.h   the help of Violyx BASIC (its commands), shown by the interpreter
  kernel/examples.h           the examples that Violyx puts into /home/Examples once
Text files are UTF-8 here; Violyx shows CP437, so they are stored in CP437 (as Write saves them)."""
import os

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
bas = os.path.join(root, "sdk", "examples", "basic")
ex = [  # where in /home/Examples, language ("" = both), source file
    ("LIESMICH.txt", "de", "sdk/examples/home/LIESMICH.txt"),
    ("README.txt", "en", "sdk/examples/home/README.txt"),
    ("BASIC/hallo.bas", "de", "sdk/examples/basic/hallo.bas"),
    ("BASIC/hello.bas", "en", "sdk/examples/basic/hello.bas"),
    ("BASIC/ratespiel.bas", "de", "sdk/examples/basic/ratespiel.bas"),
    ("BASIC/guess.bas", "en", "sdk/examples/basic/guess.bas"),
    ("BASIC/snake.bas", "de", "sdk/examples/basic/snake.bas"),
    ("BASIC/snake.bas", "en", "sdk/examples/basic/snake_en.bas"),
    ("BASIC/snake.png", "", "sdk/icons/snake.png"),
    ("BASIC/uhr.bas", "de", "sdk/examples/basic/uhr.bas"),
    ("BASIC/clock.bas", "en", "sdk/examples/basic/clock.bas"),
    ("BASIC/farben.bas", "de", "sdk/examples/basic/farben.bas"),
    ("BASIC/colours.bas", "en", "sdk/examples/basic/colours.bas"),
    ("BASIC/grafik.bas", "de", "sdk/examples/basic/grafik.bas"),
    ("BASIC/graphics.bas", "en", "sdk/examples/basic/graphics.bas"),
    ("BASIC/musik.bas", "de", "sdk/examples/basic/musik.bas"),
    ("BASIC/music.bas", "en", "sdk/examples/basic/music.bas"),
    ("BASIC/daten.bas", "de", "sdk/examples/basic/daten.bas"),
    ("BASIC/data.bas", "en", "sdk/examples/basic/data.bas"),
    ("BASIC/wetter.bas", "de", "sdk/examples/basic/wetter.bas"),
    ("BASIC/weather.bas", "en", "sdk/examples/basic/weather.bas"),
    ("C/hello.c", "", "sdk/examples/home/hello.c"),
    ("C/hello.png", "", "sdk/icons/hello.png"),
    ("C/worm.c", "", "sdk/examples/home/worm.c"),
    ("C/worm.png", "", "sdk/icons/snake.png"),
]


def text(path):
    return open(os.path.join(root, path), encoding="utf-8").read().encode("cp437")


def c_str(b):
    out, line = [], ""
    for ch in b:
        if ch == 10:
            line += "\\n"
            out.append('"' + line + '"')
            line = ""
        elif ch == 34 or ch == 92:
            line += "\\" + chr(ch)
        elif 32 <= ch < 127 and not (ch == 63 and line.endswith("?")):
            line += chr(ch)
        else:
            line += "\\x%02X\"\"" % ch
    if line:
        out.append('"' + line + '"')
    return "\n    ".join(out) if out else '""'


def c_bytes(b):
    rows = [", ".join("%d" % x for x in b[i:i + 24]) for i in range(0, len(b), 24)]
    return "{\n    " + ",\n    ".join(rows) + "}"


h = ["/* made by tools/mkbasex.py from sdk/examples/basic: do not change here */"]
for f, var in (("hilfe.txt", "help_de"), ("help.txt", "help_en")):
    h.append("static const char %s[] =\n    %s;" % (var, c_str(text(os.path.join("sdk/examples/basic", f)))))
open(os.path.join(root, "sdk", "examples", "basic_help.h"), "w", encoding="latin-1").write("\n".join(h) + "\n")

k = ["/* made by tools/mkbasex.py from sdk/examples: do not change here. The examples for programming",
     " * that Violyx puts into /home/Examples, see kernel/examples.c */"]
for i, (where, lang, src) in enumerate(ex):
    data = open(os.path.join(root, src), "rb").read()
    if not src.endswith(".png"):
        data = text(src)
    k.append("static const unsigned char ex_%d[%d] = %s;" % (i, len(data), c_bytes(data)))
k.append("static const struct {\n    const char *path, *lang;\n    const unsigned char *data;\n"
         "    unsigned len;\n} examples[] = {")
for i, (where, lang, src) in enumerate(ex):
    k.append('    {"%s", "%s", ex_%d, sizeof ex_%d},' % (where, lang, i, i))
k.append("};")
k.append("#define NEXAMPLES ((int)(sizeof examples / sizeof examples[0]))")
open(os.path.join(root, "kernel", "examples.h"), "w").write("\n".join(k) + "\n")
