#!/usr/bin/env python3
"""USB sticks in QEMU (docs/v1/usb-plan.md, U5): GLOS's USB-stick image (make usb-stick FLOPPY_AUTHKEYS=KEY.pub
USB_HOST=qemu) booted natively in QEMU on IDE, with an e1000 for SSH and one USB controller with a usb-storage stick
on it: a 32 MB FAT16 superfloppy holding HELLO.TXT. 86Box has the controllers but no USB devices: QEMU is U1 to U4's
Loop A, as it is Intel gigabit's (tools/qemu/nictest.sh).

    tools/qemu/usbtest.py uhci|ohci|ehci PORT [WORKDIR]       (PORT 0: a free one)

Checks: the controller's line and the stick's (GLOS-MSC ready, GLOS-DISK xdisk attach) in the serial log; the
stick's file read (TYPE); 1 MB put on C: by SFTP, copied to the stick and back, compared byte for byte (and the
copy's speed); the stick pulled out (QEMU's monitor, device_del): its letter gone; put back (device_add): its
letter again and the copied file still there; the drive events (APITEST drivewatch's HX-DRIVE lines) and the
desktop's notices of them (GLOS-DESK drive lines: came, safe, went, unclean, pulled-lost: GLOS.CFG gets a
[display] mode, so that the desktop is there from the start). Pulled out, the controller's schedule stops a second
later (2026-12-31, for C3: glos usb's schedule=stopped) and starts again for the stick put back. ehci: the
image's GLOS.CFG gets [usb] ehci = on first (off by default, docs/v1/usb-storage.md U4). USBTEST_IRQ=off: [usb]
irq = off too (the controllers polled, as before U8's interrupts). USBTEST_TRACE=usb_ohci_die,usb_ohci_td_*: QEMU's trace events, into qemu-usb-HOW.out. USBTEST_MEM=MB:
the PC's memory (256 unless set). WORKDIR
(default ./build/qemu) holds the copies, the logs, the test key."""
import hashlib
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import time

CTRL = {"uhci": "piix3-usb-uhci", "ohci": "pci-ohci", "ehci": "usb-ehci"}
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DEV = os.path.join(os.environ.get("RETROGPU", os.path.expanduser("~/RetroGPU")), "tools", "dev")


def say(*a):
    print(*a, flush=True)


def part_offset(img):
    """The first partition's start in bytes (the USB-stick image has a partition table)."""
    with open(img, "rb") as f:
        mbr = f.read(512)
    return struct.unpack_from("<I", mbr, 446 + 8)[0] * 512


def clean_bit(image):
    """(U7) FAT16's or FAT32's clean-shutdown bit in FAT[1] of a superfloppy image: True clean, False not, None no FAT."""
    import struct
    with open(image, "rb") as f:
        b = f.read(512)
        reserved = struct.unpack_from("<H", b, 14)[0]
        fat32 = struct.unpack_from("<H", b, 22)[0] == 0
        f.seek(reserved * 512)
        e = f.read(8)
    if len(e) < 8:
        return None
    return bool(struct.unpack_from("<I", e, 4)[0] & 0x08000000) if fat32 else bool(struct.unpack_from("<H", e, 2)[0] & 0x8000)


def mtools(*args):
    return subprocess.run([DEV, "env", "MTOOLS_SKIP_CHECK=1"] + list(args), capture_output=True, text=True)


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in CTRL:
        say("usage: %s uhci|ohci|ehci PORT [WORKDIR]" % sys.argv[0])
        return 2
    how, port = sys.argv[1], int(sys.argv[2])
    if not port:                                # (a free port: the gate's lane beside other runs on this host)
        s = socket.socket()
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
        s.close()
    work = os.path.abspath(sys.argv[3] if len(sys.argv) > 3 else os.path.join(ROOT, "build", "qemu"))
    os.makedirs(work, exist_ok=True)
    key = os.path.join(work, "qkey")
    if not os.path.exists(key):
        subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-C", "qemu-test", "-f", key], check=True)
    img = os.path.join(work, "img-usb-%s.img" % how)
    stick = os.path.join(work, "stick-%s.img" % how)
    serial = os.path.join(work, "serial-usb-%s.log" % how)
    mon = os.path.join(work, "mon-%s.sock" % how)
    for p in (serial, mon):
        if os.path.exists(p):
            os.remove(p)
    shutil.copyfile(os.path.join(ROOT, "build", "usb", "glos-usb.img"), img)
    # the stick: a FAT16 superfloppy of 32 MB, HELLO.TXT on it. USBTEST_STICK_MB=N: N MB instead, FAT32 from 512 MB on
    # (sparse: an 8 GB stick as the T42's, 2026-12-15); USBTEST_BIG_MB=N: the copies' file N MB (1)
    stick_mb = int(os.environ.get("USBTEST_STICK_MB", "32"))
    big_mb = int(os.environ.get("USBTEST_BIG_MB", "1"))
    big_kb = big_mb * 1024
    with open(stick, "wb") as f:
        f.truncate(stick_mb * 1024 * 1024)
    hello = os.path.join(work, "HELLO-%s.TXT" % how)
    open(hello, "w").write("hello from a qemu stick\r\n")
    r = mtools("mformat", "-i", stick, *(["-F"] if stick_mb >= 512 else []), "-T", str(stick_mb * 2048),
               "-h", "64", "-s", "32", "-v", "QSTICK", "::")
    r2 = mtools("mcopy", "-i", stick, hello, "::HELLO.TXT")
    if r.returncode or r2.returncode:
        say("%s: FAIL the stick's image: %s %s" % (how, r.stderr[-200:], r2.stderr[-200:]))
        return 1
    usb_cfg = (["ehci = on"] if how == "ehci" else []) + (["irq = off"] if os.environ.get("USBTEST_IRQ") == "off" else [])
    if True:                                    # (GLOS drives EHCI only with [usb] ehci = on, U4; USBTEST_IRQ=off: the
        at = "%s@@%d" % (img, part_offset(img))     # controllers polled, as before U8's interrupts. [display] mode:
        cfg = os.path.join(work, "GLOS-%s.CFG" % how)   # the desktop there from the start, its drive notices checked)
        got = mtools("mtype", "-i", at, "::GLOS/GLOS.CFG")
        open(cfg, "w", newline="").write(got.stdout.replace("\n", "\r\n").replace("\r\r\n", "\r\n")
                                         + ("\r\n[usb]\r\n" + "".join(l + "\r\n" for l in usb_cfg) if usb_cfg else "")
                                         + "\r\n[display]\r\nmode = 640x480x16\r\n")
        r = mtools("mcopy", "-o", "-i", at, cfg, "::GLOS/GLOS.CFG")
        if r.returncode:
            say("%s: FAIL GLOS.CFG: %s" % (how, r.stderr[-200:]))
            return 1
    q = subprocess.Popen(["qemu-system-i386", "-accel", "kvm", "-cpu", "pentium3", "-m",
                          os.environ.get("USBTEST_MEM", "256"),
                          "-drive", "file=%s,format=raw,if=ide" % img,
                          "-nic", "user,model=e1000,hostfwd=tcp:127.0.0.1:%d-:22" % port,
                          "-device", "%s,id=usbc" % CTRL[how],
                          "-drive", "if=none,id=stk,file=%s,format=raw,file.locking=off" % stick,
                          "-device", "usb-storage,bus=usbc.0,drive=stk,id=stick,removable=on",   # (as real sticks: RMB set)
                          "-monitor", "unix:%s,server,nowait" % mon,
                          "-serial", "file:%s" % serial, "-display", "none", "-no-reboot"]
                         + [a for t in os.environ.get("USBTEST_TRACE", "").split(",") if t for a in ("-trace", t)],
                         stdout=open(os.path.join(work, "qemu-usb-%s.out" % how), "w"), stderr=subprocess.STDOUT)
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

    def ssh(cmd, timeout=120):
        p = subprocess.run(["ssh", "-p", str(port), "-o", "ConnectTimeout=20"] + opts + ["glos@127.0.0.1", cmd],
                           capture_output=True, timeout=timeout)
        return p.returncode, (p.stdout + p.stderr).decode("latin-1").replace("\r", "")

    def sftp(batch, timeout=300):
        return subprocess.run(["sftp", "-P", str(port)] + opts + ["-b", "-", "glos@127.0.0.1"], input=batch.encode(),
                              capture_output=True, timeout=timeout).returncode

    def monitor(cmd):
        s = socket.socket(socket.AF_UNIX)
        s.connect(mon)
        s.settimeout(5)
        s.sendall((cmd + "\n").encode())
        time.sleep(1)
        got = b""
        try:
            got = s.recv(65536)
        except socket.timeout:
            pass
        s.close()
        text = got.decode("latin-1")
        text = text[text.find(cmd) + len(cmd):] if cmd in text else text
        info.append("[%s]=%r" % (cmd.split()[0], text.replace("(qemu)", "").strip()[:120]))

    try:
        up = wait(r"GLOS-NET dhcp", 180) and (wait(r"GLOS-SSH hostkey made", 120) or "GLOS-SSH off reason=no-hostkey"
                                               not in log())
        checks["up"] = bool(up)
        m = wait(r"GLOS-DISK xdisk attach slot=\d+ sectors=(\d+) volumes=(\d+) letters=(\d+)", 120)
        checks["attached"] = m is not None and m.group(3) != "0"
        lg = log()
        info.append(" ".join(re.findall(r"GLOS-USB (?:uhci|ohci|ehci)[^\n]*|GLOS-MSC[^\n]*ready[^\n]*", lg))[:300])
        letter = None
        if checks["attached"]:
            mm = wait(r"GLOS-MSC port=\S+ drives ([D-Z]):", 30)    # (QEMU's DVD drive has a letter too: not D:)
            letter = mm.group(1) if mm else "D"
            rc, o = ssh("type %s:\\HELLO.TXT" % letter)
            checks["read"] = rc == 0 and "hello from a qemu stick" in o
            # (U7, API 2.35) a watcher of the removable drives (APITEST drivewatch: WATCH "*:"), its own session,
            # a line on COM1 for each GLOS_EV_DRIVE until the WENT at the end
            watcher = None
            apitest = os.path.join(ROOT, "build", "dj", "APITEST.EXE")
            if os.path.exists(apitest) and sftp("put %s /C/APITEST.EXE\n" % apitest) == 0:
                watcher = subprocess.Popen(["ssh", "-p", str(port), "-o", "ConnectTimeout=20"] + opts
                                           + ["glos@127.0.0.1", "C:\\APITEST.EXE drivewatch 900"],
                                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                checks["watcher"] = wait(r"HX-DRIVEWATCH ready", 90) is not None
                # (2.37) USB_LIST's record of the stick: its own strings (QEMU's usb-storage says "QEMU")
                ssh("C:\\APITEST.EXE usblist", timeout=120)
                m = wait(r'HX-USB kind=2 id=\S+ parent=\S+ is=storage id=[0-9a-f]{4}:[0-9a-f]{4} maker="([^"]*)" '
                         r'name="([^"]*)"', 30)
                checks["usb-list"] = m is not None and m.group(1) == "QEMU" and m.group(2) != ""
                info.append("usb-list=%r" % (m.group(0)[:120] if m else None))
                # (2.38) NETIFS' link: QEMU's e1000 reads its link up (STATUS.LU), at 1000 Mbit/s
                ssh("C:\\APITEST.EXE netifs", timeout=120)
                m = wait(r"HX-NETIF name=e1000 kind=0 up=\d link=(\d) speed=(\d+) duplex=(\d)", 30)
                checks["netif-link"] = m is not None and m.group(1) == "2" and m.group(2) == "1000"
                info.append("netif=%r" % (m.group(0)[:100] if m else None))
            else:
                checks["watcher"] = False
            big = os.path.join(work, "big-%s.bin" % how)
            back = os.path.join(work, "back-%s.bin" % how)
            open(big, "wb").write(os.urandom(big_kb * 1024))
            if os.path.exists(back):
                os.remove(back)
            checks["put"] = sftp("put %s /C/BIG.BIN\n" % big) == 0
            t0 = time.time()
            rc, o = ssh("copy C:\\BIG.BIN %s:\\BIG.BIN" % letter, timeout=600)
            secs = time.time() - t0
            t2 = time.time()                    # (a copy on the stick itself: the T42's failed, 2026-12-15)
            rc3, o3 = ssh("copy %s:\\BIG.BIN %s:\\BIG3.BIN" % (letter, letter), timeout=600)
            checks["on-stick"] = rc3 == 0 and "not copied" not in o3
            info.append("on-stick=%.0fKB/s%s" % (big_kb / max(time.time() - t2, 0.01),
                                                 "" if checks["on-stick"] else " (%r)" % o3.strip()[-120:]))
            u0 = ssh("glos usb")[1]
            t1 = time.time()
            rc2, o2 = ssh("copy %s:\\BIG.BIN C:\\BACK.BIN" % letter, timeout=600)
            u1 = ssh("glos usb")[1]
            t3 = time.time()
            ssh("copy %s:\\BIG.BIN NUL" % letter, timeout=600)
            t4 = time.time()
            ssh("copy C:\\BIG.BIN C:\\BIG2.BIN", timeout=600)
            t5 = time.time()
            info.append("stick-to-nul=%.0fKB/s c-to-c=%.0fKB/s" % (big_kb / max(t4 - t3, 0.01), big_kb / max(t5 - t4, 0.01)))
            info.append("usb-before=%r usb-after=%r" % (re.findall(r"reads=\S+ writes=\S+", u0), re.findall(r"reads=\S+ writes=\S+", u1)))
            secs2 = time.time() - t1
            checks["copied"] = rc == 0 and rc2 == 0 and "not copied" not in o + o2
            info.append("to-stick=%.0fKB/s from-stick=%.0fKB/s" % (big_kb / max(secs, 0.01), big_kb / max(secs2, 0.01)))
            sftp("get /C/BACK.BIN %s\n" % back)
            checks["same"] = os.path.exists(back) and \
                hashlib.sha256(open(back, "rb").read()).digest() == hashlib.sha256(open(big, "rb").read()).digest()
            rc, o = ssh("chkdsk C:", timeout=300)     # (after the copies: both volumes whole, the checker able to run)
            rc2, o2 = ssh("chkdsk %s:" % letter, timeout=300)
            checks["chkdsk"] = "NOT checked" not in o and "NOT checked" not in o2 and "lost" not in o2 \
                and "nvalid" not in o2 and "cross" not in o2.lower()
            if not checks["chkdsk"]:
                info.append("chkdsk=%r/%r" % (o.strip()[-160:], o2.strip()[-160:]))
            # (U7, 2.35) EJECT tells the stick (START STOP UNIT, LoEj): it answers NOT READY until MOUNT n loads it
            # again; then the drive is back with its files
            rc, o = ssh("eject %s:" % letter)
            checks["ejected"] = rc == 0 and "can be taken out" in o \
                and re.search(r"GLOS-MSC port=\S+ eject r=0", log()) is not None
            rc, o = ssh("mount 1")
            mm = re.search(r"([D-Z]):", o)
            letter = mm.group(1) if mm else letter
            checks["mounted-again"] = rc == 0 and re.search(r"GLOS-MSC port=\S+ load r=0", log()) is not None \
                and "BIG" in ssh("dir %s:\\" % letter)[1]
            if not (checks["ejected"] and checks["mounted-again"]):
                info.append("eject/mount=%r %r" % (o.strip()[-120:], re.findall(r"GLOS-MSC port=\S+ (?:eject|load) r=-?\d+", log())))
            ssh("copy C:\\BIG.BIN %s:\\LAST.BIN" % letter, timeout=600)   # (U7: written last, then GLOS left idle:
            time.sleep(2)                       # its writes out a second after them, so pulled now, without EJECT, it
            monitor("device_del stick")         # is whole and says so at its next mount; main's kernel left its clean
                                                # bit cleared until another DOS call came)
            checks["pulled"] = wait(r"GLOS-DISK xdisk gone", 60) is not None
            checks["put-away"] = clean_bit(stick) is True   # (U7: read from the image itself: any kernel's answer)
            time.sleep(2)
            rc, o = ssh("dir %s:\\" % letter)
            rc2, o2 = ssh("dir %s:\\" % letter)
            checks["letter-gone"] = rc != 0 or rc2 != 0
            # (2026-12-31, usbidle.h) nothing on its ports a second: its schedule stopped (else it reads memory every
            # frame, and C3 never comes: power_idle_c3); glos usb says so, the log too
            stopped, o = False, ""
            t0 = time.time()
            while time.time() - t0 < 10 and not stopped:
                rc, o = ssh("glos usb")
                stopped = re.search(r"^%s \S+ .*schedule=stopped stops=[1-9]" % how, o, re.M) is not None
                if not stopped:
                    time.sleep(1)
            checks["stopped"] = stopped and re.search(r"GLOS-USB %s \S+ schedule=stopped" % how, log()) is not None
            if not checks["stopped"]:
                info.append("usb=%r" % o.strip()[:200])
            n0 = log().count("GLOS-DISK xdisk attach")
            monitor("drive_add 0 if=none,id=stk2,file=%s,format=raw,file.locking=off" % stick)   # (device_del took the
            # first, and may hold its lock on the file a while: the locking off)
            monitor("device_add usb-storage,bus=usbc.0,drive=stk2,id=stick2,removable=on")
            t0 = time.time()
            while time.time() - t0 < 120 and log().count("GLOS-DISK xdisk attach") <= n0:
                time.sleep(1)
            checks["back"] = log().count("GLOS-DISK xdisk attach") > n0
            lg = log()                          # (usbidle.h: put back while stopped, its schedule started before the
            k = lg.rfind("schedule=stopped")    # port's reset; found, mounted as ever: back)
            checks["restarted"] = k >= 0 and re.search(r"GLOS-USB %s \S+ schedule=running" % how, lg[k:]) is not None
            checks["no-unclean"] = "GLOS-DISK xdisk unclean" not in log()   # (U7: and GLOS said nothing at its mount)
            rc, o = ssh("dir %s:\\" % letter)
            checks["kept"] = rc == 0 and "BIG" in o
            # (U7, 2.35) pulled while written (a copy under way): PULLED with lost, and at the next mount its FAT's
            # clean bit cleared (UNCLEAN); then EJECT and a pull: SAFE, WENT
            dirty = os.path.join(work, "dirty-%s.bin" % how)
            open(dirty, "wb").write(os.urandom(8 * 1024 * 1024))
            sftp("put %s /C/DIRTY.BIN\n" % dirty)
            gone0 = log().count("GLOS-DISK xdisk gone")
            cp = subprocess.Popen(["ssh", "-p", str(port), "-o", "ConnectTimeout=20"] + opts
                                  + ["glos@127.0.0.1", "copy C:\\DIRTY.BIN %s:\\DIRTY.BIN" % letter],
                                  stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            time.sleep(3)
            monitor("device_del stick2")
            t0 = time.time()
            while time.time() - t0 < 60 and log().count("GLOS-DISK xdisk gone") <= gone0:
                time.sleep(1)
            try:
                cp.wait(timeout=180)
            except subprocess.TimeoutExpired:
                cp.kill()
            n0 = log().count("GLOS-DISK xdisk attach")
            monitor("drive_add 0 if=none,id=stk3,file=%s,format=raw,file.locking=off" % stick)
            monitor("device_add usb-storage,bus=usbc.0,drive=stk3,id=stick3,removable=on")
            t0 = time.time()
            while time.time() - t0 < 120 and log().count("GLOS-DISK xdisk attach") <= n0:
                time.sleep(1)
            checks["unclean-said"] = "GLOS-DISK xdisk unclean" in log()
            mm = re.findall(r"GLOS-MSC port=\S+ drives ([D-Z]):", log())
            letter = mm[-1] if mm else letter
            ssh("eject %s:" % letter)
            gone0 = log().count("GLOS-DISK xdisk gone")
            monitor("device_del stick3")
            t0 = time.time()
            while time.time() - t0 < 60 and log().count("GLOS-DISK xdisk gone") <= gone0:
                time.sleep(1)
            if watcher:
                try:
                    watcher.wait(timeout=60)
                except subprocess.TimeoutExpired:
                    watcher.kill()
            evs = [tuple(int(x) for x in (e[0], e[1], e[2])) + (e[3],)
                   for e in re.findall(r"HX-DRIVE what=(\d+) letter=\S slot=(\d+) lost=(\d+) letters=[0-9a-f]+ watch=(\d)", log())]
            kinds = [e[0] for e in evs]
            checks["ev-came"] = 1 in kinds
            checks["ev-safe"] = 3 in kinds
            checks["ev-went"] = 2 in kinds
            checks["ev-unclean"] = 4 in kinds
            checks["ev-pulled-lost"] = any(e[0] == 5 and e[2] == 1 for e in evs)
            checks["ev-own-watch"] = bool(evs) and all(e[3] == "1" for e in evs)
            info.append("drive-events=%s" % ",".join("%d/%d" % (e[0], e[2]) for e in evs))
            # (U7's desktop end, kernel/wm/deskdrv.c) the desktop took each piece of news and said it: a line each,
            # "GLOS-DESK drive WHAT E:" (a stick there when the desktop started is no news: its came is the re-plug's)
            desk = [d[0] for d in re.findall(r"GLOS-DESK drive (came|went|safe|unclean|pulled|pulled-lost) (\S+)", log())]
            for what in ("came", "safe", "went", "unclean", "pulled-lost"):
                checks["desk-" + what] = what in desk
            info.append("desk=%s" % ",".join(desk))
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
    say("    usb-%s: %s" % (how, " ".join(info)))
    say("  %-22s %s%s" % ("usb-" + how, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad)))
    return 0 if not bad else 1


if __name__ == "__main__":
    sys.exit(main())
