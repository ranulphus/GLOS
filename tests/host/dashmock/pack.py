#!/usr/bin/env python3
"""pack.py BUILD DOCS: the games dashboard's mock screens (tests/host/dashmock.c; docs/v1/apps/dashboard-plan.md, step
D0) as `make dash-mock` drew them into BUILD/SCREEN-WxHxB/ (the shim's shots: deflate's stored blocks, unpacked),
written packed into DOCS/SCREEN-WxHxB.png for the plan: a palette's when they have 256 colours or fewer, else RGB
with PNG's filters; one still larger than BUDGET brought to 256 colours (median cut). Plain Python: tools/mkhelp.py's
PNG reading and writing, tools/mktourpics.py's colours."""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "tools"))
from mkhelp import read_png, write_png  # noqa: E402
from mktourpics import fewer_colours  # noqa: E402

BUDGET = 300 * 1024


def main():
    if len(sys.argv) != 3:
        raise SystemExit("usage: pack.py BUILD DOCS")
    src, dst = sys.argv[1], sys.argv[2]
    os.makedirs(dst, exist_ok=True)
    done = 0
    for name in sorted(os.listdir(src)):
        d = os.path.join(src, name)
        if not os.path.isdir(d) or "-" not in name:
            continue
        screen, size = name.split("-", 1)
        shot = os.path.join(d, "%s-%s.png" % (screen, size.rsplit("x", 1)[1]))
        if not os.path.exists(shot):
            raise SystemExit("pack.py: %s isn't there (the script's shot)" % shot)
        w, h, rgb = read_png(shot)
        out = os.path.join(dst, name + ".png")
        write_png(out, w, h, rgb)
        how = "as drawn"
        if os.path.getsize(out) > BUDGET:
            write_png(out, w, h, fewer_colours(rgb))
            how = "brought to 256 colours"
        print("dash-mock: %s %d by %d, %d bytes (%s)" % (out, w, h, os.path.getsize(out), how))
        done += 1
    if not done:
        raise SystemExit("pack.py: no screens in %s" % src)
    return 0


if __name__ == "__main__":
    sys.exit(main())
