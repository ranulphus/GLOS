#!/usr/bin/env python3
"""SSE under GLOS in QEMU (2026-12-11): GLOS's USB-stick image (make usb-stick FLOPPY_AUTHKEYS=KEY.pub USB_HOST=qemu)
booted natively in QEMU with KVM, on one of QEMU's CPU models, and SSETEST (tests/dos/ssetest.c) run in it by SSH.
86Box has no CPU with SSE: QEMU's, with KVM the build host's own processor, are this check's silicon.

    tools/qemu/ssetest.py pentium3|pentium2|486 PORT [WORKDIR]       (PORT 0: a free one)

pentium3: SSE and FXSR (CR4.OSFXSR, FXSAVE's switch); pentium2: FXSR without SSE (FXSAVE's switch, the x87 alone);
486: neither (FNSAVE's switch, as before). Checks:
- probe: SSETEST's instructions run (no SIGILL), its CPU line as the model has it, MXCSR 1F80h in a new program;
- keep: two SSETEST KEEP at once, each in a machine of its own (DOS programs started by SSH are), with different
  seeds: each one's XMM registers, MXCSR and x87 control word kept across a dozen rounds of switches;
- xm (SSE only): SSETEST XM's unmasked SIMD exception ends that program (GLOS-CRASH vec=13, #XM's 19) or is its
  SIGFPE, never "survived"; and GLOS goes on (the probe again).
WORKDIR (default ./build/qemu) holds the copy of the image, the logs, the test key."""
import os
import re
import shutil
import socket
import subprocess
import sys
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
CPUS = {"pentium3": (1, 1), "pentium2": (1, 0), "486": (0, 0)}        # (FXSR, SSE)


def say(*a):
    print(*a, flush=True)


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in CPUS:
        say("usage: %s pentium3|pentium2|486 PORT [WORKDIR]" % sys.argv[0])
        return 2
    cpu, port = sys.argv[1], int(sys.argv[2])
    fxsr, sse = CPUS[cpu]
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
    exe = os.path.join(ROOT, "build", "dj", "SSETEST.EXE")
    if not os.path.exists(exe):
        say("sse-%s: FAIL not built: %s (make build/dj/SSETEST.EXE)" % (cpu, exe))
        return 1
    img = os.path.join(work, "img-sse-%s.img" % cpu)
    serial = os.path.join(work, "serial-sse-%s.log" % cpu)
    if os.path.exists(serial):
        os.remove(serial)
    shutil.copyfile(os.path.join(ROOT, "build", "usb", "glos-usb.img"), img)
    q = subprocess.Popen(["qemu-system-i386", "-accel", "kvm", "-cpu", cpu, "-m", "128",
                          "-drive", "file=%s,format=raw,if=ide" % img,
                          "-nic", "user,model=e1000,hostfwd=tcp:127.0.0.1:%d-:22" % port,
                          "-serial", "file:%s" % serial, "-display", "none", "-no-reboot"],
                         stdout=open(os.path.join(work, "qemu-sse-%s.out" % cpu), "w"), stderr=subprocess.STDOUT)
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

    def ssh(cmd, timeout=180):
        p = subprocess.run(["ssh", "-p", str(port), "-o", "ConnectTimeout=20"] + opts + ["glos@127.0.0.1", cmd],
                           capture_output=True, timeout=timeout)
        return p.returncode, (p.stdout + p.stderr).decode("latin-1").replace("\r", "")

    try:
        up = wait(r"GLOS-NET dhcp", 180) and (wait(r"GLOS-SSH hostkey made", 120) or "GLOS-SSH off reason=no-hostkey"
                                               not in log())
        checks["up"] = bool(up)
        m = re.search(r"GLOS-RING0 step=mm free_kb=\d+ cr4=\S+ bits=([0-9a-f]+)", log())
        info.append("cr4-bits=%s" % (m.group(1) if m else "?"))
        p = subprocess.run(["sftp", "-P", str(port)] + opts + ["-b", "-", "glos@127.0.0.1"],
                           input=("put %s /C/SSETEST.EXE\n" % exe).encode(), capture_output=True, timeout=300)
        checks["put"] = p.returncode == 0
        rc, o = ssh("C:\\SSETEST.EXE")
        want_cpu = "SSETEST cpu fxsr=%d sse=%d" % (fxsr, sse)
        checks["probe"] = rc == 0 and "SSETEST probe ok" in o and want_cpu in o and "SIGILL" not in o
        info.append("probe=%r" % " ".join(l[8:] for l in o.split("\n") if l.startswith("SSETEST")))
        outs = {}

        def keep(seed):
            outs[seed] = ssh("C:\\SSETEST.EXE KEEP 12 %d" % seed, timeout=300)
        n0 = len(re.findall(r"GLOS-NDOS start", log()))
        ts = [threading.Thread(target=keep, args=(s,)) for s in (1, 6)]
        for t in ts:
            t.start()
            time.sleep(0.3)
        for t in ts:
            t.join()
        checks["keep"] = all(outs.get(s, (1, ""))[0] == 0 and "SSETEST keep ok rounds=12 seed=%d sse=%d" % (s, sse)
                             in outs.get(s, (1, ""))[1] for s in (1, 6))
        if not checks["keep"]:
            info.append("keep=%r" % {s: outs.get(s, (None, ""))[1].strip()[-200:] for s in (1, 6)})
        info.append("machines=%d" % (len(re.findall(r"GLOS-NDOS start", log())) - n0))
        if sse:
            rc, o = ssh("C:\\SSETEST.EXE XM")
            crash = re.search(r"GLOS-CRASH why=exception vec=13 ", log())
            checks["xm"] = "SSETEST xm start" in o and "survived" not in o and (crash is not None
                                                                                or "SSETEST xm SIGFPE" in o)
            info.append("xm=%s" % ("crash vec=13" if crash else "SIGFPE" if "SIGFPE" in o else repr(o.strip()[-160:])))
            rc, o = ssh("C:\\SSETEST.EXE")
            checks["after"] = rc == 0 and "SSETEST probe ok" in o
        lg = log()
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
    say("sse-%-9s %s %s" % (cpu, "FAIL " + ",".join(bad) if bad else "PASS", " ".join(info)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
