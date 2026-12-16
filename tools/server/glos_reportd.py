#!/usr/bin/env python3
"""GLOS's report receiver (docs/v1/update-plan.md, 5-6): behind nginx at https://updates.nulph.dev/glos/report.

  glos_reportd.py --dir REPORTS [--port 8470]

POST /glos/report with a report's text, at most 1 MB:

  GLOS-REPORT 1
  kind: hand | crash | panic
  install: 16-64 hex digits (the PC's random install id, GLOS.DAT's: never its name or MAC)
  build: GLOS's build id (git describe)
  api: 2.34
  note: the user's line (hand reports)
  <a blank line, then the sections: "=== NAME" lines, each section's text after it>

answers 201 and the report's id ("R-20261216-0042"), kept as REPORTS/YYYY/MM/DD/<id>.txt (the text as it came) and
<id>.meta (its header fields, size and time, as JSON). Nothing of the request names a file: ids are made here. At most
50 reports a day from one install and 500 a day in all (429 past them). Only 127.0.0.1 is listened on; nginx is the
outside world's way in (TLS, the body's size). The sender's address is not kept.

tools/server/reports.py lists and shows what came.
"""
import argparse
import datetime
import http.server
import json
import os
import re
import threading

MAX_BODY = 1 << 20
PER_INSTALL_DAY = 50
ALL_DAY = 500
FIELDS = ("kind", "install", "build", "api", "note")
KINDS = ("hand", "crash", "panic")
INSTALL = re.compile(r"^[0-9a-f]{16,64}$")
BUILD = re.compile(r"^[0-9A-Za-z._+-]{1,64}$")
API = re.compile(r"^\d{1,2}\.\d{1,3}$")


class Store:
    def __init__(self, root):
        self.root = root
        self.lock = threading.Lock()
        self.day = None
        self.per_install = {}
        self.today = 0
        self.seq = 0

    def _roll(self, now):
        day = now.strftime("%Y%m%d")
        if day != self.day:
            self.day, self.per_install, self.today = day, {}, 0
            d = self.folder(now)
            os.makedirs(d, exist_ok=True)
            taken = [int(m.group(1)) for m in (re.match(r"^R-\d{8}-(\d{4,})\.txt$", f) for f in os.listdir(d)) if m]
            self.seq = max(taken, default=0)

    def folder(self, now):
        return os.path.join(self.root, now.strftime("%Y"), now.strftime("%m"), now.strftime("%d"))

    def put(self, text, head):
        now = datetime.datetime.now(datetime.timezone.utc)
        with self.lock:
            self._roll(now)
            inst = head["install"]
            if self.today >= ALL_DAY or self.per_install.get(inst, 0) >= PER_INSTALL_DAY:
                return None
            self.today += 1
            self.per_install[inst] = self.per_install.get(inst, 0) + 1
            self.seq += 1
            rid = "R-%s-%04d" % (self.day, self.seq)
            d = self.folder(now)
            tmp = os.path.join(d, ".%s.part" % rid)
            with open(tmp, "wb") as f:
                f.write(text)
            os.replace(tmp, os.path.join(d, rid + ".txt"))
            meta = dict(head, id=rid, bytes=len(text), received=now.isoformat(timespec="seconds"))
            with open(os.path.join(d, rid + ".meta"), "w") as f:
                json.dump(meta, f, indent=1)
            return rid


def parse_head(text):
    """The header's fields, or a reason it isn't a report."""
    try:
        s = text.decode("latin-1")
    except Exception:                           # (latin-1 decodes any bytes: kept for form)
        return None, "not text"
    lines = s.split("\n", 40)
    if not lines or lines[0].rstrip("\r") != "GLOS-REPORT 1":
        return None, "not a GLOS report (its first line: GLOS-REPORT 1)"
    head = {}
    for ln in lines[1:]:
        ln = ln.rstrip("\r")
        if not ln:
            break
        k, sep, v = ln.partition(":")
        k, v = k.strip().lower(), v.strip()
        if sep and k in FIELDS and k not in head:
            head[k] = v[:200]
    if head.get("kind") not in KINDS:
        return None, "kind: hand, crash or panic"
    if not INSTALL.match(head.get("install", "")):
        return None, "install: the PC's install id (hex)"
    if not BUILD.match(head.get("build", "")):
        return None, "build: GLOS's build id"
    if "api" in head and not API.match(head["api"]):
        return None, "api: MAJOR.MINOR"
    return head, ""


class Handler(http.server.BaseHTTPRequestHandler):
    server_version = "glos-reportd/1"
    sys_version = ""

    def log_message(self, fmt, *args):         # (no addresses kept: the method, path and status alone)
        pass

    def reply(self, code, text):
        body = (text + "\n").encode()
        self.send_response(code)
        self.send_header("Content-Type", "text/plain; charset=us-ascii")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        self.reply(404, "not here")

    def do_POST(self):
        if self.path.split("?", 1)[0] != "/glos/report":
            return self.reply(404, "not here")
        try:
            n = int(self.headers.get("Content-Length", ""))
        except ValueError:
            return self.reply(411, "a length is wanted")
        if n <= 0 or n > MAX_BODY:
            return self.reply(413, "1 MB at most")
        text = self.rfile.read(n)
        if len(text) != n:
            return self.reply(400, "short")
        head, why = parse_head(text)
        if not head:
            return self.reply(400, why)
        rid = self.server.store.put(text, head)
        if not rid:
            return self.reply(429, "too many reports today: tried again tomorrow")
        print("report %s kind=%s build=%s bytes=%d" % (rid, head["kind"], head["build"], n), flush=True)
        self.reply(201, rid)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dir", required=True)
    ap.add_argument("--port", type=int, default=8470)
    a = ap.parse_args()
    os.makedirs(a.dir, mode=0o700, exist_ok=True)
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", a.port), Handler)
    srv.store = Store(a.dir)
    srv.timeout = 30
    print("glos-reportd: 127.0.0.1:%d, reports in %s" % (a.port, a.dir), flush=True)
    srv.serve_forever()


if __name__ == "__main__":
    main()
