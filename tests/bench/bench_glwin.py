#!/usr/bin/env python3
"""bench_glwin.py [--pc NAME] [--ref NAME] [--hang] [--speed] [TEST...]: M8's windowed DOS-GL on a bench PC, as
jobs.py's glwin case does it in 86Box (and W2's, a Radeon's, since 2026-12-19). DOS-GL's conformance programs
(DOSGL_DIR's build/exe/conform, default ~/RetroGPU/gl) run full-screen with the desktop off (FULL.BAT, with the
full-screen reference's environment), then each in a window on the real desktop (GLOS_BENCH_DESK, one or more,
comma-separated), and every frame each writes (glReadPixels of its own buffer, the PC's OUT folder) must be the same
bytes both ways. Under the desktop each is an app with its turns at the engine (glos display's turns). --hang adds
the forced GL hang: TEXCUBE --hang keeps the engine in a frame until GLOS's watchdog ends it and resets the engine (a
Radeon's, owned, is never wanted: the shot comes at once and glos kill ends the program mid-frame, its engine settled),
and the first test draws right after. Files go to the PC's folder (C:\\GLWIN), removed after with the frames.

--pc (or GLOS_BENCH_PC) names the PC in PCS: bench-g400, the default (ibm300pl's G400 at GLOS_BENCH_HOST, as since
M8), athlon64 (the X1650 Pro) or t42pro (the Mobility 9600): its address, folders, reference and desktops. --ref (or
GLOS_BENCH_REF) names the full-screen reference in REFS, the PC's own by default. On a 32-bit desktop both runs ask
32 bits (CT_BPP=32: a window takes the desktop's depth). On a Radeon (W2, RetroGPU's docs/glwin-w2.md) each window
must also be windowed GL's claim, the engine owned and drawn by the command processor's ring: GLOS-GPU gpuwin,
GLOS-DISPLAY 2d desktop=cpu (the engine lent to it) and DGL-RADEON's window ring line, never DOS-GL's software
window. GLOS_BENCH_AS: the programs' first letter on the PC (T; another where GLOS.CFG has [program Txx.EXE]
profiles, direct = 1 sending them to direct sessions, never windows: the frames keep their T names). --speed (W2's exit 3):
GLQuake's timedemo demo1 (GLWIN_KIT's QDOSDGL.EXE, with ID1 in the PC's Quake folder) full-screen with the reference's
environment, then in a 640x480 window on each desktop, alternating, GLOS_BENCH_RUNS (2) of each: the window's best
at least GLOS_BENCH_SPEED (0.8) of full screen's."""
import os
import re
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bench_gui  # noqa: E402

ROOT = bench_gui.ROOT
DOSGL = os.environ.get("DOSGL_DIR", os.path.join(os.environ.get("RETROGPU", os.path.expanduser("~/RetroGPU")), "gl"))
KIT = os.environ.get("GLWIN_KIT", "/srv/bulk/glwin-games/w2")
# The PCs: its address (bench-g400's GLOS_BENCH_HOST), its host key's name in known_hosts and the file (None:
# ~/.ssh/known_hosts), the folder for the programs and the one their frames go to (HX_OUT where it isn't C:\OUT:
# athlon64's C: is the owner's MS-DOS), the full-screen reference, the desktops, Quake's folder (--speed), how the
# folder is removed at the end (GLOS's own DELTREE where the PC has no MS-DOS), and whether its card is a Radeon (W2).
PCS = {
    "bench-g400": dict(host=bench_gui.HOST, alias="bench-g400", known=None, dir="C:\\GLWIN", out="C:\\OUT",
                       ref="warp0", desks="800x600x16", quake="C:\\GAMES\\DGL\\QUAKE",
                       rm="C:\\WINDOWS\\COMMAND\\DELTREE.EXE /Y", radeon=False),
    "athlon64": dict(host="bench-h.local", alias="bench-h", known="~/bench-h/known-hosts", dir="D:\\BENCH\\GLWIN",
                     out="D:\\BENCH\\GLWIN\\OUT", ref="ring", desks="800x600x16,800x600x32",
                     quake="D:\\BENCH\\QUAKE", rm="DELTREE /Y", radeon=True,
                     benign=["GLOS-WARN agent-start cfg=unsettled",     # (its SSD's GLOS.CFG read by the BIOS: slow)
                             "GLOS-WARN vif-stuck"]),   # (its R500 VBIOS's own mode sets, glos display on: since 12-01)
    "t42pro": dict(host="192.168.1.59", alias="t42pro", known="~/bench-t42pro/known-t42pro",
                   dir="C:\\GLOS\\DGL\\GLWIN", out="C:\\GLOS\\DGL\\GLWIN\\OUT", ref="ring-pci",
                   desks="800x600x16,800x600x32", quake="C:\\GLOS\\DGL\\GAMES\\QUAKE", rm="DELTREE /Y", radeon=True),
}
# The full-screen reference: what FULL.BAT sets before the programs.
REFS = {
    "warp0": ["DGL_WARP=0"],            # the Matrox: the CPU's set-up, as its compositor window draws (M8)
    "ring": [],                         # DOS-GL's own full screen: a Radeon's command processor's ring (the window's
                                        # runs with AGP off, which a PCI Express card hasn't anyway)
    "ring-pci": ["DGL_RADEON_AGP=0"],   # ... with AGP off, as the window's ring (t42pro: AGP direct 1x is its full
                                        # screen's default under GLOS 2.39 and later)
}


def opt(args, name):
    """--name VALUE or --name=VALUE, taken out of args; None without it."""
    for i, a in enumerate(args):
        if a == name and i + 1 < len(args):
            v = args[i + 1]
            del args[i:i + 2]
            return v
        if a.startswith(name + "="):
            del args[i]
            return a[len(name) + 1:]
    return None


def sftp_path(dos):
    """C:\\GLWIN as GLOS's SFTP names it: /C/GLWIN."""
    return "/" + dos[0] + dos[2:].replace("\\", "/")


def main():
    args = sys.argv[1:]
    name = opt(args, "--pc") or os.environ.get("GLOS_BENCH_PC", "bench-g400")
    if name not in PCS:
        sys.exit("bench-glwin: no PC %s here (%s)" % (name, ", ".join(sorted(PCS))))
    pc = PCS[name]
    ref = opt(args, "--ref") or os.environ.get("GLOS_BENCH_REF", pc["ref"])
    if ref not in REFS:
        sys.exit("bench-glwin: no reference %s (%s)" % (ref, ", ".join(sorted(REFS))))
    desks = os.environ.get("GLOS_BENCH_DESK", pc["desks"]).split(",")
    hang = "--hang" in args
    speed = "--speed" in args
    want = [a.upper() for a in args if not a.startswith("--")]
    known = os.path.expanduser(pc["known"]) if pc["known"] else None
    here = ["HX_OUT=" + pc["out"]] if pc["out"].upper() != "C:\\OUT" else []     # (the frames where the PC keeps them)
    agent = bench_gui.BenchAgent(pc["host"], pc["alias"], known)
    P, O = pc["dir"], pc["out"]
    out = os.path.join(ROOT, "out", "%s-glwin" % name)
    src = os.path.join(DOSGL, "build", "exe", "conform")
    tests = sorted(f for f in os.listdir(src) if re.match(r"T\d\d\.EXE$", f))
    on_pc = (lambda t: os.environ["GLOS_BENCH_AS"][:1].upper() + t[1:]) if os.environ.get("GLOS_BENCH_AS") else (lambda t: t)
    if want:
        tests = [t for t in tests if t[:-4] in want]
    checks, notes = {"tests": bool(tests)}, []
    scp = ["scp", "-q", "-o", "BatchMode=yes", "-o", "HostKeyAlias=" + pc["alias"], "-o", "IdentitiesOnly=yes",
           "-i", agent.key] + (["-o", "UserKnownHostsFile=" + known] if known else [])

    def put(path, dst):
        return subprocess.run(scp + [path, "glos@%s:%s" % (pc["host"], dst)], capture_output=True).returncode == 0

    def frames(into):
        """The OUT folder's frames into `into`, then deleted on the PC."""
        os.makedirs(into, exist_ok=True)
        for f in os.listdir(into):
            os.remove(os.path.join(into, f))
        names = [n.strip() for n in agent.ssh("dir /b %s\\*.PPM" % O)[1].splitlines() if n.strip().upper().endswith(".PPM")]
        for n in names:
            subprocess.run(scp + ["glos@%s:%s/%s" % (pc["host"], sftp_path(O), n), os.path.join(into, n.upper())],
                           capture_output=True)
        agent.ssh("del %s\\*.PPM" % O)
        return sorted(os.listdir(into))

    def run_all(label, env):
        """Each test, started by GLOS's shell itself (an app: a batch file's program can't be one), its environment
        SET on the same line."""
        bad = []
        pre = "".join("SET %s&&" % e for e in env)
        for t in tests:
            rc, o, e = agent.ssh(pre + "%s\\%s --noexit" % (P, on_pc(t)), timeout=900)
            if rc != 0:
                bad.append("%s:%d" % (t[:-4], rc))
        if bad:
            notes.append("%s: %s" % (label, " ".join(bad)))
        return not bad

    def display_on(desk):
        ok = agent.ssh("glos display on " + desk)[0] == 0
        t0 = time.time()
        while time.time() - t0 < 60 and not agent.ssh("glos display")[1].startswith("display on mode="):
            time.sleep(0.5)
        time.sleep(3)
        return ok

    def timedemo(cmd):
        """GLQuake's fps from TD.TXT (-tdresult's line: demo frames seconds fps), None without one."""
        agent.ssh("del %s\\TD.TXT" % O)
        agent.ssh(cmd, timeout=900)
        d = tempfile.mkdtemp()
        p = os.path.join(d, "TD.TXT")
        subprocess.run(scp + ["glos@%s:%s/TD.TXT" % (pc["host"], sftp_path(O)), p], capture_output=True)
        m = re.findall(r"demo1\s+\d+\s+[\d.]+\s+([\d.]+)", open(p, "rb").read().decode("latin-1")) \
            if os.path.exists(p) else []
        return float(m[-1]) if m else None

    follow = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "glos log --follow"], stdout=subprocess.PIPE,
                              stderr=subprocess.DEVNULL)
    lines = []

    def reader():
        for raw in iter(follow.stdout.readline, b""):
            lines.append(raw.decode("latin-1").rstrip("\r\n"))
    import threading
    threading.Thread(target=reader, daemon=True).start()
    try:
        agent.ssh("md " + P)
        agent.ssh("md " + O)
        agent.ssh("del %s\\*.PPM" % O)
        checks["files-in"] = all(put(os.path.join(src, t), "%s/%s" % (sftp_path(P), on_pc(t))) for t in tests)
        if hang:
            checks["files-in"] &= put(os.path.join(DOSGL, "build", "exe", "TEXCUBE.EXE"), sftp_path(P) + "/TEXCUBE.EXE")
        for desk in desks:
            many = len(desks) > 1
            k = (lambda c, d=desk: "%s@%s" % (c, d)) if many else (lambda c: c)
            at = "%s " % desk if many else ""
            dout = os.path.join(out, desk) if many else out
            # Both runs' environment: 32 bits on a 32-bit desktop too (a window takes the desktop's depth, a full
            # screen the program's: CT_BPP=32 asks it).
            env = here + (["CT_BPP=32"] if desk.endswith("x32") else [])
            # Full-screen: the desktop off, with the reference's environment (the Matrox: the CPU's setup,
            # DGL_WARP=0, as in its compositor window; jobs.py's glwin case too).
            full_bat = os.path.join(dout, "FULL.BAT")
            os.makedirs(dout, exist_ok=True)
            with open(full_bat, "w", newline="\r\n") as f:
                f.write("@ECHO OFF\n" + "".join("SET %s\n" % e for e in REFS[ref] + env)
                        + "".join("%s\\%s --noexit\n" % (P, on_pc(t)) for t in tests))
            checks["files-in"] &= put(full_bat, sftp_path(P) + "/FULL.BAT")
            agent.ssh("glos display off")
            time.sleep(3)
            rc = agent.ssh("%s\\FULL.BAT" % P, timeout=900 * len(tests))[0]
            checks[k("full-ran")] = rc == 0
            if rc != 0:
                notes.append("%sfull-screen: FULL.BAT:%d" % (at, rc))
            full = frames(os.path.join(dout, "full"))
            # Windowed.
            checks[k("on")] = display_on(desk)
            mark = len(lines)
            checks[k("windowed-ran")] = run_all(at + "windowed", env)
            disp = agent.ssh("glos display")[1]
            m = re.search(r"gpu owner=\S+ turns=(\d+)", disp)
            if not pc["radeon"]:                # (a Radeon's glos display has no gpu line: its claims are checked below)
                checks[k("turns")] = bool(m) and int(m.group(1)) > len(tests)
            notes.append("%sdisplay: %s" % (at, " ".join(disp.split())[:200]))
            new = lines[mark:]
            checks[k("apps")] = sum(1 for l in new if "GLOS-APP start id=" in l) >= len(tests)
            if pc["radeon"]:                    # (W2: each window the claim's, owned, drawn by its ring)
                claims = sum(1 for l in new if re.search(r"GLOS-GPU gpuwin app=\d+\s*$", l))
                owned = sum(1 for l in new if "GLOS-DISPLAY 2d desktop=cpu app=" in l)   # (DGL-GLWIN's own line is
                                                # DOS-GL's info level, compiled out of the normal library)
                ring = sum(1 for l in new if "DGL-RADEON" in l and "(a GLOS window)" in l)
                soft = [l for l in new if "DGL-WARN GLWIN no present path" in l]
                checks[k("claims")] = claims >= len(tests)
                checks[k("owned")] = owned >= len(tests) and not soft
                checks[k("ring")] = ring >= len(tests)
                notes.append("%sclaims=%d owned=%d ring=%d software=%d%s" % (at, claims, owned, ring, len(soft),
                                                                           " (%s)" % soft[0][:160] if soft else ""))
            win = frames(os.path.join(dout, "win"))
            differ = [f for f in full if f not in win or open(os.path.join(dout, "full", f), "rb").read()
                      != open(os.path.join(dout, "win", f), "rb").read()] + [f for f in win if f not in full]
            checks[k("frames")] = bool(full) and not differ
            notes.append("%sframes: %d full-screen, %d windowed%s" % (at, len(full), len(win),
                                                                        ", differ: " + " ".join(differ) if differ else ""))
        if speed:
            Q = pc["quake"]
            runs, least = int(os.environ.get("GLOS_BENCH_RUNS", "2")), float(os.environ.get("GLOS_BENCH_SPEED", "0.8"))
            checks["files-in"] &= put(os.path.join(KIT, "QDOSDGL.EXE"), sftp_path(P) + "/QDOSDGL.EXE")
            for desk in desks:
                args_ = ("-nosound -nocdaudio -nolan -width 640 -height 480%s -fixedtime -tdresult %s\\TD.TXT -tdquit "
                         "+timedemo demo1" % (" -bpp 32" if desk.endswith("x32") else "", O))
                bat = os.path.join(out, "QUAKE.BAT")    # (full screen: a batch file's program isn't an app)
                with open(bat, "w", newline="\r\n") as f:
                    f.write("@ECHO OFF\n" + "".join("SET %s\n" % e for e in REFS[ref] + ["DGL_VSYNC=0"])
                            + "%s\nCD %s\n%s\\QDOSDGL.EXE %s\n" % (Q[:2], Q[2:], P, args_))
                checks["files-in"] &= put(bat, sftp_path(P) + "/QUAKE.BAT")
                fulls, wins = [], []
                for _ in range(runs):
                    agent.ssh("glos display off")
                    time.sleep(3)
                    fulls.append(timedemo("%s\\QUAKE.BAT" % P))
                    display_on(desk)
                    mark = len(lines)
                    wins.append(timedemo("SET DGL_VSYNC=0&&%s&&CD %s&&%s\\QDOSDGL.EXE %s" % (Q[:2], Q[2:], P, args_)))
                    if pc["radeon"] and not any("GLOS-DISPLAY 2d desktop=cpu app=" in l for l in lines[mark:]):
                        notes.append("speed %s: a window without the claim's owned engine" % desk)
                        wins[-1] = None
                f_best, w_best = max([x for x in fulls if x] or [0]), max([x for x in wins if x] or [0])
                checks["speed@" + desk] = f_best > 0 and w_best >= least * f_best
                notes.append("speed %s: full screen %s, window %s fps (%.0f%%)" % (
                    desk, " ".join("%s" % x for x in fulls), " ".join("%s" % x for x in wins),
                    100.0 * w_best / f_best if f_best else 0))
        if hang:
            mark = len(lines)
            pre = "".join("SET %s&&" % e for e in env)  # (the last desktop's)
            h = subprocess.Popen(agent.opts + ["glos@127.0.0.1", pre + "%s\\TEXCUBE.EXE --frames 300 --hang --noexit" % P],
                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            t0 = time.time()
            while time.time() - t0 < 300 and not any("HX-TEXCUBE hang" in l for l in lines[mark:]):
                time.sleep(1)
            time.sleep(2)
            t_shot = time.time()
            shot = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=300)
            t_shot = time.time() - t_shot
            if pc["radeon"]:
                # The engine owned (W2, as the Matrox's present path in jobs.py's glwin case): GLOS never wants it, so
                # no watchdog. The shot comes at once from the CPU's desktop, the program still in its frame, and
                # glos kill ends it there (W2's exit 6): its engine settled, the desktop's 2D module back.
                checks["hang-shot"] = shot.returncode == 0 and t_shot < 60 and h.poll() is None
                seq = re.findall(r'GLOS-AGENT post seq=(\d+) app=\d+[^"]* cmd="[^"]*TEXCUBE\.EXE', "\n".join(lines[mark:]))
                krc = agent.ssh("glos kill %s" % seq[-1])[0] if seq else -1
                notes.append("hang: shot %.0f s, glos kill %s rc=%d" % (t_shot, seq[-1] if seq else "-", krc))
            try:
                hrc = h.wait(timeout=300)
            except subprocess.TimeoutExpired:
                h.kill()
                hrc = None
            time.sleep(2)
            t = "\n".join(lines[mark:])
            if pc["radeon"]:
                checks["hang-ended"] = hrc == 255 and "GLOS-RGPU release app=" in t \
                    and "GLOS-DISPLAY 2d desktop=engine" in t and "GLOS-GPU watchdog" not in t and "result=dead" not in t
            else:
                checks["hang-ended"] = hrc == 255 and "GLOS-GPU watchdog" in t and "reason=gpu-watchdog" in t
            notes.append("hang: rc=%s" % hrc)
            again = agent.ssh(pre + "%s\\%s --noexit" % (P, on_pc(tests[0])), timeout=900)[0] == 0
            after = frames(os.path.join(out, "after"))
            checks["after-hang"] = again and bool(after) and all(
                open(os.path.join(out, "after", f), "rb").read() == open(os.path.join(dout, "full", f), "rb").read()
                for f in after)
        time.sleep(2)
        checks["no-panic"] = not any(w in l and not any(b in l for b in pc.get("benign", ())) for l in lines
                                     for w in ("GLOS-PANIC", "GLOS-WARN", "GLOS-CRASH"))
    finally:
        follow.terminate()
        os.makedirs(out, exist_ok=True)
        open(os.path.join(out, "glos.log"), "w").write("\n".join(lines) + "\n")
        agent.ssh("del %s\\*.PPM" % O)
        agent.ssh("%s %s" % (pc["rm"], P))
    for n in notes:
        print("   ", n)
    bad = [k for k, v in checks.items() if not v]
    print("bench-glwin %s%s" % ("PASS" if not bad else "FAIL", " failed: " + " ".join(bad) if bad else ""))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
