#!/usr/bin/env python3
"""The test library 1.(n+1)'s lists (docs/v1/shared-toolkit-plan.md, step S5): sdk/gui/exports.list and imports.list
as the tree has them (1.n: their latest minor), then next.list's lines appended, each at 1.(n+1), into DIR. Make builds
build/sdk/next/GUI.SHL from them (`tools/mkshlib.py --lists DIR --link`, with the toolkit's objects as GUI.SHL's,
next.c's export and fb_glos_version.c's fallback) and its stub, build/sdk/next/libguis.a, which SHLNEXT links.

  mknext.py DIR        DIR/exports.list and DIR/imports.list, each written only when it changes

So the test library is always one minor past the toolkit's lists, whatever they are: an app built with the tree's
stub (CALC, NOTEPAD, SHLTEST) is 1.n's, and SHLNEXT, built with the test library's, needs 1.(n+1)."""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import mkshlib  # noqa: E402  (its lists' reader and minors)


def additions(path, minor):
    """{"exports.list": [lines], "imports.list": [lines]} of next.list, at minor"""
    out = {"exports.list": [], "imports.list": []}
    for no, raw in enumerate(open(path), 1):
        f = raw.split("#", 1)[0].split()
        if not f:
            continue
        if f[0] == "export" and len(f) == 3 and f[2] == "function":
            out["exports.list"].append((f[1], "%-31s %-11s %s\n" % (f[1], "function", mkshlib.minor_text(minor))))
        elif f[0] == "import" and len(f) == 3 and f[2] in mkshlib.FALLBACKS:
            out["imports.list"].append((f[1], "%-23s %s     %s\n" % (f[1], mkshlib.minor_text(minor), f[2])))
        else:
            sys.exit("mknext: next.list:%d: can't read '%s' (export NAME function | import NAME libc|libglos)"
                     % (no, raw.strip()))
    return out


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    out = sys.argv[1]
    gui = os.path.join(ROOT, "sdk", "gui")
    rep = mkshlib.Report()
    lists = {n: mkshlib.read_list(os.path.join(gui, n), n == "imports.list", rep, n)
             for n in ("exports.list", "imports.list")}
    if rep.problems or None in lists.values():
        sys.exit("mknext: sdk/gui/exports.list and imports.list must be there and readable (tools/mkshlib.py --check)")
    have = mkshlib.latest(*lists.values())
    minor = (have[0], have[1] + 1)
    os.makedirs(out, exist_ok=True)
    adds = additions(os.path.join(HERE, "next.list"), minor)
    for n in ("exports.list", "imports.list"):
        names = {e.name for e in lists[n]}
        taken = [a for a, _ in adds[n] if a in names]
        if taken:                               # (the toolkit has it now: the test library needs another)
            sys.exit("mknext: next.list's %s is in sdk/gui/%s already: give the test library a name of its own"
                     % (", ".join(taken), n))
        text = open(os.path.join(gui, n)).read()
        text += ("" if not text or text.endswith("\n") else "\n") + "".join(line for _, line in adds[n])
        path = os.path.join(out, n)
        if not os.path.exists(path) or open(path).read() != text:
            with open(path, "w") as f:
                f.write(text)
    print("mknext: %s: the toolkit's lists (%s) and next.list's %d export%s and %d import%s at %s" % (
        out, mkshlib.minor_text(have), len(adds["exports.list"]), "" if len(adds["exports.list"]) == 1 else "s",
        len(adds["imports.list"]), "" if len(adds["imports.list"]) == 1 else "s", mkshlib.minor_text(minor)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
