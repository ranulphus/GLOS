#!/usr/bin/env python3
"""glos_reportd.py's checks: a receiver of its own on a free port, a temporary folder; exit 0 if all pass."""
import http.client
import os
import socket
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
fails = 0


def check(name, ok, info=""):
    global fails
    print("reportd_test: %-28s %s %s" % (name, "PASS" if ok else "FAIL", info))
    fails += 0 if ok else 1


def post(port, body, path="/glos/report"):
    c = http.client.HTTPConnection("127.0.0.1", port, timeout=10)
    c.request("POST", path, body=body, headers={"Content-Type": "text/plain"})
    r = c.getresponse()
    return r.status, r.read().decode().strip()


def report(note="the sound stops after a minute", install="0123456789abcdef", kind="hand", extra=b""):
    return ("GLOS-REPORT 1\nkind: %s\ninstall: %s\nbuild: v1.2-345-gabcdef0\napi: 2.34\nnote: %s\n\n=== log\nGLOS-BOOT "
            "step=start\n" % (kind, install, note)).encode() + extra


def main():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    d = tempfile.mkdtemp(prefix="reportd-")
    p = subprocess.Popen([sys.executable, os.path.join(HERE, "glos_reportd.py"), "--dir", d, "--port", str(port)],
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    try:
        for _ in range(50):
            try:
                socket.create_connection(("127.0.0.1", port), timeout=0.2).close()
                break
            except OSError:
                time.sleep(0.1)
        st, rid = post(port, report())
        check("a hand report", st == 201 and rid.startswith("R-") and len(rid) == 15, "%d %s" % (st, rid))
        out = subprocess.run([sys.executable, os.path.join(HERE, "reports.py"), "--dir", d, "show", rid],
                             capture_output=True, text=True).stdout
        check("kept as it came", out.startswith("GLOS-REPORT 1") and "=== log" in out)
        lst = subprocess.run([sys.executable, os.path.join(HERE, "reports.py"), "--dir", d, "list"],
                             capture_output=True, text=True).stdout
        check("listed with its note", rid in lst and "the sound stops" in lst, lst.strip()[:80])
        st2, rid2 = post(port, report())
        check("the next id", st2 == 201 and rid2[-4:] == "%04d" % (int(rid[-4:]) + 1), rid2)
        for name, body, want in (("not a report", b"hello\n", 400),
                                 ("a bad kind", report(kind="other"), 400),
                                 ("a name for install", report(install="my-laptop"), 400),
                                 ("a path in build", report().replace(b"v1.2-345-gabcdef0", b"../../etc"), 400),
                                 ("over 1 MB", report(extra=b"x" * (1 << 20)), 413)):
            st, why = post(port, body)
            check(name, st == want, "%d %s" % (st, why))
        st, _ = post(port, report(), path="/glos/other")
        check("another path", st == 404)
        n = 0
        for _ in range(60):
            st, _ = post(port, report(install="fedcba9876543210"))
            n += st == 201
        check("50 a day from one install", n == 50, "%d taken" % n)
        st, rid3 = post(port, report(install="00112233445566778899"))
        check("another install still", st == 201, rid3)
        names = sorted(os.listdir(os.path.join(d, rid[2:6], rid[6:8], rid[8:10])))
        check("only ids for names", all(f.startswith("R-") for f in names), "%d files" % len(names))
    finally:
        p.terminate()
        p.wait(timeout=5)
        subprocess.run(["rm", "-rf", d])
    print("reportd_test: %d failures" % fails)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
