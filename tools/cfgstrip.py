#!/usr/bin/env python3
"""cfgstrip.py IN OUT [--keep SECTION.KEY ...]: sdk/config/cfg.c for the native loader (GLOSN.EXE), its settings'
labels and descriptions left out. The loader reads GLOS.CFG by cfg_schema (sections, keys, types, ranges, choices,
defaults) but never shows a setting, and its DGROUP is one 64 KB segment: the Control Panel's texts filled it
(2026-12-09, 32 bytes left).

Each row of cfg_schema[] is { section, key, type, when, min, max, choices, def, label, desc }: its 9th and 10th
fields (string literals, one or several side by side) become 0. Everything else is copied as it is; a row whose
fields can't be read, or a table with no rows, stops the build.

--keep (SETUP.EXE's copy, toolkit parity plan V5): only the rows named are kept, the others left out, so that a
program that checks a few settings as SET does (cfg_find, cfg_check) carries their rows alone, not the schema's 9 KB
and the relocations of its far pointers. A row named that isn't there stops the build."""
import re
import sys

TOKEN = re.compile(r'"(?:\\.|[^"\\])*"|/\*.*?\*/|//[^\n]*|\'(?:\\.|[^\'\\])*\'|[{}(),]|\s+|[^\s"\'{}(),/]+|/',
                   re.S)


def literal(field):
    """a field's string literal's text ("net" -> net), or None"""
    lits = [x for x in field if x.startswith('"')]
    return lits[0][1:-1] if len(lits) == 1 else None


def strip(src, keep=None):
    start = src.index("const struct cfg_key cfg_schema[] = {")
    body = src.index("{", start + len("const struct cfg_key cfg_schema[] ="))
    out, i, depth, rows = [src[:body + 1]], body + 1, 1, 0
    row, fields, skip_comma, kept = None, None, False, set()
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
            if t == "," and skip_comma:         # (a row left out: its comma too)
                skip_comma = False
                continue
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
                rows += 1
                row = None
                name = "%s.%s" % (literal(fields[0]), literal(fields[1]))
                if keep is not None and name not in keep:
                    skip_comma = True
                    continue
                kept.add(name)
                out.append("{" + ",".join("".join(f) for f in fields) + "}")
                continue
        if t == "," and d == 1:
            fields.append(cur)
            cur = []
            continue
        cur.append(t)
    out.append(src[i:])
    if rows < 10:
        raise SystemExit("cfgstrip: only %d rows" % rows)
    if keep is not None and kept != set(keep):
        raise SystemExit("cfgstrip: no row for %s" % " ".join(sorted(set(keep) - kept)))
    return "".join(out), len(kept) if keep is not None else rows


def main():
    args = sys.argv[1:]
    keep = None
    if "--keep" in args:
        keep = args[args.index("--keep") + 1:]
        args = args[:args.index("--keep")]
        if not keep:
            raise SystemExit("cfgstrip: --keep names no row")
    src = open(args[0]).read()
    text, rows = strip(src, keep)
    with open(args[1], "w") as f:
        f.write("/* made by tools/cfgstrip.py from %s: the settings' labels and descriptions left out (%s) */\n"
                "#line 1 \"%s\"\n" % (args[0], "the native loader's" if keep is None else
                                      "SETUP's: the rows of " + " ".join(keep) + " alone", args[0]))
        f.write(text)
    print("cfgstrip: %d rows" % rows)


main()
