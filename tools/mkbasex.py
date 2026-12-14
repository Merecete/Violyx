#!/usr/bin/env python3
"""Makes sdk/examples/basic_examples.h from sdk/examples/basic/*.bas: the examples that the
start page of Violyx-BASIC offers. The .bas files are UTF-8; Violyx shows CP437, so they are
stored in CP437 (as Write saves them)."""
import os, sys

here = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "sdk", "examples")
ex = [  # file, language, description German, description English
    ("hallo.bas", "de", "Text, Farben und eine Frage", ""),
    ("hello.bas", "en", "", "Text, colours and a question"),
    ("ratespiel.bas", "de", "Eine Zahl raten", ""),
    ("guess.bas", "en", "", "Guess a number"),
    ("snake.bas", "de", "Das Spiel mit der Schlange", ""),
    ("snake_en.bas", "en", "", "The game with the snake"),
    ("uhr.bas", "de", "Uhrzeit und Datum, laufend neu", ""),
    ("clock.bas", "en", "", "Time and date, always up to date"),
    ("farben.bas", "de", "Alle 256 Farben", ""),
    ("colours.bas", "en", "", "All 256 colours"),
]


def c_str(b):
    out, line = [], ""
    for ch in b:
        if ch == 10:
            line += "\\n"
            out.append('"' + line + '"')
            line = ""
        elif ch == 34 or ch == 92:
            line += "\\" + chr(ch)
        elif 32 <= ch < 127:
            line += chr(ch)
        else:
            line += "\\x%02X\"\"" % ch
    if line:
        out.append('"' + line + '"')
    return "\n    ".join(out) if out else '""'


h = ["/* made by tools/mkbasex.py from the files in sdk/examples/basic: do not change here */",
     "static const struct {", "    const char *file, *lang, *de, *en, *text;", "} bas_examples[] = {"]
for f, lang, de, en in ex:
    t = open(os.path.join(here, "basic", f), encoding="utf-8").read().encode("cp437")
    h.append('    {"%s", "%s", "%s", "%s",\n    %s},' % (f, lang, de.encode("cp437").decode("latin-1"), en, c_str(t)))
h.append("};")
h.append("#define NEX ((int)(sizeof bas_examples / sizeof bas_examples[0]))")
for f, var in (("hilfe.txt", "help_de"), ("help.txt", "help_en")):
    t = open(os.path.join(here, "basic", f), encoding="utf-8").read().encode("cp437")
    h.append("static const char %s[] =\n    %s;" % (var, c_str(t)))
open(os.path.join(here, "basic_examples.h"), "w", encoding="latin-1").write("\n".join(h) + "\n")
