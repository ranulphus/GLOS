#!/usr/bin/env python3
"""USB network adapters in QEMU (docs/v1/usb-plan.md, U10): GLOS's USB-stick image (make usb-stick
FLOPPY_AUTHKEYS=KEY.pub USB_HOST=qemu, as tools/qemu/usbtest.py has it) booted natively in QEMU on IDE, with no
network card but one USB controller with QEMU's usb-net on it (RNDIS in its first configuration, CDC-ECM in its
second), on QEMU's user network with SSH forwarded: the adapter is the PC's only card.

    tools/qemu/nettest.py uhci PORT [WORKDIR]       (PORT 0: a free one)

Checks: the adapter found as ECM (its second configuration chosen, its MAC address read: GLOS-USB net=1 is=net-ecm
mac=40:54:00:12:34:56) and the network started for it (GLOS-NET dhcp ip=10.0.2.15); SSH through it (glos usb lists
the card); 1 MB by SFTP each way, compared byte for byte, and each way's speed; the adapter pulled out (QEMU's
monitor, device_del): GLOS-NET card gone; put back (device_add): GLOS-NET card ... arrived, DHCP again, SSH again.
WORKDIR (default ./build/qemu) holds the copies, the logs, the test key."""
import hashlib
import os
import shutil
import socket
import subprocess
import sys
import time
import re

CTRL = {"uhci": "piix3-usb-uhci", "ohci": "pci-ohci"}
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def say(*a):
    print(*a, flush=True)


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in CTRL:
        say("usage: %s uhci|ohci PORT [WORKDIR]" % sys.argv[0])
        return 2
    how, port = sys.argv[1], int(sys.argv[2]) or free_port()
    work = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else os.path.join(ROOT, "build", "qemu"))
    os.makedirs(work, exist_ok=True)
    key = os.path.join(work, "qkey")
    img = os.path.join(work, "img-net-%s.img" % how)
    serial = os.path.join(work, "serial-net-%s.log" % how)
    mon = os.path.join(work, "mon-net-%s.sock" % how)
    for p in (serial, mon):
        if os.path.exists(p):
            os.remove(p)
    shutil.copyfile(os.path.join(ROOT, "build", "usb", "glos-usb.img"), img)
    net = "user,id=un,hostfwd=tcp:127.0.0.1:%d-:22" % port
    q = subprocess.Popen(["qemu-system-i386", "-accel", "kvm", "-cpu", "pentium3", "-m", "256",
                          "-drive", "file=%s,format=raw,if=ide" % img, "-nic", "none",
                          "-device", "%s,id=usbc" % CTRL[how], "-netdev", net,
                          "-device", "usb-net,bus=usbc.0,netdev=un,id=adapter",
                          "-monitor", "unix:%s,server,nowait" % mon,
                          "-serial", "file:%s" % serial, "-display", "none", "-no-reboot"],
                         stdout=open(os.path.join(work, "qemu-net-%s.out" % how), "w"), stderr=subprocess.STDOUT)
    checks, info = {}, []
    opts = ["-i", key, "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR",
            "-o", "ConnectTimeout=20"]

    def log():
        try:
            return open(serial, "rb").read().decode("latin-1").replace("\r", "")
        except OSError:
            return ""

    def wait(pattern, limit, after=0):
        t0 = time.time()
        while time.time() - t0 < limit:
            m = list(re.finditer(pattern, log()))
            if len(m) > after:
                return m[after]
            if q.poll() is not None:
                return None
            time.sleep(1)
        return None

    def ssh(cmd, timeout=120):
        p = subprocess.run(["ssh", "-p", str(port)] + opts + ["glos@127.0.0.1", cmd], capture_output=True,
                           timeout=timeout)
        return p.returncode, (p.stdout + p.stderr).decode("latin-1").replace("\r", "")

    def sftp(batch, timeout=600):
        t0 = time.time()
        p = subprocess.run(["sftp", "-P", str(port)] + opts + ["-b", "-", "glos@127.0.0.1"], input=batch.encode(),
                           capture_output=True, timeout=timeout)
        return p.returncode, time.time() - t0

    def monitor(cmd):
        s = socket.socket(socket.AF_UNIX)
        s.connect(mon)
        s.settimeout(5)
        s.sendall((cmd + "\n").encode())
        time.sleep(1)
        try:
            s.recv(65536)
        except socket.timeout:
            pass
        s.close()

    def ssh_ok(tag):
        for _ in range(6):                      # (SSH's port forward answers before GLOS's server is up: tried again)
            try:
                rc, o = ssh("glos usb", timeout=60)
            except subprocess.TimeoutExpired:
                rc, o = 255, "timeout"
            if rc == 0 and "is=usb-ecm" in o:
                return o
            time.sleep(5)
        info.append("%s ssh %r" % (tag, o[-160:]))
        return None

    try:
        m = wait(r"GLOS-USB net=1 is=net-ecm mac=([0-9a-f:]+) ", 120)  # (to its space: a line read half written)
        checks["found"] = m is not None and m.group(1) == "40:54:00:12:34:56"
        checks["dhcp"] = wait(r"GLOS-NET dhcp ip=10\.0\.2\.15", 120) is not None
        info.append(" ".join(re.findall(r"GLOS-USB [^\n]*net[^\n]*|GLOS-NET dhcp[^\n]*", log()))[:300])
        st = ssh_ok("first") if checks["dhcp"] else None
        checks["ssh"] = st is not None
        if st:
            info.append(" ".join(l.strip() for l in st.splitlines() if l.startswith("net ")))
            big, back = os.path.join(work, "net-big.bin"), os.path.join(work, "net-back.bin")
            open(big, "wb").write(os.urandom(1 << 20))
            if os.path.exists(back):
                os.remove(back)
            rc, t_up = sftp("put %s /C/NETBIG.BIN\n" % big)
            rc2, t_down = sftp("get /C/NETBIG.BIN %s\n" % back)
            same = os.path.exists(back) and hashlib.sha256(open(back, "rb").read()).digest() == \
                hashlib.sha256(open(big, "rb").read()).digest()
            checks["sftp"] = rc == 0 and rc2 == 0 and same
            info.append("sftp 1 MB up %.1fs (%.0f KB/s) down %.1fs (%.0f KB/s) same=%s" % (
                t_up, 1024 / max(t_up, 0.01), t_down, 1024 / max(t_down, 0.01), same))
            ssh("DEL C:\\NETBIG.BIN")
            monitor("device_del adapter")
            checks["gone"] = wait(r"GLOS-NET card gone=usb-ecm", 60) is not None
            monitor("device_add usb-net,bus=usbc.0,netdev=un,id=adapter2")
            checks["arrived"] = wait(r"GLOS-NET card=usb-ecm arrived", 60) is not None
            checks["dhcp-again"] = wait(r"GLOS-NET dhcp ip=10\.0\.2\.15", 90, after=1) is not None
            checks["ssh-again"] = checks["dhcp-again"] and ssh_ok("again") is not None
        checks["clean"] = "GLOS-PANIC" not in log()
    except (subprocess.TimeoutExpired, OSError) as e:
        checks["error"] = False
        info.append(repr(e)[:200])
    finally:
        q.terminate()
        try:
            q.wait(timeout=20)
        except subprocess.TimeoutExpired:
            q.kill()
    bad = [k for k, v in checks.items() if not v]
    say("    net-%s: %s" % (how, " | ".join(info)))
    say("  %-22s %s%s" % ("net-" + how, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad)))
    return 0 if not bad else 1


if __name__ == "__main__":
    sys.exit(main())
