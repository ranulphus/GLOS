#!/usr/bin/env python3
"""cfgstrip.py IN OUT: sdk/config/cfg.c for the native loader (GLOSN.EXE), its settings' labels and descriptions
left out. The loader reads GLOS.CFG by cfg_schema (sections, keys, types, ranges, choices, defaults) but never shows
a setting, and its DGROUP is one 64 KB segment: the Control Panel's texts filled it (2026-12-09, 32 bytes left).

Each row of cfg_schema[] is { section, key, type, when, min, max, choices, def, label, desc }: its 9th and 10th
fields (string literals, one or several side by side) become 0. Everything else is copied as it is; a row whose
fields can't be read, or a table with no rows, stops the build."""
import re
import sys

TOKEN = re.compile(r'"(?:\\.|[^"\\])*"|/\*.*?\*/|//[^\n]*|\'(?:\\.|[^\'\\])*\'|[{}(),]|\s+|[^\s"\'{}(),/]+|/',
                   re.S)


def strip(src):
    start = src.index("const struct cfg_key cfg_schema[] = {")
    body = src.index("{", start + len("const struct cfg_key cfg_schema[] ="))
    out, i, depth, rows = [src[:body + 1]], body + 1, 1, 0
    row, fields = None, None
    while depth:
        m = TOKEN.match(src, i)
        if not m:
            raise SystemExit("cfgstrip: can't read cfg.c at offset %d" % i)
        t, i = m.group(0), m.end()
        if row is None:                         # between rows
            if t == "{":
                row, fields, cur, d = [], [], [], 1
                continue
            if t == "}":
                depth = 0
            out.append(t)
            continue
        if t in "({" and len(t) == 1:
            d += 1
        elif t in ")}" and len(t) == 1:
            d -= 1
            if d == 0:                          # the row's end
                fields.append(cur)
                if len(fields) != 10:
                    raise SystemExit("cfgstrip: a row with %d fields: %s" % (len(fields), "".join(map("".join, fields))[:80]))
                for k in (8, 9):
                    lits = [x for x in fields[k] if x.startswith('"')]
                    if not lits or any(not (x.isspace() or x.startswith('"') or x.startswith("/*")) for x in fields[k]):
                        raise SystemExit("cfgstrip: field %d isn't string literals: %s" % (k + 1, "".join(fields[k])[:80]))
                    lead = " " if fields[k] and fields[k][0].isspace() else ""
                    fields[k] = [lead + "0"]
                out.append("{" + ",".join("".join(f) for f in fields) + "}")
                rows += 1
                row = None
                continue
        if t == "," and d == 1:
            fields.append(cur)
            cur = []
            continue
        cur.append(t)
    out.append(src[i:])
    if rows < 10:
        raise SystemExit("cfgstrip: only %d rows" % rows)
    return "".join(out), rows


def main():
    src = open(sys.argv[1]).read()
    text, rows = strip(src)
    with open(sys.argv[2], "w") as f:
        f.write("/* made by tools/cfgstrip.py from %s: the settings' labels and descriptions left out (the native "
                "loader's) */\n#line 1 \"%s\"\n" % (sys.argv[1], sys.argv[1]))
        f.write(text)
    print("cfgstrip: %d rows" % rows)


main()
