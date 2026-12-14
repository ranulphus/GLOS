#!/usr/bin/env python3
"""mksnips.py OUT.H SOURCE.C...: Controls' snippets (docs/v1/toolkit-parity-plan.md 7; apps/controls): each page's
own code, cut out of its sources at build time, so that what Controls shows is what runs and can't drift from it.

In the sources a snippet is the lines between a mark of its name and the next end mark, each mark a line of its
own:

    /* CONTROLS: buttons */
    ... the code the Buttons page shows ...
    /* CONTROLS: end */

A name may have several parts (a page's callbacks, then the function that makes it), in one file or several:
they are joined in the order the files are given, a blank line between. Each part loses the indent its lines
share, and the blanks at their ends. A mark inside a part, an end with no part open, a part left open at a
file's end, a name that isn't a C identifier, or a part with no code stops the build.

OUT.H: for each name, `static const char snip_NAME[]`, its text with a line's "\\n" at each line's end; then
`static const struct controls_snip controls_snips[]`, each { "NAME", snip_NAME, lines }, by name, ending with
{ 0, 0, 0 }. The one source that includes it defines struct controls_snip { const char *name, *text; int lines; }
first."""
import os
import re
import sys

MARK = re.compile(r"^\s*/\* CONTROLS: ([A-Za-z_][A-Za-z0-9_]*) \*/\s*$")
ANY = re.compile(r"/\* CONTROLS:")


def cut(path, snips, order, bad):
    name, part, at = None, [], 0
    for n, line in enumerate(open(path, encoding="utf-8").read().replace("\r\n", "\n").split("\n"), 1):
        m = MARK.match(line)
        if not m:
            if ANY.search(line):
                bad.append("%s:%d: a CONTROLS mark that isn't one of its own line ('/* CONTROLS: name */')" % (path, n))
            elif name:
                part.append(line.rstrip())
            continue
        what = m.group(1)
        if what == "end":
            if not name:
                bad.append("%s:%d: an end mark with no part open" % (path, n))
                continue
            while part and not part[-1]:
                part.pop()
            while part and not part[0]:
                part.pop(0)
            if not part:
                bad.append("%s:%d: %s's part has no code" % (path, at, name))
            else:
                lead = min(len(l) - len(l.lstrip(" ")) for l in part if l)
                if name not in snips:
                    snips[name] = []
                    order.append(name)
                snips[name].append([l[lead:] for l in part])
            name, part = None, []
            continue
        if name:
            bad.append("%s:%d: %s's mark inside %s's part (from line %d)" % (path, n, what, name, at))
            continue
        name, part, at = what, [], n
    if name:
        bad.append("%s:%d: %s's part not ended ('/* CONTROLS: end */')" % (path, at, name))


def c_string(line):
    return '"' + line.replace("\\", "\\\\").replace('"', '\\"').replace("\t", "\\t") + '\\n"'


def main():
    if len(sys.argv) < 3:
        sys.exit("usage: mksnips.py OUT.H SOURCE.C...")
    out, sources = sys.argv[1], sys.argv[2:]
    snips, order, bad = {}, [], []
    for s in sources:
        cut(s, snips, order, bad)
    if bad:
        for b in bad:
            print("mksnips: " + b, file=sys.stderr)
        sys.exit(1)
    lines = ["/* Controls' snippets: made by tools/mksnips.py from %s. Not edited by hand. */"
             % ", ".join(os.path.basename(s) for s in sources), ""]
    for name in sorted(snips):
        text = []
        for i, part in enumerate(snips[name]):
            if i:
                text.append("")
            text += part
        lines.append("static const char snip_%s[] =" % name)
        lines += ["    " + c_string(l) for l in text[:-1]]
        lines.append("    " + c_string(text[-1]) + ";")
        snips[name] = len(text)
    lines.append("static const struct controls_snip controls_snips[] = {")
    lines += ['    { "%s", snip_%s, %d },' % (n, n, snips[n]) for n in sorted(snips)]
    lines += ["    { 0, 0, 0 }", "};", ""]
    tmp = out + ".tmp"
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
    with open(tmp, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))
    os.replace(tmp, out)
    print("mksnips: %s: %d snippets, %d lines" % (out, len(snips), sum(snips.values())))


if __name__ == "__main__":
    main()
