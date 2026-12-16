#!/usr/bin/env python3
"""GLOS's reports as the receiver kept them (tools/server/glos_reportd.py), read on the server.

  reports.py [--dir REPORTS] list [N]      the newest N (20): id, kind, build, size, the note
  reports.py [--dir REPORTS] show ID       a report's text
  reports.py [--dir REPORTS] path ID       where it is
"""
import argparse
import glob
import json
import os
import sys

DEFAULT = "/srv/bulk/glos-server/reports"


def metas(root):
    out = []
    for m in glob.glob(os.path.join(root, "*", "*", "*", "R-*.meta")):
        try:
            out.append((json.load(open(m)), m))
        except (OSError, ValueError):
            pass
    out.sort(key=lambda x: x[0].get("id", ""), reverse=True)
    return out


def find(root, rid):
    if not rid.startswith("R-") or len(rid) < 15 or not rid[2:10].isdigit():
        return None
    p = os.path.join(root, rid[2:6], rid[6:8], rid[8:10], rid + ".txt")
    return p if os.path.isfile(p) else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dir", default=DEFAULT)
    ap.add_argument("cmd", choices=("list", "show", "path"))
    ap.add_argument("arg", nargs="?")
    a = ap.parse_args()
    if a.cmd == "list":
        for m, _ in metas(a.dir)[:int(a.arg or 20)]:
            print("%-16s %-5s %-24s %8d  %s" % (m.get("id"), m.get("kind"), m.get("build", "")[:24], m.get("bytes", 0),
                                                m.get("note", "")[:60]))
        return 0
    p = find(a.dir, a.arg or "")
    if not p:
        print("reports: no report %s" % a.arg, file=sys.stderr)
        return 1
    if a.cmd == "path":
        print(p)
    else:
        sys.stdout.write(open(p, encoding="latin-1").read())
    return 0


if __name__ == "__main__":
    sys.exit(main())
