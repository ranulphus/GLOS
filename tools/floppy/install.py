#!/usr/bin/env python3
"""install.py HOST: GLOS put on a PC's hard disk over the network (docs/floppy.md), from its setup floppy.

The PC has been started from GLOS's setup floppy (make floppy: build/floppy/glos1440.img, tools/ndos/nfloppy.py's:
GLOS with no DOS, started by its own loader), so GLOS runs there with its network, SSH and SFTP, and answers as
HOST (glos-setup.local, or its address). GLOS's DISK command puts GLOS on the first hard disk: its loader, kernel,
COMMAND.COM, keys and its own boot records, on a disk with nothing on it (--new-disk), one erased (--new-disk
--erase-existing), or in the disk's free space beside the systems there (--free: GLOS's start-up menu offers them).
The PC is restarted, from the floppy again, so that the new volume has its drive letter (MS-DOS's: C:, or D: beside
another system's C:), and the programs go there over SFTP. From this computer:

  tools/floppy/install.py glos-setup.local --new-disk
  tools/floppy/install.py glos-setup.local --free

What goes to GLOS's folder: GLOSK.BIN and GLOSLDR.SYS (GLOS's own start: no GLOS.EXE and no DOS since hosted
mode's end, #67, 2026-12-11), GLOS's own COMMAND.COM, the programs (build/apps, without their symbols: the copies
tools/shipstrip.py strips into build/ship, the owner's 2026-12-14), CERTS.DAT, the package key, the
fonts' smoothing data, a GLOS.CFG with the PC's name (--name), and KEYS\\ (AUTHKEYS, who may log in; the PC makes
its own host key at its first start). GLOS Bench's GLBENCH.EXE and in BENCH\\ all four of its scenes' packs (the
owner's, 2026-12-10), where make apps found them (GLOSBench's build: GLOSBENCH_DIR; --no-bench: without); without
them, a line says so and GLOS goes without. The USB stick and the CD (tools/ndos) carry the same.

Nothing is partitioned or formatted without --new-disk, and never a disk whose partition table has an entry (any
system's: GLOS reads the table itself) without --erase-existing. --native is the only way and is accepted as a
word. Run from the repository's root, after `make all apps floppy`.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import shipstrip                                # noqa: E402  (the programs as they leave the build: stripped)
APPS = ["FILES", "TERM", "NOTEPAD", "CALC", "IMAGES", "PAINT", "MONITOR", "CONTROL", "MIXER", "RECORDER", "PLAYER", "STUDIO", "PDF", "GAMES", "CHAT", "WEB", "DISKS", "HELP", "SKI", "HVCRAFT", "PKG", "FETCH", "REPORT", "UPDATE", "BENCH",
        "CONTROLS",                     # (Controls, the toolkit's reference: in every GLOS, parity plan P1)
        "REPORTS",                      # (the crash dialog and Send a Report: REPORT's desktop side, 2026-12-17)
        "DASH"]                         # (the games dashboard, 2027-01-01: docs/v1/apps/dashboard-plan.md, D1)
SAVERS = ["STARS", "PIPES", "TEXT", "OBJECTS", "MAZE"]                      # (apps/savers: NAME.SCR, GLOS's folder)



def die(msg):
    print("install: " + msg, file=sys.stderr)
    sys.exit(1)


class Pc:
    """The PC over SSH and SFTP, with the floppy's host key as the only one trusted."""

    def __init__(self, host, port, key, hostkey_pub):
        self.host, self.port = host, port
        self.tmp = tempfile.mkdtemp(prefix="glos-install-")
        known = os.path.join(self.tmp, "known")
        kind, blob = open(hostkey_pub).read().split()[:2]
        open(known, "w").write("glos-setup %s %s\n" % (kind, blob))
        self.opts = ["-o", "IdentitiesOnly=yes", "-o", "BatchMode=yes", "-o", "UserKnownHostsFile=" + known,
                     "-o", "HostKeyAlias=glos-setup", "-o", "StrictHostKeyChecking=yes", "-o", "LogLevel=ERROR",
                     "-o", "ConnectTimeout=10", "-i", key]

    def ssh(self, command, timeout=300):
        """(exit code, output) of a command there: a DOS command line, or one of GLOS's own (glos ...)."""
        try:
            p = subprocess.run(["ssh", "-p", str(self.port)] + self.opts + ["glos@" + self.host, command],
                               capture_output=True, timeout=timeout)
        except subprocess.TimeoutExpired:
            return 255, "(no answer in %d seconds)" % timeout
        return p.returncode, (p.stdout + p.stderr).decode("latin-1").replace("\r", "")

    def sftp(self, lines, timeout=1800):
        batch = os.path.join(self.tmp, "batch")
        open(batch, "w").write("\n".join(lines) + "\n")
        p = subprocess.run(["sftp", "-P", str(self.port), "-b", batch] + self.opts + ["glos@" + self.host],
                           capture_output=True, timeout=timeout)
        return p.returncode, (p.stdout + p.stderr).decode("latin-1")

    def up(self, limit=300):
        """Waits until GLOS answers there: its version line, or None."""
        t0 = time.time()
        while time.time() - t0 < limit:
            rc, out = self.ssh("glos ver", timeout=30)
            if rc == 0 and out.strip():
                return out.strip().split("\n")[0]
            time.sleep(3)
        return None

    def dos(self, command, what, ok=(0,), timeout=600):
        """A DOS command there, its output shown; its exit code must be one of `ok`."""
        print("  > " + command)
        rc, out = self.ssh(command, timeout=timeout)
        for line in out.strip().split("\n"):
            if line.strip():
                print("    " + line.rstrip())
        if rc not in ok:
            die("%s failed (exit code %d)" % (what, rc))
        return out

    def parts(self):
        """The first hard disk's partitions, as GLOS's DISK command lists them (GLOS reads the table itself):
        a list of (number, type, MB, fat), or None if the disk can't be read."""
        rc, out = self.ssh("glos disk 1", timeout=120)
        if rc != 0 or not re.match(r"Disk 1: \d+ MB", out) or "can't be read" in out:
            return None                         # (no first disk, or the BIOS couldn't read it)
        found = []
        for n, kind, mb in re.findall(r"^  (\d+)  .*? \[(\w\w)\] +(\d+) MB", out, re.M):
            found.append((int(n), kind, int(mb), kind.lower() in ("01", "04", "06", "0b", "0c", "0e")))
        return found

    def disk(self, args, what, timeout=3600):
        """One of DISK's writes there (with /Y: what it destroys was said and agreed to here), its words shown."""
        print("  > DISK " + args)
        rc, out = self.ssh("glos disk " + args, timeout=timeout)
        for line in out.strip().split("\n"):
            if line.strip():
                print("    " + line.rstrip())
        if rc != 0:
            die("%s failed (exit code %d)" % (what, rc))

    def put_text(self, path, lines):
        """A text file there (DOS's line ends), by SFTP: path as /C/NAME."""
        src = os.path.join(self.tmp, "text")
        open(src, "wb").write("\r\n".join(lines).encode("ascii") + b"\r\n")
        rc, out = self.sftp(["put %s %s" % (src, path)])
        if rc != 0:
            die("couldn't write %s: %s" % (path, out.strip()[-200:]))

    def get_text(self, path):
        """A text file from there, its lines; None if there is none."""
        dst = os.path.join(self.tmp, "got")
        if os.path.exists(dst):
            os.unlink(dst)
        rc, out = self.sftp(["get %s %s" % (path, dst)])
        if rc != 0 or not os.path.exists(dst):
            return None
        return open(dst, "rb").read().decode("latin-1").replace("\r", "").rstrip("\x1a\n").split("\n")


WALLS = ["SUNSET.PNG", "NIGHTCTY.PNG", "NEONROAD.PNG", "STARGRID.PNG"]       # (the Makefile's WALL_NAMES)
# GLOS Bench's scenes' packs (GLOSBench's, copied by make apps into build/glos/BENCH): all four in every install, the
# stick and the CD (the owner's, 2026-12-10); the native floppy has none (its 1.2 MB are full).
BENCH_PACKS = ["GCANY", "GTOWN", "GHARB", "GFORS"]


def bench_files():
    """GLOS Bench's GLBENCH.EXE and the scenes' packs, as make apps copied them from GLOSBench's build: (local path,
    name there) for each that is there; what isn't is said, and GLOS goes without it (BENCH.EXE says what is
    missing: GLBENCH.EXE, or a scene "not installed")."""
    files, missing = [], []
    for src, dst in [("build/glos/GLBENCH.EXE", "GLBENCH.EXE")] + [
            ("build/glos/BENCH/%s.PAK" % p, "BENCH/%s.PAK" % p) for p in BENCH_PACKS]:
        (files if os.path.exists(os.path.join(ROOT, src)) else missing).append((src, dst))
    if missing:
        print("install: GLOS Bench's %s not built, so not copied (GLOSBench's build in GLOSBENCH_DIR, then make apps)"
              % ", ".join(dst.split("/")[-1] for _, dst in missing), file=sys.stderr)
    return files


def glos_files(args):
    """(local path, name there under /C/GLOS) for the whole system; what is missing ends the run (GLOS Bench's
    program and packs apart: bench_files). The programs (DJGPP's) are their stripped copies in build/ship
    (tools/shipstrip.py: made now, from the build's, which keep their symbols; NAME.SYM in build/apps/sym)."""
    files = [("build/kernel/GLOSK.BIN", "GLOSK.BIN"),
             ("build/glos/COMMAND.COM", "COMMAND.COM"),         # (GLOS's own, for programs that shell out: S4c)
             ("build/ow/GLOSLDR.SYS", "GLOSLDR.SYS")]           # (GLOS's loader: no GLOS.EXE since #67, 2026-12-11)
    files += [("build/apps/%s.EXE" % a, a + ".EXE") for a in APPS + ["SSH", "SFTP", "SSHKEY", "EDIT"]]
    files += [("build/apps/%s.SCR" % v, v + ".SCR") for v in SAVERS]   # (the savers' programs: phase D)
    files += [("build/glos/WALLS/%s" % w, "WALLS/" + w) for w in WALLS]     # (GLOS's own wallpapers: make apps)
    files += [("build/glos/CERTS.DAT", "CERTS.DAT"), ("sdk/gui/fonts/SMOOTH.DAT", "SMOOTH.DAT"),
              ("sdk/gui/fonts/FONTS.DAT", "FONTS.DAT"),         # (the UI's small and large fonts: toolkit 2)
              ("build/sdk/GUI.SHL", "GUI.SHL"),                 # (the shared toolkit, mapped into the apps linked
                                                                #  with it: docs/v1/shared-toolkit-plan.md, S3)
              ("sdk/gui/fonts/ICONS.DAT", "ICONS.DAT"),         # (GLOS's colour icons, by name)
              ("build/apps/PDFFONTS.DAT", "PDFFONTS.DAT"),      # (the PDF Viewer's stand-in fonts: phase F)
              ("build/apps/HELP.DAT", "HELP.DAT"),              # (the user guide's pages: Help)
              ("build/apps/PCIIDS.DAT", "PCIIDS.DAT"),          # (PCI devices' names: the Control Panel, the Task Manager)
              ("build/apps/USBIDS.DAT", "USBIDS.DAT"),          # (... and for USB devices)
              ("build/glos/CPURATE.EXE", "CPURATE.EXE"),        # (DOS-GL's CPU rating, run at the first start:
                                                                #  kernel/core/cpurate.c)
              ("build/glos/KEYS/PKG/GLOS.PUB", "KEYS/PKG/GLOS.PUB"),
              (os.path.join(args.keys, "AUTHKEYS"), "KEYS/AUTHKEYS")]     # (no HOSTKEY: the PC makes its own at
                                                                #  its first start, the owner's 2026-12-01/03)
    seed = os.path.join(tempfile.mkdtemp(), "SEED.BIN")        # (... from this seed: 32 bytes of this computer's,
    with open(seed, "wb") as f:                                 #  each install its own, as SETUP's and DISK's)
        f.write(os.urandom(32))
    files += [(seed, "KEYS/SEED.BIN")]
    missing = [src for src, _ in files if not os.path.exists(os.path.join(ROOT, src))]
    if missing:
        die("not built: %s (make all apps native-loader build/apps/FETCH.EXE build/apps/REPORT.EXE build/apps/UPDATE.EXE build/apps/PKG.EXE build/glos/CPURATE.EXE)"
            % ", ".join(missing))
    files += [] if getattr(args, "no_bench", False) else bench_files()
    return [(shipstrip.shipped(src), dst) for src, dst in files]


def put_glos(pc, args, files, drive="C", new_cfg=False):
    total = sum(os.path.getsize(os.path.join(ROOT, src)) for src, _ in files)
    print("GLOS into %s:\\GLOS: %d files, %.1f MB" % (drive, len(files), total / 1e6))
    pc.sftp(["-mkdir /%s/GLOS" % drive, "-mkdir /%s/GLOS/KEYS" % drive, "-mkdir /%s/GLOS/KEYS/PKG" % drive,
             "-mkdir /%s/GLOS/WALLS" % drive, "-mkdir /%s/GLOS/BENCH" % drive])
    t0 = time.time()
    rc, out = pc.sftp(["put %s /%s/GLOS/%s" % (os.path.join(ROOT, src), drive, dst) for src, dst in files])
    if rc != 0:
        die("copying failed: %s" % out.strip()[-300:])
    rc, out = pc.sftp(["ls -l /%s/GLOS" % drive, "ls -l /%s/GLOS/KEYS" % drive, "ls -l /%s/GLOS/KEYS/PKG" % drive,
                       "ls -l /%s/GLOS/WALLS" % drive, "-ls -l /%s/GLOS/BENCH" % drive])
    sizes = {}
    for line in out.split("\n"):
        w = line.split()
        if len(w) >= 9 and w[4].isdigit():
            sizes[w[-1].split("/")[-1].upper()] = int(w[4])
    bad = [dst for src, dst in files if sizes.get(dst.split("/")[-1].upper()) != os.path.getsize(os.path.join(ROOT, src))]
    if bad:
        die("these aren't there whole: %s" % ", ".join(bad))
    print("  copied and checked in %d seconds" % (time.time() - t0))
    if new_cfg or pc.get_text("/%s/GLOS/GLOS.CFG" % drive) is None:
        pc.put_text("/%s/GLOS/GLOS.CFG" % drive, ["[net]", "hostname = " + args.name]
                    + (["cable = " + args.cable] if args.cable else [])
                    + ["[desktop]", "tour = on", "tips = on"]    # (Help's tour the first time the desktop comes on)
                    + (["[sound]", "blaster = " + args.old_blaster] if getattr(args, "old_blaster", None) else []))
        print("  %s:\\GLOS\\GLOS.CFG: the PC's name is %s (%s.local)" % (drive, args.name, args.name))
    else:
        print("  %s:\\GLOS\\GLOS.CFG is there already: kept" % drive)


BLASTER_SET = re.compile(r"(?i)^\s*@?\s*SET\s+BLASTER\s*=\s*(\S.*?)\s*$")


def blaster_of(lines):
    """The value the last SET BLASTER= of a batch file's lines gives, or None."""
    found = None
    for line in lines or []:
        m = BLASTER_SET.match(line)
        if m:
            found = m.group(1)
    return found


def old_blaster(pc):
    """The Sound Blaster's resources as a DOS already on the PC's disks has them (AUTOEXEC.BAT's SET BLASTER, or
    FreeDOS's FDAUTO.BAT's), read before DISK changes anything: GLOS.CFG's [sound] blaster for the native GLOS,
    which has no DOS to set it (a card jumpered away from 220h, or an ESS AudioDrive). (drive, file, value) or
    None. One SFTP batch; a drive or file that isn't there is passed over."""
    tmp = os.path.join(pc.tmp, "old")
    os.makedirs(tmp, exist_ok=True)
    names = [(d, n) for d in "CDEFGHIJ" for n in ("AUTOEXEC.BAT", "FDAUTO.BAT")]
    for d, n in names:
        if os.path.exists(os.path.join(tmp, d + n)):
            os.unlink(os.path.join(tmp, d + n))
    pc.sftp(["-get /%s/%s %s" % (d, n, os.path.join(tmp, d + n)) for d, n in names], timeout=600)
    for d, n in names:
        f = os.path.join(tmp, d + n)
        if os.path.exists(f):
            b = blaster_of(open(f, "rb").read().decode("latin-1").replace("\r", "").split("\n"))
            if b:
                return d, n, b
    return None


def native_install(pc, args, files):
    """GLOS put on the first hard disk by its own DISK command, the PC restarted (from the floppy again)
    so that the new volume has its letter, and the programs copied there. The drive GLOS went to: its letter."""
    parts = pc.parts()
    if parts is None:
        die("the PC's first hard disk can't be read (glos disk 1)")
    old = old_blaster(pc) if parts else None
    if old:
        args.old_blaster = old[2]
        print("  %s:\\%s sets BLASTER=%s: GLOS.CFG's [sound] blaster" % old)
    if args.free:
        how, what = "1 install /free /y", "GLOS put in the disk's free space"
    elif not parts:
        if not args.new_disk:
            die("the first hard disk has nothing on it: --new-disk puts GLOS on it")
        how, what = "1 install /y", "GLOS put on the new disk"
    else:
        if not (args.new_disk and args.erase_existing):
            die("the first hard disk has partitions (%s): --free puts GLOS beside them; --new-disk --erase-existing "
                "erases them" % ", ".join("type %s, %d MB" % p[1:3] for p in parts))
        how, what = "1 install /erase /y", "GLOS put on the erased disk"
    pc.disk(how, what)
    print("Restarting the PC from the floppy again, so that GLOS has the new volume as a drive")
    pc.ssh("glos reboot --force", timeout=30)
    time.sleep(15)
    ver = pc.up(900)
    if not ver:
        die("GLOS didn't come back after the restart (is the floppy still in, and the first to start?)")
    for drive in "CDEFGHIJ":                    # (the first volume with GLOS's kernel that isn't the floppy)
        rc, out = pc.sftp(["ls -l /%s/GLOS/GLOSK.BIN" % drive], timeout=120)
        if rc == 0 and "GLOSK.BIN" in out.upper():
            print("  GLOS's volume is %s:" % drive)
            return drive
    die("GLOS's new volume has no drive after the restart (glos disk 1, and the log, say why)")


def main():
    ap = argparse.ArgumentParser(description="GLOS put on a PC's hard disk over the network, from its setup floppy")
    ap.add_argument("host", help="the PC as the floppy's GLOS answers: glos-setup.local, or its address")
    ap.add_argument("--port", type=int, default=22)
    ap.add_argument("--key", help="the private key to log in with (default: the one whose public half the floppy "
                                  "was made with: ~/.ssh/glos_bench, else ~/.ssh/id_ed25519)")
    ap.add_argument("--keys", default="build/floppy/keys", help="the floppy's keys (HOSTKEY, HOSTKEY.pub, AUTHKEYS)")
    ap.add_argument("--name", default="glos", help="the installed PC's name on the network (NAME.local)")
    ap.add_argument("--cable", metavar="SETTING", help="the installed system's cable link, as GLOS.CFG's [net] cable "
                                                       "has it: \"client COM1\" (docs/cable.md)")
    ap.add_argument("--new-disk", action="store_true", help="partition and format the first hard disk first")
    ap.add_argument("--erase-existing", action="store_true", help="with --new-disk: even if the disk has partitions")
    ap.add_argument("--native", action="store_true", help="(the only way since hosted mode's end: kept as a word)")
    ap.add_argument("--free", action="store_true", help="in the disk's free space, beside the systems there")
    ap.add_argument("--no-bench", action="store_true", help="without GLOS Bench's program and scenes' packs (53 MB: "
                                                          "a small disk, a slow link)")
    ap.add_argument("--bench-all", action="store_true", help="(as without it: every install has GLOS Bench's four "
                                                             "scenes' packs since 2026-12-10)")
    args = ap.parse_args()
    os.chdir(ROOT)
    key = args.key or next((k for k in (os.path.expanduser("~/.ssh/glos_bench"), os.path.expanduser("~/.ssh/id_ed25519"))
                            if os.path.exists(k)), None)
    if not key:
        die("no private key: --key FILE")
    if not os.path.exists(os.path.join(args.keys, "HOSTKEY.pub")):
        die("no %s/HOSTKEY.pub: make floppy first (the floppy's own keys)" % args.keys)
    files = glos_files(args)
    pc = Pc(args.host, args.port, key, os.path.join(args.keys, "HOSTKEY.pub"))
    ver = pc.up(60)
    if not ver:
        die("no answer from GLOS at %s port %d (is the PC started from the floppy, and on the network?)"
            % (args.host, args.port))
    print("GLOS there: " + ver)
    drive = native_install(pc, args, files)
    put_glos(pc, args, files, drive, new_cfg=True)
    print("Done. Take the floppy out, then restart the PC (ssh ... glos reboot, or its reset button). It starts "
          "GLOS from %s: and answers as %s.local, to the same keys." % (drive, args.name))

if __name__ == "__main__":
    main()
