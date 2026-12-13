#!/usr/bin/env python3
"""DRAW's CACHE for a machine's own DOS memory (N6g.6c, 2026-12-12): GLOS's USB-stick image (make usb-stick
FLOPPY_AUTHKEYS=KEY.pub USB_HOST=qemu) booted natively in QEMU with KVM, and APITEST machine run in a machine of its
own (glos ndos run). 86Box's CPUs have no PAT (the bf6's Pentium II, the 486s): QEMU's Pentium III is where the PAT
path runs. (The memory type itself shows only on silicon: bench A, cached against write-combining rings.)

    tools/qemu/cachetest.py pentium3|pentium2|486 PORT [WORKDIR]       (PORT 0: a free one)

pentium3: the PAT's entry 1 made write-combining at start (GLOS-PAT entry1=wc); APITEST's m-cache: 64 KB of its
DOS block made WC (GLOS-NDM wc on ... by=pat), the query saying WC, write-back again (GLOS-NDM wc off).
pentium2 (its PAT taken away, as bench A's Deschutes): no PAT (no GLOS-PAT line); m-cache's WC by the
fixed ranges on frames the system VM lends (GLOS-MTRR fixed-wc owner=machine-N, then fixed-wc off: part 1b).
486: no PAT and no MTRRs: m-cache's WC answered GLOS_E_FUNCTION (DOS-GL keeps cached rings), no wc line.
Both: no panic, glos exit. WORKDIR (default ./build/qemu) holds the image's copy, the logs and the test key."""
import os
import re
import shutil
import socket
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CPUS = {"pentium3": ("pentium3", "pat"), "pentium2": ("pentium2,-pat", "fixed"), "486": ("486", "none")}
                                                # (QEMU's model, and the way it has: its pentium2 has a PAT, a real
                                                # Deschutes, bench A's, none: taken away; the 486 has no MTRRs either)


def say(*a):
    print(*a, flush=True)


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in CPUS:
        say("usage: %s pentium3|pentium2|486 PORT [WORKDIR]" % sys.argv[0])
        return 2
    cpu, port = sys.argv[1], int(sys.argv[2])
    model, way = CPUS[cpu]
    pat = way == "pat"
    if not port:
        s = socket.socket()
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
        s.close()
    work = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else os.path.join(ROOT, "build", "qemu"))
    os.makedirs(work, exist_ok=True)
    key = os.path.join(work, "qkey")
    if not os.path.exists(key):
        subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-C", "qemu-test", "-f", key], check=True)
    exe = os.path.join(ROOT, "build", "dj", "APITEST.EXE")
    if not os.path.exists(exe):
        say("cache-%s: FAIL not built: %s (make build/dj/APITEST.EXE)" % (cpu, exe))
        return 1
    img = os.path.join(work, "img-cache-%s.img" % cpu)
    serial = os.path.join(work, "serial-cache-%s.log" % cpu)
    if os.path.exists(serial):
        os.remove(serial)
    shutil.copyfile(os.path.join(ROOT, "build", "usb", "glos-usb.img"), img)
    q = subprocess.Popen(["qemu-system-i386", "-accel", "kvm", "-cpu", model, "-m", "128",
                          "-drive", "file=%s,format=raw,if=ide" % img,
                          "-nic", "user,model=e1000,hostfwd=tcp:127.0.0.1:%d-:22" % port,
                          "-serial", "file:%s" % serial, "-display", "none", "-no-reboot"],
                         stdout=open(os.path.join(work, "qemu-cache-%s.out" % cpu), "w"), stderr=subprocess.STDOUT)
    checks, info = {}, []
    opts = ["-i", key, "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR"]

    def log():
        try:
            return open(serial, "rb").read().decode("latin-1").replace("\r", "")
        except OSError:
            return ""

    def wait(pattern, limit):
        t0 = time.time()
        while time.time() - t0 < limit:
            m = re.search(pattern, log())
            if m:
                return m
            if q.poll() is not None:
                return None
            time.sleep(1)
        return None

    def ssh(cmd, timeout=300):
        p = subprocess.run(["ssh", "-p", str(port), "-o", "ConnectTimeout=20"] + opts + ["glos@127.0.0.1", cmd],
                           capture_output=True, timeout=timeout)
        return p.returncode, (p.stdout + p.stderr).decode("latin-1").replace("\r", "")

    try:
        up = wait(r"GLOS-NET dhcp", 180) and (wait(r"GLOS-SSH hostkey made", 120) or "GLOS-SSH off reason=no-hostkey"
                                               not in log())
        checks["up"] = bool(up)
        checks["pat-line"] = ("GLOS-PAT entry1=wc" in log()) == bool(pat)
        p = subprocess.run(["sftp", "-P", str(port)] + opts + ["-b", "-", "glos@127.0.0.1"],
                           input=("put %s /C/APITEST.EXE\n" % exe).encode(), capture_output=True, timeout=300)
        checks["put"] = p.returncode == 0
        ssh("glos ndos run C:\\APITEST.EXE machine")
        wait(r"HX-APITEST done pass=", 120)
        lg = log()
        m = re.search(r"HX-APITEST case=m-cache ok=(\d)(.*)", lg)
        checks["m-cache"] = bool(m) and m.group(1) == "1"
        info.append("m-cache=%s" % (m.group(0)[len("HX-APITEST case="):].strip()[:120] if m else "none"))
        if way == "pat":
            on = re.search(r"GLOS-NDM wc on machine=\d+ lin=([0-9a-f]+) bytes=10000 by=pat", lg)
            off = on and re.search(r"GLOS-NDM wc off machine=\d+ lin=%s bytes=10000" % on.group(1), lg)
        elif way == "fixed":
            on = re.search(r"GLOS-MTRR fixed-wc owner=machine-\d+ prog=APITEST\.EXE lin=\S+ phys=([0-9a-f]+) bytes=10000", lg)
            off = on and re.search(r"GLOS-MTRR fixed-wc off owner=machine-\d+ phys=%s bytes=10000" % on.group(1), lg)
        else:
            on = off = None
        checks["wc-lines"] = bool(on and off) if way != "none" else ("GLOS-NDM wc on" not in lg
                                                                    and "GLOS-MTRR fixed-wc owner" not in lg)
        if m and m.group(2):
            fn = re.search(r"r=(-?\d+),(-?\d+),", m.group(2))
            checks["answer"] = bool(fn) and (fn.group(2) == "0") == (way != "none")    # (WC done, or FUNCTION)
        bad_cases = re.findall(r"HX-APITEST case=(\S+) ok=0", lg)
        if bad_cases:
            info.append("other-cases-failed=%s" % ",".join(bad_cases[:8]))   # (QEMU has no sound card: said, not judged)
        checks["no-panic"] = "GLOS-PANIC" not in lg
        checks["exit"] = ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    finally:
        try:
            q.wait(timeout=30)
        except subprocess.TimeoutExpired:
            q.kill()
            q.wait()
    bad = [k for k, v in checks.items() if not v]
    say("cache-%-9s %s %s" % (cpu, "FAIL " + ",".join(bad) if bad else "PASS", " ".join(info)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
