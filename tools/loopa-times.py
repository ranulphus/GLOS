#!/usr/bin/env python3
"""Where a gate's time went: the LOOPA-TIME lines (tests/loopa/jobs.py's matrix(), one a case) of a gate's logs
added up, by suite and over the gate, then the cases that took longest and the ones that waited longest.

    tools/loopa-times.py out/gate-remote/devserver-20261204-200507     (a gate's logs: SUITE.log each)
    tools/loopa-times.py out/gate/loopa-ssh.log ...                    (or logs named one by one)
    tools/loopa-times.py --top 30 DIR

Times are emulator-minutes as the cases saw them (a suite runs two at once, the gate four suites at once): what
shortening a kind of wait would give back, before the lanes share it out. queue: waiting for an emulator's room;
setup: an Agent's disk and emulator made; boot: waiting for GLOS up and listening; vm: a run waited on to its end
(its boot in it); ssh: SSH commands; tools: other programs; wait: the cases' own sleeps and polling; other: the
rest."""
import argparse
import glob
import os
import re
import sys

KINDS = ("queue", "setup", "boot", "vm", "ssh", "tools", "wait", "other")
LINE = re.compile(r"^LOOPA-TIME (.*)$")


def read(path):
    out = []
    for raw in open(path, encoding="latin-1"):
        m = LINE.match(raw.strip())
        if m:
            f = dict(kv.split("=", 1) for kv in m.group(1).split())
            f["suite"] = re.sub(r"\.log$", "", os.path.basename(path))
            for k in KINDS + ("total",):
                f[k] = float(f.get(k, 0))
            f["emus"] = int(f.get("emus", 0))
            out.append(f)
    return out


def mins(s):
    return "%6.1f" % (s / 60.0)


def table(rows, title):
    print(title)
    print("  %-20s %5s %5s %7s  %s" % ("suite", "cases", "emus", "total", "  ".join("%6s" % k for k in KINDS)))
    by = {}
    for r in rows:
        by.setdefault(r["suite"], []).append(r)
    order = sorted(by, key=lambda s: -sum(r["total"] for r in by[s]))
    for name in order + ["(all)"]:
        rs = rows if name == "(all)" else by[name]
        tot = sum(r["total"] for r in rs)
        print("  %-20s %5d %5d %s  %s" % (name, len(rs), sum(r["emus"] for r in rs), mins(tot) + " ",
                                         "  ".join(mins(sum(r[k] for r in rs)) for k in KINDS)))
    tot = sum(r["total"] for r in rows) or 1.0
    print("  %-20s %5s %5s %7s  %s" % ("(share)", "", "", "", "  ".join("%5.0f%%" % (100.0 * sum(r[k] for r in rows)
                                                                                     / tot) for k in KINDS)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("paths", nargs="+", help="a gate's log folder, or suites' logs")
    ap.add_argument("--top", type=int, default=15, help="cases listed by total and by wait (15)")
    a = ap.parse_args()
    files = []
    for p in a.paths:
        files += sorted(glob.glob(os.path.join(p, "*.log"))) if os.path.isdir(p) else [p]
    rows = [r for f in files for r in read(f)]
    if not rows:
        print("no LOOPA-TIME lines in %s" % " ".join(a.paths))
        return 1
    table(rows, "Emulator-minutes by suite (%d cases):" % len(rows))
    for key, title in (("total", "longest"), ("wait", "most time in their own waits"),
                       ("boot", "most time waiting for GLOS to start")):
        print("\nThe %d cases with the %s:" % (a.top, title))
        for r in sorted(rows, key=lambda r: -r[key])[:a.top]:
            print("  %-14s %-46s %s min  (%s)  emus=%d ok=%s" % (
                r["suite"], r["case"][:46], mins(r[key]).strip(),
                " ".join("%s=%.0f" % (k, r[k]) for k in KINDS if r[k] >= 1), r["emus"], r["ok"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
