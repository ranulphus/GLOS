#!/usr/bin/env python3
"""USB RS232 adapters in QEMU (docs/v1/usb-plan.md, U9): GLOS's USB-stick image (make usb-stick
FLOPPY_AUTHKEYS=KEY.pub USB_HOST=qemu, as tools/qemu/usbtest.py has it) booted natively in QEMU on IDE, with an e1000
for SSH and one USB controller with QEMU's usb-serial on it (an FTDI FT232), its other end a TCP socket this script
holds: the far end of the wire.

    tools/qemu/sertest.py uhci|ohci PORT [WORKDIR]       (PORT 0: a free one)

Checks: the adapter found as a line (GLOS-USB ... is=serial-ftdi line=USB1); `glos usb line 1 BAUD MS TEXT` at 9600
and 115200: TEXT (several packets' worth) comes out at the socket whole, and what the socket sends while the line is
open comes in whole (the command's text=); glos usb lists the line; the adapter pulled out (QEMU's monitor,
device_del): GLOS-USB ... line=USB1 gone; put back: USB1 again, and a third exchange works. Then a DOS program's COM
port on it (U9 part 2, ROSS): USB1 the PC's COM2 by the line layer's auto (QEMU has no COM2 of its own), SERECHO in
a machine (its profile: machine = 1, serial = COM2) says "SERECHO ready" at the socket, takes the socket's
"PING 4711" by its receive interrupt and answers "PONG 4711". Then GLOS's own users of a COM number (U9 part 3, the
line layer): SERIAL.EXE (the Terminal's serial sessions, API 2.10) on COM2 at an SSH login, the far side's bytes on
its terminal and its keys on the wire; and the cable link (`glos net client COM2 115200`) over the adapter, the
wire answered by a SLIP responder here that replies to pings: PING 192.168.250.1 gets its replies; the adapter
pulled out, the link stops (GLOS-NET cable lost), put back, it starts again by itself. USBTEST_IRQ=off: [usb] irq =
off (the controllers polled). WORKDIR (default ./build/qemu) holds the copies, the logs, the test key."""
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time

CTRL = {"uhci": "piix3-usb-uhci", "ohci": "pci-ohci"}
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DEV = os.path.join(os.environ.get("RETROGPU", os.path.expanduser("~/RetroGPU")), "tools", "dev")


def say(*a):
    print(*a, flush=True)


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def part_offset(img):
    with open(img, "rb") as f:
        mbr = f.read(512)
    return struct.unpack_from("<I", mbr, 446 + 8)[0] * 512


def mtools(*args):
    return subprocess.run([DEV, "env", "MTOOLS_SKIP_CHECK=1"] + list(args), capture_output=True, text=True)


class Wire:
    """The socket end of QEMU's usb-serial: what GLOS sends, kept; what we send, when asked."""

    def __init__(self, port):
        self.port, self.got, self.sock, self.lock = port, b"", None, threading.Lock()
        self.stop = False
        self.t = threading.Thread(target=self.run, daemon=True)
        self.t.start()

    def run(self):
        while not self.stop:
            try:
                if self.sock is None:
                    self.sock = socket.create_connection(("127.0.0.1", self.port), timeout=2)
                    self.sock.settimeout(0.2)
                b = self.sock.recv(4096)
                if not b:
                    self.sock = None            # (QEMU closed it: the device unplugged)
                    time.sleep(0.5)
                    continue
                with self.lock:
                    self.got += b
            except socket.timeout:
                continue
            except OSError:
                self.sock = None
                time.sleep(0.5)

    def take(self):
        with self.lock:
            g, self.got = self.got, b""
        return g

    def send(self, data):
        if self.sock is not None:
            self.sock.sendall(data)


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in CTRL:
        say("usage: %s uhci|ohci PORT [WORKDIR]" % sys.argv[0])
        return 2
    how, port = sys.argv[1], int(sys.argv[2]) or free_port()
    wport = free_port()
    work = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else os.path.join(ROOT, "build", "qemu"))
    os.makedirs(work, exist_ok=True)
    key = os.path.join(work, "qkey")
    img = os.path.join(work, "img-ser-%s.img" % how)
    serial = os.path.join(work, "serial-ser-%s.log" % how)
    mon = os.path.join(work, "mon-ser-%s.sock" % how)
    for p in (serial, mon):
        if os.path.exists(p):
            os.remove(p)
    shutil.copyfile(os.path.join(ROOT, "build", "usb", "glos-usb.img"), img)
    at = "%s@@%d" % (img, part_offset(img))
    cfg = os.path.join(work, "GLOS-ser-%s.CFG" % how)
    got = mtools("mtype", "-i", at, "::GLOS/GLOS.CFG")
    extra = "\r\n[program SERECHO.EXE]\r\nmachine = 1\r\nserial = COM2\r\n"     # (the machine's step: below)
    if os.environ.get("USBTEST_IRQ") == "off":
        extra += "\r\n[usb]\r\nirq = off\r\n"
    open(cfg, "w", newline="").write(got.stdout.replace("\n", "\r\n").replace("\r\r\n", "\r\n") + extra)
    if got.returncode or mtools("mcopy", "-o", "-i", at, cfg, "::GLOS/GLOS.CFG").returncode \
            or mtools("mcopy", "-o", "-i", at, os.path.join(ROOT, "build", "ow", "dos", "SERECHO.EXE"),
                      "::SERECHO.EXE").returncode \
            or mtools("mcopy", "-o", "-i", at, os.path.join(ROOT, "build", "apps", "SERIAL.EXE"),
                      "::SERIAL.EXE").returncode:
        say("ser-%s: FAIL GLOS.CFG, SERECHO.EXE or SERIAL.EXE onto the image" % how)
        return 1
    q = subprocess.Popen(["qemu-system-i386", "-accel", "kvm", "-cpu", "pentium3", "-m", "256",
                          "-drive", "file=%s,format=raw,if=ide" % img,
                          "-nic", "user,model=e1000,hostfwd=tcp:127.0.0.1:%d-:22" % port,
                          "-device", "%s,id=usbc" % CTRL[how],
                          "-chardev", "socket,id=wire,host=127.0.0.1,port=%d,server=on,wait=off" % wport,
                          "-device", "usb-serial,bus=usbc.0,chardev=wire,id=adapter",
                          "-monitor", "unix:%s,server,nowait" % mon,
                          "-serial", "file:%s" % serial, "-display", "none", "-no-reboot"],
                         stdout=open(os.path.join(work, "qemu-ser-%s.out" % how), "w"), stderr=subprocess.STDOUT)
    checks, info = {}, []
    opts = ["-i", key, "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR"]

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
        p = subprocess.run(["ssh", "-p", str(port), "-o", "ConnectTimeout=20"] + opts + ["glos@127.0.0.1", cmd],
                           capture_output=True, timeout=timeout)
        return p.returncode, (p.stdout + p.stderr).decode("latin-1").replace("\r", "")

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

    def exchange(tag, baud, line=1):
        """GLOS sends out (several packets), the wire sends back in while the line is open: both whole."""
        out = ("%s-%d:" % (tag, baud) + "".join("%03d" % i for i in range(60)))    # (about 190 bytes: 3+ packets)
        back = ("WIRE-%s-%d:" % (tag, baud) + "".join(chr(65 + i % 26) for i in range(150))).encode()
        wire.take()
        res = {}

        def run():
            res["r"] = ssh("glos usb line %d %d 3000 %s" % (line, baud, out), timeout=60)
        t = threading.Thread(target=run)
        t.start()
        t0, seen = time.time(), b""
        while time.time() - t0 < 10 and out.encode() not in seen:
            seen += wire.take()
            time.sleep(0.1)
        wire.send(back)
        time.sleep(0.5)
        wire.send(b"")
        t.join(timeout=70)
        rc, o = res.get("r", (255, ""))
        m = re.search(r"text=(.*)", o)
        ok_out = out.encode() in seen
        ok_in = bool(m) and back.decode() in m.group(1)
        checks["%s-out" % tag] = ok_out
        checks["%s-in" % tag] = rc == 0 and ok_in
        info.append("%s %s" % (tag, re.sub(r"text=.*", "", o).strip()[:120]))
        if not ok_out:
            info.append("%s wire got %r" % (tag, seen[:120]))
        if not ok_in:
            info.append("%s glos got %r" % (tag, o[-200:]))

    def machine():
        """U9 part 2: SERECHO in a machine, its COM2 on USB1: ready, PING, PONG. COM2 by the line layer's auto (QEMU's
        BIOS lists COM1 alone, so the adapter has the lowest number free: [usb] serial1's default, line.h)."""
        rc, o = ssh("glos usb")
        checks["com-auto"] = rc == 0 and "COM2 is USB1" in o and "COM1 is the PC's own" in o
        if not checks["com-auto"]:
            info.append("glos usb %r" % o[-200:])
        wire.take()
        res = {}

        def run():
            res["r"] = ssh("C:\\SERECHO.EXE", timeout=90)
        t = threading.Thread(target=run)
        t.start()
        t0, seen, sent = time.time(), b"", False
        while time.time() - t0 < 40 and b"PONG 4711" not in seen:
            seen += wire.take()
            if not sent and b"SERECHO ready" in seen:
                wire.send(b"PING 4711\r\n")
                sent = True
            time.sleep(0.1)
        t.join(timeout=100)
        rc, o = res.get("r", (255, ""))
        checks["machine-echo"] = rc == 0 and "SERECHO end bad=0" in o and b"PONG 4711" in seen
        checks["machine-line"] = "GLOS-NDOS com2 on usb1 prog=SERECHO.EXE" in log()
        info.append("machine %r / %r" % (seen[-60:], o.strip()[-120:]))

    def serial_app():
        """U9 part 3: SERIAL.EXE COM2 at an SSH login (a terminal: ssh -tt), COM2 the adapter's by the line layer:
        the far side's line on its terminal, its keys on the wire, Ctrl+] ends it."""
        p = subprocess.Popen(["ssh", "-tt", "-p", str(port), "-o", "ConnectTimeout=20"] + opts + ["glos@127.0.0.1"],
                             stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        out = {"t": b""}

        def reader():
            while True:
                b = p.stdout.read1(4096)
                if not b:
                    break
                out["t"] += b

        def expect(text, limit=30):
            t0 = time.time()
            while time.time() - t0 < limit:
                if text.encode() in out["t"]:
                    return True
                time.sleep(0.2)
            return False

        def send(text):
            p.stdin.write(text.encode())
            p.stdin.flush()
        threading.Thread(target=reader, daemon=True).start()
        ok = expect(">", 60)
        wire.take()
        send("C:\\SERIAL.EXE COM2 9600\r")
        checks["app-open"] = ok and expect("Connected to COM2 at 9600 8N1", 60)
        wire.send(b"far side 4711\r\n")
        checks["app-in"] = expect("far side 4711", 30)
        send("keys 0815")
        t0, seen = time.time(), b""
        while time.time() - t0 < 20 and b"keys 0815" not in seen:
            seen += wire.take()
            time.sleep(0.1)
        checks["app-out"] = b"keys 0815" in seen
        send("\x1d")
        checks["app-end"] = expect("Connection to COM2 closed.", 30)
        send("exit\r")
        try:
            p.wait(timeout=30)
        except subprocess.TimeoutExpired:
            p.kill()
        info.append("serial %r" % out["t"].decode("latin-1")[-160:])

    def slip_responder(stop):
        """The far PC of the cable: SLIP frames off the wire; an ICMP echo request to 192.168.250.1 answered."""
        END, ESC, ESC_END, ESC_ESC = 0xC0, 0xDB, 0xDC, 0xDD
        frame, esc, n = bytearray(), False, 0

        def csum(b):
            if len(b) % 2:
                b = b + b"\0"
            t = sum(struct.unpack("!%dH" % (len(b) // 2), b))
            while t >> 16:
                t = (t & 0xFFFF) + (t >> 16)
            return ~t & 0xFFFF

        def answer(f):
            nonlocal n
            if len(f) < 28 or f[0] >> 4 != 4 or f[9] != 1:
                return
            hl = (f[0] & 15) * 4
            if f[hl] != 8 or f[16:20] != bytes([192, 168, 250, 1]):
                return
            ip = bytearray(f[:hl])
            ip[12:16], ip[16:20] = f[16:20], f[12:16]
            ip[10:12] = b"\0\0"
            ip[10:12] = struct.pack("!H", csum(bytes(ip)))
            icmp = bytearray(f[hl:])
            icmp[0] = 0
            icmp[2:4] = b"\0\0"
            icmp[2:4] = struct.pack("!H", csum(bytes(icmp)))
            body = bytes(ip) + bytes(icmp)
            enc = bytearray([END])
            for c in body:
                enc += bytes([ESC, ESC_END]) if c == END else bytes([ESC, ESC_ESC]) if c == ESC else bytes([c])
            enc.append(END)
            wire.send(bytes(enc))
            n += 1
        while not stop["now"]:
            for c in wire.take():
                if c == END:
                    if frame:
                        answer(bytes(frame))
                    frame, esc = bytearray(), False
                elif esc:
                    frame.append(END if c == ESC_END else ESC if c == ESC_ESC else c)
                    esc = False
                elif c == ESC:
                    esc = True
                else:
                    frame.append(c)
            time.sleep(0.05)
        stop["answered"] = n

    def cable():
        """U9 part 3: the cable link on COM2, the adapter's: pings over it answered; pulled out, the link stops; put
        back, it starts again by itself (the network thread's watch, every two seconds)."""
        stop = {"now": False}
        wire.take()
        t = threading.Thread(target=slip_responder, args=(stop,), daemon=True)
        t.start()
        rc, o = ssh("glos net client COM2 115200")
        checks["cable-on"] = rc == 0 and wait(r"GLOS-NET cable role=client com=2 usb=1 baud=115200", 20) is not None
        if not checks["cable-on"]:
            info.append("cable on %r" % o.strip()[-160:])
        rc, o = ssh("PING 192.168.250.1 -n 3", timeout=60)
        checks["cable-ping"] = rc == 0 and len(re.findall(r"(?i)reply from 192\.168\.250\.1", o)) >= 2
        info.append("cable ping %r" % o.strip()[-160:])
        monitor("device_del adapter2")
        checks["cable-lost"] = wait(r"GLOS-NET cable lost com=2 why=usb-gone", 30) is not None
        monitor("device_add usb-serial,bus=usbc.0,chardev=wire,id=adapter3")
        checks["cable-back"] = wait(r"GLOS-NET cable role=client com=2 usb=1 baud=115200", 60, after=1) is not None
        if checks["cable-back"]:
            time.sleep(2)
            rc, o = ssh("PING 192.168.250.1 -n 3", timeout=60)
            checks["cable-ping-again"] = rc == 0 and len(re.findall(r"(?i)reply from 192\.168\.250\.1", o)) >= 2
        ssh("glos net cable off")
        stop["now"] = True
        t.join(timeout=5)
        info.append("cable answered=%s" % stop.get("answered"))

    wire = Wire(wport)
    try:
        up = wait(r"GLOS-NET dhcp", 180) and (wait(r"GLOS-SSH hostkey made", 120) or "GLOS-SSH off reason=no-hostkey"
                                               not in log())
        checks["up"] = bool(up)
        m = wait(r"GLOS-USB port=\S+ is=serial-ftdi line=USB(\d)", 60)
        checks["found"] = m is not None and m.group(1) == "1"
        info.append(" ".join(re.findall(r"GLOS-USB (?:uhci|ohci)[^\n]*|GLOS-USB [^\n]*serial[^\n]*", log()))[:300])
        if checks["found"] and checks["up"]:
            exchange("a", 9600)
            exchange("b", 115200)
            st = ssh("glos usb")[1]
            checks["listed"] = re.search(r"line USB1 is=serial-ftdi baud=115385", st) is not None
            info.append(" ".join(re.findall(r"line USB\d[^\n]*|port=\S+ addr[^\n]*serial[^\n]*", st)))
            monitor("device_del adapter")
            checks["gone"] = wait(r"GLOS-USB port=\S+ line=USB1 gone", 60) is not None
            monitor("device_add usb-serial,bus=usbc.0,chardev=wire,id=adapter2")
            checks["back"] = wait(r"GLOS-USB port=\S+ is=serial-ftdi line=USB1", 60, after=1) is not None
            if checks["back"]:
                time.sleep(1)
                exchange("c", 115200)
                machine()
                serial_app()
                cable()
        checks["clean"] = "GLOS-PANIC" not in log()
    except (subprocess.TimeoutExpired, OSError) as e:
        checks["error"] = False
        info.append(repr(e)[:200])
    finally:
        wire.stop = True
        q.terminate()
        try:
            q.wait(timeout=20)
        except subprocess.TimeoutExpired:
            q.kill()
    bad = [k for k, v in checks.items() if not v]
    say("    ser-%s: %s" % (how, " | ".join(info)))
    say("  %-22s %s%s" % ("ser-" + how, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad)))
    return 0 if not bad else 1


if __name__ == "__main__":
    sys.exit(main())
