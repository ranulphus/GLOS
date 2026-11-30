#!/usr/bin/env python3
"""GLOS Loop A jobs (milestones-m0-m4.md). Runs inside the dev container
through RetroGPU's harness:

  jobs.py m1 [--profile P ...] [--boot B ...]
  jobs.py refuse
  jobs.py m2 [--profile P ...] [--boot B ...] [-j N]
  jobs.py hostile [--profile P ...] [--boot B ...] [-j N]
  jobs.py sched [--profile P ...] [--boot B ...] [-j N]
  jobs.py mem [--profile P ...] [--boot B ...] [-j N]
  jobs.py mem-page [--profile P ...] [--boot B ...] [-j N]   (in mem too)
  jobs.py umaprobe [--profile P ...] [-j N]
  jobs.py shell [--profile P ...] [-j N]      (RETROGPU must have the glosshell boots)
  jobs.py net [-j N]
  jobs.py ssh [-j N]                          (on the host: it needs ssh, and runs Loop A through tools/dev)
  jobs.py sess [--profile P ...] [--boot B ...] [-j N]   (on the host, as ssh)

m1: on each machine profile (bf6, 486dx2, 486dx4) and boot (default: no
XMS driver, raw mode; himemx: XMS mode, DOS=HIGH), RUN.BAT does
    VECCHK save, GLOS /ROUNDTRIP, VECCHK check, KEYWAIT (Enter typed), VMODE
and the run passes when the kernel's RTC tick count over 988.6 ms (18
PIT channel-2 windows) is within 2% of 1012, GLOS exits with code 0, the
interrupt vectors and PIC masks are as they were, the BIOS keyboard works
and the display is in text mode.

m2: M2.BAT (the HX tools XMSINFO, VBEINFO, VMODE, XMSTEST, WAITSEC and
KEYWAIT) runs once from RUN.BAT and once under "GLOS /RUN COMMAND /C", on
each profile and boot; the HX lines must be the same. Expected differences:
XMSINFO's free= and largest= (GLOS's own memory comes out of the pool), and
on the raw boot every XMS line (there is no driver without GLOS; GLOS's
XMSTEST lines are compared with the HIMEMX boot's instead, but for the HMA
and A20). After GLOS: VECCHK, a key through the BIOS and text mode.

sched: m2 with "GLOS /SELFTEST": a bulk thread that never blocks and an
urgent one sleeping 10 ticks at a time run beside the VM. The HX lines must
still match; the sleeper must wake every 10 ticks, at most 2 late; and bulk
must get 20-40% of the ticks when it and the VM were both ready (the 30%
budget).

mem: MEM /C natively and under "GLOS /RUN MEM /C" (PRD P7): GLOS's own
memory (its PSP, the resident stub and its environment) is 4 KB or less,
and MEM's largest program size is within 4 KB of plain DOS's.

shell: GLOS as the DOS shell (SHELL= on the glosshell and glosshell-himemx
boots). RUN.BAT, run from AUTOEXEC.BAT, sets a variable and EXITs; GLOS
copies that environment back and runs the console from GLOS.CFG
(SHCON.BAT), which must see the variable, PATH and COMSPEC, and reports
MEM /C. Then without GLOSK.BIN: GLOS refuses and hands over to
COMMAND.COM /P, which runs AUTOEXEC.BAT and so the job.

net: GLOS /SELFTEST with each Loop A NE2000 (M3 items 1-3): the card is
found and claimed, DHCP gives lwIP SLiRP's 10.0.2.15, a line sent from the
host to the echo service (port 7, forwarded) comes back, and DOS is clean
afterwards; with the Crynwr packet driver loaded, GLOS leaves the card alone
(GLOS-NET refuse reason=packet-driver).

ssh: GLOS headless (the agent) with the test keys (tests/keys) on bf6 +
RTL8029 and 486DX2 + ISA NE2000; from the host, through SLiRP's forward of
port 22, OpenSSH's ssh runs built-in commands (output and exit codes exact),
three at once, then DOS commands: ECHOARGS's stdout (through INT 21h 40h,
09h, 02h, 06h and INT 29h), stderr and exit code 7 exactly, a program found
in the current directory, an internal command (COMMAND.COM), three queued at
once; 1 MB up and back by sftp and by scp (same sha256), with a listing, a
rename, a removal and a directory made and removed; then glos shot of a
known screen against tests/loopa/golden.txt
(GLOS_GOLDEN=update records it), glos log, glos ps, and glos kill ending a
WAITSEC; a stranger's key is refused, and "glos exit" ends the run with
VECCHK clean. With the two cases on 486DX2 and bf6 + RTL8029, this is M3's
exit (make loopa-m3). (The run
ends on the host's word: a fixed wait in guest time lost to run.py's
wall-clock idle limit whenever 86Box ran slower than real time.) The first
connection's time is logged, not judged (PRD D28).

sess: exclusive sessions (M4e E1). SESSTEST leaves behind video mode 13h,
IRQ5's PIC mask bit flipped, a DOS clock 30 s fast (the PIT sped up), Caps
Lock and INT 60h hooked into its own memory. Natively, VECCHK, VMODE and
TIMECHK afterwards must see every one of those (or the test proves nothing);
under GLOS /RUN, with GLOS as the shell (glosshell boots) and as an agent
job by ssh (bf6 + RTL8029, 486DX2 + NE2000), none, and GLOS's log must show
the session beginning and ending with the mode put back and the vector
taken out. Profiles (E2): with GLOS as the shell and a GLOS.CFG giving
PROFCHK.EXE a variable, a PATH of its own and a 4 MB cap, PROFCHK (DJGPP)
sees them and gets at most 4 MB from DPMI; the same program as NOPROF.EXE
sees the shell's environment and gets more than 8 MB. Direct mode (E3):
under direct profiles djtst205's ENABLE passes, DIRTEST runs at IOPL 3
with an IRQ 0 handler that EOIs the PIC itself and GLOS takes back its
keyboard line and RTC rate from it, and SESSTEST leaves nothing behind;
without a profile ENABLE still stops at its first check. Kills (E5): a
SESSTEST that hangs once it has made its changes, killed with the hotkey
inside a batch file's session, leaves nothing behind when the batch goes
on (the kill alone puts it back), and glos kill of one as an agent job is
reason=agent.

hostile: HOSRUN.BAT runs every tests/dos/hostile.c case under one "GLOS /RUN
COMMAND /C"; the harness types Ctrl-Alt-Shift-Esc after each one's "armed"
line (and Ctrl-Alt-Del first for CAD). Each must end in GLOS-KILL (PRIV by
GLOS itself) and be followed by a KEYWAIT that gets Enter, with the reset requests, the A20 wrap and the vif-stuck
warnings expected; then the batch, GLOS and the machine carry on: the
kernel's tick still advancing, VECCHK, WAITSEC (the BIOS tick), a key and
text mode, and DOS's clock within 2 s of the RTC (the session's end, M4e).
Exit status 1 if any job fails."""
import argparse
import concurrent.futures
import os
import re
import signal
import subprocess
import sys
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
MGA = os.environ.get("RETROGPU", os.path.expanduser("~/RetroGPU"))     # the HAL and Loop A (MGA-Glide's until 2026-11-08)
PROFILES = ["bf6", "486dx2", "486dx4"]
BOOTS = ["default", "himemx"]
EXPECT, TOL = 1012, 0.02


IN_CONTAINER = os.path.exists("/.dockerenv")

# LOOPA_OOM_FIRST=1 (devserver's gates, the owner's choice of 2026-11-17): if the machine runs out of memory, the
# kernel ends this test run's processes (the driver, its emulators) before anyone else's: they are cheap to run
# again. Raising one's own score needs no privilege, and children inherit it.
if os.environ.get("LOOPA_OOM_FIRST"):
    try:
        with open("/proc/self/oom_score_adj", "w") as _f:
            _f.write("1000")
    except OSError:
        pass


def memory_room():
    """LOOPA_MIN_FREE_MB=N (devserver's gates, the owner's choice of 2026-11-17, 8192 there): an emulator starts
    only while the machine has N MB available (/proc/meminfo's MemAvailable, the machine's own in Docker too),
    else waits; before any of the run's clocks start. Unset or 0: no wait."""
    need = int(os.environ.get("LOOPA_MIN_FREE_MB", "0") or 0)
    said = False
    while need > 0:
        try:
            avail = int(re.search(r"^MemAvailable:\s+(\d+) kB", open("/proc/meminfo").read(), re.M).group(1)) // 1024
        except (OSError, AttributeError, ValueError):
            return
        if avail >= need:
            return
        if not said:
            print("    (memory: %d MB available, %d MB wanted before an emulator starts: waiting)" % (avail, need),
                  file=sys.stderr, flush=True)
            said = True
        time.sleep(5)


def runpy_cmd():
    """run.py, directly in the dev container, else through it (on the host network)."""
    runpy = os.environ.get("LOOPA_RUNPY", os.path.join(MGA, "tools/loopa/run.py"))     # (LOOPA_RUNPY: a RetroGPU
                                                # branch's run.py, the rest of RetroGPU from RETROGPU's main)
    if IN_CONTAINER:
        return [sys.executable, runpy]
    return [os.path.join(MGA, "tools/dev"), "python3", runpy]


def power_off(name):
    """A background run's emulated PC switched off as by its switch: its 86Box, known by the run's own folder,
    killed (the Popen is the runner, or the container's client: killing that leaves the PC running)."""
    vm = os.path.join(ROOT, "out", name, "vm").encode()
    for d in os.listdir("/proc"):
        if d.isdigit():
            try:
                args = open("/proc/%s/cmdline" % d, "rb").read().split(b"\0")
            except OSError:
                continue
            if b"86Box" in os.path.basename(args[0]) and vm in args:
                try:
                    os.kill(int(d), signal.SIGKILL)
                except OSError:
                    pass


class Background(subprocess.Popen):
    """A background run: kill() switches its PC off too (86Box outlives the runner, or the container's client,
    by up to the run's time limit otherwise, and counts among the emulators a suite may have)."""
    def kill(self):
        power_off(self.run_name)
        super().kill()


# ---- the native variant (docs/v1/native-dos.md, stage 1 of the route to a GLOS with no DOS: jobs.py SUITE --native,
# or LOOPA_NATIVE=1): a case's PC starts GLOS from a disk with no DOS on it, where the hosted run starts FreeDOS
# from Loop A's floppy and GLOS.EXE from RUN.BAT. What a case gives run.py is made that disk (native_args), GLOS's
# own files where the case has them (C:\TEST: the loader's command line says so); a case that can't be made one
# (GLOS.EXE /RUN, /ROUNDTRIP, HIMEM's XMS mode, the DOS's COMMAND.COM under GLOS, a game's own disk, no GLOS at
# all) is hosted only, and skipped.
NATIVE = bool(os.environ.get("LOOPA_NATIVE"))
NATIVE_FLAGS = ("/DIRECT", "/NOVME", "/VERBOSE", "/DPMITRACE", "/SELFTEST", "/GDB", "/AGENT", "/CACHE=", "/STUBPAGE=")
HX_TOOLS = ("UTEXIT.COM", "SERSAY.COM", "WAITSEC.COM", "REBOOT.COM", "VMODE.COM", "KEYWAIT.COM", "VECCHK.COM", "SBCHK.COM")
_native_lock = threading.Lock()
WATCOM = os.environ.get("WATCOM", os.path.expanduser("~/.local/opt/watcom-20260901"))    # (as run.py finds them)
CWSDPMI = os.path.join(os.environ.get("DJGPP_PREFIX", os.path.expanduser("~/.local/opt/djgpp-gcc1220")), "dos", "CWSDPMI.EXE")


def hx_done(text):
    """The run's end as its PC said it: RUN.BAT's last line, after GLOS.EXE. A native run has nothing after GLOS:
    its end is GLOS's own leave."""
    return "HX-DONE 0" in text or (NATIVE and "GLOS-EXIT code=" in text)


def said_lines(text, line):
    """How many times the PC said the line, as a line of its own (natively RUN.BAT's lines are run by GLOS's
    shell, and the agent's log quotes each command)."""
    return len(re.findall(r"^%s$" % re.escape(line), text, re.M))


def home_prompt():
    """The prompt on the PC's own screen at the start: the folder DOS was in when GLOS started (A:\\, Loop A's boot
    floppy's), or natively the folder AUTOEXEC.BAT's session is left in (RUN.BAT's CD \\TEST)."""
    return "C:\\TEST>" if NATIVE else "A:\\>"


def vm_line():
    """The line GLOS says when it starts as the agent; natively it starts as the shell and the agent at once."""
    return "GLOS-VM shell own autoexec=" if NATIVE else "GLOS-VM agent comspec="


def hx_vecchk(text):
    """DOS's vectors as they were before GLOS (VECCHK check, after GLOS.EXE): natively there is no DOS to give them
    back to, and nothing runs after GLOS, so with no VECCHK check in the run it holds; but where VECCHK did check (a
    plain DOS reference run, or after a /RUN program inside GLOS natively: N7) its own word counts."""
    return "HX-VECCHK ok" in text or (NATIVE and "HX-VECCHK changed" not in text)


def hx_sbchk(text):
    """The Sound Blaster's DMA stopped once GLOS had gone (SBCHK, after GLOS.EXE): natively nothing runs after GLOS,
    so GLOS's own driver's stop at its leave says it (N7's survey, 2026-11-27: every audio case failed only this)."""
    return re.search(r"HX-SBCHK dma=\d+ stopped", text) is not None or \
        (NATIVE and re.search(r"GLOS-(SB|ESS|SOUND|CMI|ICH|ES|VIA) stop irqs=\d+", text) is not None)
                                                # (each card's driver's own: ess.c's, crystal.c's GLOS-SOUND for the
                                                # Crystal, OPTi and AcerMagic cards, cmi8738.c's ...)


class HostedOnly(Exception):
    """A case the native variant can't run: why."""


NATIVE_STARTS = {}                              # a native run's GLOS starts (native_args: a hosted run's GLOS.EXE twice)


def glos_exits(text, n):
    """GLOS left n times, the last for good: hosted, n GLOS-EXIT code=0 (DOS started it again); natively, n starts
    (glos restart's: the PC restarts and GLOS starts again) and then one end, code 0 (N7)."""
    if NATIVE:                                  # (a native restart says no GLOS-EXIT: the PC starts again, GLOS-BOOT)
        return text.count("GLOS-BOOT step=start") == n and text.count("GLOS-EXIT code=0") == 1
    return text.count("GLOS-EXIT code=0") == n


def in_dev(cmd):
    """A command that needs the dev container's tools (mtools, a 32-bit gcc): as it is there, else through it."""
    return cmd if IN_CONTAINER else [os.path.join(MGA, "tools/dev")] + cmd


def freedos_bin():
    """FreeDOS's programs (MEM, XCOPY, FC ...: the cases' tools, on A: in a hosted run), out of Loop A's golden boot
    floppy, once: their folder."""
    d = os.path.join(ROOT, "out", "native-img", "FREEDOS-BIN")
    with _native_lock:
        if not os.path.isdir(d) or not os.listdir(d):
            os.makedirs(d, exist_ok=True)
            gold = subprocess.run(in_dev([os.path.join(MGA, "tools/loopa/mkgolden.sh")]), capture_output=True,
                                  cwd=MGA).stdout.decode().strip().splitlines()[-1]
            subprocess.run(in_dev(["sh", "-c", "MTOOLS_SKIP_CHECK=1 mcopy -n -i '%s/boot.img' '::FREEDOS/BIN/*' '%s/'"
                                   % (gold, d)]), capture_output=True)
    return d


def native_args(name, args, own_shell=False, cwd=None):
    """run.py's arguments for the case's native run: its files, RUN.BAT's lines and GLOS.EXE's flags made a disk
    GLOS starts from (tools/ndos/native-image.sh), given as --hdd. AUTOEXEC.BAT, which GLOS's shell runs at the
    start, sets PATH and calls C:\\RUN.BAT as Loop A's own does: the lines the hosted RUN.BAT has before GLOS.EXE
    (those after it have no DOS to run in: the run ends at GLOS's own end, native_watch), or all of them when the
    hosted PC starts GLOS as DOS's shell (--boot-cfg glosshell). own_shell: a glosshell run with no COMMAND.COM of
    GLOS's beside it (the DOS's under GLOS) runs its lines in GLOS's own shell natively (the census gate's programs,
    tools/gate/run.py --native); cwd: where the run's relative paths are (a survey job's), else this tree."""
    files, cmds, pre, rest, boot, i = [], [], [], [], "default", 0
    exe, wrap, xargs, game, games_file = None, "", "", None, None
    here = cwd or ROOT

    def path(p):                                # (a file's source, made absolute where the job's tree has it)
        return p if os.path.isabs(p) or not os.path.exists(os.path.join(here, p)) else os.path.join(here, p)
    while i < len(args):
        a = args[i]
        if "=" in a and a.split("=", 1)[0] in ("--args", "--wrap", "--exe", "--game", "--games-file", "--ovl"):
            a, v = a.split("=", 1)              # (run.py's --args=... form: one word)
            args = args[:i] + [a, v] + args[i + 1:]
        if a in ("--file", "--cmd", "--pre", "--boot-cfg"):
            v = args[i + 1]
            if a == "--file":
                v = path(v.split("=", 1)[0]) + ("=" + v.split("=", 1)[1] if "=" in v else "")
            {"--file": files, "--cmd": cmds, "--pre": pre}.get(a, []).append(v)
            boot = args[i + 1] if a == "--boot-cfg" else boot
            i += 2
        elif a in ("--exe", "--wrap", "--args"):
            exe, wrap, xargs = (path(args[i + 1]) if a == "--exe" else exe, args[i + 1] if a == "--wrap" else wrap,
                                args[i + 1] if a == "--args" else xargs)
            i += 2
        elif a in ("--game", "--games-file"):  # (a game's D: beside the native disk: run.py attaches it, N7)
            game, games_file = (args[i + 1] if a == "--game" else game, path(args[i + 1]) if a == "--games-file"
                                else games_file)
            rest += [a, path(args[i + 1]) if a == "--games-file" else args[i + 1]]
            i += 2
        elif a == "--ovl" and own_shell:        # (onto the game's D:, run.py's)
            rest += [a, path(args[i + 1])]
            i += 2
        elif a in ("--ovl", "--net-dos", "--floppy", "--hdd"):
            raise HostedOnly(a[2:])
        else:
            rest.append(a)
            i += 1
    if game and not cmds and not exe:           # (the game's own lines, as run.py's RUN.BAT has them: games.json)
        import json
        g = json.load(open(games_file or os.path.join(MGA, "tools/games/games.json")))[game]
        cmds = ["D:", "CD \\" + g["cwd"]] + [(wrap + " " if wrap else "") + l + (" " + xargs if xargs else "")
                                              for l in g["run"]] + ["C:", "SERSAY HX-GAME-EXIT"]
    if boot not in ("default", "glosshell"):
        raise HostedOnly("--boot-cfg " + boot)  # (HIMEMX, UMBPCI ...: a DOS's own set-up under GLOS: none natively)
    if exe:                                     # (run.py's --exe: the program copied to C:\TEST, and run there behind
        n = os.path.basename(exe).upper()       # --wrap's words when no --cmd says otherwise)
        files.append(exe + "=/TEST/" + n)
        if not cmds:
            cmds = [("%s C:\\TEST\\%s %s" % (wrap, n, xargs)).strip()]
    if boot == "default" and not any(re.match(r"(?i)^\s*(C:\\TEST\\)?GLOS(\.EXE)?(\s|$)", c) for c in cmds):
        return None                             # (N7: no GLOS in it, a reference run, the program on DOS alone: it runs
                                                # on Loop A's own DOS as it is, not GLOS's to start natively)
    dst = {f.split("=", 1)[1].upper() for f in files if "=" in f}
    if own_shell and boot == "glosshell" and "/TEST/COMMAND.COM" not in dst:     # (natively the shell is GLOS's own
        files.append(os.path.join(ROOT, "build/glos/COMMAND.COM") + "=/TEST/COMMAND.COM")   # COMSPEC: none, and
        dst.add("/TEST/COMMAND.COM")            # every line but the programs GLOS runs itself was cannot-run)
    flags, prog = [], []
    if boot == "glosshell":
        if "/TEST/COMMAND.COM" not in dst and not own_shell:
            raise HostedOnly("the DOS's COMMAND.COM under GLOS")
        lines = pre + cmds + ["VMODE", "SERSAY HX-EXIT program returned without ending the run", "UTEXIT 124"]
    elif boot == "default":
        at = [k for k, c in enumerate(cmds) if re.match(r"(?i)^\s*(C:\\TEST\\)?GLOS(\.EXE)?(\s|$)", c)]
        if not at:
            raise HostedOnly("no GLOS in it")
        starts = [cmds[k].split()[1:] for k in at]
        if len(at) > 1 and (any([f.upper() for f in s] != [f.upper() for f in starts[0]] for s in starts)
                            or "/RUN" in [f.upper() for f in starts[0]]):
            raise HostedOnly("GLOS started more than once, with other flags or /RUN")   # (a native variant's)
        flags = cmds[at[0]].split()[1:]
        up = [f.upper() for f in flags]
        if "/RUN" in up:                        # (GLOS.EXE [flags] /RUN PROGRAM [ARGS]: natively the program from GLOS's
            k = up.index("/RUN")                # shell, below)
            flags, prog = flags[:k], flags[k + 1:]
            if not prog:
                raise HostedOnly("GLOS.EXE /RUN without a program")
        if any(not f.upper().startswith(NATIVE_FLAGS) for f in flags) or "/ROUNDTRIP" in up:
            raise HostedOnly("GLOS.EXE " + " ".join(flags))
        if "GLOS" in " ".join(pre).upper() and "SET GLOS=" in " ".join(pre).upper():
            flags += [w for l in pre if l.upper().startswith("SET GLOS=") for w in l[9:].split()]
            pre = [l for l in pre if not l.upper().startswith("SET GLOS=")]
        lines = pre + cmds[:at[0]]
        if len(at) > 1:                         # (N7: GLOS started again by DOS, natively glos restart: RUN.BAT runs at
            stages = [cmds[:at[0]]] + [[c for c in cmds[at[j - 1] + 1:at[j]]  # each start, a marker in C:\OUT says
                                        if not re.match(r"(?i)^\s*(VECCHK|VMODE|SBCHK)\b", c)]  # which stage's
                                       for j in range(1, len(at))]                                 # lines are next;
            lines = pre + ["IF EXIST C:\\OUT\\N7START.%d GOTO N7S%d" % (j, j) for j in range(len(at), 1, -1)]
            for j, stage in enumerate(stages, 1):      # Agent.ssh makes the case's glos exit a glos restart but for
                lines += ([":N7S%d" % j] if j > 1 else []) + stage + (    # the last start's)
                    ["ECHO stage > C:\\OUT\\N7START.%d" % (j + 1)] if j < len(stages) else []) + ["GOTO N7END"]
            lines += [":N7END"]
            NATIVE_STARTS[name] = len(at)
        if prog:                                # (N7: /RUN's program run from GLOS's shell, its exit code said (run_code),
            # (START /WAIT: waited for to its end, as /RUN waits, though it becomes an app, which a terminal's run
            # lets go on beside: APITEST many was killed by the GLOS EXIT after it, gate 2's api-bf6-default)
            lines += ["START /WAIT " + " ".join(prog), "SERSAY HX-RUN-CODE %ERRORLEVEL%"] + cmds[at[0] + 1:] + ["GLOS EXIT"]
                                                # the lines after GLOS.EXE run there too, then GLOS's end: VECCHK,
                                                # VMODE and SBCHK then look at what GLOS's session put back)
    work = os.path.join(ROOT, "out", "native-img", name)
    os.makedirs(work, exist_ok=True)
    # (BLASTER: the hosted RUN.BAT sets it before GLOS.EXE, whose loader reads it to find the Sound Blaster; a native
    # GLOS starts before any batch file, so the same value goes where a DOS-less PC's user puts it, GLOS.CFG's
    # [sound] blaster, in the case's own GLOS.CFG or one of its own. The SET stays for DOS programs' environment.)
    blaster = [l.split("=", 1)[1].strip() for l in lines if re.match(r"(?i)^\s*SET\s+BLASTER=", l)]
    if blaster:
        own = [f for f in files if "=" in f and f.split("=", 1)[1].upper() == "/TEST/GLOS.CFG"]
        text = ""
        if own:
            src = own[0].split("=", 1)[0]
            text = open(src if os.path.isabs(src) else os.path.join(ROOT, src), newline="").read()
            files = [f for f in files if f not in own]
        if not re.search(r"(?im)^\s*blaster\s*=", text):
            text = text + ("" if not text or text.endswith("\n") else "\r\n") + "[sound]\r\nblaster = %s\r\n" % blaster[-1]
        with open(os.path.join(work, "GLOS.CFG"), "w", newline="") as f:
            f.write(text)
        files = files + [os.path.join(work, "GLOS.CFG") + "=/TEST/GLOS.CFG"]
    with open(os.path.join(work, "AUTOEXEC.BAT"), "w", newline="") as f:
        # (C:\OUT: the harness's tools keep their files there, VECCHK's saved vectors for one; Loop A's own disk has it)
        f.write("@ECHO OFF\r\nSET PATH=C:\\HX;C:\\FREEDOS\\BIN\r\nMD C:\\OUT\r\nIF EXIST C:\\RUN.BAT CALL C:\\RUN.BAT\r\n"
                + ("IF EXIST C:\\RUN.BAT C:\\HX\\UTEXIT 125\r\n" if boot == "glosshell" else ""))
    # (natively the DOS programs' mouse is GLOS's own INT 33h, kernel/vm/vmouse.c: no CuteMouse, unless
    # LOOPA_CTMOUSE=1 asks for it, to compare)
    mouse = "--mouse" in rest and rest[rest.index("--mouse") + 1] != "none" and bool(os.environ.get("LOOPA_CTMOUSE"))
    with open(os.path.join(work, "RUN.BAT"), "w", newline="") as f:
        f.write("\r\n".join(["C:", "CD \\TEST", "SERSAY HX-BOOT loop=A test=%s" % name]
                            + (["CTMOUSE"] if mouse else []) + lines) + "\r\n")      # (as run.py's RUN.BAT has it)
    put = [os.path.join(work, "AUTOEXEC.BAT") + "=\\AUTOEXEC.BAT", os.path.join(work, "RUN.BAT") + "=\\RUN.BAT"]
    if mouse:                                   # (CuteMouse, the DOS programs' mouse until GLOS's own INT 33h: run.py's)
        import importlib.util
        spec = importlib.util.spec_from_file_location("loopa_run", os.path.join(MGA, "tools/loopa/run.py"))
        loopa_run = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(loopa_run)
        put += [loopa_run.ctmouse(work) + "=\\HX\\CTMOUSE.EXE"]
    put += [os.path.join(MGA, "build/ow/dos", t) + "=\\HX\\" + t for t in HX_TOOLS]
    put += [os.path.join(WATCOM, "binw/dos4gw.exe") + "=\\HX\\DOS4GW.EXE"]
    if os.path.exists(CWSDPMI):
        put += [CWSDPMI + "=\\HX\\CWSDPMI.EXE"]
    fd = freedos_bin()
    put += [os.path.join(fd, n) + "=\\FREEDOS\\BIN\\" + n.upper() for n in sorted(os.listdir(fd))]
    has_dir = False
    for f in files:
        src, to = f.split("=", 1) if "=" in f else (f, "/TEST/" + os.path.basename(f).upper())
        if to.upper() == "/TEST/GLOS.EXE":
            continue                            # (GLOSLDR.SYS is the loader here)
        if to.replace("\\", "/")[:2].upper() == "D:":
            rest += ["--file", f]               # (onto the game's D:, which run.py makes and fills)
            continue
        has_dir = True
        put.append((src if os.path.isabs(src) else os.path.join(ROOT, src)) + "=" + to.replace("/", "\\"))
    if not has_dir:                             # (C:\TEST, RUN.BAT's folder, even with nothing of the case's in it)
        open(os.path.join(work, "EMPTY"), "w").close()
        put.append(os.path.join(work, "EMPTY") + "=\\TEST\\EMPTY")
    img = os.path.join(work, "c.img")
    # (256 MB, sparse: glwin's 45 frames of 900 KB filled the 64 MB disk native-image.sh makes by default, and Loop
    # A's own C: is 492 MB; LOOPA_NATIVE_DISK_MB another size)
    mk = subprocess.run(in_dev(["env", "GLOS_CMDLINE=" + " ".join(["\\TEST"] + flags),
                                "GLOS_DISK_MB=" + os.environ.get("LOOPA_NATIVE_DISK_MB", "256"), "sh", "tools/ndos/native-image.sh",
                                img] + put), cwd=ROOT, capture_output=True)
    if mk.returncode != 0:
        raise RuntimeError("native-image.sh for %s: %s" % (name, mk.stderr.decode("latin-1")[-300:]))
    return rest + ["--hdd", img]


def run_code(text):
    """The exit code GLOS.EXE /RUN's program ended with: hosted, GLOS's own (GLOS-EXIT code=N: GLOS leaves with it);
    natively, where GLOS stays, the shell's ERRORLEVEL after it (HX-RUN-CODE N, native_args). None if not said."""
    m = re.search(r"HX-RUN-CODE (\d+)" if NATIVE else r"GLOS-EXIT code=(\d+)", text)
    return int(m.group(1)) if m else None


def native_collect(name, img, out=None):
    """A native run's C:\\OUT (the harness's tools' and the programs' files) taken from its disk into the run's
    files\\, its PPM frames made PNGs beside them, as run.py does with the golden disk's (it takes nothing from an
    --hdd disk: a native run's pictures, HX-IMG's and a GL test's frames, were never looked at, N7 2026-11-29)."""
    import struct
    out = out or os.path.join(ROOT, "out", name)   # (the census gate's runs keep theirs elsewhere)
    files = os.path.join(out, "files")
    try:
        with open(img, "rb") as f:
            start = struct.unpack_from("<I", f.read(512), 446 + 8)[0]     # (the first partition's: GLOS's volume)
    except (OSError, struct.error):
        return
    os.makedirs(files, exist_ok=True)
    subprocess.run(in_dev(["sh", "-c", "MTOOLS_SKIP_CHECK=1 mcopy -s -n -o -i '%s@@%d' '::OUT/*' '%s/'"
                           % (img, start * 512, files)]), capture_output=True)
    for fn in os.listdir(files):                # (DOS's names, as run.py's golden disk has them: a DJGPP program's
        if re.match(r"(?i)^[^.]{1,8}(\.[^.]{1,3})?$", fn) and fn != fn.upper():   # long-name create keeps its
            os.rename(os.path.join(files, fn), os.path.join(files, fn.upper()))   # case natively, t01_0.PPM)
    sys.path.insert(0, os.path.join(MGA, "tools", "loopa"))
    import png as mga_png
    for fn in sorted(os.listdir(files)):
        if fn.upper().endswith(".PPM"):
            try:
                w, h, rgb = mga_png.read_ppm(os.path.join(files, fn))
            except ValueError:
                continue                        # (cut short: the guest stopped while writing it)
            mga_png.write_png(os.path.join(out, fn[:-4].lower() + ".png"), w, h, rgb)


def native_watch(name, proc):
    """A native run's end: nothing is under GLOS to say HX-DONE after it, so when GLOS says it has left
    (GLOS-EXIT code=N: glos exit) the PC is switched off; a code of 0 is the run's PASS."""
    out = os.path.join(ROOT, "out", name)

    def watch():
        code = None
        while proc.poll() is None:
            try:
                m = re.search(rb"GLOS-EXIT code=(\d+)", open(os.path.join(out, "serial.log"), "rb").read())
            except OSError:
                m = None
            m = [c for c in (m and re.findall(rb"GLOS-EXIT code=(\d+)", open(os.path.join(out, "serial.log"),
                                                                                  "rb").read()) or []) if c != b"200"]
            if m:                               # (code 200: glos restart, the PC starting GLOS again: not its end)
                code = int(m[0])
                time.sleep(1)
                power_off(name)
                break
            time.sleep(0.5)
        if code is not None:
            try:
                proc.wait(timeout=60)
            except subprocess.TimeoutExpired:
                pass
            try:                                # (an HX-DONE with another code than 0, a /RUN program's run's, fails it
                done = re.findall(rb"HX-DONE (\d+)", open(os.path.join(out, "serial.log"), "rb").read())  # as run.py
            except OSError:                                                                         # fails one)
                done = []
            with open(os.path.join(out, "status"), "w") as f:
                f.write("PASS" if code == 0 and all(d == b"0" for d in done) else "FAIL")
    t = threading.Thread(target=watch, daemon=True)
    t.start()
    return t


def run(name, args, background=False):
    if os.environ.get("GLOS_SET"):              # GLOS.EXE's flags for the whole run (GLOS_SET=/DIRECT: forced direct mode;
        args = ["--pre", "SET GLOS=" + os.environ["GLOS_SET"]] + args      # not as the shell, started before RUN.BAT)
    name += os.environ.get("LOOPA_SUFFIX", "")  # (tools/soak.sh: the same case several times at once, each run
    out = os.path.join(ROOT, "out", name)       # under a name and in a folder of its own)
    native = NATIVE and "--hdd" not in args
    if native:
        conv = native_args(name, args)
        if conv is None:
            native = False                      # (a reference run with no GLOS in it: on Loop A's DOS, as it is)
        else:
            args = conv
    os.makedirs(out, exist_ok=True)
    for stale in ("serial.log", "status", "result.json"):   # a background run's caller polls these
        if os.path.exists(os.path.join(out, stale)):
            os.remove(os.path.join(out, stale))
    env = dict(os.environ, MGA_DOCKER_NETWORK="host") if not IN_CONTAINER else None
    cmd = runpy_cmd() + ["--name", name, "--out", out, "--idle", "60", "--boot-grace", "60", "--timeout", "300"] + args
    memory_room()
    if background or native:
        proc = Background(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, cwd=ROOT, env=env)
        proc.run_name = name
        proc.native_starts = NATIVE_STARTS.get(name, 1) if native else 1
        proc.native_img = args[args.index("--hdd") + 1] if native else None     # (its C:\\OUT, at its end: Agent.wait)
        watcher = native_watch(name, proc) if native else None
        if background:
            return proc
        proc.wait()
        watcher.join(timeout=90)
        if native:
            native_collect(name, args[args.index("--hdd") + 1])
    else:
        subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, cwd=ROOT, env=env)
    status = open(os.path.join(out, "status")).read().strip() if os.path.exists(os.path.join(out, "status")) else "?"
    serial = open(os.path.join(out, "serial.log"), "rb").read().decode("latin-1").replace("\r", "") \
        if os.path.exists(os.path.join(out, "serial.log")) else ""
    return status, serial


def m1(profile, boot):
    name = "m1-%s-%s" % (profile, boot)
    status, serial = run(name, [
        "--machine", profile, "--boot-cfg", boot,
        "--file", "build/ow/GLOS.EXE=/TEST/GLOS.EXE", "--file", "build/kernel/GLOSK.BIN=/TEST/GLOSK.BIN",
        "--cmd", "SERSAY HX-START m1", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE /ROUNDTRIP",
        "--cmd", "VECCHK check", "--cmd", "KEYWAIT 20", "--cmd", "SERSAY HX-DONE 0",
        "--keys", "@HX-KEYWAIT ready,1:0x1c"])
    m = re.search(r"GLOS-RING0 ticks=(\d+)", serial)
    ticks = int(m.group(1)) if m else -1
    mode = re.search(r"GLOS-RING0 step=entry mode=(\w+)", serial)
    checks = {
        "ticks": abs(ticks - EXPECT) <= EXPECT * TOL,
        "exit0": "GLOS-EXIT code=0" in serial,
        "vecchk": hx_vecchk(serial),
        "keyboard": "HX-KEY scan=1c" in serial,
        "textmode": "HX-VMODE bios=03" in serial,
        "mode": bool(mode) and mode.group(1) == ("xms" if boot == "himemx" else "raw"),
        "status": status == "PASS",
    }
    bad = [k for k, v in checks.items() if not v]
    print("  %-22s %s ticks=%d mode=%s%s" % (name, "PASS" if not bad else "FAIL", ticks,
                                              mode.group(1) if mode else "?",
                                              "" if not bad else " failed: " + " ".join(bad)), flush=True)
    return not bad


HX = os.path.join(os.environ.get("MGA_CACHE", os.path.expanduser("~/.cache/mga-glide")), "glos", "hx")


def refuse():
    """GLOS refuses to start over another DPMI host and leaves the machine as it was."""
    status, serial = run("m1-refuse-dpmi", [
        "--file", "build/ow/GLOS.EXE=/TEST/GLOS.EXE", "--file", "build/kernel/GLOSK.BIN=/TEST/GLOSK.BIN",
        "--file", HX + "/HDPMI32.EXE=/HX/HDPMI32.EXE",
        "--cmd", "SERSAY HX-START refuse", "--cmd", "HDPMI32 -r", "--cmd", "VECCHK save",
        "--cmd", "C:\\TEST\\GLOS.EXE /ROUNDTRIP", "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"])
    ok = status == "PASS" and "GLOS-REFUSE reason=dpmi" in serial and hx_vecchk(serial) \
        and "GLOS-RING0" not in serial
    print("  %-22s %s" % ("m1-refuse-dpmi", "PASS" if ok else "FAIL"), flush=True)
    return ok


GLOS_FILES = ["--file", "build/ow/GLOS.EXE=/TEST/GLOS.EXE", "--file", "build/kernel/GLOSK.BIN=/TEST/GLOSK.BIN",
              "--file", "build/glos/COMMAND.COM=/TEST/COMMAND.COM"]     # (GLOS's own COMMAND.COM beside it: S4c)
GLOS_API = "%s.%s" % tuple(re.search(r"#define GLOS_%s (\d+)" % w, open(os.path.join(ROOT, "include/glos/api.h")).read()).group(1)
                           for w in ("MAJOR", "MINOR"))     # (the shell's VER says it)
GLOS_FILES_DOS = GLOS_FILES[:4]         # without it: as DOS's shell, the DOS's COMMAND.COM under GLOS (M3's way)
MGA_DOS = os.path.join(MGA, "build/ow/dos")
M2_FILES = ["--file", MGA_DOS + "/XMSINFO.COM=/HX/XMSINFO.COM", "--file", MGA_DOS + "/VBEINFO.COM=/HX/VBEINFO.COM",
            "--file", "build/ow/dos/XMSTEST.EXE=/HX/XMSTEST.EXE", "--file", "build/ow/dos/HOSTILE.EXE=/HX/HOSTILE.EXE"]
M2_BAT = ["@ECHO OFF", "SERSAY HX-M2 begin", "XMSINFO", "VBEINFO", "VMODE", "XMSTEST", "WAITSEC 2",
          "SERSAY HX-M2 waited", "KEYWAIT 20", "SERSAY HX-M2 end"]
KEY_ENTER = "@HX-KEYWAIT ready,1:0x1c"
KILL_KEYS = "1:0x1d:down,1:0x38:down,1:0x2a:down,1.3:0x01,1.6:0x2a:up,1.6:0x38:up,1.6:0x1d:up"
# The same as a person types it, a third of a second apart: in direct mode the keys wait in the keyboard,
# which drops them when the BIOS sends it an LED update (as on silicon; supervisor.md §9.7).
KILL_KEYS_SPACED = "1:0x1d:down,1.3:0x38:down,1.6:0x2a:down,1.9:0x01,2.2:0x2a:up,2.5:0x38:up,2.8:0x1d:up"
CAD_KEYS = "1:0x1d:down,1:0x38:down,1.2:0x53,1.5:0x38:up,1.5:0x1d:up"
HOSTILE = ["CLIJMP", "POPFIF", "HLTCLI", "A20OFF", "PICREMAP", "RTCWRITE", "PITPROG", "KBCRESET", "CF9RESET", "CAD",
           "PRIV"]


def batfile(name, lines):
    """A DOS batch file in out/, for --file."""
    path = os.path.join(ROOT, "out", "bat", name)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, "w", newline="").write("\r\n".join(lines) + "\r\n")
    return path


def hx_lines(serial, begin, end):
    """The HX- lines between two markers, as a sorted list."""
    a, b = serial.find(begin), serial.find(end)
    if a < 0 or b < 0:
        return None
    return sorted(l for l in serial[a:b].split("\n") if l.startswith("HX-") and not l.startswith("HX-M2 "))


def normalise(lines, raw):
    out = []
    for l in lines:
        if l.startswith("HX-XMS ") or l.startswith("HX-XMSTEST "):
            if raw:
                continue
            l = re.sub(r" (free|largest)=\d+", "", l)
        out.append(l)
    return out


def m2(profile, boot, selftest=False):
    """One profile and boot: M2.BAT natively, then under GLOS."""
    tag = "%s-%s" % (profile, boot)
    suite = "sched" if selftest else "m2"
    bat = batfile("m2-%s/M2.BAT" % tag, M2_BAT)
    common = ["--machine", profile, "--boot-cfg", boot, "--file", bat + "=/TEST/M2.BAT"] + M2_FILES + GLOS_FILES
    st0, base = run("m2-base-" + tag, common + [
        "--cmd", "SERSAY HX-START m2", "--cmd", "CALL C:\\TEST\\M2.BAT", "--cmd", "SERSAY HX-DONE 0",
        "--keys", KEY_ENTER])
    st1, glos = run(suite + "-glos-" + tag, common + [
        "--cmd", "SERSAY HX-START m2", "--cmd", "VECCHK save",
        "--cmd", "C:\\TEST\\GLOS.EXE %s/RUN %%COMSPEC%% /C C:\\TEST\\M2.BAT" % ("/SELFTEST " if selftest else ""), "--cmd", "VECCHK check",
        "--cmd", "KEYWAIT 20", "--cmd", "SERSAY HX-DONE 0", "--keys", KEY_ENTER + "," + KEY_ENTER])
    lb, lg = hx_lines(base, "HX-M2 begin", "HX-M2 end"), hx_lines(glos, "HX-M2 begin", "HX-M2 end")
    raw = boot == "default"
    same = lb is not None and lg is not None and normalise(lb, raw) == normalise(lg, raw)
    checks = {
        "base": st0 == "PASS" and lb is not None,
        "glos": st1 == "PASS" and lg is not None,
        "same-lines": same,
        "exit0": "GLOS-EXIT code=0" in glos,
        "vm": "GLOS-RING0 step=vm" in glos and "GLOS-VM leave code=0" in glos,
        "clean": "GLOS-PANIC" not in glos and "GLOS-WARN" not in glos,
        "vecchk": hx_vecchk(glos),
        "keyboard": glos.count("HX-KEY scan=1c") == 2,
        "textmode": "HX-VMODE bios=03" in glos.split("GLOS-EXIT")[-1],
    }
    info = ""
    if selftest:
        sc = re.search(r"GLOS-SCHED switches=\d+ contended_bulk=(\d+) contended_normal=(\d+)", glos)
        st = re.search(r"GLOS-SCHEDTEST wakes=(\d+) late_max=(\d+) burn=(\d+)", glos)
        lv = re.search(r"GLOS-VM leave code=\d+ ticks=(\d+)", glos)
        share = int(sc.group(1)) / max(1, int(sc.group(1)) + int(sc.group(2))) if sc else -1
        checks["sleeper"] = bool(st and lv) and int(st.group(1)) >= int(lv.group(1)) // 10 - 50 \
            and int(st.group(2)) <= 2
        checks["budget"] = 0.20 <= share <= 0.40
        info = " bulk=%.0f%%%s" % (share * 100, " late_max=" + st.group(2) if st else "")
    bad = [k for k, v in checks.items() if not v]
    if not same and lb is not None and lg is not None:
        nb, ng = normalise(lb, raw), normalise(lg, raw)
        diff = ["-" + l for l in nb if l not in ng] + ["+" + l for l in ng if l not in nb]
        bad.append("diff: " + " | ".join(diff[:8]))
    xms = [l for l in (lg or []) if l.startswith("HX-XMSTEST ")]
    return "  %-22s %s%s%s" % (suite + "-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad, xms


def hostile(profile, boot):
    tag = "%s-%s" % (profile, boot)
    lines = ["@ECHO OFF", "SERSAY HX-HOS begin"]
    keys = []
    for c in HOSTILE:
        # After each kill, the next program must get the keyboard through the BIOS.
        lines += ["HOSTILE " + c, "SERSAY HX-HOS after " + c, "KEYWAIT 10"]
        if c == "CAD":
            keys += ["@HX-HOSTILE CAD armed", CAD_KEYS, "@GLOS-RESET-REQ source=cad", KILL_KEYS]
        elif c != "PRIV":
            keys += ["@HX-HOSTILE %s armed" % c, KILL_KEYS]
        keys += [KEY_ENTER]
    lines += ["WAITSEC 1", "SERSAY HX-HOS end"]
    # Not HOSTILE.BAT: DOS looks in the current directory before PATH, so
    # "HOSTILE CLIJMP" would run the batch file again.
    bat = batfile("hostile-%s/HOSRUN.BAT" % tag, lines)
    st, serial = run("hostile-" + tag, ["--machine", profile, "--boot-cfg", boot, "--file",
                                        bat + "=/TEST/HOSRUN.BAT"] + M2_FILES + GLOS_FILES + SESS_FILES + [
        "--cmd", "SERSAY HX-START hostile", "--cmd", "VECCHK save",
        "--cmd", "C:\\TEST\\GLOS.EXE /RUN %COMSPEC% /C C:\\TEST\\HOSRUN.BAT", "--cmd", "VECCHK check",
        "--cmd", "WAITSEC 1", "--cmd", "SERSAY HX-HOS waited", "--cmd", "C:\\TEST\\TIMECHK.EXE",
        "--cmd", "KEYWAIT 20", "--cmd", "SERSAY HX-DONE 0",
        "--keys", ",".join(keys + [KEY_ENTER]), "--timeout", "900"])
    kills = [int(t) for t in re.findall(r"GLOS-KILL psp=\w+ at=\S+ ticks=(\d+)", serial)]
    leave = re.search(r"GLOS-VM leave code=\d+ ticks=(\d+)", serial)
    checks = {
        "status": st == "PASS",
        "kills": len(kills) == len(HOSTILE),
        "each": all("HX-HOS after " + c in serial for c in HOSTILE),
        "resets": all("GLOS-RESET-REQ source=" + s in serial for s in ("kbc", "cf9", "cad")),
        "a20-wrap": "HX-HOSTILE a20 wrap=1" in serial,
        "vif-stuck": serial.count("GLOS-WARN vif-stuck") >= 3,
        "priv": "GLOS-WARN v86-priv" in serial and "HX-HOSTILE survived" not in serial,
        "reasons": serial.count(" reason=hotkey") == len(HOSTILE) - 1 and " reason=priv" in serial,     # (M4e)
        "tick-alive": bool(leave and kills and int(leave.group(1)) > kills[-1] + 800),
        "exit0": "GLOS-EXIT code=0" in serial,
        "no-panic": "GLOS-PANIC" not in serial,
        "vecchk": hx_vecchk(serial),
        "bios-tick": "HX-HOS waited" in serial,
        "time": bool(re.search(r"HX-TIME rtc=\S+ dos=\S+ diff=[012] ", serial)),     # the session's end (M4e)
        "keyboard": serial.count("HX-KEY scan=1c") == len(HOSTILE) + 1,
        "textmode": "HX-VMODE bios=03" in serial,
    }
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s kills=%d%s" % ("hostile-" + tag, "PASS" if not bad else "FAIL", len(kills),
                                      "" if not bad else " failed: " + " ".join(bad)), not bad


def int2f_exit(profile, boot):
    """GLOS leaving with INT 2Fh hooked over (kernel/vm/v86.c int2f_unhook): I2FTSR, run by GLOS /RUN, hooks INT
    2Fh after GLOS and stays resident, as DOSLFN did on bench-g400 (2026-11-05, a hang). GLOS's entry in its PSP
    becomes a JMP FAR on down the chain and the PSP stays (256 bytes); then on plain DOS INT 2Fh still reaches the
    TSR and, beyond it, the XMS driver (or nothing, raw); GLOS starts again on top of the chain and leaves clean."""
    tag = "%s-%s" % (profile, boot)
    g = "C:\\TEST\\GLOS.EXE /RUN "
    st, serial = run("i2f-" + tag, ["--machine", profile, "--boot-cfg", boot] + GLOS_FILES + [
        "--file", "build/ow/dos/I2FTSR.EXE=/TEST/I2FTSR.EXE",
        "--cmd", "SERSAY HX-START i2f", "--cmd", "MEM /C > C:\\OUT\\BASE.TXT",
        "--cmd", g + "C:\\TEST\\I2FTSR.EXE", "--cmd", "C:\\TEST\\I2FTSR.EXE CHECK",
        "--cmd", "MEM /C > C:\\OUT\\AFTER.TXT", "--cmd", g + "C:\\TEST\\I2FTSR.EXE CHECK",
        "--cmd", "SERSAY HX-DONE 0"])
    p = os.path.join(ROOT, "out", "i2f-" + tag, "files", "AFTER.TXT")
    after = open(p, "rb").read().decode("latin-1") if os.path.exists(p) else ""
    own = re.search(r"^\s*GLOS\s+([\d,]+)", after, re.M)
    tsr = re.search(r"HX-I2FTSR psp=(\w+) prev=(\w+):(\w+)", serial)
    checks_ = re.findall(r"HX-I2F tsr=(\d) xms=(\w+) vec=(\w+):(\w+)", serial)
    xms = "80" if boot == "himemx" else "00"
    checks = {
        "status": st == "PASS" and serial.count("GLOS-EXIT code=0") == 2,
        "pass-through": serial.count("GLOS-VM int2f pass-through") == 1 and bool(tsr),
        "dos": len(checks_) == 2 and checks_[0][:2] == ("1", xms),
        "kept": bool(own) and int(own.group(1).replace(",", "")) in (256, 272),   # (the PSP; FreeDOS counts its MCB)
        "again": len(checks_) == 2 and checks_[1][:2] == ("1", "80"),
        "clean": "GLOS-WARN" not in serial and "GLOS-PANIC" not in serial,
    }
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("i2f-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


def mem(profile, boot):
    tag = "%s-%s" % (profile, boot)
    st, serial = run("mem-" + tag, ["--machine", profile, "--boot-cfg", boot] + GLOS_FILES + [
        "--cmd", "SERSAY HX-START mem", "--cmd", "MEM /C > C:\\OUT\\BASE.TXT",
        "--cmd", "C:\\TEST\\GLOS.EXE /RUN MEM /C > C:\\OUT\\GLOS.TXT", "--cmd", "SERSAY HX-DONE 0"])
    files = os.path.join(ROOT, "out", "mem-" + tag, "files")

    def read(n):
        p = os.path.join(files, n)
        return open(p, "rb").read().decode("latin-1") if os.path.exists(p) else ""

    def largest(t):
        m = re.search(r"Largest executable program size\s+\d+K \(([\d,]+) bytes\)", t)
        return int(m.group(1).replace(",", "")) if m else -1
    base, glos = read("BASE.TXT"), read("GLOS.TXT")
    own = re.search(r"^\s*GLOS\s+([\d,]+)", glos, re.M)
    own = int(own.group(1).replace(",", "")) if own else -1
    lb, lg = largest(base), largest(glos)
    limit = 8192 if "buffer=4112" in serial else 4096         # (P7: 8 KB with the disk cache's block buffer)
    checks = {
        "status": st == "PASS" and "GLOS-EXIT code=0" in serial,
        "resident": "GLOS-VM resident" in serial and "GLOS-WARN" not in serial,
        "own<=4K": 0 < own <= limit,
        "largest": lb > 0 and lg > 0 and lb - lg <= limit,
    }
    # Agent mode, as bench-g400 runs: MEM /C as an SSH job after the settings writer has read GLOS.CFG and written
    # it once (until 2026-10-29 it held the DOS server's 32 KB transfer buffer for good: 35 KB in MEM).
    import time
    cfg = batfile("memag-%s/GLOS.CFG" % tag, ["; jobs.py mem, agent mode", "[time]", "sntp = off"])
    agent = Agent("memag-" + tag, profile, "ne2kpci" if profile == "bf6" else "ne2k", [
        "--boot-cfg", boot, "--file", cfg + "=/TEST/GLOS.CFG", "--cmd", "SERSAY HX-START memag",
        "--cmd", "MEM /C > C:\\OUT\\BASE.TXT", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"])
    ag = ""
    try:
        if agent.listening():
            agent.ssh("glos config set time zone UTC0")       # a line added: one write
            t0 = time.time()
            while time.time() - t0 < 120 and "GLOS-CFG written" not in agent.log():
                time.sleep(1)
            agent.ssh("WAITSEC 2")                      # the stub idle once more: the buffer given back
            rc, ag, _ = agent.ssh("MEM /C")
        agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        pass
    text = agent.wait()
    abase = os.path.join(ROOT, "out", "memag-" + tag, "files", "BASE.TXT")
    abase = open(abase, "rb").read().decode("latin-1") if os.path.exists(abase) else ""
    aown = re.search(r"^\s*GLOS\s+([\d,]+)", ag, re.M)
    aown = int(aown.group(1).replace(",", "")) if aown else -1
    alb, alg = largest(abase), largest(ag)
    checks["agent-cfg"] = "GLOS-CFG loaded" in text and "GLOS-CFG written" in text
    alimit = 8192 if "buffer=4112" in text else 4096
    checks["agent-own<=4K"] = 0 < aown <= alimit
    checks["agent-largest"] = alb > 0 and alg > 0 and alb - alg <= alimit
    checks["agent-exit"] = "GLOS-EXIT code=0" in text and "GLOS-PANIC" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s glos=%d largest=%d/%d agent glos=%d largest=%d/%d%s" % (
        "mem-" + tag, "PASS" if not bad else "FAIL", own, lg, lb, aown, alg, alb,
        "" if not bad else " failed: " + " ".join(bad)), not bad



# The upper memory area (docs/upper-memory.md).
UMA_FILES = ["--file", "build/dj/UMAPROBE.EXE=/TEST/UMAPROBE.EXE", "--file", "build/ow/dos/STUBTSR.EXE=/TEST/STUBTSR.EXE",
             "--file", "build/dj/NESTRM.EXE=/TEST/NESTRM.EXE"]
UMA_CASES = [("bf6", "g200"), ("bf6", "g400"), ("bf6", "g450"), ("bf6", "vbe"), ("486dx2", "vbe"),
             ("486dx2", "g200pci"), ("486dx2", "g450pci")]


def out_file(name, f):
    p = os.path.join(ROOT, "out", name, "files", f)
    return open(p, "rb").read().decode("latin-1").replace("\r", "") if os.path.exists(p) else ""


def umaprobe(profile, card):
    """U0: UMAPROBE on plain DOS, then under GLOS /RUN: what is in C0000h-EFFFFh, which pages are free and the
    page auto would take; the two the same (GLOS maps nothing there unless asked)."""
    name = "umaprobe-%s-%s" % (profile, card)
    st, serial = run(name, ["--machine", profile, "--card", card] + GLOS_FILES + UMA_FILES + [
        "--cmd", "SERSAY HX-START umaprobe", "--cmd", "C:\\TEST\\UMAPROBE.EXE > C:\\OUT\\DOS.TXT",
        "--cmd", "C:\\TEST\\GLOS.EXE /RUN C:\\TEST\\UMAPROBE.EXE > C:\\OUT\\GLOS.TXT", "--cmd", "SERSAY HX-DONE 0",
        "--timeout", "600"])
    dos, glos = out_file(name, "DOS.TXT"), out_file(name, "GLOS.TXT")
    end = re.search(r"UMAPROBE free=(\d+) first=(\w+) auto=(\w+)", dos)
    pages = lambda t: re.findall(r"UMAPROBE page=\w+ kind=\w+.*", t)
    checks = {"status": st == "PASS" and "GLOS-EXIT code=0" in serial, "probe": bool(end),
              "same": bool(end) and pages(dos) == pages(glos) and end.group(0) in glos}
    bad = [k for k, v in checks.items() if not v]
    return "  %-24s %s %s%s" % (name, "PASS" if not bad else "FAIL", end.group(0)[9:] if end else "",
                                "" if not bad else " failed: " + " ".join(bad)), not bad


def mempage(profile, boot):
    """U1, U2: the stub in a page of upper memory. Under /RUN with /STUBPAGE=AUTO, the cache off and on: the page
    UMAPROBE's rule picks, MEM /C with GLOS at 1 KB or less (5 KB with the block buffer) and the largest program
    within the same of plain DOS; the way out through the copy-down (stub-down), VECCHK clean, MEM as before.
    In agent mode ([memory] stub_page = auto): MEM /C as a job; STUBTSR after GLOS's block, so that the copy-down
    takes a block anywhere (AH=48h); then, GLOS started again, STUBTSR ALL holding DOS's memory: glos exit refused
    and GLOS still answering, then, the memory back, glos exit.
    U3: the DPMI host's real-mode stacks in pages of GLOS's (rm-stacks, two slots, a 4 KB page each): NESTRM three levels deep, the
    first two levels on the page's slots and the third on its own memory, then one level on a slot again."""
    import time
    tag = "%s-%s" % (profile, boot)
    g = "C:\\TEST\\GLOS.EXE /STUBPAGE=AUTO "
    nest = batfile("mempage-%s/NEST.BAT" % tag, ["@ECHO OFF", "C:\\TEST\\NESTRM.EXE 3 > C:\\OUT\\NEST1.TXT",
                                                 "C:\\TEST\\NESTRM.EXE 1 > C:\\OUT\\NEST2.TXT"])
    st, serial = run("mempage-" + tag, ["--machine", profile, "--boot-cfg", boot] + GLOS_FILES + UMA_FILES + [
        "--file", nest + "=/TEST/NEST.BAT",
        "--cmd", "SERSAY HX-START mempage", "--cmd", "C:\\TEST\\UMAPROBE.EXE > C:\\OUT\\UMA.TXT",
        "--cmd", "VECCHK save", "--cmd", "MEM /C > C:\\OUT\\BASE.TXT",
        "--cmd", g + "/CACHE=OFF /RUN MEM /C > C:\\OUT\\OFF.TXT", "--cmd", "VECCHK check",
        "--cmd", "MEM /C > C:\\OUT\\AFTER1.TXT",
        "--cmd", g + "/CACHE=ON /RUN MEM /C > C:\\OUT\\ON.TXT", "--cmd", "VECCHK check",
        "--cmd", "MEM /C > C:\\OUT\\AFTER2.TXT",
        "--cmd", g + "/RUN %COMSPEC% /C C:\\TEST\\NEST.BAT", "--cmd", "VECCHK check",
        "--cmd", "SERSAY HX-DONE 0", "--timeout", "1200"])
    f = lambda n: out_file("mempage-" + tag, n)

    def largest(t):
        m = re.search(r"Largest executable program size\s+\d+K \(([\d,]+) bytes\)", t)
        return int(m.group(1).replace(",", "")) if m else -1

    def own(t, name="GLOS"):
        m = re.search(r"^\s*%s\s+([\d,]+)" % name, t, re.M)
        return int(m.group(1).replace(",", "")) if m else -1

    def free(t):
        m = re.search(r"^\s*Free\s+([\d,]+)", t, re.M)
        return int(m.group(1).replace(",", "")) if m else -1
    auto = re.search(r"UMAPROBE free=\d+ first=\w+ auto=(\w+)", f("UMA.TXT"))
    res = re.findall(r"GLOS-VM resident psp=(\w+) stub=\d+ freed=\d+ page=(\w+)( buffer=4112)?", serial)
    base = largest(f("BASE.TXT"))
    starts = re.findall(r"GLOS-DPMI start .*? level=(\d+) .*? rm=(\w+)", serial)
    nested = re.findall(r"HX-NESTRM depth=(\d+) version=(-?\d+)", f("NEST1.TXT") + f("NEST2.TXT"))
    checks = {
        "status": st == "PASS" and serial.count("GLOS-EXIT code=0") == 3,
        "page": len(res) == 3 and bool(auto) and all(r[1].lower() == auto.group(1).lower() for r in res),
        "rm-stacks": len(re.findall(r"GLOS-VM rm-stacks pages=[0-9a-f]+,[0-9a-f]+ slots=2", serial)) == 3,
        "rm-slots": starts == [("1", "page"), ("2", "page"), ("3", "own"), ("1", "page")],
        "nestrm": [d for d, v in nested] == ["1", "2", "3", "1"] and all(int(v) > 0 for d, v in nested),
        "own": 0 < own(f("OFF.TXT")) <= 1024 and 0 < own(f("ON.TXT")) <= 5120,
        "largest": base > 0 and 0 <= base - largest(f("OFF.TXT")) <= 1024 and 0 <= base - largest(f("ON.TXT")) <= 5120,
        "down": serial.count("GLOS-VM stub-down") == 3,
        "after": base > 0 and largest(f("AFTER1.TXT")) == base and largest(f("AFTER2.TXT")) == base,
        "vecchk": serial.count("HX-VECCHK ok") == 3,
        "clean": "GLOS-WARN" not in serial and "GLOS-PANIC" not in serial and "refused" not in serial,
    }
    cfg = batfile("mempage-ag-%s/GLOS.CFG" % tag, ["; jobs.py mem-page, agent mode", "[time]", "sntp = off",
                                                  "[memory]", "stub_page = auto"])
    agent = Agent("mempage-ag-" + tag, profile, "ne2kpci" if profile == "bf6" else "ne2k", [
        "--boot-cfg", boot, "--file", cfg + "=/TEST/GLOS.CFG"] + UMA_FILES + [
        "--cmd", "SERSAY HX-START mempage-ag", "--cmd", "VECCHK save", "--cmd", "MEM /C > C:\\OUT\\BASE.TXT",
        "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "VECCHK check", "--cmd", "MEM /C > C:\\OUT\\AFTER.TXT",
        "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"], timeout=1200)
    ag, tsr, ver, refused = "", "", "", False

    def until(what, limit):
        t0 = time.time()
        while time.time() - t0 < limit and what not in agent.log():
            time.sleep(1)
        return what in agent.log()
    try:
        if agent.listening():
            _, ag, _ = agent.ssh("MEM /C")
            agent.ssh("C:\\TEST\\STUBTSR.EXE")
            agent.ssh("glos exit")
            if agent.listening(after="GLOS-EXIT code=0"):
                _, tsr, _ = agent.ssh("C:\\TEST\\STUBTSR.EXE ALL 60")
                agent.ssh("glos exit")
                refused = until("GLOS-EXIT refused", 60)
                rc, ver, _ = agent.ssh("glos ver")
                ver = ver if rc == 0 else ""
                until("HX-STUBTSR freed", 300)
                agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        pass
    text = agent.wait()
    ares = re.findall(r"GLOS-VM resident psp=(\w+) stub=\d+ freed=\d+ page=(\w+)( buffer=4112)?", text)
    downs = re.findall(r"GLOS-VM stub-down seg=(\w+)", text)
    abase = largest(out_file("mempage-ag-" + tag, "BASE.TXT"))
    alimit = 5120 if ares and ares[0][2] else 1024
    other = re.search(r"HX-STUBTSR psp=\w+ kept=\d+ other=(\d+)", tsr)
    checks["ag-page"] = len(ares) == 2 and all(r[1] != "none" for r in ares)
    checks["ag-own"] = 0 < own(ag) <= alimit
    checks["ag-largest"] = abase > 0 and 0 <= abase - largest(ag) <= alimit
    checks["ag-48h"] = len(downs) >= 1 and len(ares) >= 1 and \
        int(downs[0], 16) != int(ares[0][0], 16) + 0x10 + (0x101 if ares[0][2] else 0)
    checks["ag-refused"] = refused and bool(other) and int(other.group(1)) < 2744 and bool(ver.startswith("GLOS "))
    checks["ag-exit"] = len(downs) == 2 and text.count("GLOS-EXIT code=0") == 2 and text.count("HX-VECCHK ok") == 2
    # (the first STUBTSR stays, where the first GLOS was: free memory is DOS's before less its block, in two
    # pieces, and no block is GLOS's)
    after, before = out_file("mempage-ag-" + tag, "AFTER.TXT"), out_file("mempage-ag-" + tag, "BASE.TXT")
    checks["ag-after"] = free(before) > 0 and free(before) - free(after) == own(after, "STUBTSR") and own(after) < 0
    checks["ag-clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s page=%s glos=%d/%d agent glos=%d%s" % (
        "mempage-" + tag, "PASS" if not bad else "FAIL", res[0][1] if res else "?", own(f("OFF.TXT")),
        own(f("ON.TXT")), own(ag), "" if not bad else " failed: " + " ".join(bad)), not bad


UMB_FILES = ["--file", os.path.join(MGA, "build/ow/dos/UMBINFO.COM") + "=/HX/UMBINFO.COM"]


def umb(profile, boot):
    """B1 (docs/upper-memory.md): GLOS among UMBs DOS has from the chipset's shadow RAM (MGA-Glide's umbpci boot:
    HIMEMX, UMBPCI.SYS, DOS=HIGH,UMB; the bf6's 440BX). A TSR loaded high first (STUBTSR), then: GLOS loaded high
    (LH GLOS.EXE: its PSP, stub and the disk cache's block buffer in a UMB) under MEM /C and under DSKTORT, which
    reads and writes the scratch disk through that buffer; GLOS low with the cache on, and plain DOS, for DSKTORT's
    digest; GLOS with /STUBPAGE=AUTO, which leaves the UMBs alone (they read as RAM: no page qualifies). Every run
    ends clean, VECCHK each time, and the UMBs at the end as the TSR left them."""
    tag = "%s-%s" % (profile, boot)
    t = "C:\\TEST\\DSKTORT.EXE 81 1 600 170"
    g = "C:\\TEST\\GLOS.EXE "
    st, serial = run("umb-" + tag, ["--machine", profile, "--boot-cfg", boot, "--scratch-hdd", "64", "--timeout",
                                    "1800", "--idle", "600"] + GLOS_FILES + UMA_FILES + CACHE_FILES + UMB_FILES + [
        "--cmd", "SERSAY HX-START umb", "--cmd", "UMBINFO",
        "--cmd", "LH C:\\TEST\\STUBTSR.EXE > C:\\OUT\\TSR.TXT", "--cmd", "UMBINFO", "--cmd", "VECCHK save",
        "--cmd", t + " > C:\\OUT\\P.TXT",
        "--cmd", "LH " + g + "/CACHE=ON /RUN MEM /C > C:\\OUT\\LH.TXT", "--cmd", "VECCHK check",
        "--cmd", "LH " + g + "/CACHE=ON /RUN " + t + " > C:\\OUT\\LHT.TXT", "--cmd", "VECCHK check",
        "--cmd", g + "/CACHE=ON /RUN " + t + " > C:\\OUT\\LOWT.TXT", "--cmd", "VECCHK check",
        "--cmd", g + "/STUBPAGE=AUTO /RUN MEM /C > C:\\OUT\\PAGE.TXT", "--cmd", "VECCHK check",
        "--cmd", "C:\\TEST\\UMAPROBE.EXE > C:\\OUT\\UMA.TXT", "--cmd", "UMBINFO", "--cmd", "SERSAY HX-DONE 0"])
    f = lambda n: out_file("umb-" + tag, n)

    def row(text, name="GLOS"):                 # MEM /C: total, conventional, upper
        m = re.search(r"^\s*%s\s+([\d,]+)\s+\(\s*\d+K\)\s+([\d,]+)\s+\(\s*\d+K\)\s+([\d,]+)" % name, text, re.M)
        return tuple(int(x.replace(",", "")) for x in m.groups()) if m else None

    def tort(text):
        m = re.search(r"DSKTORT ops=(\d+) bad=(\d+) pio=(\d+) files=(\d+) cross=(\w+) digest=(\w+) ok=(\d)", text)
        return m.groups() if m else None
    umbs = [dict(kv.split("=") for kv in line.split()[1:]) for line in re.findall(r"^HX-UMB .*$", serial, re.M)]
    tsr = re.search(r"HX-STUBTSR psp=(\w+)", f("TSR.TXT") + serial)
    res = re.findall(r"GLOS-VM resident psp=(\w+) stub=\d+ freed=\d+ page=(\w+)( buffer=4112)?", serial)
    tr = {k: tort(f(k + ".TXT")) for k in ("P", "LHT", "LOWT")}
    ends = re.findall(r"GLOS-CACHE end mode=(\w+) hits=(\d+) .* mismatches=(\d+)", serial)
    lh = row(f("LH.TXT"))
    auto = re.search(r"UMAPROBE free=\d+ first=\w+ auto=(\w+)", f("UMA.TXT"))
    checks = {
        "status": st == "PASS" and serial.count("GLOS-EXIT code=0") == 4,
        "umbs": len(umbs) == 3 and int(umbs[0].get("free", "0")) > 32768,
        "tsr-high": bool(tsr) and int(tsr.group(1), 16) >= 0xA000 and len(umbs) == 3
        and int(umbs[1]["free"]) < int(umbs[0]["free"]),
        "lh": len(res) == 4 and int(res[0][0], 16) >= 0xA000 and int(res[1][0], 16) >= 0xA000 and res[0][2] != ""
        and bool(lh) and lh[1] == 0 and lh[2] > 0,
        "low": len(res) == 4 and int(res[2][0], 16) < 0xA000,
        "tort": all(v and v[6] == "1" and v[4] == "ok" for v in tr.values()) and len({v[5] for v in tr.values() if v}) == 1,
        "tort-cache": len(ends) == 4 and all(e[0] == "on" and e[2] == "0" for e in ends)     # (on in every run;
        and int(ends[1][1]) > 0 and int(ends[2][1]) > 0,                                 #  hits under DSKTORT)
        "page": len(res) == 4 and res[3][1] == "none" and bool(auto) and auto.group(1) == "none",
        # (as the TSR left them, but for free neighbours DOS has joined since: an arena header back each time)
        "umbs-after": len(umbs) == 3 and int(umbs[2]["blocks"]) <= int(umbs[1]["blocks"])
        and int(umbs[2]["free"]) - int(umbs[1]["free"]) == 16 * (int(umbs[1]["blocks"]) - int(umbs[2]["blocks"])),
        "vecchk": serial.count("HX-VECCHK ok") == 4,
        "clean": "GLOS-WARN" not in serial and "GLOS-PANIC" not in serial,
    }
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s umb=%s lh=%s glos=%s" % (
        "umb-" + tag, "PASS" if not bad else "FAIL", umbs[0].get("free", "?") if umbs else "?",
        res[0][0] if res else "?", "/".join(str(x) for x in lh) if lh else "?") \
        + ("" if not bad else " failed: " + " ".join(bad)), not bad


CACHE_FILES = ["--file", "build/dj/DSKTORT.EXE=/TEST/DSKTORT.EXE", "--file", "build/dj/DISKRD.EXE=/TEST/DISKRD.EXE",
               "--file", "build/dj/LAZYCHK.EXE=/TEST/LAZYCHK.EXE", "--file", "build/ow/dos/XMSBIG.EXE=/TEST/XMSBIG.EXE"]


def cache(profile, boot):
    """The disk cache (docs/disk-cache.md C3), on a blank scratch disk (MGA-Glide run.py --scratch-hdd):
    DSKTORT (random reads and writes by CHS and LBA, from V86 code and from protected mode, sectors written
    through the IDE ports behind the BIOS's back, DOS files, a C: file read raw through FAT16) under plain
    DOS and under GLOS with the cache off, on and verifying: every run right, the same digest of what each call
    returned, no mismatch; again with a 1 MB cache (evictions); the cache filled, then LAZYCHK (DPMI memory
    touched page by page) and XMSBIG (XMS's largest block, a run) get their memory back from it; a direct-mode
    session (its ports untrapped) bypasses it and drops it at its end; P7 with the cache on (8 KB); in agent
    mode glos cache, glos stat and glos mem, and the mode changed live by glos config; and with [cache] driver =
    glos (docs/v1/native-dos.md, N1c) GLOS's own IDE driver in the BIOS's place: DSKTORT again, on and
    verifying (every hit read again from the BIOS and compared), and with glos-read (its reads, the BIOS's
    writes) verifying, each with the digest plain DOS gives."""
    import json
    import time
    tag = "%s-%s" % (profile, boot)
    ops = 2000 if profile == "bf6" else 600
    t = "C:\\TEST\\DSKTORT.EXE 81 %d %d 170"
    g = "C:\\TEST\\GLOS.EXE "
    common = ["--machine", profile, "--boot-cfg", boot, "--scratch-hdd", "64", "--timeout", "2400", "--idle", "900"] \
        + GLOS_FILES + CACHE_FILES
    checks = {}

    def files(name):
        d = os.path.join(ROOT, "out", name, "files")
        return {f: open(os.path.join(d, f), "rb").read().decode("latin-1").replace("\r", "")
                for f in (os.listdir(d) if os.path.isdir(d) else [])}

    def tort(text):
        m = re.search(r"DSKTORT ops=(\d+) bad=(\d+) pio=(\d+) files=(\d+) cross=(\w+) digest=(\w+) ok=(\d)", text)
        return m.groups() if m else None

    if NATIVE:
        # (N7: natively no DOS runs between GLOS's starts and no BIOS disk path stands beside GLOS's own: one boot
        # takes the cache through its modes live, [cache] enabled by the shell's CONFIG SET, against a plain DOS
        # run's digest; a 1 MB cache the same; memory given back to LAZYCHK and XMSBIG. [cache] driver = glos and
        # P7's MEM /C beside DOS's are hosted mode's alone. GLOS ends by its last line's /RUN: native_args.)
        end = g + "/RUN C:\\HX\\SERSAY.COM HX-CACHE-DONE"
        run("cache-plain-" + tag, common + ["--cmd", (t % (1, ops)) + " > C:\\OUT\\P.TXT", "--cmd", "SERSAY HX-DONE 0"])
        r = {"P": tort(files("cache-plain-" + tag).get("P.TXT", ""))}
        st, serial = run("cache-tort-" + tag, common + [
            "--cmd", "CONFIG set cache enabled off", "--cmd", (t % (1, ops)) + " > C:\\OUT\\OFF.TXT",
            "--cmd", "CONFIG set cache enabled on", "--cmd", (t % (1, ops)) + " > C:\\OUT\\ON.TXT",
            "--cmd", "CONFIG set cache enabled verify", "--cmd", (t % (1, ops)) + " > C:\\OUT\\VER.TXT", "--cmd", end])
        f = files("cache-tort-" + tag)
        r.update({k: tort(f.get(k + ".TXT", "")) for k in ("OFF", "ON", "VER")})
        e = re.search(r"GLOS-CACHE end mode=(\w+) hits=(\d+) .* mismatches=(\d+)", serial)
        checks["tort"] = st == "PASS" and all(v and v[6] == "1" and v[4] == "ok" for v in r.values())
        checks["digest"] = all(r.values()) and len({v[5] for v in r.values()}) == 1
        checks["tort-cache"] = bool(e) and e.group(1) == "verify" and int(e.group(2)) > 0 and e.group(3) == "0"
        checks["tort-clean"] = "GLOS-PANIC" not in serial and "GLOS-WARN" not in serial
        cfg = batfile("cache-mem-%s/GLOS.CFG" % tag, ["; jobs.py cache", "[cache]", "size = 1"])
        st2, s2 = run("cache-small-" + tag, common + ["--file", cfg + "=/TEST/GLOS.CFG",
            "--cmd", "CONFIG set cache enabled on", "--cmd", ("C:\\TEST\\DSKTORT.EXE 81 2 %d 0" % ops) + " > C:\\OUT\\SM.TXT",
            "--cmd", "CONFIG set cache enabled off",
            "--cmd", ("C:\\TEST\\DSKTORT.EXE 81 2 %d 0" % ops) + " > C:\\OUT\\SMOFF.TXT", "--cmd", end])
        f2 = files("cache-small-" + tag)
        a, b = tort(f2.get("SM.TXT", "")), tort(f2.get("SMOFF.TXT", ""))
        e2 = re.search(r"GLOS-CACHE end mode=\w+ .* kb=(\d+)", s2)
        checks["small"] = st2 == "PASS" and bool(a and b) and a[6] == "1" and b[6] == "1" and a[5] == b[5] \
            and bool(e2) and int(e2.group(1)) <= 1024 and "kb_max=1024" in s2
        fill = batfile("cache-mem-%s/FILL.BAT" % tag, ["@ECHO OFF"] + [
            "C:\\TEST\\DISKRD.EXE C:\\TEST\\GLOSK.BIN %d > C:\\OUT\\R%d.TXT" % (lba, i)
            for i, lba in enumerate((0, 32768, 65536))] + ["C:\\TEST\\LAZYCHK.EXE", "C:\\TEST\\XMSBIG.EXE"])
        st3, s3 = run("cache-mem-" + tag, common + ["--file", fill + "=/TEST/FILL.BAT",
            "--cmd", "CONFIG set cache enabled on", "--cmd", "CALL C:\\TEST\\FILL.BAT", "--cmd", end])
        m = re.search(r"HX-LAZY largest=(\d+) first=(\d) second=(\d) zero=(\d) kept=(\d) huge=(\d)", s3)
        x = re.search(r"HX-XMSBIG largest=(\d+) total=(\d+) alloc=(\S+) moved=(\w+)", s3)
        e3 = re.search(r"GLOS-CACHE end mode=\w+ .* reclaims=(\d+) mismatches=0", s3)
        checks["memory"] = st3 == "PASS" and bool(m) and m.groups()[1:] == ("1", "1", "1", "1", "0") \
            and int(m.group(1)) > 32768 and bool(x) and x.group(3) == "ok" and x.group(4) == "ok" \
            and bool(e3) and int(e3.group(1)) > 0 and "GLOS-PANIC" not in s3
    else:
        # Four ways, one seed: plain DOS, GLOS with the cache off, on, verifying.
        st, serial = run("cache-tort-" + tag, common + [
            "--cmd", "VECCHK save", "--cmd", (t % (1, ops)) + " > C:\\OUT\\P.TXT",
            "--cmd", g + "/CACHE=OFF /RUN " + (t % (1, ops)) + " > C:\\OUT\\OFF.TXT",
            "--cmd", g + "/CACHE=ON /RUN " + (t % (1, ops)) + " > C:\\OUT\\ON.TXT",
            "--cmd", g + "/CACHE=VERIFY /RUN " + (t % (1, ops)) + " > C:\\OUT\\VER.TXT",
            "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"])
        f = files("cache-tort-" + tag)
        r = {k: tort(f.get(k + ".TXT", "")) for k in ("P", "OFF", "ON", "VER")}
        ends = re.findall(r"GLOS-CACHE end mode=(\w+) hits=(\d+) .* drops=(\d+) reclaims=\d+ mismatches=(\d+)", serial)
        checks["tort"] = st == "PASS" and all(v and v[6] == "1" and v[4] == "ok" for v in r.values())
        checks["digest"] = all(r.values()) and len({v[5] for v in r.values()}) == 1
        checks["tort-cache"] = [e[0] for e in ends] == ["on", "verify"] and all(int(e[1]) > 0 and int(e[2]) > 0
                                                                                and e[3] == "0" for e in ends)
        checks["tort-clean"] = serial.count("GLOS-EXIT code=0") == 3 and "GLOS-PANIC" not in serial \
            and "GLOS-WARN" not in serial and hx_vecchk(serial)

        # A 1 MB cache: blocks evicted all the time, nothing wrong; then the cache filled, and given back.
        cfg = batfile("cache-mem-%s/GLOS.CFG" % tag, ["; jobs.py cache", "[cache]", "size = 1"])
        st2, s2 = run("cache-small-" + tag, common + ["--file", cfg + "=/TEST/GLOS.CFG",
            "--cmd", g + "/CACHE=ON /RUN " + ("C:\\TEST\\DSKTORT.EXE 81 2 %d 0" % ops) + " > C:\\OUT\\SM.TXT",
            "--cmd", "DEL C:\\TEST\\GLOS.CFG",
            "--cmd", g + "/CACHE=OFF /RUN " + ("C:\\TEST\\DSKTORT.EXE 81 2 %d 0" % ops) + " > C:\\OUT\\SMOFF.TXT",
            "--cmd", "SERSAY HX-DONE 0"])
        f2 = files("cache-small-" + tag)
        a, b = tort(f2.get("SM.TXT", "")), tort(f2.get("SMOFF.TXT", ""))
        e2 = re.search(r"GLOS-CACHE end mode=on .* kb=(\d+)", s2)
        checks["small"] = st2 == "PASS" and bool(a and b) and a[6] == "1" and b[6] == "1" and a[5] == b[5] \
            and bool(e2) and int(e2.group(1)) <= 1024 and "kb_max=1024" in s2
        fill = batfile("cache-mem-%s/FILL.BAT" % tag, ["@ECHO OFF"] + [
            "C:\\TEST\\DISKRD.EXE C:\\TEST\\GLOSK.BIN %d > C:\\OUT\\R%d.TXT" % (lba, i)
            for i, lba in enumerate((0, 32768, 65536))] + ["C:\\TEST\\LAZYCHK.EXE", "C:\\TEST\\XMSBIG.EXE"])
        st3, s3 = run("cache-mem-" + tag, common + ["--file", fill + "=/TEST/FILL.BAT",
            "--cmd", g + "/CACHE=ON /RUN %COMSPEC% /C C:\\TEST\\FILL.BAT", "--cmd", "SERSAY HX-DONE 0"])
        m = re.search(r"HX-LAZY largest=(\d+) first=(\d) second=(\d) zero=(\d) kept=(\d) huge=(\d)", s3)
        x = re.search(r"HX-XMSBIG largest=(\d+) total=(\d+) alloc=(\S+) moved=(\w+)", s3)
        e3 = re.search(r"GLOS-CACHE end mode=on .* reclaims=(\d+) mismatches=0", s3)
        checks["memory"] = st3 == "PASS" and bool(m) and m.groups()[1:] == ("1", "1", "1", "1", "0") \
            and int(m.group(1)) > 32768 and bool(x) and x.group(3) == "ok" and x.group(4) == "ok" \
            and bool(e3) and int(e3.group(1)) > 0 and "GLOS-PANIC" not in s3

        # GLOS's own IDE driver in the BIOS's place: the scratch disk matched, the same digest as plain DOS, nothing
        # wrong, no mismatch when the BIOS reads the hits again.
        icfg = batfile("cache-ide-%s/GLOS.CFG" % tag, ["; jobs.py cache", "[cache]", "driver = glos"])
        st6, s6 = run("cache-ide-" + tag, common + ["--file", icfg + "=/TEST/GLOS.CFG",
            "--cmd", g + "/CACHE=ON /RUN " + (t % (1, ops)) + " > C:\\OUT\\ION.TXT",
            "--cmd", g + "/CACHE=VERIFY /RUN " + (t % (1, ops)) + " > C:\\OUT\\IVER.TXT",
            "--cmd", "SERSAY HX-DONE 0"])
        rcfg = batfile("cache-ider-%s/GLOS.CFG" % tag, ["; jobs.py cache", "[cache]", "driver = glos-read"])
        st7, s7 = run("cache-ider-" + tag, common + ["--file", rcfg + "=/TEST/GLOS.CFG",
            "--cmd", g + "/CACHE=VERIFY /RUN " + (t % (1, ops)) + " > C:\\OUT\\IRD.TXT", "--cmd", "SERSAY HX-DONE 0"])
        i_rd = tort(files("cache-ider-" + tag).get("IRD.TXT", ""))
        f6 = files("cache-ide-" + tag)
        i_on, i_ver = tort(f6.get("ION.TXT", "")), tort(f6.get("IVER.TXT", ""))
        ends6 = re.findall(r"GLOS-CACHE end mode=(\w+) hits=(\d+) .* mismatches=(\d+)", s6)
        checks["ide"] = st6 == "PASS" and all(v and v[6] == "1" and v[4] == "ok" for v in (i_on, i_ver)) \
            and bool(r.get("P")) and i_on[5] == r["P"][5] == i_ver[5] \
            and s6.count("GLOS-IDE dl=81 driver=glos") == 2 and [e[0] for e in ends6] == ["on", "verify"] \
            and all(e[2] == "0" for e in ends6) and "GLOS-IDE error" not in s6 and "GLOS-PANIC" not in s6 \
            and st7 == "PASS" and bool(i_rd) and i_rd[6] == "1" and i_rd[5] == r["P"][5] \
            and "GLOS-IDE dl=81 driver=glos-read" in s7 and " mismatches=0" in s7 and "GLOS-IDE error" not in s7

    # A direct-mode session: the cache stands aside, and drops everything when it ends.
    dcfg = batfile("cache-direct-%s/GLOS.CFG" % tag, ["; jobs.py cache", "[cache]", "enabled = on",
                                                      "[program DSKTORT.EXE]", "direct = 1"])
    st4, s4 = run("cache-direct-" + tag, common + ["--file", dcfg + "=/TEST/GLOS.CFG",
        "--cmd", g + "/RUN " + ("C:\\TEST\\DSKTORT.EXE 81 3 %d 170" % (ops // 4)) + " > C:\\OUT\\D.TXT",
        "--cmd", "SERSAY HX-DONE 0"])
    d = tort(files("cache-direct-" + tag).get("D.TXT", ""))
    checks["direct"] = st4 == "PASS" and bool(d) and d[6] == "1" and "GLOS-CACHE drop reason=direct" in s4 \
        and "GLOS-CACHE start mode=on" in s4

    if not NATIVE:
        # P7 with the cache on: GLOS's own memory, block buffer included, 8 KB or less.
        st5, s5 = run("cache-p7-" + tag, ["--machine", profile, "--boot-cfg", boot] + GLOS_FILES + [
            "--cmd", "MEM /C > C:\\OUT\\BASE.TXT", "--cmd", g + "/CACHE=ON /RUN MEM /C > C:\\OUT\\GLOS.TXT",
            "--cmd", "SERSAY HX-DONE 0"])
        f5 = files("cache-p7-" + tag)
        own = re.search(r"^\s*GLOS\s+([\d,]+)", f5.get("GLOS.TXT", ""), re.M)
        own = int(own.group(1).replace(",", "")) if own else -1

        def largest(text):
            q = re.search(r"Largest executable program size\s+\d+K \(([\d,]+) bytes\)", text)
            return int(q.group(1).replace(",", "")) if q else -1
        lb, lg = largest(f5.get("BASE.TXT", "")), largest(f5.get("GLOS.TXT", ""))
        checks["p7"] = st5 == "PASS" and 4096 < own <= 8192 and lb > 0 and lg > 0 and lb - lg <= 8192 \
            and "buffer=4112" in s5

    # Agent mode: the commands, and the mode changed live.
    acfg = batfile("cache-agent-%s/GLOS.CFG" % tag, ["; jobs.py cache", "[cache]", "enabled = on", "[time]",
                                                     "sntp = off"])
    agent = Agent("cache-agent-" + tag, profile, "ne2kpci" if profile == "bf6" else "ne2k", [
        "--boot-cfg", boot, "--scratch-hdd", "64", "--file", acfg + "=/TEST/GLOS.CFG"] + CACHE_FILES + [
        "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1500)

    def js():
        rc, out, _ = agent.ssh("glos cache")
        try:
            return json.loads(out) if rc == 0 else {}
        except ValueError:
            return {}
    try:
        if agent.listening():
            j0 = js()
            agent.ssh("C:\\TEST\\DISKRD.EXE C:\\TEST\\GLOSK.BIN 0")
            agent.ssh("C:\\TEST\\DISKRD.EXE C:\\TEST\\GLOSK.BIN 0")
            j1 = js()
            rc, st_out, _ = agent.ssh("glos stat")
            rc2, mem_out, _ = agent.ssh("glos mem")
            checks["agent-on"] = j0.get("mode") == "on" and j0.get("buffer") == 4096 and j1.get("hits", 0) > 0 \
                and json.loads(st_out)["mem"]["cache_kb"] > 0 and re.search(r"\ncache kb=[1-9]", mem_out) is not None
            agent.ssh("glos config set cache enabled verify")
            agent.ssh("C:\\TEST\\DISKRD.EXE C:\\TEST\\GLOSK.BIN 0")
            j2 = js()
            agent.ssh("glos config set cache enabled count")
            agent.ssh("C:\\TEST\\DISKRD.EXE C:\\TEST\\GLOSK.BIN 0")
            rc, lbas, _ = agent.ssh("glos cache lbas")
            agent.ssh("glos config set cache enabled off")
            j3 = js()
            agent.ssh("glos config set cache enabled on")
            rc4, _, _ = agent.ssh("glos cache drop")
            j4 = js()
            rc5, mem7, _ = agent.ssh("MEM /C")
            own7 = re.search(r"^\s*GLOS\s+([\d,]+)", mem7, re.M)
            checks["agent-modes"] = j2.get("mode") == "verify" and j2.get("mismatches") == 0 \
                and re.match(r"sectors=[1-9]\d* distinct=[1-9]", lbas) is not None and j3.get("mode") == "off" \
                and rc4 == 0 and j4.get("mode") == "on" and j4.get("blocks") == 0
            if not NATIVE:                      # (P7 is DOS's MEM /C beside GLOS: hosted mode's)
                checks["agent-p7"] = bool(own7) and int(own7.group(1).replace(",", "")) <= 8192
        agent.ssh("glos exit")
    except (subprocess.TimeoutExpired, KeyError, ValueError):
        checks["agent"] = False
    text = agent.wait()
    checks["agent-clean"] = "GLOS-EXIT code=0" in text and "GLOS-PANIC" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s digest=%s ops=%d%s" % ("cache-" + tag, "PASS" if not bad else "FAIL",
                                             r["ON"][5] if r.get("ON") else "-", ops,
                                             "" if not bad else " failed: " + " ".join(bad)), not bad

SHCON = ["@ECHO OFF", "SERSAY HX-SHELL console var=%GLOSVAR% comspec=%COMSPEC%", "MEM /C > C:\\OUT\\SHELL.TXT",
         "SERSAY HX-DONE 0", "UTEXIT 0"]


def shell(profile, boot):
    """boot is the RAM configuration: default or himemx; the boot floppy is glosshell(-himemx)."""
    tag = "%s-%s" % (profile, boot)
    cfg_boot = "glosshell" + ("-himemx" if boot == "himemx" else "")
    con = batfile("shell-%s/SHCON.BAT" % tag, SHCON)
    cfg = batfile("shell-%s/GLOS.CFG" % tag, ["; GLOS as the shell, for jobs.py shell", "[shell]",
                                               "console = C:\\TEST\\SHCON.BAT"])
    st, serial = run("shell-" + tag, ["--machine", profile, "--boot-cfg", cfg_boot] + GLOS_FILES_DOS + [
        "--file", con + "=/TEST/SHCON.BAT", "--file", cfg + "=/TEST/GLOS.CFG",
        "--cmd", "SERSAY HX-START shell", "--cmd", "SET GLOSVAR=from-autoexec",
        "--cmd", "SERSAY HX-SHELL autoexec comspec=%COMSPEC%", "--cmd", "EXIT"])
    text = ""
    p = os.path.join(ROOT, "out", "shell-" + tag, "files", "SHELL.TXT")
    if os.path.exists(p):
        text = open(p, "rb").read().decode("latin-1")
    own = re.search(r"^\s*GLOS\s+([\d,]+)", text, re.M)
    largest = re.search(r"Largest executable program size\s+\d+K \(([\d,]+) bytes\)", text)
    comspec = "comspec=A:\\FREEDOS\\BIN\\COMMAND.COM"
    checks = {
        "status": st == "PASS",
        "shell": "GLOS-BOOT step=shell" in serial and "GLOS-VM resident" in serial,
        "autoexec": "HX-SHELL autoexec " + comspec in serial and "GLOS-VM autoexec code=" in serial,
        "env-back": "GLOS-VM env bytes=" in serial,
        "console": "HX-SHELL console var=from-autoexec " + comspec in serial,
        "clean": "GLOS-WARN" not in serial and "GLOS-PANIC" not in serial,
        "mem": bool(own and largest),
    }
    # The fallback: no kernel to start.
    st2, fb = run("shellfb-" + tag, ["--machine", profile, "--boot-cfg", cfg_boot,
                                     "--file", "build/ow/GLOS.EXE=/TEST/GLOS.EXE",
                                     "--cmd", "SERSAY HX-START shellfb", "--cmd", "SERSAY HX-FB comspec=%COMSPEC%",
                                     "--cmd", "SERSAY HX-DONE 0"])
    checks["fallback"] = st2 == "PASS" and "GLOS-REFUSE reason=no-kernel" in fb \
        and "GLOS-SHELL fallback=A:\\FREEDOS\\BIN\\COMMAND.COM /P=A:\\AUTOEXEC.BAT /E:2048" in fb \
        and "HX-FB " + comspec in fb
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s glos=%s largest=%s%s" % ("shell-" + tag, "PASS" if not bad else "FAIL",
                                               own.group(1) if own else "?", largest.group(1) if largest else "?",
                                               "" if not bad else " failed: " + " ".join(bad)), not bad


NET_CASES = [("bf6", "ne2kpci"), ("bf6", "ne2k"), ("486dx2", "ne2k"), ("486dx2", "ne2kpci"), ("486dx4", "ne2kpci"),
             ("bf6", "rtl8139c+"), ("bf6", "i82557"), ("bf6", "i82558"), ("486dx2", "rtl8139c+"), ("486dx4", "i82557"),
             ("bf6", "pcnetpci"), ("486dx2", "pcnetpci"),  # (phase H: AMD PCnet-PCI, kernel/drv/pcnet.c)
             ("bf6", "dec_21140_tulip_migrate"), ("bf6", "dec_21143_tulip")]   # (... DEC's Tulip, kernel/drv/tulip.c)
try:                                            # (the PCnet only where RetroGPU's run.py knows the card: its
    _nics = open(os.path.join(os.environ.get("RETROGPU", os.path.expanduser("~/RetroGPU")),   # branch glos-pcnet,
                              "tools", "loopa", "hostio.py")).read()                          # until merged)
except OSError:
    _nics = ""
NET_CASES = [c for c in NET_CASES if '"%s"' % c[1] in _nics or c[1] in ("ne2k", "ne2kpci", "rtl8139c+", "i82557", "i82558")]
if os.environ.get("NET_ONLY"):                  # e.g. NET_ONLY=rtl8139c+,i82557
    NET_CASES = [c for c in NET_CASES if c[1] in os.environ["NET_ONLY"].split(",")]


def net(profile, card):
    """A card found and claimed, DHCP, a TCP echo from the host, and the mDNS responder answering for its name
    (GLOS asks it itself under /SELFTEST: SLiRP carries no multicast). On bf6 with the RTL8029 the name
    comes from GLOS.CFG's [net] section; elsewhere it is "glos"."""
    tag = "%s-%s" % (profile, card)
    line = "hello-glos-" + tag
    name = "bench-g450" if (profile, card) == ("bf6", "ne2kpci") else "glos"
    cfg = ["--file", batfile("net-%s/GLOS.CFG" % tag, ["[net]", "hostname = " + name]) + "=/TEST/GLOS.CFG"] \
        if name != "glos" else []
    st, serial = run("net-" + tag, ["--machine", profile, "--net", card, "--net-fwd", "7",
                                    "--tcp-send", "GLOS-NET dhcp|net:7|" + line] + GLOS_FILES + cfg + [
        "--cmd", "SERSAY HX-START net", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE /SELFTEST /RUN WAITSEC 12",
        "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"])
    want = {"ne2kpci": "rtl8029", "rtl8139c+": "rtl8139", "i82557": "i8255x", "i82558": "i8255x",
            "pcnetpci": "pcnet", "dec_21140_tulip_migrate": "tulip", "dec_21143_tulip": "tulip"}.get(card, "ne2000")
    echo = os.path.join(ROOT, "out", "net-" + tag, "tcp-0.txt")
    echo = open(echo, "rb").read().decode("latin-1") if os.path.exists(echo) else ""
    checks = {
        "status": st == "PASS" and "GLOS-EXIT code=0" in serial,
        "card": "GLOS-NET card=%s base=" % want in serial,
        "dhcp": "GLOS-NET dhcp ip=10.0.2.15 gw=10.0.2.2 mask=255.255.255.0" in serial,
        "echo": line in echo,
        "mdns": "GLOS-NET mdns name=%s.local\n" % name in serial
                and "GLOS-NET mdns answer=ok name=%s.local\n" % name in serial,
        "clean": "GLOS-WARN" not in serial and "GLOS-PANIC" not in serial and hx_vecchk(serial),
    }
    if card == "ne2k":                          # the Crynwr driver owns the ISA card: GLOS refuses it
        st2, s2 = run("netpd-" + tag, ["--machine", profile, "--net", card, "--net-dos"] + GLOS_FILES + [
            "--cmd", "SERSAY HX-START netpd", "--cmd", "NE2000 0x60 10 0x300",
            "--cmd", "C:\\TEST\\GLOS.EXE /SELFTEST /RUN WAITSEC 1", "--cmd", "SERSAY HX-DONE 0"])
        checks["pktdrv"] = st2 == "PASS" and "GLOS-NET refuse reason=packet-driver int=60" in s2 \
            and "GLOS-EXIT code=0" in s2 and "GLOS-NET card=" not in s2
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("net-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


# SSH_ONE=1 runs one case (SSH_PROFILE, SSH_CARD); SSH_TAG suffixes its name; SSH_EXTRA adds run.py options.
SSH_CASES = ([(os.environ.get("SSH_PROFILE", "bf6"), os.environ.get("SSH_CARD", "ne2kpci"))] if os.environ.get("SSH_ONE")
             else [("bf6", "ne2kpci"), ("486dx2", "ne2k"), ("bf6", "ne2k"), ("bf6", "rtl8139c+"), ("bf6", "i82557"),
                   ("bf6", "i82558"), ("486dx2", "rtl8139c+")])    # (M5 A6: the bus-master cards)
if os.environ.get("SSH_ONLY"):                  # e.g. SSH_ONLY=rtl8139c+,i82557: those cards' cases, no reboot ones
    SSH_CASES = [c for c in SSH_CASES if c[1] in os.environ["SSH_ONLY"].split(",")]
KEYS = ["--file", "tests/keys/hostkey=/TEST/KEYS/HOSTKEY", "--file", "tests/keys/AUTHKEYS=/TEST/KEYS/AUTHKEYS"]

# HDPMI32i (the HX runtime, a behavioural baseline only: PRD D26), fetched by tools/survey/survey.py.
HX = os.path.join(os.environ.get("MGA_CACHE", os.path.join(os.path.expanduser("~"), ".cache", "mga-glide")),
                  "glos", "hx")


def dpmiconf(profile, boot):
    """DPMICONF-32 (tests/dos/dpmiconf.c) under CWSDPMI (the DJGPP stub
    loads it from C:\\HX), HDPMI32i and GLOS: the baselines prove the
    checks, GLOS must pass them all."""
    tag = "%s-%s" % (profile, boot)
    common = ["--machine", profile, "--boot-cfg", boot, "--file", "build/dj/DPMICONF.EXE=/TEST/DPMICONF.EXE",
              "--file", "build/ow/dos/DPMI16.EXE=/TEST/DPMI16.EXE",       # its 16-bit child (M4d)
              "--timeout", "400", "--idle", "150", "--cmd", "SERSAY HX-START dpmiconf"]
    end = ["--cmd", "SERSAY HX-DONE 0"]
    out = {
        "cwsdpmi": run("dpmiconf-cws-" + tag, common + ["--cmd", "C:\\TEST\\DPMICONF.EXE"] + end),
        "hdpmi32i": run("dpmiconf-hdpmi-" + tag, common + ["--file", HX + "/HDPMI32I.EXE=/HX/HDPMI32I.EXE",
                        "--cmd", "HDPMI32I -r", "--cmd", "C:\\TEST\\DPMICONF.EXE"] + end),
        "glos": run("dpmiconf-glos-" + tag, common + GLOS_FILES + [
            "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE /RUN C:\\TEST\\DPMICONF.EXE", "--cmd", "VECCHK check"]
            + end),
    }
    checks, info = {}, ""
    for host, (st, text) in out.items():
        checks[host] = "HX-TEST dpmi-end fails=0" in text
        if not checks[host]:
            info += " %s:[%s]" % (host, " ".join(l.split()[1] for l in text.splitlines()
                                                 if l.startswith("HX-TEST") and " FAIL" in l))
    gl = out["glos"][1]
    unimpl = re.findall(r"GLOS-DPMI-UNIMPL \S+ ax=(\w+)", gl)
    checks["unimpl-none"] = not unimpl
    checks["clean"] = "GLOS-PANIC" not in gl and "GLOS-WARN" not in gl and "GLOS-CRASH" not in gl
    checks["vecchk"] = hx_vecchk(gl)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("dpmiconf-" + tag, "PASS" if not bad else "FAIL",
                               "" if not bad else " failed: " + " ".join(bad), info), not bad


def dpmiconf16(profile, boot):
    """DPMICONF-16 (tests/dos/dpmi16/) under HDPMI16 and HDPMI16i, its
    baselines, and GLOS (M4d): the baselines prove the checks, GLOS must pass
    them all, its glos-* ones too (a 32-bit child of the 16-bit client)."""
    tag = "%s-%s" % (profile, boot)
    common = ["--machine", profile, "--boot-cfg", boot, "--file", "build/ow/dos/DPMI16.EXE=/TEST/DPMI16.EXE",
              "--file", "build/dj/DPMICONF.EXE=/TEST/DPMICONF.EXE", "--timeout", "400", "--idle", "150",
              "--cmd", "SERSAY HX-START dpmi16"]
    end = ["--cmd", "SERSAY HX-DONE 0"]
    hosts = {
        "hdpmi16": common + ["--file", HX + "/HDPMI16.EXE=/HX/HDPMI16.EXE", "--cmd", "HDPMI16 -r",
                             "--cmd", "C:\\TEST\\DPMI16.EXE"] + end,
        "hdpmi16i": common + ["--file", HX + "/HDPMI16I.EXE=/HX/HDPMI16I.EXE", "--cmd", "HDPMI16I -r",
                              "--cmd", "C:\\TEST\\DPMI16.EXE"] + end,
        "glos": common + GLOS_FILES + ["--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE /RUN C:\\TEST\\DPMI16.EXE",
                                       "--cmd", "VECCHK check"] + end,
    }
    procs = {h: run("dpmi16-%s-%s" % (h, tag), a, background=True) for h, a in hosts.items()}
    text = {}
    for h, pr in procs.items():
        pr.wait()
        log = os.path.join(ROOT, "out", "dpmi16-%s-%s" % (h, tag), "serial.log")
        text[h] = open(log, "rb").read().decode("latin-1").replace("\r", "") if os.path.exists(log) else ""
    checks, info = {}, ""
    for host, t in text.items():
        checks[host] = "HX-TEST dpmi16-end fails=0" in t
        if not checks[host]:
            info += " %s:[%s]" % (host, " ".join(l.split()[1] for l in t.splitlines()
                                                 if l.startswith("HX-TEST") and " FAIL" in l) or "no end")
    gl = text["glos"]
    checks["unimpl-none"] = not re.findall(r"GLOS-DPMI-UNIMPL \S+ ax=(\w+)", gl)
    checks["clean"] = "GLOS-PANIC" not in gl and "GLOS-WARN" not in gl
    checks["one-crash"] = gl.count("GLOS-CRASH why=") == 1            # the child that faults on purpose
    checks["vecchk"] = hx_vecchk(gl)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("dpmi16-" + tag, "PASS" if not bad else "FAIL",
                               "" if not bad else " failed: " + " ".join(bad), info), not bad


BORLAND = os.path.join(os.environ.get("MGA_CACHE", os.path.expanduser("~/.cache/mga-glide")), "glos", "borland")
# Ctrl-F9 (compile and run) once the IDE is up; Alt-X when the program has reported.
TPX_KEYS = "@HX-TPX start,15:0x1d:down,15.2:0x43,15.4:0x1d:up,@HX-TEST tpx-run,4:0x38:down,4.2:0x2d,4.4:0x38:up"


def tpx(profile, boot):
    """TPX.EXE, Turbo Pascal 7's IDE, a 16-bit DPMI client on Borland's RTM
    (M4d): it opens tests/borland/hello.pas, compiles and runs it (Ctrl-F9),
    the program reports over COM1, and Alt-X leaves. Without GLOS RTM loads
    DPMI16BI.OVL as the host; under GLOS, GLOS is the host. Both must report,
    and TPX end with code 0."""
    tag = "%s-%s" % (profile, boot)
    files = []
    for f in ("TPX.EXE", "RTM.EXE", "DPMI16BI.OVL", "TURBO.TPL"):
        files += ["--file", "%s/%s=/TP/%s" % (BORLAND, f, f)]
    files += ["--file", "tests/borland/hello.pas=/TP/HELLO.PAS", "--file", "build/ow/dos/RUNOUT.EXE=/TEST/RUNOUT.EXE"]
    # RUNOUT: it empties the BIOS key buffer first (the boot's F1 would open TPX's help) and reports the exit code.
    common = ["--machine", profile, "--boot-cfg", boot, "--timeout", "400", "--idle", "150", "--keys", TPX_KEYS,
              "--cmd", "C:", "--cmd", "CD \\TP", "--cmd", "SERSAY HX-TPX start"] + files
    line = "C:\\TEST\\RUNOUT.EXE TPX C:\\TP\\TPX.EXE HELLO.PAS"
    end = ["--cmd", "SERSAY HX-DONE 0"]
    hosts = {"base": common + ["--cmd", line] + end,
             "glos": common + GLOS_FILES + ["--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE /RUN " + line,
                                            "--cmd", "VECCHK check"] + end}
    if not os.path.exists(os.path.join(BORLAND, "TPX.EXE")):
        return "  %-22s FAIL no %s/TPX.EXE (make m4d-inputs; BORLAND_DIR)" % ("tpx-" + tag, BORLAND), False
    procs = {h: run("tpx-%s-%s" % (h, tag), a, background=True) for h, a in hosts.items()}
    text = {}
    for h, pr in procs.items():
        pr.wait()
        log = os.path.join(ROOT, "out", "tpx-%s-%s" % (h, tag), "serial.log")
        text[h] = open(log, "rb").read().decode("latin-1").replace("\r", "") if os.path.exists(log) else ""
    checks = {}
    for h, t in text.items():
        checks[h + "-ran"] = "HX-TEST tpx-run ok sum=5050" in t
        checks[h + "-exit0"] = "HX-RUN TPX code=0" in t
    gl = text["glos"]
    checks["glos-16bit"] = "GLOS-DPMI start bits=16" in gl and "GLOS-DPMI resident" in gl     # RTM's TSR
    checks["clean"] = "GLOS-PANIC" not in gl and "GLOS-WARN" not in gl and "GLOS-CRASH" not in gl and "DPMI-UNIMPL" not in gl
    checks["vecchk"] = hx_vecchk(gl)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("tpx-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad)), \
        not bad


def same_screen(a, b):
    """Two screenshots alike but for a text cursor's blink: whatever differs
    lies inside one 9x16 character cell (MGA-Glide's PNG reader)."""
    sys.path.insert(0, os.path.join(MGA, "tools", "loopa"))
    import png as mga_png
    try:
        (w, h, p), (w2, h2, q) = mga_png.read_png(a), mga_png.read_png(b)
    except (OSError, ValueError, AssertionError):
        return False
    if (w, h) != (w2, h2):
        return False
    cells, row = set(), w * 3
    for y in range(h):
        if p[y * row:(y + 1) * row] == q[y * row:(y + 1) * row]:
            continue
        for x in range(w):
            if p[y * row + x * 3:y * row + x * 3 + 3] != q[y * row + x * 3:y * row + x * 3 + 3]:
                cells.add((x // 9, y // 16))
        if len(cells) > 1:
            return False
    return True


def dpmi_hello(boot):
    """MGA-Glide's HELLO, DOS/4GW (Open Watcom) and DJGPP, on bf6 (Matrox
    cards are AGP-only in 86Box): the same HX-TEST and HX-IMG lines with and
    without GLOS, the pictures alike but for the text cursor's blink."""
    res, info = {}, ""
    for kind, exe in (("dos4gw", "build/ow/dos/HELLO.EXE"), ("djgpp", "build/djgpp/HELLO.EXE")):
        path = os.path.join(MGA, exe)
        if not os.path.exists(path):
            res[kind] = False
            info += " %s: no %s (make it in MGA-Glide)" % (kind, exe)
            continue
        common = ["--machine", "bf6", "--boot-cfg", boot, "--exe", path] + (["--pre", "CLS"] if NATIVE else [])
                                                # (N7: natively the screen above HELLO's lines is GLOS's start's, not
                                                # DOS's: both runs begin on a clear one, so the pictures are its alone)
        st0, base = run("hello-%s-base-%s" % (kind, boot), common)
        st1, gl = run("hello-%s-glos-%s" % (kind, boot), common + GLOS_FILES + ["--wrap", "C:\\TEST\\GLOS.EXE /RUN"])

        def lines(t):                           # HX-IMG without its CRC: the pictures are compared below
            return sorted(re.sub(r" crc=\w+", "", l.strip()) for l in t.splitlines()
                          if l.startswith("HX-TEST") or l.startswith("HX-IMG"))
        imgs = re.findall(r"^HX-IMG (\S+)", base, re.M)
        sfx = os.environ.get("LOOPA_SUFFIX", "")   # (run() puts each run's files under its name and the suffix)
        same = all(same_screen(os.path.join(ROOT, "out", "hello-%s-base-%s%s" % (kind, boot, sfx), i + ".png"),
                               os.path.join(ROOT, "out", "hello-%s-glos-%s%s" % (kind, boot, sfx), i + ".png"))
                   for i in imgs)
        unimpl = set(re.findall(r"GLOS-DPMI-UNIMPL \S+ ax=(\w+)", gl))
        res[kind] = (st0 == "PASS" and st1 == "PASS" and lines(gl) == lines(base) and lines(base) != [] and same
                     and "GLOS-DPMI start" in gl and "GLOS-PANIC" not in gl and "GLOS-CRASH" not in gl
                     and not unimpl)
        if not res[kind]:
            info += " %s: %s/%s" % (kind, st0, st1)
    bad = [k for k, v in res.items() if not v]
    return "  %-22s %s%s" % ("hello-bf6-" + boot, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad) + info), not bad


def lazy_oom(profile, boot):
    """LAZYCHK OOM: a client that touches more lazily backed memory than there is gets its page fault (DJGPP's
    SIGSEGV), GLOS says GLOS-WARN dpmi-no-memory once for it (the client retries nothing, but the line is once a
    context whatever it does), and GLOS goes on: the batch's next line runs, nothing panics."""
    tag = "%s-%s" % (profile, boot)
    st, gl = run("lazyoom-" + tag, ["--machine", profile, "--boot-cfg", boot,
                                    "--file", "build/dj/LAZYCHK.EXE=/TEST/LAZYCHK.EXE", "--timeout", "300",
                                    "--cmd", "SERSAY HX-START lazyoom"] + GLOS_FILES + [
        "--cmd", "C:\\TEST\\GLOS.EXE /RUN C:\\TEST\\LAZYCHK.EXE OOM", "--cmd", "SERSAY HX-DONE 0"])
    warns = re.findall(r"GLOS-WARN dpmi-no-memory lin=[0-9a-f]{8} psp=[0-9a-f]{4} free_kb=\d+ held_kb=\d+ "
                       r"unbacked_kb=\d+", gl)
    checks = {"status": st == "PASS", "touched": "HX-LAZY oom-touch" in gl and "HX-LAZY oom-survived" not in gl,
              "warned": len(warns) == 1 and gl.count("GLOS-WARN dpmi-no-memory") == 1,
              "clean": "GLOS-PANIC" not in gl and "GLOS-CRASH" not in gl and "HX-DONE 0" in gl}
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("lazyoom-" + tag, "PASS" if not bad else "FAIL", " " + warns[0][9:] if warns else "",
                               "" if not bad else " failed: " + " ".join(bad)), not bad


def lazy(profile, boot):
    """LAZYCHK (M4e): DPMI memory backed when first touched. Under GLOS 0501h hands over all of 0500h's largest
    block and then 8 MB more, pages read as zero when first touched and keep what is written (GLQuake's UNIX_SBRK
    heap), but not four times that block besides. CWSDPMI's line is shown, not judged."""
    tag = "%s-%s" % (profile, boot)
    common = ["--machine", profile, "--boot-cfg", boot, "--file", "build/dj/LAZYCHK.EXE=/TEST/LAZYCHK.EXE",
              "--timeout", "300", "--cmd", "SERSAY HX-START lazy"]
    end = ["--cmd", "SERSAY HX-DONE 0"]
    st0, cws = run("lazy-cws-" + tag, common + ["--cmd", "C:\\TEST\\LAZYCHK.EXE"] + end)
    st1, gl = run("lazy-glos-" + tag, common + GLOS_FILES + [
        "--cmd", "C:\\TEST\\GLOS.EXE /RUN C:\\TEST\\LAZYCHK.EXE"] + end)
    m = re.search(r"HX-LAZY largest=(\d+) first=(\d) second=(\d) zero=(\d) kept=(\d) huge=(\d)", gl)
    c = re.search(r"HX-LAZY .*", cws)
    checks = {"status": st1 == "PASS", "lazy": bool(m) and m.groups()[1:] == ("1", "1", "1", "1", "0")
              and int(m.group(1)) > 32768,
              "clean": "GLOS-PANIC" not in gl and "GLOS-CRASH" not in gl and "GLOS-WARN" not in gl}
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("lazy-" + tag, "PASS" if not bad else "FAIL",
                               " cwsdpmi: %s" % (c.group(0)[8:] if c else st0),
                               "" if not bad else " failed: " + " ".join(bad)), not bad


def rmdeep(profile, boot):
    """RMDEEP: real-mode calls nested eight deep on the DPMI host's own real-mode stack (0301h with SS:SP 0, back
    into protected mode through a callback each time). Under GLOS: all eight levels, on one segment (the block
    1687h asked for), each SP a slice (512 bytes) below the last, none past the block's 4 KB. Until 2026-11-03 the
    block was 2 KB and the fifth level's SP wrapped to FFxxh. CWSDPMI's line is shown, not judged."""
    tag = "%s-%s" % (profile, boot)
    common = ["--machine", profile, "--boot-cfg", boot, "--file", "build/dj/RMDEEP.EXE=/TEST/RMDEEP.EXE",
              "--timeout", "300", "--cmd", "SERSAY HX-START rmdeep"]
    end = ["--cmd", "SERSAY HX-DONE 0"]
    st0, cws = run("rmdeep-cws-" + tag, common + ["--cmd", "C:\\TEST\\RMDEEP.EXE"] + end)
    st1, gl = run("rmdeep-glos-" + tag, common + GLOS_FILES + [
        "--cmd", "C:\\TEST\\GLOS.EXE /RUN C:\\TEST\\RMDEEP.EXE"] + end)
    m = re.search(r"HX-RMDEEP levels=(\d+) ss=([0-9a-f,]+) sp=([0-9a-f,]+)", gl)
    c = re.search(r"HX-RMDEEP .*", cws)
    sps = [int(x, 16) for x in m.group(3).split(",")] if m else []
    checks = {"status": st1 == "PASS", "levels": bool(m) and m.group(1) == "8",
              "one-ss": bool(m) and len(set(m.group(2).split(","))) == 1,
              "slices": len(sps) == 8 and all(0 < sps[i + 1] < sps[i] <= 0x1000 for i in range(7)),
              "clean": "GLOS-PANIC" not in gl and "GLOS-CRASH" not in gl and "GLOS-WARN" not in gl}
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s sp=%s%s%s" % ("rmdeep-" + tag, "PASS" if not bad else "FAIL", m.group(3) if m else "?",
                                     " cwsdpmi: %s" % (c.group(0)[10:] if c else st0),
                                     "" if not bad else " failed: " + " ".join(bad)), not bad


def cachewc(profile, boot):
    """CACHEWC (API 1.4): GLOS_FN_CACHE. On the Pentium II (bf6: MTRRs with write-combining) a 64 KB unit of the
    program's DOS memory is made write-combining and reads back what was written, and GLOS gives it back when the
    program ends (GLOS-MTRR restored); a quarter unit, a unit's middle, DOS's own memory and write-through are
    refused (GLOS_E_ARGUMENT). On a 486 (no MTRRs) GLOS_E_FUNCTION or GLOS_E_ARGUMENT, and no change.
    API 2.11: a page of the video card's own memory, mapped by the program, write-combining (HX-CACHE-CARD):
    three pages and the program's own memory refused, the page after it in its place, uncached again, and the
    one left at the end taken back by GLOS (GLOS-MTRR page off the last such line)."""
    tag = "%s-%s" % (profile, boot)
    st, gl = run("cachewc-" + tag, ["--machine", profile, "--boot-cfg", boot, "--file",
                                    "build/dj/CACHEWC.EXE=/TEST/CACHEWC.EXE", "--timeout", "300",
                                    "--cmd", "SERSAY HX-START cachewc"] + GLOS_FILES + [
        "--cmd", "C:\\TEST\\GLOS.EXE /RUN C:\\TEST\\CACHEWC.EXE", "--cmd", "SERSAY HX-DONE 0"])
    m = re.search(r"HX-CACHE wc=(\d+) unit16=(\d+) part=(\d+) foreign=(\d+) type=(\d+) kept=(\d)", gl)
    mtrr = profile == "bf6"
    want = ("0", "3", "3", "3", "3", "1") if mtrr else None
    c = re.search(r"HX-CACHE-CARD bar=[0-9a-f]{8} page=(\d+) odd=(\d+) ram=(\d+) again=(\d+) next=(\d+) uc=(\d+) "
                  r"left=(\d+) read=(\d)", gl)
    pages = re.findall(r"GLOS-MTRR page (on|off) ", gl)
    checks = {"status": st == "PASS", "line": bool(m),
              "calls": bool(m) and (m.groups() == want if mtrr else
                                    m.group(1) in ("1", "3") and m.group(6) == "1"),
              "set": ("GLOS-MTRR set" in gl) == mtrr,
              "restored": ("GLOS-MTRR restored" in gl) == mtrr,
              "card": (bool(c) and c.groups() == ("0", "3", "3", "0", "0", "0", "0", "1")
                       and pages == ["on", "off", "on", "off", "on", "off"]) if mtrr
                      else (not pages and ("HX-CACHE-CARD none" in gl
                                           or bool(c) and c.group(1) in ("1", "3") and c.group(8) == "1")),
              "clean": "GLOS-PANIC" not in gl and "GLOS-CRASH" not in gl and "GLOS-WARN" not in gl}
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s %s%s%s" % ("cachewc-" + tag, "PASS" if not bad else "FAIL", m.group(0)[9:] if m else "",
                                  " card " + c.group(0)[27:] if c else "",
                                  "" if not bad else " failed: " + " ".join(bad)), not bad


def dpmi(profile, boot):
    """DPMIMINI (tests/dos/dpmimini.asm): with no host; as a 32-bit client
    under HDPMI32i, which proves the test; and under GLOS as a 16-bit and a
    32-bit client."""
    tag = "%s-%s" % (profile, boot)
    common = ["--machine", profile, "--boot-cfg", boot, "--file", "build/ow/dos/DPMIMINI.COM=/TEST/DPMIMINI.COM"]
    st0, none = run("dpmi-none-" + tag, common + [
        "--cmd", "SERSAY HX-START dpmi", "--cmd", "C:\\TEST\\DPMIMINI", "--cmd", "SERSAY HX-DONE 0"])
    st1, hd = run("dpmi-hdpmi-" + tag, common + ["--file", HX + "/HDPMI32I.EXE=/HX/HDPMI32I.EXE",
        "--cmd", "SERSAY HX-START dpmi", "--cmd", "HDPMI32I -r", "--cmd", "C:\\TEST\\DPMIMINI /32",
        "--cmd", "SERSAY HX-DONE 0"])
    runs = {}
    for bits in ("16", "32"):
        runs[bits] = run("dpmi-glos%s-%s" % (bits, tag), common + GLOS_FILES + [
            "--cmd", "SERSAY HX-START dpmi", "--cmd", "VECCHK save",
            "--cmd", "C:\\TEST\\GLOS.EXE /RUN C:\\TEST\\DPMIMINI.COM%s" % (" /32" if bits == "32" else ""),
            "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"])

    def line(text, key):
        m = re.search(r"HX-DPMI %s[^\r\n]*" % key, text)
        return m.group(0) if m else None
    checks = {"none": "HX-DPMI none" in none, "hdpmi": "HX-DPMI done" in hd}
    for bits, (st, gl) in runs.items():
        checks.update({
            "glos" + bits: st == "PASS" and "HX-DPMI done" in gl and "GLOS-DPMI start bits=" + bits in gl,
            "exit7-" + bits: "GLOS-DPMI exit code=7" in gl and run_code(gl) == 7,
            "same-dos-" + bits: line(gl, "rm") is not None and line(gl, "rm") == line(hd, "rm")
                                and line(gl, "int21") == line(hd, "int21"),
            "vendor" + bits: "HX-DPMI vendor glos=0 dos4g=1" in gl,
            "espfix" + bits: bits == "32" or "HX-DPMI espfix hi=1234" in gl,
            "clean" + bits: "GLOS-PANIC" not in gl and "GLOS-WARN" not in gl and "DPMI-UNIMPL" not in gl,
            "vecchk" + bits: hx_vecchk(gl),
        })
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("dpmi-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


# ---- M4b: DJGPP 2.05's own tests (make djtst), CRASHME, MGA-Glide's DJGPP tools

CTRL_C = ["3:0x1d:down", "3.3:0x2e:down", "3.6:0x2e:up", "3.9:0x1d:up"]
# NAME, keys timed from RUNOUT's "HX-RUN-START NAME" (scan codes: 39h space, 10h q)
DJTST = [("FAULT", []), ("NULL", []), ("FPU", []), ("RAISE", []), ("INFOBLK", []), ("BRK", []), ("MULTISPN", []),
         ("MULTISPN3", []), ("NEAR", []), ("NEAR2", []), ("NEAR3", []), ("ENABLE", []), ("GETOCW", []), ("STAT", []),
         ("TIMER", ["4:0x39"]), ("UCLOCK", ["3:0x39"]), ("HANG", CTRL_C), ("CTRLC", CTRL_C),
         ("SIGNALS", ["2:0x39", "10:0x10"]), ("CRASHME", []), ("CRASHGP", [])]
# DJGPP turns a key or the timer into a signal by cutting DS's limit to 4 KB
# in the IRQ handler, so the next data access faults: HANG, CTRLC and
# SIGNALS need MGA-Glide's 86Box patch 0112 (in MGA-Glide since 2026-10-04), without
# which the dynarec checked no limit on loads.
EXC_LINE = re.compile(r"^(.*?) at eip=([0-9a-f]+)")


def dj_runs(text):
    """{NAME: (output lines, exit code)} from RUNOUT's HX-OUT and HX-RUN lines."""
    out = {}
    for l in text.splitlines():
        m = re.match(r"HX-OUT (\S+) ?(.*)", l)
        if m:
            out.setdefault(m.group(1), [[], None])[0].append(m.group(2))     # as sent: a cut keeps its length
        m = re.match(r"HX-RUN (\S+) code=(-?\d+)", l)
        if m:
            out.setdefault(m.group(1), [[], None])[1] = int(m.group(2))
    return out


def dj_key(name, lines):
    """What must be the same on two hosts: the lines that don't hold their
    addresses, selectors or timings, and the fault's kind and EIP."""
    keep = []
    for l in lines:
        m = EXC_LINE.match(l)
        if m and not l.startswith("SIGFPE handler"):
            keep.append("%s at eip=%s" % (m.group(1), m.group(2)) if name not in ("HANG", "CTRLC", "SIGNALS")
                        else m.group(1))                # where a key or a timer stopped it: anywhere
        elif "xiting due to" in l or l.startswith("gnal SIG"):
            continue                            # below, from the joined text
        elif l.startswith("Call frame traceback"):
            keep.append(l)
        elif name in ("FPU", "RAISE", "GETOCW", "STAT", "BRK", "ENABLE"):
            keep.append(l)
        elif name == "INFOBLK" and not re.search(r"linear_address|pid|selector|run mode", l):
            keep.append(l)
        elif name == "TIMER" and not l.startswith("iter"):
            keep.append(l)
        elif name == "MULTISPN3":               # itself 3 times by system(), each a client level (M4c)
            keep.append(re.sub(r"\b[0-9a-f]{4}\b", "#", l))
    # DJGPP's signal line may follow a line the program hadn't ended, and
    # RUNOUT cuts lines at 160 bytes: look for it in the lines as written.
    keep += ["Exiting due to signal " + m for m in re.findall(r"Exiting due to signal (SIG[A-Z]+)", "\n".join(dj_unwrap(lines)))]
    return keep


def dj_unwrap(lines):
    """RUNOUT's lines with its 160-byte cuts joined up again."""
    out, cont = [], False
    for l in lines:
        if cont:
            out[-1] += l
        else:
            out.append(l)
        cont = len(l) == 160
    return out


def dj_own(name, lines):
    """Checks a run must pass on its own: None, or why not."""
    if name == "TIMER":
        tics = [int(m.group(1)) for m in (re.search(r"tics = (\d+)", l) for l in lines) if m]
        return None if tics and max(tics) >= 5 else "tics=%s" % (max(tics) if tics else 0)
    if name == "UCLOCK":
        if sum(1 for l in lines if l.startswith("uclock ->")) < 40:
            return "only %d readings" % sum(1 for l in lines if l.startswith("uclock ->"))
        for l in lines[1:]:
            m = re.match(r"uclock -> \w{8} \w{8}\s+(\w{8}) (\w{8})", l)
            if m and (m.group(1) != "00000000" or int(m.group(2), 16) >= 0x80000000):
                return "went back: " + l
        return None
    if name in ("HANG", "CTRLC"):
        return None if any(l.startswith("INTR key Pressed") for l in lines) else "no SIGINT"
    if name == "SIGNALS":
        ticks = [int(m.group(1)) for m in (re.match(r"Tick (\d+)", l) for l in lines) if m]
        fpe = sum(1 for l in lines if l.endswith("SIGFPE") and l.startswith("."))
        return None if ticks and max(ticks) >= 5 and fpe else "ticks=%s fpe=%d" % (max(ticks) if ticks else 0, fpe)
    return None


# ENABLE reads IF with PUSHF after DJGPP's disable(). CWSDPMI (IOPL 3) clears
# the real IF; HDPMI32i clears it too, at IOPL 0, by returning to the client
# with IF off, which a `cli; jmp $` then turns into a dead machine. GLOS keeps
# the virtual IF (PRD D20), so PUSHF shows IF set and ENABLE stops at its
# first check, unless the run is in direct mode (IOPL 3, M4e: GLOS_SET=/DIRECT).
DJ_KNOWN = {"ENABLE": (1, "disable -> incorrect; expected 0")} if "/DIRECT" not in os.environ.get("GLOS_SET", "").upper() \
    else {}
# SIGNALS fires SIGALRM and SIGFPE as fast as it can, then ends on purpose with
# an FP exception. CWSDPMI doesn't always get there (one bf6 run died with a
# GPF in the signal storm), so GLOS is held to the test's own ending.
DJ_EXPECT = {"SIGNALS": (255, ["Floating Point exception", "Exiting due to signal SIGFPE"])}


def djtst(profile, boot):
    """DJGPP 2.05's tests (djtst205) by RUNOUT, which sends what each prints
    to COM1: under CWSDPMI, the baseline, and GLOS. Then CRASHME's crash
    report, its file, and symcrash naming the code."""
    tag = "%s-%s" % (profile, boot)
    bat = os.path.join(ROOT, "out", "djtst-" + tag + ".bat")
    with open(bat, "w", newline="\r\n") as f:
        for name, _ in DJTST:
            prog = {"CRASHME": "C:\\TEST\\DJ\\CRASHME.EXE", "CRASHGP": "C:\\TEST\\DJ\\CRASHME.EXE gp",
                    "MULTISPN3": "C:\\TEST\\DJ\\MULTISPN.EXE 3"}.get(
                name, "C:\\TEST\\DJ\\%s.EXE" % name)
            f.write("C:\\TEST\\RUNOUT.EXE %s %s\n" % (name, prog))
        # (the crash reports' folder is beside GLOS.EXE, which runs from C:\TEST here: not C:\GLOS by name)
        f.write("C:\\TEST\\RUNOUT.EXE CRASHFILE %COMSPEC% /C TYPE C:\\TEST\\CRASH\\CRASH000.TXT\n")
    files = ["--file", bat + "=/TEST/DJ.BAT", "--file", "build/ow/dos/RUNOUT.EXE=/TEST/RUNOUT.EXE",
             "--file", "build/dj/CRASHME.EXE=/TEST/DJ/CRASHME.EXE"]
    for name, _ in DJTST:
        if name not in ("CRASHME", "CRASHGP", "MULTISPN3"):
            files += ["--file", "build/dj/djtst/%s.EXE=/TEST/DJ/%s.EXE" % (name, name)]
    keys = ",".join("@HX-RUN-START %s,%s" % (n, ",".join(k)) for n, k in DJTST if k)
    common = ["--machine", profile, "--boot-cfg", boot, "--timeout", "1500", "--idle", "300", "--keys", keys,
              "--cmd", "SERSAY HX-START djtst"] + files
    end = ["--cmd", "SERSAY HX-DONE 0"]
    hosts = {"cws": common + ["--cmd", "CALL C:\\TEST\\DJ.BAT"] + end,     # CALL: back to RUN.BAT
             "glos": common + GLOS_FILES + ["--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE /RUN C:\\TEST\\DJ.BAT",
                                            "--cmd", "VECCHK check"] + end}
    procs = {h: run("djtst-%s-%s" % (h, tag), a, background=True) for h, a in hosts.items()}
    text, status = {}, {}
    for h, pr in procs.items():
        pr.wait()
        out = os.path.join(ROOT, "out", "djtst-%s-%s" % (h, tag))
        log = os.path.join(out, "serial.log")
        text[h] = open(log, "rb").read().decode("latin-1").replace("\r", "") if os.path.exists(log) else ""
        status[h] = open(os.path.join(out, "status")).read().strip() if os.path.exists(os.path.join(out, "status")) else "?"
    runs = {h: dj_runs(t) for h, t in text.items()}
    checks, info = {"runs-pass": all(v == "PASS" for v in status.values())}, ""
    if not checks["runs-pass"]:
        info += " runs: %s;" % " ".join("%s=%s" % kv for kv in sorted(status.items()))
    for name, _ in DJTST:
        if name in ("CRASHME", "CRASHGP"):
            continue
        g, c = runs["glos"].get(name), runs["cws"].get(name)
        why = None
        if name in DJ_KNOWN:
            code, text_ = DJ_KNOWN[name]
            checks[name.lower() + "-known"] = bool(g) and g[1] == code and any(text_ in l for l in g[0])
            info += " %s: known (M4e);" % name
            continue
        if name in DJ_EXPECT and g and g[1] is not None:
            code, want = DJ_EXPECT[name]
            key = dj_key(name, g[0])
            why = None if g[1] == code and all(w in key for w in want) else "ending: code %s %s" % (g[1], key[-2:])
            why = why or dj_own(name, g[0])
            if c and dj_key(name, c[0]) != key:
                info += " %s: baseline ended %s;" % (name, dj_key(name, c[0])[-1:])
        elif not g or g[1] is None:
            why = "no run"
        elif not c or c[1] is None:
            why = "no baseline"
        elif g[1] != c[1]:
            why = "code %s, baseline %s" % (g[1], c[1])
        elif dj_key(name, g[0]) != dj_key(name, c[0]):
            diff = [l for l in dj_key(name, g[0]) if l not in dj_key(name, c[0])][:2]
            why = "output: " + " | ".join(diff or ["(lines missing)"])
        else:
            why = dj_own(name, g[0])
            if not why and dj_own(name, c[0]):   # the baseline's own (UCLOCK's race, wider in 86Box): not GLOS's
                info += " %s: baseline only, %s;" % (name, dj_own(name, c[0]))
        checks[name.lower()] = why is None
        if why:
            info += " %s: %s;" % (name, why)
    gl = text["glos"]
    reports = re.findall(r"^GLOS-CRASH why=(\S+) vec=(\w+)", gl, re.M)
    checks["crash-reports"] = reports == [("exception", "0e"), ("exception", "0d")]
    checks["crash-codes"] = (runs["glos"].get("CRASHME", [[], None])[1] == 255
                             and runs["glos"].get("CRASHGP", [[], None])[1] == 255)
    checks["crash-file"] = any(l.startswith("why=exception vec=0e") for l in runs["glos"].get("CRASHFILE", [[]])[0])
    log = os.path.join(ROOT, "out", "djtst-glos-" + tag, "serial.log")
    sym = subprocess.run([sys.executable, os.path.join(ROOT, "tools/symcrash.py"), log, "--exe",
                          os.path.join(ROOT, "build/dj/CRASHME.EXE")], capture_output=True, text=True).stdout
    checks["symcrash"] = re.search(r"^eip\s+\w+\s+_crash_here", sym, re.M) is not None and \
        re.search(r"^eip\s+\w+\s+_crash_gp", sym, re.M) is not None
    checks["vecchk"] = hx_vecchk(gl)
    checks["clean"] = "GLOS-PANIC" not in gl and "GLOS-WARN" not in gl and "DPMI-UNIMPL" not in gl
    # MULTISPN3's children ran as levels of its context (M4c).
    ms = gl[gl.find("HX-RUN-START MULTISPN3"):gl.find("HX-RUN MULTISPN3")]
    checks["multispn-levels"] = (len(re.findall(r"GLOS-DPMI start [^\n]* level=2 ", ms)) == 3      # each child's
                                 and len(re.findall(r"GLOS-DPMI exit code=\d+ level=2", ms)) == 3)  # start and exit
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("djtst-" + tag, "PASS" if not bad else "FAIL",
                               "" if not bad else " failed: " + " ".join(bad), info), not bad


def dpmi_tools(boot):
    """MGA-Glide's DJGPP tools on bf6, without GLOS and under it (--wrap):
    STACKPG (INT 31h's stack), MOUSETST (CuteMouse's PS/2 IRQ and its INT
    33h), JOYTEST (the game port, timed with uclock), SBBEEP (the Sound
    Blaster DAC at uclock pace, 440 Hz in the recording)."""
    res, info = {}, ""
    joy = ("@HX-TEST centre,1:joy:axis:0:-32767,2:joy:axis:0:32767,3:joy:axis:0:0,3:joy:axis:1:-32767,"
           "4:joy:axis:1:32767,5:joy:axis:1:0,5:joy:axis:2:-32767,6:joy:axis:2:32767,7:joy:axis:2:0,"
           "7:joy:axis:3:-32767,8:joy:axis:3:32767,9:joy:axis:3:0,10:joy:button:0:1,11:joy:button:1:1,"
           "12:joy:button:2:1,13:joy:button:3:1")
    tools = [("stackpg", "STACKPG", []),
             ("mouse", "MOUSETST", ["--mouse", "ps2", "--keys", "@HX-TEST driver,1:mouse:40:-20:1,2:mouse:40:-20:0"]),
             ("joy", "JOYTEST", ["--keys", joy]),
             ("wav", "SBBEEP", ["--sound", "sb16", "--wav", "--pre", "SET BLASTER=A220 I5 D1 H5 T6"])]
    for key, exe, extra in tools:
        path = os.path.join(MGA, "build/djgpp/%s.EXE" % exe)
        if not os.path.exists(path):
            res[key] = False
            info += " %s: no %s (make it in MGA-Glide)" % (key, path)
            continue
        common = ["--machine", "bf6", "--boot-cfg", boot, "--exe", path, "--timeout", "200", "--idle", "80"] + extra
        st0, base = run("tools-%s-base-%s" % (key, boot), common)
        st1, gl = run("tools-%s-glos-%s" % (key, boot), common + GLOS_FILES + ["--wrap", "C:\\TEST\\GLOS.EXE /RUN"])

        def lines(t):
            return sorted(re.sub(r"\b(ms|t|us|ticks|spin)=\S+", "", l.strip()) for l in t.splitlines()
                          if l.startswith("HX-TEST"))
        ok = st0 == "PASS" and st1 == "PASS" and "GLOS-DPMI start" in gl and "GLOS-PANIC" not in gl \
            and "GLOS-CRASH" not in gl and "DPMI-UNIMPL" not in gl
        if key == "wav":
            wav = os.path.join(ROOT, "out", "tools-wav-glos-%s" % boot, "audio.wav")
            ok = ok and wavcheck_run([sys.executable, os.path.join(MGA, "tools/loopa/wavcheck.py"), wav_for_check(wav), "--tone",
                                        "440"], capture_output=True).returncode == 0
        res[key] = ok
        if not ok:
            info += " %s: %s/%s" % (key, st0, st1)
    bad = [k for k, v in res.items() if not v]
    return "  %-22s %s%s" % ("tools-bf6-" + boot, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad) + info), not bad


def fmsynth_case(boot):
    """GLOS's FM synthesiser for DOS programs (sdk/fm, include/glos/fmsynth.h; 2026-11-26): FMSYNTH plays a General
    MIDI flute's F sharp (370 Hz) through it on 86Box's Sound Blaster 16's OPL3 at 388h, on plain DOS and in a GLOS
    session (GLOS.EXE /RUN: the chip the program's), and the recording has the tone both times. Judge it from a
    run on its own: under load --wav's recording has gaps (86Box behind the wall clock)."""
    path = os.path.join(ROOT, "build", "dj", "FMSYNTH.EXE")
    if not os.path.exists(path):
        return "  %-22s FAIL no %s (make build/dj/FMSYNTH.EXE)" % ("fmsynth-" + boot, path), False
    common = ["--machine", "bf6", "--boot-cfg", boot, "--sound", "sb16", "--wav", "--file", path + "=/TEST/FMSYNTH.EXE",
              "--timeout", "200", "--idle", "80"]
    checks, info = {}, ""
    for how, pre in (("dos", ""), ("glos", "C:\\TEST\\GLOS.EXE /RUN ")):
        st, text = run("fmsynth-%s-%s" % (how, boot), common + (GLOS_FILES if how == "glos" else []) + [
            "--cmd", "SERSAY HX-START fmsynth", "--cmd", pre + "C:\\TEST\\FMSYNTH.EXE 388 1500 > C:\\OUT\\FM.TXT",
            "--cmd", "SERSAY HX-DONE 0"])
        wav = os.path.join(ROOT, "out", "fmsynth-%s-%s" % (how, boot), "audio.wav")
        said = os.path.join(ROOT, "out", "fmsynth-%s-%s" % (how, boot), "files", "FM.TXT")
        said = open(said, "rb").read().decode("latin-1") if os.path.exists(said) else ""
        checks[how + "-ran"] = st == "PASS" and "FMSYNTH open port=388 chip=3" in said and "FMSYNTH played queued=0" in said
        checks[how + "-tone"] = os.path.exists(wav) and wavcheck_run(
            [sys.executable, os.path.join(MGA, "tools/loopa/wavcheck.py"), wav_for_check(wav), "--tone", "370"],
            capture_output=True).returncode == 0
        if how == "glos":
            checks["glos-session"] = "GLOS-SESSION begin" in text and "GLOS-PANIC" not in text
        if not checks[how + "-ran"]:
            info += " %s: %s %r" % (how, st, [l for l in said.splitlines() if l.startswith("FMSYNTH")][:3])
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("fmsynth-" + boot, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad) + info), not bad


# ---- M4c: HDPMI's regression tests (make m4c-inputs), HDPMI32i against GLOS

# Left out: interactive (WAITKEY, MOUEVNT*, NEWCLMZ starts a shell), HDPMI's
# own internals or privileges (DISPGDT, DISPIDT, PRVILEG0, SETCR0, SETCR4,
# SETMSR, EXC0ER0, I3102103 fault inside HDPMI, I4B8105 its VDS), a speed
# test (INTSPEED), EMUHLT, IRQ1EXC and IRQ12EXC (they wait for keys or the mouse under HDPMI32i too), and
# GETCLMZ (EXEC2D's helper). EXC0E2 prints with AH=09h through a 32-bit pointer, which HDPMI translates and a plain
# host passes to DOS as DS:DX, DS the host's real-mode stack: with that stack in upper memory (docs/upper-memory.md
# U3) no '$' ever comes and DOS prints for good (2026-11-03).
HR_SKIP = {"EXC0E2", "EMUHLT", "IRQ1EXC", "IRQ12EXC", "WAITKEY", "MOUEVNT1", "MOUEVNT2", "MOUEVNT3", "NEWCLMZ", "DISPGDT", "DISPIDT", "PRVILEG0", "SETCR0",
           "SETCR4", "SETMSR", "EXC0ER0", "I3102103", "I4B8105", "INTSPEED", "GETCLMZ"}


# Differences from HDPMI32i that are expected, and why (supervisor.md §13,
# §14, §20). A test that differs only in selector numbers (GLOS's client
# code selector is 97h where HDPMI's is 9Fh, its callbacks' stack another)
# needs no entry.
HR_KNOWN = {
    # HDPMI's own INT 21h translation for 32-bit clients (EXEC, 55h, AH=09h
    # from a 32-bit DS:EDX), which a plain DPMI host doesn't do.
    "EXEC2C": "hx-api", "EXEC2D": "hx-api", "INT2155": "hx-api",
    # An unhandled exception: the same exit code, but HDPMI prints its dump on
    # the program's output and GLOS writes GLOS-CRASH to the log (§19).
    "EXC00": "dump", "EXC05": "dump", "EXC06": "dump", "EXC07": "dump", "EXC0B": "dump", "EXC0C": "dump",
    "EXC0D": "dump", "EXC0E": "dump", "I3105032": "dump",
    "EXC11": "privileged",      # HDPMI sets CR0.AM for the client; a ring-3 client can't
    "EXAMPLE": "timing",        # the exit code counts IRQs
    # (EXC01MZ, single-step routing, differed only through 86Box's stale single-step trap: patch 0113, M4d.)
    "I3100001": "error-code",   # 0000h with CX=0: 8021h ([DPMI1.0]); HDPMI leaves AX=0
    # HDPMI refuses a second client started by the first; GLOS runs it as a level (M4c).
    "I3100002": "nested", "NEWCL": "nested", "NEWCL2": "nested",
    "I3100003": "layout",       # the host's own LDT layout
    # Pages 0507h has just made memory of (they were a device's, 0508h), which nobody has touched since: GLOS says
    # not accessed, not written (19h). HDPMI says so with XMS, and accessed and written (79h) without, which is how
    # this suite's cases boot.
    "I310508A": "fresh-page-bits",
    "I3103002": "xms",          # the HDPMI run has no XMS; GLOS's server has no 4309h handle table
    "I31090X": "iopl0",         # PUSHF shows the real IF at IOPL 0 (D20)
    # 0305h: GLOS has no state to save (size 0), HDPMI 1Ch; RAWJMP5 then loops
    # once more inside RUNOUT's window.
    "RAWJMP1": "state-size", "RAWJMP2": "state-size", "RAWJMP3": "state-size", "RAWJMP5": "state-size",
    "RAWJMP6": "iopl0",
    "RMCB7": "rmcb-fs",         # FS in a callback's register structure: HDPMI passes a selector, GLOS 0
    "RMCB8": "nest-limit",      # GLOS fails the 17th nested real-mode call; HDPMI exits fatally at 39
}


# Tests whose own output may be damaged, on a boot without HIMEM. Their printf writes a number's digits through DS
# at an address it took from EBP: in an exception handler, on the host's locked stack, that is low memory at the
# stack's offset (3F5xh with GLOS's 16 KB stack; F5xh under HDPMI), and there FreeDOS has its disk buffers when it
# isn't loaded high. Which buffer holds the test's own output file then depends on what is where on the disk: when
# it is the one at that address, a few bytes of a line are the digits printed after them (M6 step H: the loader
# grew, the files moved, and both tests' lines changed). Nothing of GLOS's is wrong in either case.
HR_SCRIBBLE = {"I3102101", "I3102102"}


def hr_tests():
    d = os.path.join(ROOT, "build", "hdpmireg")
    return sorted((f[:-4].upper(), f) for f in os.listdir(d) if f.lower().endswith(".exe")) if os.path.isdir(d) else []


def hdpmireg(profile, boot):
    """HDPMI's regression tests by RUNOUT, under HDPMI32i (their baseline)
    and GLOS: each test's exit code and output, compared."""
    tag = "%s-%s" % (profile, boot)
    tests = [(n, f) for n, f in hr_tests() if n not in HR_SKIP]
    bat = os.path.join(ROOT, "out", "hdpmireg-" + tag + ".bat")
    with open(bat, "w", newline="\r\n") as f:
        for n, _ in tests:
            f.write("C:\\TEST\\RUNOUT.EXE %s C:\\TEST\\HR\\%s.EXE\n" % (n, n))
    files = ["--file", bat + "=/TEST/HR.BAT", "--file", "build/ow/dos/RUNOUT.EXE=/TEST/RUNOUT.EXE"]
    for n, fn in hr_tests():                    # GETCLMZ too: EXEC2D starts it
        files += ["--file", "build/hdpmireg/%s=/TEST/HR/%s.EXE" % (fn, n)]
    # Some wait for a key at the end (EXAMPLE): Enter, then Esc, a few seconds
    # into each; RUNOUT drops what a quicker test left in the buffer.
    keys = ",".join("@HX-RUN-START %s,6:0x1c,8:0x01" % n for n, _ in tests)
    common = ["--machine", profile, "--boot-cfg", boot, "--timeout", "2400", "--idle", "240", "--keys", keys,
              "--cmd", "SERSAY HX-START hdpmireg", "--cmd", "CD \\TEST\\HR"] + files
    end = ["--cmd", "SERSAY HX-DONE 0"]
    hosts = {"hdpmi": common + ["--file", HX + "/HDPMI32I.EXE=/HX/HDPMI32I.EXE", "--cmd", "HDPMI32I -r",
                                "--cmd", "CALL C:\\TEST\\HR.BAT"] + end,
             "glos": common + GLOS_FILES + ["--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE /RUN C:\\TEST\\HR.BAT",
                                            "--cmd", "VECCHK check"] + end}
    procs = {h: run("hdpmireg-%s-%s" % (h, tag), a, background=True) for h, a in hosts.items()}
    text, status = {}, {}
    for h, pr in procs.items():
        pr.wait()
        out = os.path.join(ROOT, "out", "hdpmireg-%s-%s" % (h, tag))
        log = os.path.join(out, "serial.log")
        text[h] = open(log, "rb").read().decode("latin-1").replace("\r", "") if os.path.exists(log) else ""
        status[h] = open(os.path.join(out, "status")).read().strip() if os.path.exists(os.path.join(out, "status")) else "?"
    runs = {h: dj_runs(t) for h, t in text.items()}
    same, sel, known, new, gone = [], [], [], [], []
    for n, _ in tests:
        g, h = runs["glos"].get(n), runs["hdpmi"].get(n)
        if g and h and g[1] == h[1] and hr_norm(g[0]) == hr_norm(h[0]):
            (gone if n in HR_KNOWN else same).append(n)
        elif g and h and g[1] == h[1] and hr_sel(g[0]) == hr_sel(h[0]):
            (gone if n in HR_KNOWN else sel).append(n)
        elif n in HR_KNOWN or (n in HR_SCRIBBLE and g and h and g[1] == h[1] and len(g[0]) == len(h[0])):
            known.append(n)                     # (a scribbled one: the same exit code and as many lines)
        else:
            new.append(n)
    ok = not new and all(v == "PASS" for v in status.values())
    return "  %-22s %s same=%d selectors=%d known=%d%s%s%s" % (
        "hdpmireg-" + tag, "PASS" if ok else "FAIL", len(same), len(sel), len(known),
        " differ: " + " ".join(new) if new else "", " (known, now alike: %s)" % " ".join(gone) if gone else "",
        "" if all(v == "PASS" for v in status.values()) else " runs=%s" % status), ok


def hr_norm(lines):
    """A test's lines with what is the host's own (addresses, HDPMI banners)
    made comparable: hex numbers of 3 or more digits become #."""
    return [re.sub(r"\b[0-9A-Fa-f]{3,8}h?\b", "#", l).rstrip() for l in lines]


def hr_sel(lines):
    """hr_norm, and two-digit hex after = or : too (selectors)."""
    return [re.sub(r"(?<=[=:])[0-9A-Fa-f]{2}\b", "#", l) for l in hr_norm(lines)]



# ---- M4c: ecm's lDebugX stepping his dpmimini.com (make m4c-inputs)

def ecm(profile, boot):
    """lDebugX, a debugger that follows its program into protected mode,
    runs ecm's dpmimini.com from tests/ecm/script.txt (go to each of its
    breakpoints, registers, a trace step) under HDPMI32i and GLOS: the same
    output but for selectors and addresses."""
    tag = "%s-%s" % (profile, boot)
    files = ["--file", "build/ow/dos/RUNOUT.EXE=/TEST/RUNOUT.EXE", "--file", "build/ecm/ldebugx.com=/TEST/ECM/LDEBUGX.COM",
             "--file", "build/ecm/dpmimini.com=/TEST/ECM/DPMIMINI.COM", "--file", "tests/ecm/script.txt=/TEST/ECM/SCRIPT.TXT"]
    line = "C:\\TEST\\RUNOUT.EXE ECM C:\\TEST\\ECM\\LDEBUGX.COM C:\\TEST\\ECM\\DPMIMINI.COM < C:\\TEST\\ECM\\SCRIPT.TXT"
    common = ["--machine", profile, "--boot-cfg", boot, "--timeout", "600", "--idle", "120",
              "--cmd", "SERSAY HX-START ecm", "--cmd", "CD \\TEST\\ECM"] + files
    end = ["--cmd", "SERSAY HX-DONE 0"]
    bat = os.path.join(ROOT, "out", "ecm-" + tag + ".bat")
    with open(bat, "w", newline="\r\n") as f:
        f.write(line + "\n")
    hosts = {"hdpmi": common + ["--file", HX + "/HDPMI32I.EXE=/HX/HDPMI32I.EXE", "--cmd", "HDPMI32I -r", "--cmd", line] + end,
             "glos": common + GLOS_FILES + ["--file", bat + "=/TEST/ECM.BAT", "--cmd", "VECCHK save",
                                            "--cmd", "C:\\TEST\\GLOS.EXE /RUN C:\\TEST\\ECM.BAT", "--cmd", "VECCHK check"] + end}
    procs = {h: run("ecm-%s-%s" % (h, tag), a, background=True) for h, a in hosts.items()}
    text = {}
    for h, pr in procs.items():
        pr.wait()
        log = os.path.join(ROOT, "out", "ecm-%s-%s" % (h, tag), "serial.log")
        text[h] = open(log, "rb").read().decode("latin-1").replace("\r", "") if os.path.exists(log) else ""
    runs = {h: dj_runs(t).get("ECM") for h, t in text.items()}
    g, hd = runs["glos"], runs["hdpmi"]
    ok = bool(g and hd and g[1] == hd[1] and hr_norm(g[0]) == hr_norm(hd[0]))
    ok = ok and hx_vecchk(text["glos"]) and "GLOS-PANIC" not in text["glos"]
    info = ""
    if g and hd and not ok:
        a, b = hr_norm(g[0]), hr_norm(hd[0])
        info = " first difference: %r / %r" % next(((x, y) for x, y in zip(a, b) if x != y), (len(a), len(b)))
    return "  %-22s %s%s" % ("ecm-" + tag, "PASS" if ok else "FAIL", info), ok


GOLDEN = os.path.join(ROOT, "tests/loopa/golden.txt")      # "NAME SHA256" lines


def png_pixels(data):
    """(width, height, sha256 of the decoded scanlines) of a PNG, or None."""
    import hashlib
    import struct
    import zlib
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        return None
    p, idat, w, h = 8, b"", 0, 0
    while p + 12 <= len(data):
        n = struct.unpack(">I", data[p:p + 4])[0]
        kind, body = data[p + 4:p + 8], data[p + 8:p + 8 + n]
        if zlib.crc32(kind + body) != struct.unpack(">I", data[p + 8 + n:p + 12 + n])[0]:
            return None
        if kind == b"IHDR":
            w, h = struct.unpack(">II", body[:8])
        elif kind == b"IDAT":
            idat += body
        p += 12 + n
    return w, h, hashlib.sha256(zlib.decompress(idat)).hexdigest()


def api_version():
    """The API's version as include/glos/api.h has it now ((major << 16) | minor)."""
    src = open(os.path.join(ROOT, "include", "glos", "api.h")).read()
    major = int(re.search(r"#define GLOS_MAJOR\s+(\d+)", src).group(1))
    minor = int(re.search(r"#define GLOS_MINOR\s+(\d+)", src).group(1))
    return major << 16 | minor


def golden(name, value):
    """value against tests/loopa/golden.txt; GLOS_GOLDEN=update records it instead."""
    lines = dict(l.split() for l in open(GOLDEN) if l.strip()) if os.path.exists(GOLDEN) else {}
    if os.environ.get("GLOS_GOLDEN") == "update":
        lines[name] = value
        with open(GOLDEN, "w") as f:
            f.writelines("%s %s\n" % kv for kv in sorted(lines.items()))
        return True
    return lines.get(name) == value


class Agent:
    """GLOS headless (the agent) in a background Loop A run with the test keys,
    and OpenSSH's ssh to it through SLiRP's forward of port 22 (on the host)."""

    def __init__(self, name, profile, card, args, timeout=600, files=True, idle=300):
        import socket
        import tempfile
        s = socket.socket()
        s.bind(("0.0.0.0", 0))
        self.port = s.getsockname()[1]
        s.close()
        self.proc = run(name, os.environ.get("SSH_EXTRA", "").split() + [
            "--machine", profile, "--net", card, "--net-fwd", "%d:22" % self.port, "--timeout", str(timeout),
            "--idle", str(idle)] + (GLOS_FILES + KEYS if files else []) + args, background=True)   # (files: a native
                                                                    # boot's disk has them: --hdd takes none)
        self.autoexec = NATIVE and files        # (a native run's RUN.BAT is run by GLOS, after it starts: listening)
        self.serial = os.path.join(ROOT, "out", self.proc.run_name, "serial.log")
        self.restarts = getattr(self.proc, "native_starts", 1) - 1     # (N7: glos exits to make restarts natively)
        self.tmp = tempfile.mkdtemp()
        self.key, known = os.path.join(self.tmp, "client"), os.path.join(self.tmp, "known")
        open(self.key, "w").write(open(os.path.join(ROOT, "tests/keys/client")).read())
        os.chmod(self.key, 0o600)
        open(known, "w").write("[127.0.0.1]:%d %s" % (self.port,
                                                      open(os.path.join(ROOT, "tests/keys/hostkey.pub")).read()))
        self.base = ["ssh", "-p", str(self.port), "-o", "IdentitiesOnly=yes", "-o", "BatchMode=yes",
                     "-o", "StrictHostKeyChecking=yes", "-o", "UserKnownHostsFile=" + known,
                     "-o", "ConnectTimeout=60", "-o", "LogLevel=ERROR"]
        self.opts = self.base + ["-i", self.key]

    def log(self):
        return open(self.serial, "rb").read().decode("latin-1").replace("\r", "") \
            if os.path.exists(self.serial) else ""

    def listening(self, limit=240, after=None):
        """GLOS up with its network and listening (after the line `after`, for a second start)."""
        import time
        t0 = time.time()
        while time.time() - t0 < limit:
            text = self.log()
            if after:                           # (natively a RUN.BAT line, HX-..., comes after its own start's
                k = text.rfind("GLOS-BOOT step=start", 0, text.index(after)) \
                    if NATIVE and after.startswith("HX-") and after in text else -1   # network and SSH: from that
                text = text[k:] if k >= 0 else text[text.index(after):] if after in text else ""    # start; a
                                                # command's line, glos reboot's, ends its own start: after it)
            if ("GLOS-NET dhcp" in text or "GLOS-NET cable member" in text) and "GLOS-SSH listen" in text \
                    and (not self.autoexec or "GLOS-SHELL autoexec done" in text):
                return True                     # (an address by a card, or by a cable that is the PC's network;
                                                # natively, RUN.BAT's lines before GLOS.EXE done as well)
            time.sleep(1)
        return False

    def ssh(self, cmd, keyfile=None, timeout=180, input=None):
        if self.restarts and cmd.strip() == "glos exit":    # (N7: natively no DOS starts GLOS again after it: the
            cmd, self.restarts = "glos restart", self.restarts - 1      # PC restarts, RUN.BAT's next stage: native_args)
        p = subprocess.run((self.base + ["-i", keyfile] if keyfile else self.opts) + ["glos@127.0.0.1", cmd],
                           capture_output=True, timeout=timeout, input=input)
        return p.returncode, p.stdout.decode("latin-1"), p.stderr.decode("latin-1")

    def wait(self):
        self.proc.wait()
        if getattr(self.proc, "native_img", None):  # (N7: a native run's C:\\OUT, as run.py takes the golden disk's)
            native_collect(self.proc.run_name, self.proc.native_img)
        return self.log()


def mem_largest(text):
    """MEM /C's largest executable program size in bytes, or -1."""
    m = re.search(r"Largest executable program size\s+\d+K \(([\d,]+) bytes\)", text)
    return int(m.group(1).replace(",", "")) if m else -1


def xfer_case(profile, boot):
    """The DOS server's transfer buffer at the top of conventional memory (kernel/dos/dos.c, 2026-11-09): an SFTP
    session open (the server held, so its 32 KB buffer is a DOS block), STUBTSR started as a job goes resident
    below the buffer, not above it, and DOS's allocation strategy is its own again (first fit); the session closed,
    the buffer is freed at the next job and leaves no hole under the TSR."""
    import time
    tag = "%s-%s" % (profile, boot)
    cfg = batfile("xfer-%s/GLOS.CFG" % tag, ["; jobs.py xfer", "[time]", "sntp = off"])
    agent = Agent("xfer-" + tag, profile, "ne2kpci" if profile == "bf6" else "ne2k", [
        "--boot-cfg", boot, "--file", cfg + "=/TEST/GLOS.CFG", "--file", "build/ow/dos/STUBTSR.EXE=/TEST/STUBTSR.EXE",
        "--cmd", "SERSAY HX-START xfer", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks = {"up": False, "held": False, "tsr": False, "below": False, "strategy": False, "nohole": False}
    info, sftp = "", None

    def until(what, limit, start=0):
        t0 = time.time()
        while time.time() - t0 < limit and what not in agent.log()[start:]:
            time.sleep(1)
        return what in agent.log()[start:]
    try:
        checks["up"] = agent.listening()
        if checks["up"]:
            _, before, _ = agent.ssh("MEM /C")                 # (GLOS.CFG's buffer freed by then: the agent waits)
            mark = len(agent.log())
            sftp = subprocess.Popen(["sftp", "-P", str(agent.port)] + agent.base[3:] + ["-i", agent.key, "-b", "-",
                                    "glos@127.0.0.1"], stdin=subprocess.PIPE, stdout=subprocess.DEVNULL,
                                    stderr=subprocess.DEVNULL)
            sftp.stdin.write(b"ls /C/\n")
            sftp.stdin.flush()
            checks["held"] = until("GLOS-DOS xfer seg=", 120, mark)
            _, out, _ = agent.ssh("C:\\TEST\\STUBTSR.EXE")
            m = re.search(r"HX-STUBTSR psp=(\w+) kept=\d+ other=\d+ strat=(\d+)", out)
            x = re.findall(r"GLOS-DOS xfer seg=(\w+)", agent.log()[mark:])
            checks["tsr"] = bool(m)
            if m and x:
                info += " tsr=%s xfer=%s strat=%s" % (m.group(1).lower(), x[-1], m.group(2))
                checks["below"] = int(m.group(1), 16) < int(x[-1], 16)
                checks["strategy"] = m.group(2) == "0"
            sftp.stdin.write(b"quit\n")
            sftp.stdin.close()
            sftp.wait(timeout=60)
            sftp = None
            _, after, _ = agent.ssh("MEM /C")                  # (a job: the stub frees the unheld buffer first)
            b, a = mem_largest(before), mem_largest(after)
            info += " largest=%d->%d" % (b, a)
            checks["nohole"] = b > 0 and 0 <= b - a <= 1024     # (the TSR's 256 bytes and its block's header)
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        info += " timeout"
    finally:
        if sftp:
            sftp.kill()
    text = agent.wait()
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("xfer-" + tag, "PASS" if not bad else "FAIL", info + (" failed: " + " ".join(bad) if bad else "")), not bad


def reboot_case(profile, card):
    """glos reboot (M5 A5): refused while a job runs, then the machine resets, comes up and starts GLOS again
    (Loop A's boot runs the same RUN.BAT), which answers and leaves."""
    import time
    tag = "reboot-%s-%s" % (profile, card)
    agent = Agent("ssh-" + tag, profile, card, ["--cmd", "SERSAY HX-START reboot", "--cmd", "C:\\TEST\\GLOS.EXE",
                                                "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks = {"listen": agent.listening()}
    try:
        slow = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "WAITSEC 100"], stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL)
        t0 = time.time()
        while time.time() - t0 < 120 and 'cmd="WAITSEC 100"' not in agent.log():
            time.sleep(0.5)
        rc, _, err = agent.ssh("glos reboot")
        checks["refused"] = rc == 1 and "a job is running" in err
        checks["kill"] = agent.ssh("glos kill")[0] == 0 and slow.wait(timeout=120) == 255
        checks["reboot"] = agent.ssh("glos reboot")[0] == 0
        t0 = time.time()
        while time.time() - t0 < 400 and agent.log().count("GLOS-SSH listen") < 2:
            time.sleep(1)
        while time.time() - t0 < 400 and agent.log().count("GLOS-NET dhcp") < 2:
            time.sleep(1)
        rc, out, _ = agent.ssh("glos ver")
        checks["again"] = rc == 0 and out.startswith("GLOS ")
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["line"] = "GLOS-REBOOT\n" in text and said_lines(text, "HX-START reboot") == 2
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("ssh-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad)), \
        not bad


def killed_case(profile, card):
    """Clients killed while GLOS writes to them (bench C, 2026-11-27, found by ROSS): each of five SSH clients
    starts `glos log --follow` and is killed (SIGKILL) while the log streams, so the host's side resets the
    connection with output still queued in GLOS's ring. GLOS's four connection slots must come free again
    (kernel/ssh/sshd.c: a slot whose pcb lwIP dropped was kept for ever, and four such refused every connection,
    "GLOS-SSH refuse reason=busy"): a sixth connection runs its command, and the log has no refusal. (86Box's
    SLiRP doesn't hand the guest the host's reset as bench C's network did: unfixed, this passed too. It guards the
    close path for killed clients; the reset itself is the code's: on_err, then a ring nothing can drain.)"""
    import time
    tag = "killed-%s-%s" % (profile, card)
    big = os.path.join(ROOT, "out", tag + "-big.dat")   # (not in the run's own directory: run.py empties it)
    os.makedirs(os.path.dirname(big), exist_ok=True)
    with open(big, "wb") as f:
        f.write(b"".join(b"line %07d of a file too big to be read at once by a client that stopped\r\n" % i
                         for i in range(40000)))
    agent = Agent("ssh-" + tag, profile, card, ["--file", big + "=/TEST/BIG.DAT", "--cmd", "SERSAY HX-START killed",
                                                "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"],
                  timeout=600)
    checks = {"listen": agent.listening()}
    try:
        # A client that stops reading: its pipe and socket fill, then TCP's window, then GLOS's ring; killed then,
        # the host's side resets the connection with output still in the ring (bench C's runner, killed hung).
        for i in range(5):
            cl = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "type C:\\TEST\\BIG.DAT"],
                                  stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
            time.sleep(8)
            cl.kill()
            cl.wait()
        time.sleep(3)
        rc, out, _ = agent.ssh("glos ver", timeout=60)
        checks["sixth"] = rc == 0 and "GLOS" in out
        checks["no-refusal"] = "refuse reason=busy" not in agent.log()
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % (tag, "PASS" if not bad else "FAIL", " failed: " + " ".join(bad) if bad else ""), not bad


def cli_case(profile, card):
    """The command-line tools of C1 (docs/v1/cli.md, 2026-11-27) on a real GLOS, over SSH: what the host tests can't
    show, the kernel's side. MEM's figures from DOS's own MCB chain and GLOS's XMS (640K conventional, a free block
    that is most of it), MEM /C's program list; CHKDSK's summary from the volume's figures; TREE, LABEL (shown),
    KEYB and MODE's status; FIND, SORT and FC through pipes and files; DISK C: (the partition behind a letter); and
    FORMAT C:, SYS C: and FDISK, which must refuse or only say what they would do on the disk GLOS runs from.
    Everything said goes to out/ssh-cli-*/cli.txt for the eye."""
    tag = "cli-%s-%s" % (profile, card)
    agent = Agent("ssh-" + tag, profile, card, ["--cmd", "SERSAY HX-START cli", "--cmd", "C:\\TEST\\GLOS.EXE",
                                                "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks = {"listen": agent.listening()}
    said = []

    def run(cmd):
        rc, out, err = agent.ssh(cmd, timeout=120)
        said.append("> %s  (exit %d)\n%s%s" % (cmd, rc, out, err))
        return rc, out + err
    try:
        rc, out = run("mem")
        m = re.search(r"Conventional\s+(\d+)K", out)
        big = re.search(r"Largest executable program size\s+(\d+)K", out)
        checks["mem"] = rc == 0 and m is not None and int(m.group(1)) == 640 and big is not None \
            and 400 <= int(big.group(1)) <= 640
        rc, out = run("mem /c")
        checks["mem-c"] = rc == 0 and ("GLOS" if NATIVE else "COMMAND") in out.upper()     # (natively GLOS's
        # shell is the shell: no COMMAND.COM stays; GLOS's own block, named as hosted)
        rc, out = run("chkdsk c:")
        checks["chkdsk"] = rc == 0 and "bytes total disk space" in out and "bytes available on disk" in out
        rc, out = run("dir /s /b /o:n c:\\test")     # (C1e: DIR's switches)
        small = "COMMAND  COM" if NATIVE else "GLOS     EXE"    # (natively C:\TEST has no GLOS.EXE)
        checks["dir-s"] = rc == 0 and "C:\\TEST\\GLOSK.BIN" in out.upper() and "C:\\TEST\\KEYS\\" in out.upper()
        rc, out = run("dir /a:-d /o:-s c:\\test")
        checks["dir-o"] = rc == 0 and 0 <= out.upper().find("GLOSK") < out.upper().find(small) \
            and "<DIR>" not in out
        rc, out = run("tree c:\\test")
        checks["tree"] = rc in (0, 1) and ("Folder PATH listing" in out or "Directory PATH listing" in out
                                           or "No subdirectories exist" in out)
        rc, out = run("label c:")
        checks["label"] = "Volume Serial Number is" in out
        was = re.search(r"Volume in drive C is (.*?)\s*\r?$", out, re.M)
        rc, out = run("label c:glos cli")          # (FreeDOS's kernel makes no label by DOS's FCB calls: refused;
        rc2, out2 = run("vol c:")                  # GLOS's own DOS makes it, natively)
        if NATIVE:
            checks["label-set"] = rc == 0 and "Volume in drive C is GLOS CLI" in out2
        else:
            checks["label-refused"] = rc != 0 and "FreeDOS" in out and "GLOS CLI" not in out2 \
                and (not was or ("Volume in drive C is " + was.group(1)) in out2)
        rc, out = run("CONFIG GET REGION CODEPAGE")    # (glos config's words in capitals, as at a DOS prompt)
        checks["config-caps"] = rc == 0 and out.strip() != "" and "no such" not in out and "usage" not in out
        rc, out = run("keyb")
        checks["keyb"] = "Current keyboard code" in out
        rc, out = run("mode con")
        checks["mode"] = "Columns=" in out and "Lines=" in out
        run("echo pear> c:\\test\\f1.txt")
        run("echo apple>> c:\\test\\f1.txt")
        run("echo pear> c:\\test\\f2.txt")
        rc, out = run("type c:\\test\\f1.txt | sort")
        checks["sort"] = rc == 0 and out.replace("\r", "").startswith("apple\npear")
        rc, out = run("find /c \"pear\" c:\\test\\f1.txt")
        checks["find"] = rc == 0 and re.search(r"F1\.TXT: 1", out.upper()) is not None
        rc, out = run("fc c:\\test\\f1.txt c:\\test\\f2.txt")
        checks["fc"] = "Comparing files" in out and "*****" in out
        rc, out = run("disk c:")
        checks["disk-letter"] = rc == 0 and "partition" in out.lower()
        rc, out = run("format c:")
        checks["format-refused"] = rc != 0 or "would" in out.lower() or "refuse" in out.lower() or "/y" in out.lower()
        rc, out = run("sys c:")
        checks["sys-refused"] = rc != 0 or "would" in out.lower() or "/y" in out.lower()
        rc, out = run("fdisk")
        checks["fdisk"] = "DISK" in out
        checks["net"] = agent.ssh("glos ver")[0] == 0
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    finally:
        with open(os.path.join(ROOT, "out", agent.proc.run_name, "cli.txt"), "w") as f:     # (LOOPA_SUFFIX's)
            f.write("\n".join(said))
    text = agent.wait()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % (tag, "PASS" if not bad else "FAIL", " failed: " + " ".join(bad) if bad else ""), not bad


def window_box(png):
    """The desktop's one window in a shot: its frame's box (left, top, right, bottom), from the desktop's own colour
    at the screen's corner (MGA-Glide's PNG reader, as same_screen's), or None."""
    sys.path.insert(0, os.path.join(MGA, "tools", "loopa"))
    import png as mga_png
    try:
        w, h, p = mga_png.read_png(png)
    except (OSError, ValueError, AssertionError):
        return None
    bg = p[(2 * w + 2) * 3:(2 * w + 2) * 3 + 3]
    xs, ys = [], []
    for y in range(0, h - 30, 2):               # (the task bar at the bottom left out)
        for x in range(0, w, 2):
            if p[(y * w + x) * 3:(y * w + x) * 3 + 3] != bg:
                xs.append(x), ys.append(y)
    return (min(xs), min(ys), max(xs), max(ys)) if xs else None


def shot_pixel(png, at):
    """A shot's pixel at (x, y), RGB bytes, or None (MGA-Glide's PNG reader)."""
    sys.path.insert(0, os.path.join(MGA, "tools", "loopa"))
    import png as mga_png
    try:
        w, h, p = mga_png.read_png(png)
    except (OSError, ValueError, AssertionError):
        return None
    x, y = at
    return p[(y * w + x) * 3:(y * w + x) * 3 + 3] if 0 <= x < w and 0 <= y < h else None


def termmachine_case(profile, vcard, card):
    """N6c end to end (docs/v1/native-dos.md; the owner's choices of 2026-11-29: DOS text programs through xterm, in
    the Terminal in the card's ROM font, as seamless as possible), on a native boot: in the Terminal (TERM.EXE, a
    window on the desktop) its shell runs SCRDRAW, whose profile says machine = 1, so it runs in a machine of its
    own; the machine sends the alternate screen and its screen's size (CSI ?1049h, 8;25;80 t, 4;400;640 t), and the
    Terminal takes the ROM's 8x16 font, its window fitted (TERM rom-font height=16 cols=80 rows=25); when the
    program ends, ?1049l, and the Terminal's own font and the shell's lines come back (TERM rom-font back). A shot
    of each; the machine started and ended (GLOS-NDOS start/end, code 0). The Terminal is in the ROM's 8x16 from
    its start, the shell too (the owner, 2026-11-30: "as seamless as possible"), so before, during and after, its
    window is the same: the three shots' window the same size and place (only the text differs); and in DOS's colours
    (the owner, 2026-11-30: "DOS's: grey on black"), so the empty screen below the text is the same colour before as
    in the program's."""
    import threading
    import time
    tag = "%s-%s" % (profile, vcard)
    name = "termmach-" + tag
    if not NATIVE:
        return "  %-22s PASS skipped: a native boot's machines (LOOPA_NATIVE=1)" % name, True
    cfg = batfile("termmach-%s/GLOS.CFG" % tag, ["; jobs.py desk, N6c's Terminal and machines", "[program SCRDRAW.EXE]",
                                                "machine = 1"])
    agent = Agent(name, profile, card, ["--card", vcard, "--file", "build/apps/TERM.EXE=/TEST/TERM.EXE",
                                        "--file", "build/ow/dos/SCRDRAW.EXE=/TEST/SCRDRAW.EXE",
                                        "--file", cfg + "=/TEST/GLOS.CFG",
                                        "--cmd", "SERSAY HX-START termmach", "--cmd", "C:\\TEST\\GLOS.EXE",
                                        "--cmd", "SERSAY HX-DONE 0"], timeout=1200)
    checks, notes, lines = {"listen": agent.listening()}, [], []
    out = os.path.join(ROOT, "out", agent.proc.run_name)

    def reader(p):
        for raw in iter(p.stdout.readline, b""):
            lines.append(raw.decode("latin-1").rstrip("\r\n"))

    def until(text, limit=120):
        t0 = time.time()
        while time.time() - t0 < limit:
            if any(l.startswith(text) for l in lines):
                return True
            time.sleep(0.3)
        notes.append("waited for %r" % text)
        return False

    def shot(n):
        p = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=180)
        open(os.path.join(out, n), "wb").write(p.stdout)
    term = None
    try:
        agent.ssh("glos display on")
        t0 = time.time()
        while time.time() - t0 < 60 and " 800x600x16 " not in agent.ssh("glos display")[1]:
            time.sleep(0.5)
        term = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\TERM.EXE -log"], stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT)
        threading.Thread(target=reader, args=(term,), daemon=True).start()
        checks["fonts"] = until("TERM rom-fonts 16=1 14=1 8=1")
        checks["rom-default"] = until("TERM rom-font default on")
        time.sleep(4)
        agent.ssh("glos type c:\\n")
        agent.ssh("glos type cd \\\\test\\n")
        time.sleep(2)
        shot("before.png")
        agent.ssh("glos type scrdraw wait 8\\n")
        checks["rom16"] = until("TERM rom-font height=16 cols=80 rows=25")
        time.sleep(3)
        shot("machine16.png")
        checks["back"] = until("TERM rom-font back", 120)
        time.sleep(2)
        shot("back.png")
        agent.ssh("glos type exit\\n")
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    finally:
        if term:
            term.kill()
        with open(os.path.join(out, "term.txt"), "w") as f:
            f.write("\n".join(lines))
    frames = [window_box(os.path.join(out, n)) for n in ("before.png", "machine16.png", "back.png")]
    checks["same-window"] = frames[0] is not None and frames[0] == frames[1] == frames[2]
    if not checks["same-window"]:
        notes.append("windows %s" % frames)
    if frames[0]:                               # (a point of the empty screen low in the window, left of any text)
        at = (frames[0][0] + 16, frames[0][3] - 48)
        cols = [shot_pixel(os.path.join(out, n), at) for n in ("before.png", "machine16.png", "back.png")]
        checks["same-colours"] = cols[0] is not None and cols[0] == cols[1] == cols[2]
        if not checks["same-colours"]:
            notes.append("background at %s: %s" % (at, cols))
    text = agent.wait()
    checks["machine"] = bool(re.search(r"GLOS-NDOS start prog=SCRDRAW\.EXE .* drives=system", text)) \
        and bool(re.search(r"GLOS-NDOS end prog=SCRDRAW\.EXE code=0 ", text))
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text and "GLOS-NDOS fault" not in text
    bad = [k for k, v in checks.items() if not v]
    info = (" " + "; ".join(notes)) if bad and notes else ""
    return "  %-22s %s%s" % (name, "PASS" if not bad else "FAIL", (" failed: " + " ".join(bad) if bad else "") + info), \
        not bad


def termrom_case(profile, vcard, card):
    """N6c's Terminal side (docs/v1/native-dos.md; the owner's choices of 2026-11-29): a DOS program that takes the
    tab's alternate screen and says its screen's size (CSI 8;rows;cols t, CSI 4;height;width t, as GLOS's machines
    send them: here TYPE of a file that holds them) has it in the card's own ROM font of that height, 8x16 for 25
    rows of 400 pixels, 8x8 for 50, the window fitted; when it leaves the alternate screen the tab's own font and
    size come back. And the desktop asked for with no size: 800x600x16, its default. A shot of each screen; the
    Terminal's own ground DOS's black in the shell's and the program's alike (the owner, 2026-11-30: "DOS's: grey on
    black"), by the black pixels each has beyond the desktop's own shot."""
    import threading
    import time
    tag = "%s-%s" % (profile, vcard)
    d = os.path.join(ROOT, "out", "termrom-" + tag + "-files")
    os.makedirs(d, exist_ok=True)
    box = b"\xc9" + b"\xcd" * 20 + b"\xbb\r\n\xba DOS's own screen  \xba\r\n\xc8" + b"\xcd" * 20 + b"\xbc\r\n"
    files = {"ROM16.TXT": b"\x1b[?1049h\x1b[8;25;80t\x1b[4;400;640t\x1b[2J\x1b[H" + box + b"\x01\x02\x03 \xb0\xb1\xb2\xdb\r\n",
             "ROM50.TXT": b"\x1b[?1049h\x1b[8;50;80t\x1b[4;400;640t\x1b[2J\x1b[H" + box + b"eight by eight\r\n",
             "ROMOFF.TXT": b"\x1b[?1049l"}
    args = ["--card", vcard, "--file", "build/apps/TERM.EXE=/TEST/TERM.EXE"]
    for n, b in files.items():
        open(os.path.join(d, n), "wb").write(b)
        args += ["--file", "%s=/TEST/%s" % (os.path.relpath(os.path.join(d, n), ROOT), n)]
    agent = Agent("termrom-" + tag, profile, card, args + ["--cmd", "SERSAY HX-START termrom", "--cmd", "C:\\TEST\\GLOS.EXE",
                                                         "--cmd", "SERSAY HX-DONE 0"], timeout=1200)
    checks, notes, lines = {"listen": agent.listening()}, [], []
    out = os.path.join(ROOT, "out", agent.proc.run_name)

    def reader(p):
        for raw in iter(p.stdout.readline, b""):
            lines.append(raw.decode("latin-1").rstrip("\r\n"))

    def until(text, limit=90):
        t0 = time.time()
        while time.time() - t0 < limit:
            if any(l.startswith(text) for l in lines):
                return True
            time.sleep(0.3)
        notes.append("waited for %r" % text)
        return False

    def shot(name):
        p = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=180)
        open(os.path.join(out, name), "wb").write(p.stdout)
    term = None
    try:
        checks["default"] = agent.ssh("glos display on")[0] == 0
        t0 = time.time()
        while time.time() - t0 < 60 and " 800x600x16 " not in agent.ssh("glos display")[1]:
            time.sleep(0.5)
        checks["default"] = checks["default"] and " 800x600x16 " in agent.ssh("glos display")[1] \
            and "GLOS-DISPLAY default 800x600x16" in agent.log()
        time.sleep(2)
        shot("desk.png")
        term = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\TERM.EXE -log"], stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT)
        threading.Thread(target=reader, args=(term,), daemon=True).start()
        checks["fonts"] = until("TERM rom-fonts 16=1 14=1 8=1")
        time.sleep(4)
        agent.ssh("glos type c:\\n")
        agent.ssh("glos type type \\\\test\\\\rom16.txt\\n")
        checks["rom16"] = until("TERM rom-font height=16 cols=80 rows=25")
        time.sleep(3)
        shot("rom16.png")
        agent.ssh("glos type type \\\\test\\\\romoff.txt\\n")
        checks["back"] = until("TERM rom-font back")
        n_back = sum(l.startswith("TERM rom-font back") for l in lines)
        agent.ssh("glos type type \\\\test\\\\rom50.txt\\n")
        checks["rom8"] = until("TERM rom-font height=8 cols=80 rows=50")
        time.sleep(3)
        shot("rom8.png")
        agent.ssh("glos type type \\\\test\\\\romoff.txt\\n")
        t0 = time.time()
        while time.time() - t0 < 60 and sum(l.startswith("TERM rom-font back") for l in lines) <= n_back:
            time.sleep(0.3)
        checks["back-again"] = sum(l.startswith("TERM rom-font back") for l in lines) > n_back
        time.sleep(2)
        shot("back.png")
        agent.ssh("glos type exit\\n")
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    finally:
        if term:
            term.kill()
        with open(os.path.join(out, "term.txt"), "w") as f:
            f.write("\n".join(lines))
    text = agent.wait()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text

    def black(name):                            # (pure black pixels in a shot: the Terminal's ground, DOS's)
        try:
            got = png_rgb(open(os.path.join(out, name), "rb").read())
        except OSError:
            return -1
        return sum(1 for i in range(0, len(got[2]), 3) if got[2][i:i + 3] == b"\0\0\0") if got else -1
    desk = black("desk.png")
    grounds = {n: black(n) - desk for n in ("rom16.png", "back.png")}
    notes.append("black beyond the desktop's: %s" % grounds)
    checks["dos-ground"] = desk >= 0 and all(v >= 200000 for v in grounds.values())
    bad = [k for k, v in checks.items() if not v]
    info = (" " + "; ".join(notes)) if bad and notes else ""
    return "  %-22s %s%s" % ("termrom-" + tag, "PASS" if not bad else "FAIL", (" failed: " + " ".join(bad) if bad else "") + info), not bad


def lfn_case(profile, card):
    """Long names in GLOS's own shell (docs/v1/cli.md, after C3a; the owner, 2026-11-29), natively: GLOS's DOS has
    INT 21h 71xxh, so the shell's names are long (sh.lfn, from 71A0h). Over SSH, each line a session of its own:
    MD of a folder with spaces in its name, a file written into it by >, DIR with the 8.3 alias in its columns
    and the long name on the right, TYPE and CD by the names in another case (CD says the folder's own), COPY
    and REN to long names, DIR /B, DEL by a pattern, RD; the root's listing without it after. Then SFTP (its own
    71A0h): a folder with spaces made, a file with a long name put, listed, got back the same and renamed, the
    shell's DIR /B finding the new name, and both removed. (The host's tests have the shell's side:
    tests/shell/lfn.txt.)"""
    tag = "lfn-%s-%s" % (profile, card)
    agent = Agent("ssh-" + tag, profile, card, ["--cmd", "SERSAY HX-START lfn", "--cmd", "C:\\TEST\\GLOS.EXE",
                                                "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks, said = {"listen": agent.listening()}, []
    folder = "C:\\Long Folder Name"

    def run(cmd):
        rc, out, err = agent.ssh(cmd, timeout=120)
        said.append("> %s  (exit %d)\n%s%s" % (cmd, rc, out, err))
        return rc, (out + err).replace("\r", "")
    try:
        rc, out = run('md "%s"' % folder)
        checks["md"] = rc == 0
        rc, out = run('echo hello from a long name> "%s\\A Long File.txt"' % folder)
        checks["write"] = rc == 0
        rc, out = run('dir "%s"' % folder)
        checks["dir"] = rc == 0 and re.search(r"^\S+~\d +TXT +\d+ .* A Long File\.txt$", out, re.M) is not None
        rc, out = run('type "c:\\long folder name\\a long file.txt"')
        checks["type"] = rc == 0 and "hello from a long name" in out
        rc, out = run('cd "c:\\LONG FOLDER NAME" && cd')
        checks["cd"] = rc == 0 and folder.replace("\\\\", "\\") in out
        rc, out = run('copy "%s\\A Long File.txt" "%s\\Second copy.txt"' % (folder, folder))
        checks["copy"] = rc == 0 and "1 file(s) copied" in out
        rc, out = run('ren "%s\\second copy.txt" "Renamed Copy.txt"' % folder)
        checks["ren"] = rc == 0
        rc, out = run('dir /b "%s"' % folder)
        checks["dir-b"] = rc == 0 and [l for l in out.split("\n") if l] == ["A Long File.txt", "Renamed Copy.txt"]
        rc, out = run('del "%s\\*.txt"' % folder)
        checks["del"] = rc == 0
        rc, out = run('rd "%s"' % folder)
        checks["rd"] = rc == 0
        rc, out = run("dir /b c:\\")
        checks["gone"] = rc == 0 and "Long Folder Name" not in out and "TEST" in out
        # SFTP: a folder and a file with long names, put, listed, got back, renamed; the shell sees the name
        out_dir = os.path.join(ROOT, "out", agent.proc.run_name)
        local, back = os.path.join(out_dir, "upload.txt"), os.path.join(out_dir, "back.txt")
        open(local, "wb").write(b"long names over SFTP\r\n" * 100)
        if os.path.exists(back):
            os.remove(back)
        sf = "/C/SFTP Long Folder"

        def sftp(lines):
            batch = os.path.join(out_dir, "batch")
            open(batch, "w").write("".join(l + "\n" for l in lines))
            p = subprocess.run(["sftp", "-P", str(agent.port)] + agent.base[3:] + ["-i", agent.key, "-b", batch,
                                                                                  "glos@127.0.0.1"],
                               capture_output=True, timeout=300)
            text = (p.stdout + p.stderr).decode("latin-1")
            said.append("sftp: %s  (exit %d)\n%s" % (" ; ".join(lines), p.returncode, text))
            return p.returncode, text
        rc, out = sftp(['mkdir "%s"' % sf, 'put %s "%s/Upload Long Name.txt"' % (local, sf), 'ls -1 "%s"' % sf,
                        'get "%s/Upload Long Name.txt" %s' % (sf, back),
                        'rename "%s/Upload Long Name.txt" "%s/Renamed Upload.txt"' % (sf, sf), 'ls -1 "%s"' % sf])
        checks["sftp-put"] = rc == 0 and "Upload Long Name.txt" in out and os.path.exists(back) \
            and open(back, "rb").read() == open(local, "rb").read()
        checks["sftp-rename"] = rc == 0 and "Renamed Upload.txt" in out
        rc, out = run('dir /b "C:\\SFTP Long Folder"')
        checks["sftp-shell"] = rc == 0 and [l for l in out.split("\n") if l] == ["Renamed Upload.txt"]
        rc, out = sftp(['rm "%s/Renamed Upload.txt"' % sf, 'rmdir "%s"' % sf])
        checks["sftp-rm"] = rc == 0
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    finally:
        with open(os.path.join(ROOT, "out", agent.proc.run_name, "lfn.txt"), "w") as f:
            f.write("\n".join(said))
    text = agent.wait()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % (tag, "PASS" if not bad else "FAIL", " failed: " + " ".join(bad) if bad else ""), not bad


def netcli_case(profile, card):
    """C3a's network commands (docs/v1/cli.md) on a real GLOS, over SSH, with SLiRP's network (DHCP gives
    10.0.2.15/24, the gateway 10.0.2.2, the name server 10.0.2.3): IPCONFIG, IPCONFIG /ALL, ip addr and ifconfig say
    so; HOSTNAME renames GLOS at once (mDNS) and saves it; IPCONFIG /SET puts the same address by hand (the
    connection stays), saved in GLOS.CFG and applied at once (DHCP Enabled No), /RENEW then refused; /SET DHCP
    gives DHCP's again, and /RENEW asks it again and answers with the address. (/RELEASE would take this
    connection's address away: the host's test has its words.)"""
    import time
    tag = "netcli-%s-%s" % (profile, card)
    agent = Agent("ssh-" + tag, profile, card, ["--cmd", "SERSAY HX-START netcli", "--cmd", "C:\\TEST\\GLOS.EXE",
                                                "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks, said = {"listen": agent.listening()}, []

    def run(cmd):
        rc, out, err = agent.ssh(cmd, timeout=120)
        said.append("> %s  (exit %d)\n%s%s" % (cmd, rc, out, err))
        return rc, (out + err).replace("\r", "")
    try:
        rc, out = run("ipconfig")
        checks["ipconfig"] = rc == 0 and "IPv4 Address. . . . . . . . . . . : 10.0.2.15\n" in out \
            and "Subnet Mask . . . . . . . . . . . : 255.255.255.0" in out and "Default Gateway . . . . . . . . . : 10.0.2.2" in out
        rc, out = run("IPCONFIG /ALL")
        checks["ipconfig-all"] = rc == 0 and "DHCP Enabled. . . . . . . . . . . : Yes" in out \
            and re.search(r"Physical Address\. \. \. \. \. \. \. \. \. : ([0-9A-F]{2}-){5}[0-9A-F]{2}\n", out) is not None \
            and "DNS Servers . . . . . . . . . . . : 10.0.2.3" in out \
            and "Host Name . . . . . . . . . . . . : glos" in out
        rc, out = run("ip addr")
        checks["ip-addr"] = rc == 0 and "inet 10.0.2.15/24 brd 10.0.2.255 scope global dynamic eth0" in out
        rc, out = run("ifconfig")
        checks["ifconfig"] = rc == 0 and "inet 10.0.2.15  netmask 255.255.255.0  broadcast 10.0.2.255" in out
        rc, out = run("hostname")
        checks["hostname"] = rc == 0 and out.strip() == "glos"
        n0 = agent.log().count("GLOS-NET mdns name=netcli.local")
        rc, out = run("hostname netcli")
        time.sleep(2)
        rc2, out2 = run("hostname")
        checks["hostname-set"] = rc == 0 and out2.strip() == "netcli" \
            and agent.log().count("GLOS-NET mdns name=netcli.local") > n0
        rc, out = run("ipconfig /set 10.0.2.15/24 10.0.2.2 10.0.2.3")
        time.sleep(2)
        rc2, out2 = run("ipconfig /all")
        rc3, out3 = run("glos config get net address")
        checks["set-fixed"] = rc == 0 and "DHCP Enabled. . . . . . . . . . . : No" in out2 \
            and "IPv4 Address. . . . . . . . . . . : 10.0.2.15(Preferred)" in out2 and out3.strip() == "10.0.2.15/24" \
            and "GLOS-NET address 10.0.2.15/24 gateway=10.0.2.2" in agent.log()
        rc, out = run("ipconfig /renew")
        checks["renew-refused"] = rc == 1 and "set by hand" in out
        n1 = agent.log().count("GLOS-NET dhcp ip=10.0.2.15")
        rc, out = run("ipconfig /set dhcp")
        t0 = time.time()
        while time.time() - t0 < 30 and agent.log().count("GLOS-NET dhcp ip=10.0.2.15") <= n1:
            time.sleep(1)
        rc2, out2 = run("glos config get net address")
        checks["set-dhcp"] = rc == 0 and out2.strip() == "dhcp" and agent.log().count("GLOS-NET dhcp ip=10.0.2.15") > n1
        rc, out = run("ipconfig /renew")
        checks["renew"] = rc == 0 and "IPv4 Address. . . . . . . . . . . : 10.0.2.15" in out
        rc, out = run("ip addr add 300.1.1.1/24")
        checks["ip-bad"] = rc == 1 and "192.168.1.50/24" in out
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    finally:
        with open(os.path.join(ROOT, "out", agent.proc.run_name, "netcli.txt"), "w") as f:
            f.write("\n".join(said))
    text = agent.wait()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % (tag, "PASS" if not bad else "FAIL", " failed: " + " ".join(bad) if bad else ""), not bad


def edit_case(profile, card):
    """EDIT (apps/edit; docs/v1/edit.md, C2 steps E1-E3) at an SSH login's terminal: started by its name from another
    folder (GLOS's EDIT.EXE beside GLOS.EXE, before any EDIT the DOS has on PATH), a new file typed into (an e
    acute in UTF-8: the code page's 82h in the file), saved by Ctrl+O and left by Ctrl+X; opened again, changed,
    and Ctrl+X's question answered N: the file as it was; a line copied to GLOS's clipboard (glos clip reads it)
    and what the agent puts there pasted; the shell's prompt back each time."""
    import time
    tag = "edit-%s-%s" % (profile, card)
    agent = Agent("ssh-" + tag, profile, card, ["--file", "build/apps/EDIT.EXE=/TEST/EDIT.EXE",
                                                "--cmd", "SERSAY HX-START edit", "--cmd", "C:\\TEST\\GLOS.EXE",
                                                "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks, info = {"listen": agent.listening()}, ""
    try:
        t = Login(agent)
        checks["prompt"] = t.expect("C:\\TEST>")
        t.send("cd \\\r")
        t.expect("C:\\>")
        t.send("edit c:\\test\\new.txt\r")
        checks["started"] = t.expect("new.txt") and t.expect("New file")
        # (EDIT sends only the cells that change, so its screen is not read as text here: what it did is checked)
        t.send("first line\rsecond \u00e9\x0f")         # (UTF-8 from the terminal)
        time.sleep(3)
        rc, out, _ = agent.ssh("type c:\\test\\new.txt")   # (while EDIT runs: Ctrl+O saved; the raw bytes)
        checks["saved"] = rc == 0 and out == "first line\r\nsecond \x82"
        t.send("\x18")
        checks["back"] = t.expect("C:\\>")
        t.send("edit c:\\test\\new.txt\r")             # ("Col:1": EDIT's status line is up, so its keys are its)
        checks["again"] = t.expect("Col:1")
        t.send("changed \x18")
        time.sleep(3)
        checks["asked"] = "EDIT" in agent.ssh("glos ps")[1].upper()     # (Ctrl+X asked, so EDIT still runs)
        t.send("n")
        checks["back2"] = t.expect("C:\\>")
        rc, out3, _ = agent.ssh("type c:\\test\\new.txt")
        checks["not-saved"] = out3 == out
        # (E3) GLOS's clipboard: a line copied by Shift+End and Ctrl+Ins is the agent's glos clip's; what the agent
        # puts there Shift+Ins pastes
        t.send("edit c:\\test\\new.txt\r")
        checks["third"] = t.expect("Col:1")
        t.send("\x1b[1;2F\x1b[2;5~")
        time.sleep(3)
        clip = agent.ssh("glos clip")[1]
        checks["copied"] = clip == "first line"
        agent.ssh("glos clip from-the-agent")
        t.send("\x1b[1;5F\r\x1b[2;2~\x0f\x18")
        checks["back3"] = t.expect("C:\\>")
        rc, out4, _ = agent.ssh("type c:\\test\\new.txt")
        checks["pasted"] = out4 == "first line\r\nsecond \x82\r\nfrom-the-agent"
        if not checks["saved"] or not checks["not-saved"] or not checks["copied"] or not checks["pasted"]:
            info += " file=%r again=%r clip=%r pasted=%r" % (out, out3, clip, out4)
        t.send("exit\r")
        t.end()
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % (tag, "PASS" if not bad else "FAIL", " failed: " + " ".join(bad) if bad else "",
                               info if bad else ""), not bad


def idle_case(profile, card):
    """The prompt on the PC's own screen (GLOS with no desktop; kernel/shell/lcon.c, docs/v1/shell.md S2d), the
    screen read as text (glos shot --text) and typed at as at its keyboard (glos type): the start-up lines (how
    the PC is reached) and the prompt, in the root of the drive DOS started from, the cursor behind it; the
    shell's own commands; a DOS program, which writes on the screen itself and reads the keyboard itself, the
    prompt below it afterwards; a program another session runs, written over the prompt, and the prompt and
    what was being typed again below; EXIT, which begins a new session there. Ctrl-Alt-Del while a job runs only
    asks (GLOS-RESET-REQ), and at the prompt with nothing running restarts the PC, which starts GLOS again (Loop
    A's boot runs the same RUN.BAT): with [shell] prompt = off set before, the screen then has the line that
    says GLOS runs, and no prompt."""
    import time
    tag = "idle-%s-%s" % (profile, card)
    agent = Agent("ssh-" + tag, profile, card, ["--file", "build/ow/dos/ECHOARGS.EXE=/TEST/ECHOARGS.EXE",
                                                "--file", "build/ow/dos/TYPEIN.EXE=/TEST/TYPEIN.EXE",
                                                "--cmd", "SERSAY HX-START idle", "--cmd", "C:\\TEST\\GLOS.EXE",
                                                "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks = {"listen": agent.listening()}
    cad = "0.5:0x1D:down,0.6:0x38:down,0.7:0x153,0.9:0x38:up,1:0x1D:up"
    info = ""
    try:
        def screen():
            rc, out, _ = agent.ssh("glos shot --text")
            return out if rc == 0 else ""

        def rows(out):                          # the screen's lines down to the last with anything on it
            lines = out.split("\n")
            lines = [l for l in lines if not l.startswith("cursor=")]
            while lines and not lines[-1]:
                lines.pop()
            return lines

        def until(pred, limit=60):
            t0, out = time.time(), ""
            while time.time() - t0 < limit:
                out = screen()
                if pred(out):
                    return out
                time.sleep(1)
            return out

        def typed(text):
            agent.ssh("glos type " + text)

        out = until(lambda o: "GLOS shell 1.0" in o and rows(o)[-1:] == [home_prompt()], 120)
        checks["greeting"] = "GLOS is running on this PC" in out and out.count("GLOS shell 1.0") == 1
        checks["prompt"] = rows(out)[-1:] == [home_prompt()]
        m = re.search(r"cursor=(\d+),(\d+)", out)
        checks["cursor"] = bool(m) and int(m.group(1)) == len(home_prompt()) and int(m.group(2)) == len(rows(out)) - 1
        out = until(lambda o: "glos.local, 10.0.2.15" in o)     # (in the start-up lines, or as a notice above the prompt)
        checks["address"] = "glos.local, 10.0.2.15" in out and rows(out)[-1:] == [home_prompt()]
        if not all(checks.values()):
            info += " start: " + " | ".join(rows(out)[-6:])
        typed("ver\\n")
        out = until(lambda o: o.count("GLOS shell 1.0") == 2 and rows(o)[-1:] == [home_prompt()])
        checks["ver"] = out.count("GLOS shell 1.0 (GLOS API %s)" % GLOS_API) >= 1 and home_prompt() + "ver" in out
        typed("c:\\n")
        typed("cd \\\\test\\n")
        out = until(lambda o: rows(o)[-1:] == ["C:\\TEST>"])
        checks["cd"] = rows(out)[-1:] == ["C:\\TEST>"]
        # A DOS program: its output is DOS's own writing on the screen, the prompt below it
        typed("echoargs one two\\n")
        out = until(lambda o: "\none two\n" in o and rows(o)[-1:] == ["C:\\TEST>"])
        r = rows(out)                           # (ECHOARGS: its arguments, a line by INT 29h, one to stderr)
        checks["program"] = r[-5:] == ["C:\\TEST>echoargs one two", "one two", "nine two six int29",
                                       "echoargs: 2 arguments", "C:\\TEST>"]
        if not checks["program"]:
            info += " program: " + " | ".join(r[-5:])
        # ... and one that reads a line from the keyboard: the keys are its while it runs
        typed("typein\\n")
        t0 = time.time()
        while time.time() - t0 < 60 and "HX-TYPE ready" not in agent.log():
            time.sleep(0.5)
        typed("hello there\\n")
        t0 = time.time()
        while time.time() - t0 < 60 and "HX-TYPE got=" not in agent.log():
            time.sleep(0.5)
        out = until(lambda o: rows(o)[-1:] == ["C:\\TEST>"])
        checks["keys"] = "HX-TYPE got=hello there\n" in agent.log() and rows(out)[-1:] == ["C:\\TEST>"]
        # Another session's program writes on the screen, over the prompt and what is being typed there: both
        # again below it, and the line goes on
        typed("echoargs lo")
        until(lambda o: rows(o)[-1:] == ["C:\\TEST>echoargs lo"])
        rc, afar, _ = agent.ssh("C:\\TEST\\ECHOARGS.EXE from afar")
        out = until(lambda o: rows(o)[-1:] == ["C:\\TEST>echoargs lo"] and "from afar" in o)
        checks["afar"] = "from afar" in afar \
            and rows(out)[-5:] == ["C:\\TEST>echoargs lo", "from afar", "nine two six int29", "echoargs: 2 arguments",
                                   "C:\\TEST>echoargs lo"]      # (the program's lines begin on a row of their own)
        if not checks["afar"]:
            info += " afar: " + " | ".join(rows(out)[-7:]) + " ;"
        typed("cal\\n")
        out = until(lambda o: "\nlocal\n" in o and rows(o)[-1:] == ["C:\\TEST>"])
        checks["line-kept"] = rows(out)[-5:] == ["C:\\TEST>echoargs local", "local", "nine two six int29",
                                         "echoargs: 1 arguments", "C:\\TEST>"]
        if not (checks["afar"] and checks["line-kept"]):
            info += " afar: " + " | ".join(rows(out)[-6:])
        # EXIT: a new session, its start-up lines again
        typed("exit\\n")
        again = "C:\\>" if NATIVE else home_prompt()     # (natively a new session starts in the root: the first was
                                                        # left in C:\\TEST by RUN.BAT's CD)
        out = until(lambda o: rows(o)[-1:] == [again])
        r = rows(out)
        checks["exit-again"] = r[-1:] == [again] and "C:\\TEST>exit" in r \
            and any(l.startswith("GLOS is running on this PC") for l in r[r.index("C:\\TEST>exit"):]) \
            and any(l.startswith("GLOS shell 1.0") for l in r[r.index("C:\\TEST>exit"):])
        if not checks["exit-again"]:
            info += " exit: " + " | ".join(r[-6:])
        open(os.path.join(agent.tmp, "screen-exit.txt"), "w").write(out)
        checks["set-off"] = agent.ssh("glos config set shell prompt off")[0] == 0     # (for the next start)
        slow = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "WAITSEC 100"], stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL)
        t0 = time.time()
        while time.time() - t0 < 120 and 'cmd="WAITSEC 100"' not in agent.log():
            time.sleep(0.5)
        agent.ssh("glos key " + cad)
        t0 = time.time()
        while time.time() - t0 < 30 and "GLOS-RESET-REQ source=cad" not in agent.log():
            time.sleep(0.5)
        time.sleep(3)
        checks["busy"] = "GLOS-RESET-REQ source=cad" in agent.log() and "GLOS-REBOOT" not in agent.log()
        checks["kill"] = agent.ssh("glos kill")[0] == 0 and slow.wait(timeout=120) == 255
        time.sleep(2)
        keyed = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "glos key " + cad], stdout=subprocess.DEVNULL,
                                 stderr=subprocess.DEVNULL)     # (the PC restarts under it: its reply may never come)
        t0 = time.time()
        while time.time() - t0 < 60 and "GLOS-REBOOT source=cad" not in agent.log():
            time.sleep(0.5)
        keyed.kill()
        while time.time() - t0 < 400 and agent.log().count("GLOS-SSH listen") < 2:
            time.sleep(1)
        while time.time() - t0 < 400 and agent.log().count("GLOS-NET dhcp") < 2:
            time.sleep(1)
        rc, out, _ = agent.ssh("glos ver")
        checks["again"] = rc == 0 and out.startswith("GLOS ")
        # ... with the prompt off: the line that says GLOS runs and how it is reached, said once, and no prompt
        out = until(lambda o: "its address" in o, 90)
        checks["off"] = "GLOS is running on this PC (no desktop). Ctrl-Alt-Del restarts the PC.\n" in out \
            and "Its name is glos.local, its address 10.0.2.15: reach it with ssh.\n" in out \
            and out.count("GLOS is running") == 1 and "GLOS shell" not in out
        if not checks["off"]:
            info += " off: " + " | ".join(rows(out)[-5:])
        typed("ver\\n")                         # (the keys are DOS's there: nothing of GLOS's answers)
        time.sleep(3)
        checks["off-keys"] = "GLOS shell" not in screen()
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["line"] = "GLOS-REBOOT source=cad\n" in text and said_lines(text, "HX-START idle") == 2
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("ssh-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad) + info), not bad


class Login:
    """`ssh -tt` to GLOS's shell (a session in the kernel: docs/v1/shell.md, S2): keys sent, and what comes back
    read with the terminal's sequences and carriage returns taken out."""

    def __init__(self, agent):
        self.p = subprocess.Popen(agent.opts + ["-tt", "glos@127.0.0.1"], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        os.set_blocking(self.p.stdout.fileno(), False)
        self.raw, self.at = b"", 0

    def text(self):
        try:
            while True:
                d = os.read(self.p.stdout.fileno(), 4096)
                if not d:
                    break
                self.raw += d
        except (BlockingIOError, OSError):
            pass
        return re.sub(r"\x1b\[[0-9;]*[A-Za-z]", "", self.raw.decode("utf-8", "replace")).replace("\r", "")

    def send(self, keys):
        self.p.stdin.write(keys if isinstance(keys, bytes) else keys.encode())
        self.p.stdin.flush()

    def expect(self, what, limit=60):
        """what, after what was last expected: True, and on from there."""
        import time
        t0 = time.time()
        while time.time() - t0 < limit:
            i = self.text().find(what, self.at)
            if i >= 0:
                self.at = i + len(what)
                return True
            time.sleep(0.2)
        return False

    def end(self, limit=30):
        try:
            return self.p.wait(timeout=limit)
        except subprocess.TimeoutExpired:
            self.p.kill()
            return -1


def shell_case(profile, card):
    """`ssh pc` logs in to GLOS's shell (kernel/shell/shsess.c; docs/v1/shell.md, step S2a): a prompt; the line
    edited (Backspace), kept (Up) and completed (Tab); the shell's own commands on DOS's files, UTF-8 at the
    terminal and the PC's code page in the file; a program's output and its exit code; a line typed to a program
    that reads one; a line with its input from a file, and a batch file, through the DOS's COMMAND.COM; Ctrl+C to
    a program; what a program writes with the BIOS's teletype (by INT 10h, and by a far call as MS-DOS 7.1's
    console driver), at the terminal and not on the PC's screen; a program that sets a mode, which the terminal
    is told of;
    GLOS's own commands by their names as the shell's (PS, CLOCK), by GLOS's old ones (GLOS VER), a failing one's
    exit code, a long answer whole (LOG) with a line typed ahead of its end; EXIT, and the connection's end with
    code 0. A GLOS app started here goes on beside the shell and still writes to this terminal; started by a line
    with no terminal, the line is its to its end. A second login while the first is open; and a login dropped
    with a program running, which is ended."""
    tag = "shell-%s-%s" % (profile, card)
    agent = Agent("ssh-" + tag, profile, card, [
        "--file", "build/ow/dos/ECHOARGS.EXE=/TEST/ECHOARGS.EXE", "--file", "build/ow/dos/CONIN.EXE=/TEST/CONIN.EXE",
        "--file", "build/dj/APPTEST.EXE=/TEST/APPTEST.EXE", "--file", "build/ow/dos/SCRTEXT.EXE=/TEST/SCRTEXT.EXE",
        "--cmd", "SERSAY HX-START shell", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks = {"listen": agent.listening()}
    try:
        t = Login(agent)
        checks["banner"] = t.expect("GLOS shell 1.0") and t.expect("C:\\TEST>")     # (the folder DOS is in)
        t.send("cd \\\r")
        t.expect("C:\\>")
        t.send("cd test\r")
        checks["cd"] = t.expect("C:\\TEST>")
        t.send("vex\x7fr\r")
        checks["edited"] = t.expect("GLOS shell 1.0 (GLOS API %s)\n" % GLOS_API)
        t.send("dir /w\r")
        checks["dir"] = t.expect(" Directory of C:\\TEST\n") and t.expect("GLOSK.BIN" if NATIVE else "GLOS.EXE") \
            and t.expect(" file(s)") \
            and t.expect("C:\\TEST>")
        t.send("df\r")                            # (the drive's size and free space, by DOS's own figures)
        checks["df"] = t.expect("Drive  Volume") and t.expect("\nC:     ") and t.expect(" MB ") and t.expect("%\n") \
            and t.expect("C:\\TEST>")
        # (natively GLOS's DOS has long names (71xxh): the shell's names are as they were made or typed, as
        # MS-DOS 7.1's COMMAND.COM shows them with long names; hosted, FreeDOS's 8.3 in capitals)
        lfn = (lambda up, low: low if NATIVE else up)
        t.send("du c:\\test /s\r")
        checks["du"] = t.expect(lfn(" KB  C:\\TEST\n", " KB  C:\\test\n")) and t.expect(" file(s)\n") \
            and t.expect("C:\\TEST>")
        t.send("echo caf\u00e9 > t.txt\r")
        t.expect("C:\\TEST>")
        t.send("ty\tt.\t\r")                    # (TYPE, then T.TXT, by Tab)
        checks["tab-type"] = t.expect(lfn("TYPE T.TXT", "TYPE t.txt")) and t.expect("\ncaf\u00e9 \n")
        rc, out, _ = agent.ssh("TYPE C:\\TEST\\T.TXT")      # (the file's own bytes, by the DOS's TYPE: code page 437)
        checks["code-page"] = rc == 0 and "caf\x82" in out.encode("latin-1", "replace").decode("latin-1") \
            or b"caf\x82" in subprocess.run(agent.opts + ["glos@127.0.0.1", "TYPE C:\\TEST\\T.TXT"],
                                           capture_output=True, timeout=60).stdout
        t.expect("C:\\TEST>")
        t.send("\x1b[A\x1b[A")                    # (Up twice: the ECHO line again)
        checks["history"] = t.expect("echo caf\u00e9 > t.txt")
        t.send("\x03")
        checks["given-up"] = t.expect("^C\n") and t.expect("C:\\TEST>")
        t.send("del t.txt && echo gone\r")
        checks["chain"] = t.expect("1 file(s) deleted\ngone\n")
        t.send("nosuch\r")
        checks["unknown"] = t.expect("Bad command or file name\n")
        t.send("echoargs one two\r")
        checks["program"] = t.expect("\none two\n") and t.expect("nine two six int29\n") \
            and t.expect("echoargs: 2 arguments\n")
        t.send("echo %errorlevel%\r")
        checks["code"] = t.expect("\n7\n")
        t.send("conin line\r")
        t.expect("conin line\n")
        t.send("typed into it\r")
        checks["typed"] = t.expect("LINE typed into it\n")
        t.send("conin code 3 || echo failed with %errorlevel%\r")
        checks["or"] = t.expect("failed with 3\n")
        t.send("echo echo from batch %1 > b.bat\r")
        t.expect("C:\\TEST>")
        t.send("b hello\r")
        checks["batch"] = t.expect("from batch hello")
        # XCOPY, MORE and DELTREE (built in since 2026-11-25): MORE's page waits for a key, DELTREE asks
        t.send("md xs && md xs\\sub && echo one> xs\\a.txt && echo two> xs\\sub\\b.txt && xcopy xs xd /s\r")
        checks["xcopy"] = t.expect(lfn("Reading source file(s)...\nXS\\A.TXT\nXS\\SUB\\B.TXT\n",
                                       "Reading source file(s)...\nxs\\a.txt\nxs\\sub\\b.txt\n")) \
            and t.expect("2 File(s) copied\n") and t.expect("C:\\TEST>")
        t.send("for %i in (1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30) do "
               "echo line %i>> m.txt\r")
        t.expect("C:\\TEST>")
        t.send("more m.txt\r")
        checks["more-page"] = t.expect("line 24\n-- More --")
        t.send(" ")
        checks["more-rest"] = t.expect("line 30\n") and t.expect("C:\\TEST>")
        t.send("deltree xd\r")
        checks["deltree-ask"] = t.expect(lfn('Delete directory "XD"', 'Delete directory "xd"')
                                         + ' and all its subdirectories? [yn] ')
        t.send("y")
        checks["deltree"] = t.expect(lfn("y\nDeleting XD...\n", "y\nDeleting xd...\n")) and t.expect("C:\\TEST>")
        t.send("deltree /y xs m.txt && dir /b xd\r")
        checks["deltree-gone"] = t.expect(lfn("Deleting XS...\nDeleting M.TXT...\n", "Deleting xs...\nDeleting m.txt...\n")) \
            and t.expect("File not found")
        t.send("echo from a file > in.txt\r")
        t.expect("C:\\TEST>")
        t.send("conin line < in.txt\r")           # (its input from a file: the line whole to COMMAND.COM)
        checks["redirected"] = t.expect("LINE from a file")
        t.expect("C:\\TEST>")
        t.send("del in.txt\r")
        t.expect("C:\\TEST>")
        t.send("conin line\r")
        t.expect("conin line\n")
        t.send("\x03")
        checks["break"] = t.expect("^C") and t.expect("C:\\TEST>")
        # What a program writes with the BIOS's teletype is its terminal's too, with no desktop as with one: by
        # INT 10h, and by a far call through the vector as MS-DOS 7.1's console driver does (at a login on
        # bench-g400 nothing a program wrote arrived: 2026-11-13), and as that driver writes in a text mode,
        # straight into the screen's memory (CONIN drv). A program that sets a mode has the PC's own screen from
        # there, and the terminal is told.
        t.send("conin tty teletyped\r")
        checks["teletype"] = t.expect("\nteletyped\n") and t.expect("C:\\TEST>")
        t.send("conin far farcalled\r")
        checks["teletype-far"] = t.expect("\nfarcalled\n") and t.expect("C:\\TEST>")
        t.send("conin drv asmsdoswrites\r")       # (MS-DOS's driver writes into the text screen in a text mode: the
        checks["teletype-drv"] = t.expect("\nasmsdoswrites\n") and t.expect("C:\\TEST>")     # mode byte says another)
        rc, out, _ = agent.ssh("C:\\TEST\\SCRTEXT.EXE")
        checks["not-on-screen"] = rc == 0 and "SCR-END" in out and "teletyped" not in out and "farcalled" not in out \
            and "asmsdoswrites" not in out
        t.send("conin mode\r")
        checks["full"] = t.expect("has the PC's own screen") and t.expect("C:\\TEST>")
        # A line the program is part way along when it takes the screen is not cut in two by that notice (CONIN
        # midmode: a piece of a line, the mode set, a wait, the line's end): the piece is taken off the terminal
        # and written again under the notice ("MODE do", the notice, "ne" in a Terminal, one gate, 2026-11-18).
        t.send("conin midmode\r")
        checks["full-mid"] = t.expect("now.)\nMID done\n") and t.expect("C:\\TEST>")
        # GLOS's own commands, the shell's too: by their names here, and by GLOS's old ones; one that fails says so
        # in the exit code; and what is typed while one runs waits for it.
        t.send("ps\r")
        checks["ps"] = t.expect("thread shell ") and t.expect("C:\\TEST>")
        t.send("GLOS Ver\r")
        checks["glos-name"] = t.expect("GLOS 1.0 preview (API ")
        t.send("clock\r")
        checks["renamed"] = t.expect("time utc=") and t.expect("C:\\TEST>")
        t.send("kill 9999\recho code %errorlevel%\r")
        checks["own-code"] = t.expect("no such job") and t.expect("code 1\n")
        t.send("log\recho after the log\r")
        checks["long"] = t.expect("GLOS-SHELL begin") and t.expect('GLOS-SSH exec="glos log"') \
            and t.expect("after the log\n")
        # A GLOS app goes on beside the shell: the prompt is back at once, and what the app writes later comes to
        # this terminal, above the line being typed, which is kept. With no terminal the line is the app's to its
        # end: its output and its exit code.
        t.send("apptest run B 6\r")
        checks["app-beside"] = t.expect("C:\\TEST>", 30)
        t.send("echo meanwhi")
        checks["app-words"] = t.expect("APP-OK name=B", 60)
        t.send("le\r")
        checks["line-kept"] = t.expect("\nmeanwhile\n")
        if not checks["line-kept"]:
            print("LINE-KEPT: %r" % t.text()[-700:], flush=True)
        rc, out, _ = agent.ssh("C:\\TEST\\APPTEST.EXE run A 2")
        checks["app-line"] = rc == 40 and "APP-OK name=A" in out
        # A program run at a terminal (API 2.1's GLOS_INIT_TERMINAL and SYS's TERMINAL: S2c): the shell waits for
        # it; the terminal's size is told it; what is typed reaches it as the terminal sent it (Ctrl+C and an
        # arrow's sequence among it) and what it writes comes as it is; its exit code is the shell's. With no
        # terminal it has none, and says so.
        t.send("apptest term\r")
        checks["term"] = t.expect("TERM cols=80 rows=24\n", 60)
        t.send("ab\x03\x1b[A")
        checks["term-raw"] = t.expect("<61><62><03><1b><5b><41>")
        t.send("q")
        checks["term-end"] = t.expect("<71>") and t.expect("C:\\TEST>")
        t.send("echo code %errorlevel%\r")
        checks["term-code"] = t.expect("code 7\n")
        rc, out, _ = agent.ssh("C:\\TEST\\APPTEST.EXE term")
        checks["term-none"] = rc == 4 and "APP-TERM none" in out
        two = Login(agent)                          # a second login beside the first
        checks["second"] = two.expect("C:\\TEST>")
        two.send("echo two\r")
        checks["second-runs"] = two.expect("\ntwo\n")
        two.send("exit\r")
        checks["second-exit"] = two.end() == 0
        t.send("del b.bat\r")
        t.expect("C:\\TEST>")
        t.send("exit\r")
        checks["exit"] = t.end() == 0
        drop = Login(agent)                         # a login dropped under its program: the program is ended
        drop.expect("C:\\TEST>")
        drop.send("c:\\test\\conin line\r")
        drop.expect("conin line\n")
        n = agent.log().count("GLOS-AGENT done")
        drop.p.kill()
        t0 = time.time()
        while time.time() - t0 < 60 and agent.log().count("GLOS-AGENT done") == n:
            time.sleep(0.5)
        checks["dropped"] = agent.log().count("GLOS-AGENT done") == n + 1
        checks["after"] = agent.ssh("glos ver")[0] == 0
        checks["glos-exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["ends"] = text.count("GLOS-SHELL begin") == 3 and text.count("GLOS-SHELL end") == 3
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("ssh-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad)), \
        not bad


class Slip:
    """This end of a SLIP line (RFC 1055) on a TCP connection to Loop A's COM2 bridge: IP packets each way, an
    ICMP echo and a TCP SYN made by hand (no root, no interface)."""

    def __init__(self, port, me, peer):
        import socket
        self.s = socket.create_connection(("127.0.0.1", port), timeout=10)
        self.s.settimeout(0.2)
        self.me, self.peer = bytes(me), bytes(peer)
        self.buf = b""

    @staticmethod
    def csum(data):
        if len(data) & 1:
            data += b"\0"
        t = sum(int.from_bytes(data[i:i + 2], "big") for i in range(0, len(data), 2))
        while t >> 16:
            t = (t & 0xFFFF) + (t >> 16)
        return (~t & 0xFFFF).to_bytes(2, "big")

    def send(self, proto, payload):
        h = bytes([0x45, 0]) + (20 + len(payload)).to_bytes(2, "big") + bytes([0, 1, 0, 0, 64, proto, 0, 0]) + self.me + self.peer
        h = h[:10] + self.csum(h) + h[12:]
        pkt = (h + payload).replace(b"\xdb", b"\xdb\xdd").replace(b"\xc0", b"\xdb\xdc")
        self.s.sendall(b"\xc0" + pkt + b"\xc0")

    def packets(self, limit):
        """IP packets from the peer that arrive within `limit` seconds: (protocol, payload) each."""
        import socket
        import time
        t0, out = time.time(), []
        while time.time() - t0 < limit:
            try:
                d = self.s.recv(4096)
            except socket.timeout:
                d = b""
            self.buf += d
            while b"\xc0" in self.buf:
                f, self.buf = self.buf.split(b"\xc0", 1)
                f = f.replace(b"\xdb\xdc", b"\xc0").replace(b"\xdb\xdd", b"\xdb")
                if len(f) >= 20 and f[0] == 0x45 and f[12:16] == self.peer and f[16:20] == self.me \
                        and self.csum(f[:20]) == b"\0\0":
                    out.append((f[9], f[20:int.from_bytes(f[2:4], "big")]))
            if out:
                return out
        return out

    def ping(self, n, limit=5):
        """An echo request of n bytes of data: True if its reply comes back whole."""
        data = bytes((i * 7 + 0xC0) & 0xFF for i in range(n))       # (the bytes SLIP escapes are among them)
        icmp = bytes([8, 0, 0, 0, 0x47, 0x4C, 0, n & 0xFF]) + data
        self.send(1, icmp[:2] + self.csum(icmp) + icmp[4:])
        return any(pr == 1 and len(pl) == 8 + n and pl[0] == 0 and pl[4:8] == icmp[4:8] and pl[8:] == data
                   and self.csum(pl) == b"\0\0" for pr, pl in self.packets(limit))

    def syn(self, port, limit=5):
        """A TCP SYN to the peer's port: True if a SYN-ACK answers (then a reset, so nothing is left open)."""
        seg = (40000).to_bytes(2, "big") + port.to_bytes(2, "big") + (1000).to_bytes(4, "big") + bytes(4) \
            + bytes([0x50, 0x02]) + (4096).to_bytes(2, "big") + bytes(4)
        pseudo = self.me + self.peer + bytes([0, 6]) + len(seg).to_bytes(2, "big")
        self.send(6, seg[:16] + self.csum(pseudo + seg) + seg[18:])
        for pr, pl in self.packets(limit):
            if pr == 6 and len(pl) >= 20 and pl[0:2] == port.to_bytes(2, "big") and pl[13] & 0x12 == 0x12 \
                    and int.from_bytes(pl[8:12], "big") == 1001:
                rst = seg[:4] + (1001).to_bytes(4, "big") + bytes(4) + bytes([0x50, 0x04]) + bytes(6)
                pseudo = self.me + self.peer + bytes([0, 6]) + len(rst).to_bytes(2, "big")
                self.send(6, rst[:16] + self.csum(pseudo + rst) + rst[18:])
                return True
        return False


def cable_port(name, limit=120):
    import time
    t0 = time.time()
    path = os.path.join(ROOT, "out", name, "com2.port")
    while time.time() - t0 < limit:
        if os.path.exists(path) and open(path).read().strip():
            return int(open(path).read())
        time.sleep(0.5)
    return 0


def plip_case(profile, card):
    """The parallel link (kernel/drv/plip.c, kernel/net/slip.c; docs/v1/cable-network.md, N2): a PC with no
    network card, 86Box's PLIP device on LPT1 (card "plip": Ethernet frames over the parallel port, joined to
    SLiRP) and [net] cable = client LPT1. GLOS's own PLIP is then the PC's network: the port taken (378h, IRQ
    7), an address by DHCP over it, SSH and SFTP from the host (256 KB there and back, the copies identical),
    `glos net`'s line with its counts and no errors; the port DOS's again after `glos exit`."""
    import hashlib
    import time
    tag = "plip-%s" % profile
    cfg = batfile(tag + "/GLOS.CFG", ["; jobs.py ssh, the parallel link", "[time]", "sntp = off", "[net]",
                                      "cable = client lpt1"])
    agent = Agent("ssh-" + tag, profile, card, ["--file", cfg + "=/TEST/GLOS.CFG",
                                                "--cmd", "SERSAY HX-START plip", "--cmd", "VECCHK save",
                                                "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "VECCHK check",
                                                "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks, info = {"listen": agent.listening()}, ""
    try:
        log = agent.log()
        checks["port"] = "GLOS-NET cable role=client lpt=1 io=378 irq=7 ip=192.168.250.2 peer=192.168.250.1" in log
        checks["address"] = "GLOS-NET cable member ip=10.0.2.15 gw=10.0.2.2 mask=255.255.255.0" in log
        t0 = time.time()
        rc, out, _ = agent.ssh("glos ver")
        info += " first=%.1fs" % (time.time() - t0)
        checks["ver"] = rc == 0 and out.startswith("GLOS 1.0 preview (API ")
        big = os.path.join(agent.tmp, "big.bin")
        back = os.path.join(agent.tmp, "back.bin")
        open(big, "wb").write(os.urandom(256 << 10))
        want = hashlib.sha256(open(big, "rb").read()).hexdigest()
        fx = ["-P", str(agent.port)] + agent.base[3:] + ["-i", agent.key]
        batch = os.path.join(agent.tmp, "batch")
        open(batch, "w").write("cd /C/TEST\nput %s BIG.BIN\nget BIG.BIN %s\nrm BIG.BIN\n" % (big, back))
        t0 = time.time()
        p = subprocess.run(["sftp"] + fx + ["-b", batch, "glos@127.0.0.1"], capture_output=True, timeout=900)
        secs = time.time() - t0
        info += " sftp=%.1fs (%.0f KB/s)" % (secs, 512 / secs)
        checks["sftp"] = p.returncode == 0 and os.path.exists(back) \
            and hashlib.sha256(open(back, "rb").read()).hexdigest() == want
        if not checks["sftp"]:
            info += " sftp-rc=%d err=%r" % (p.returncode, p.stderr.decode("latin-1")[-200:])
        rc, out, _ = agent.ssh("glos net")
        m = re.search(r"cable rx=(\d+) tx=(\d+) rx_bad=(\d+) tx_dropped=(\d+) rx_errors=(\d+) tx_errors=(\d+) "
                      r"collisions=(\d+) irqs=(\d+)", out)
        checks["net"] = rc == 0 and "no network card\n" in out and "cable=client lpt=1 io=378 irq=7 ip=10.0.2.15 " in out \
            and "member=yes" in out and bool(m) and int(m.group(1)) > 300 and int(m.group(2)) > 300 \
            and int(m.group(5)) == 0 and int(m.group(6)) == 0 and int(m.group(8)) > 0
        if not checks["net"]:
            info += " net=%r" % out[-300:]
        else:
            info += " rx=%s tx=%s collisions=%s" % (m.group(1), m.group(2), m.group(7))
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["clean"] = not re.search(r"GLOS-PANIC|GLOS-WARN|GLOS-CRASH", text)
    checks["done"] = "GLOS-EXIT code=0" in text and hx_vecchk(text) and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("ssh-" + tag, "PASS" if not bad else "FAIL",
                             info + ("" if not bad else " failed: " + " ".join(bad))), not bad


def typed_keys(text, start=1.0, step=0.15):
    """Loop A's --keys list (after a marker) for a line of text on a US keyboard: a tap a character, Shift held
    round those that need it."""
    plain = "\x1b1234567890-=\b\tqwertyuiop[]\n\0asdfghjkl;'`\0\\zxcvbnm,./"
    shift = "\0!@#$%^&*()_+\0\0QWERTYUIOP{}\0\0ASDFGHJKL:\"~\0|ZXCVBNM<>?"
    items, t = [], start
    for c in text:
        if c == " ":
            items.append("%.2f:0x39" % t)
        elif c in plain and c != "\0":
            items.append("%.2f:0x%02x" % (t, plain.index(c) + 1))
        else:
            k = shift.index(c) + 1
            items += ["%.2f:0x2a:down" % t, "%.2f:0x%02x" % (t + 0.03, k), "%.2f:0x2a:up" % (t + 0.1)]
        t += step
    return ",".join(items)


def batch_case(profile, card):
    """The shell's batch language against FreeDOS's COMMAND.COM (docs/v1/shell.md, step S4a): the same batch files
    run by `COMMAND /C NAME.BAT` (FreeDOS's, which a line with no terminal still gets for a batch file) and by
    `CALL NAME.BAT` (GLOS's shell, which runs the lines itself): the same output and the same exit code.
    Parameters and SHIFT, ECHO's state and the lines shown, IF (==, EXIST with a file, a pattern and a folder's
    NUL, ERRORLEVEL after a program and after a command of the shell's own), GOTO, CALL and a batch file that
    names another, FOR over words and files. Where the two COMMAND.COMs differ GLOS has MS-DOS's way, checked by
    its own output: a label's first eight characters count (FreeDOS: all of them). And PAUSE where nobody is
    at a keyboard goes on."""
    tag = "batch-%s-%s" % (profile, card)
    bats = {
        "T1.BAT": ["@echo off", "echo [%0] [%1] [%2] [%9] 100%% [%NOPE%]", "shift", "echo [%0] [%1]", "echo.", "echo"],
        "T2.BAT": ["@echo off", 'if "%1"=="" goto none', "if %1==yes echo said yes", "if not %1==yes echo not yes",
                   "if exist c:\\test\\t1.bat echo t1 is there", "if exist c:\\test\\*.bat echo some bats",
                   "if not exist c:\\test\\nope.txt echo nope is not", "if exist c:\\test\\nul echo folder", "goto end",
                   "echo skipped", ":none", "echo no argument", ":end", "echo done"],
        "T3.BAT": ["@echo off", "call c:\\test\\t3b first", "echo back", "c:\\test\\t3b chained", "echo never"],
        "T3B.BAT": ["@echo inner %1"],
        "T4.BAT": ["@echo off", "for %%f in (a b,c) do echo item %%f", "for %%f in (c:\\test\\t3*.bat) do echo file %%f",
                   "echo loop done"],
        "T5.BAT": ["@echo off", "c:\\test\\conin code 3", "echo after", "if errorlevel 3 echo three or more",
                   "if errorlevel 4 echo four or more", "if not errorlevel 4 echo less than four",
                   "c:\\test\\echoargs one two", "if errorlevel 1 echo nonzero"],
        "T6.BAT": ["echo first", "@echo second", "rem a remark", "echo off", "echo third"],
        "T7.BAT": ["@echo off", "goto longlabelname", "echo skipped", ":longlabelother", "echo eight", "set V=x y",
                   "echo [%V%]", "goto nowhere", "echo not reached"],
        "T8.BAT": ["@echo off", "pause", "echo after the pause"],
        "T9.BAT": ["@echo off", "set V=set in the batch", "c:\\test\\conin env V", 'c:\\test\\conin system "echo deep"'],
        "LINES.TXT": ["echo first", "set V=kept", "c:\\test\\conin env V", "c:\\test\\conin code 3",
                      "if errorlevel 3 echo three", "exit"],
        "NOEXIT.TXT": ["echo no exit here"],
    }
    files = []
    for n, lines in bats.items():
        files += ["--file", batfile(tag + "/" + n, lines) + "=/TEST/" + n]
    agent = Agent("ssh-" + tag, profile, card, files + [
        "--file", "build/ow/dos/ECHOARGS.EXE=/TEST/ECHOARGS.EXE", "--file", "build/ow/dos/CONIN.EXE=/TEST/CONIN.EXE",
        "--cmd", "SERSAY HX-START batch", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks, info = {"listen": agent.listening()}, ""
    try:
        import time
        m = None
        for _ in range(0 if NATIVE else 60):    # (the log's lines come a little after what they tell of: on the
            m = re.search(r"GLOS-VM agent comspec=(\S+)", agent.log())     # 486 under a gate's load this one was
            if m:                               # not there yet at the first look, "COMMAND" was GLOS's own, and
                break                           # every comparison had nothing of FreeDOS's: 2026-11-19)
            time.sleep(0.5)
        checks["comspec"] = NATIVE or m is not None
        freedos = m.group(1) if m else "COMMAND"        # (FreeDOS's by its place: COMSPEC is GLOS's own now, S4c)
        if NATIVE:                              # (no agent's line names it natively: the native disk has FreeDOS's
            freedos = "C:\\FREEDOS\\BIN\\COMMAND.COM"      # programs in C:\FREEDOS\BIN, its COMMAND.COM among them)
        for n, args in (("T1", "one two three"), ("T2", "yes"), ("T2", "no"), ("T2", ""), ("T3", ""), ("T4", ""),
                        ("T5", ""), ("T6", "")):
            a = agent.ssh("%s /C C:\\TEST\\%s.BAT %s" % (freedos, n, args))
            b = agent.ssh("CALL C:\\TEST\\%s.BAT %s" % (n, args))
            key = "%s%s" % (n.lower(), "-" + args.split()[0] if args else "")
            checks[key] = a[0] == b[0] and a[1] == b[1] and len(a[1]) > 4
            if not checks[key]:
                info += " %s: freedos=%r glos=%r" % (key, (a[0], a[1][-200:]), (b[0], b[1][-200:]))
        rc, out, e = agent.ssh("CALL C:\\TEST\\T7.BAT")
        checks["labels"] = out.replace("\r", "") == "eight\n[x y]\n" and "Label not found" in e
        rc, out, e = agent.ssh("CALL C:\\TEST\\T8.BAT", timeout=60)
        checks["pause"] = rc == 0 and "Press any key" in out and "after the pause" in out
        if not (checks["labels"] and checks["pause"]):
            info += " last=%r" % ((rc, out[-200:], e[-100:]),)
        # Redirection and pipes around programs (S4b): the shell's own, against FreeDOS's COMMAND.COM running the
        # same line whole; a pipe's temporary file is gone afterwards
        for key, line in (("redir-out", "C:\\TEST\\ECHOARGS.EXE one two > C:\\TEST\\O1.TXT"),
                          ("redir-append", "C:\\TEST\\ECHOARGS.EXE three >> C:\\TEST\\O1.TXT"),
                          ("redir-in", "C:\\TEST\\CONIN.EXE line < C:\\TEST\\T3B.BAT"),
                          ("pipe", "TYPE C:\\TEST\\T3B.BAT | C:\\TEST\\CONIN.EXE line"),
                          ("pipe-prog", "C:\\TEST\\ECHOARGS.EXE piped words | C:\\TEST\\CONIN.EXE line")):
            a = agent.ssh('%s /C %s' % (freedos, line))
            fa = agent.ssh("TYPE C:\\TEST\\O1.TXT")[1] if key.startswith("redir-o") or key == "redir-append" else ""
            if key == "redir-out":
                agent.ssh("DEL C:\\TEST\\O1.TXT")
            b = agent.ssh(line)
            fb = agent.ssh("TYPE C:\\TEST\\O1.TXT")[1] if key.startswith("redir-o") or key == "redir-append" else ""
            checks[key] = a[0] == b[0] and a[1] == b[1] and (len(a[1]) > 4 or len(fa) > 4) and (key != "redir-out" or fa == fb)
            if not checks[key]:
                info += " %s: freedos=%r glos=%r files=%r/%r" % (key, (a[0], a[1][-160:]), (b[0], b[1][-160:], b[2][-80:]), fa[-80:], fb[-80:])
        left = agent.ssh("DIR C:\\ /B")[1] + agent.ssh("DIR C:\\TEST /B")[1] + agent.ssh("DIR A:\\ /B")[1]
        checks["pipe-files-gone"] = ".TMP" not in left.upper()
        # GLOS's own COMMAND.COM (S4c) is what a program that shells out is given: COMSPEC names it; a line
        # through the C library's system() is run by GLOS's shell (a built-in, a program and its exit code, a
        # batch file that sets a variable for the program it starts); one that shells out from a program that
        # was itself started that way (two deep); and with no terminal a batch file named as a program is its
        # too, the same as FreeDOS's COMMAND.COM runs it
        own = "C:\\TEST\\COMMAND.COM"
        rc, out, e = agent.ssh("C:\\TEST\\CONIN.EXE env COMSPEC")
        checks["comspec"] = out.strip().upper() == "ENV COMSPEC=" + own.replace("\\\\", "\\")
        rc, out, e = agent.ssh('C:\\TEST\\CONIN.EXE system "echo from a child"')
        checks["system-echo"] = out.replace("\r", "") == "from a child\nSYSTEM rc=0\n"
        rc, out, e = agent.ssh('C:\\TEST\\CONIN.EXE system "c:\\test\\conin code 7"')
        checks["system-code"] = out.replace("\r", "") == "SYSTEM rc=7\n"
        rc, out, e = agent.ssh("C:\\TEST\\CONIN.EXE system c:\\test\\t9.bat")
        checks["system-batch"] = out.replace("\r", "") == "ENV V=set in the batch\ndeep\nSYSTEM rc=0\nSYSTEM rc=0\n" \
            and "GLOS-COMMAND begin" in agent.log() and "depth=2" in agent.log()
        if not all(checks[k] for k in ("comspec", "system-echo", "system-code", "system-batch")):
            info += " shellout=%r" % ((rc, out[-200:], e[-100:]),)
        # COMMAND with no /C reads lines from its standard input (here a file: each is shown after the prompt,
        # as DOS's line input shows it) until EXIT: its variables and the last program's exit code stay from
        # line to line, and the folder it was started in is its own; /K runs a line first; an input that runs
        # dry ends it (FreeDOS's COMMAND.COM waits for ever there)
        want = ["C:\\TEST>echo first", "first", "C:\\TEST>set V=kept", "C:\\TEST>c:\\test\\conin env V", "ENV V=kept",
                "C:\\TEST>c:\\test\\conin code 3", "C:\\TEST>if errorlevel 3 echo three", "three", "C:\\TEST>exit"]
        rc, out, e = agent.ssh("%s < C:\\TEST\\LINES.TXT" % own, timeout=90)
        got = [l for l in out.replace("\r", "").split("\n") if l]
        checks["command-lines"] = rc == 0 and got[:1] != [] and got[0].startswith("GLOS shell") and got[1:] == want
        rc2, out2, e2 = agent.ssh("%s /K echo k first < C:\\TEST\\LINES.TXT" % own, timeout=90)
        got2 = [l for l in out2.replace("\r", "").split("\n") if l]
        checks["command-k"] = rc2 == 0 and got2 == ["k first"] + want
        rc3, out3, e3 = agent.ssh("%s < C:\\TEST\\NOEXIT.TXT" % own, timeout=90)
        got3 = [l for l in out3.replace("\r", "").split("\n") if l]
        checks["command-dry"] = rc3 == 0 and got3[1:] == ["C:\\TEST>echo no exit here", "no exit here", "C:\\TEST>"]
        if not (checks["command-lines"] and checks["command-k"] and checks["command-dry"]):
            info += " command=%r" % ((rc, out[-300:], e[-80:], rc2, out2[-200:], rc3, out3[-100:]),)
        a, b = agent.ssh("%s /C C:\\TEST\\T5.BAT" % freedos), agent.ssh("C:\\TEST\\T5.BAT")
        checks["bat-as-program"] = a[0] == b[0] and a[1] == b[1] and len(b[1]) > 4
        log = agent.log()                       # (every COMMAND.COM of GLOS's left through the kernel)
        checks["commands-ended"] = log.count("GLOS-COMMAND begin") == log.count("GLOS-COMMAND end") \
            and "GLOS-COMMAND gone" not in log
        # DATE, TIME and CHCP are the shell's own too (GLOS's clock, the region's format and code page)
        d, t, c = agent.ssh("DATE"), agent.ssh("TIME"), agent.ssh("CHCP")
        bad_date = agent.ssh("DATE 16/11/2026")
        checks["date-time"] = bool(re.match(r"Current date is (Sun|Mon|Tue|Wed|Thu|Fri|Sat) [\d./-]{8,10}\r?\n$", d[1])) \
            and bool(re.match(r"Current time is \d\d?[:.]\d\d[:.]\d\d", t[1])) and c[1].strip() == "Active code page: 437" \
            and bad_date[0] == 1 and "Invalid date" in bad_date[2] and agent.ssh("TIME 12:34:56")[0] == 0 \
            and bool(re.match(r"Current time is 12[:.]3[45]", agent.ssh("TIME")[1]))
        if not checks["date-time"]:
            info += " date=%r time=%r chcp=%r bad=%r" % (d[1], t[1], c[1], bad_date)
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["clean"] = not re.search(r"GLOS-PANIC|GLOS-WARN|GLOS-CRASH", text)
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("ssh-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad),
                             info if bad else ""), not bad


def ownshell_case(profile, card):
    """GLOS as DOS's shell with the shell its own (docs/v1/shell.md, step S4d): SHELL=GLOS.EXE /SHELL in CONFIG.SYS
    and GLOS's COMMAND.COM beside GLOS.EXE. GLOS starts in the agent's mode with no COMMAND.COM of the DOS's under
    it; the session at the PC's own screen runs AUTOEXEC.BAT first (the Loop A machine's: it sets PATH and calls
    RUN.BAT, whose lines are this test's and which takes itself out of the way at its end), with COMSPEC GLOS's
    own; what the file SET is the system's environment after: a program started over SSH has it, and so has a
    new session's shell; the prompt is at the PC after it; and with [shell] command = dos the DOS's COMMAND.COM
    runs AUTOEXEC.BAT as before."""
    import time
    tag = "ownshell-%s-%s" % (profile, card)
    lines = ["SERSAY HX-START ownshell", "SET GLOSVAR=from-autoexec", "SERSAY HX-SHELL autoexec comspec=%COMSPEC%",
             "REN C:\\RUN.BAT RUN.OLD"]
    args = ["--boot-cfg", "glosshell", "--file", "build/ow/dos/CONIN.EXE=/TEST/CONIN.EXE"]
    for c in lines:
        args += ["--cmd", c]
    agent = Agent("ssh-" + tag, profile, card, args, timeout=600)
    checks, info = {"listen": agent.listening()}, ""
    try:
        t0 = time.time()
        while time.time() - t0 < 120 and "GLOS-SHELL autoexec done" not in agent.log():
            time.sleep(1)
        text = agent.log()
        boot = "C" if NATIVE else "A"           # (natively the disk GLOS started from: there is no boot floppy)
        checks["mode"] = "GLOS-VM shell own autoexec=%s:\\AUTOEXEC.BAT" % boot in text \
            and "GLOS-VM autoexec code=" not in text
        checks["autoexec"] = "GLOS-SHELL autoexec=%s:\\AUTOEXEC.BAT" % boot in text \
            and "GLOS-SHELL autoexec done code=0" in text \
            and "HX-SHELL autoexec comspec=C:\\TEST\\COMMAND.COM" in text and "UTEXIT" not in text
        rc, out, e = agent.ssh("C:\\TEST\\CONIN.EXE env GLOSVAR")
        rc2, out2, e2 = agent.ssh("C:\\TEST\\CONIN.EXE env PATH")
        checks["env-program"] = out.strip() == "ENV GLOSVAR=from-autoexec" and out2.startswith("ENV PATH=") \
            and "%s:\\FREEDOS\\BIN" % boot in out2.upper() and "C:\\HX" in out2.upper()
        rc3, out3, e3 = agent.ssh("SET")
        checks["env-session"] = "GLOSVAR=from-autoexec" in out3 and "COMSPEC=C:\\TEST\\COMMAND.COM" in out3.upper()
        rc4, out4, e4 = agent.ssh("SERSAY HX-SHELL by-path")     # (found along AUTOEXEC.BAT's PATH)
        checks["path"] = rc4 == 0 and "HX-SHELL by-path" in agent.log()
        if not all(checks.values()):
            info += " env=%r path=%r set=%r" % (out, out2, out3[-300:])
        shot = agent.ssh("glos shot --text")
        checks["prompt"] = bool(re.search(r"^[A-Z]:\\[^>\n]*>", shot[1], re.M))
        if not checks["prompt"]:
            info += " screen=%r" % (shot[1][-400:],)
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    power_off("ssh-" + tag)
    text = agent.wait()
    checks["clean"] = not re.search(r"GLOS-PANIC|GLOS-WARN|GLOS-CRASH", text)
    # [shell] command = dos: the DOS's COMMAND.COM under GLOS, which runs AUTOEXEC.BAT (M3's way), GLOS's own
    # COMMAND.COM beside GLOS.EXE or not (natively there is no DOS under GLOS: not run)
    if NATIVE:
        bad = [k for k, v in checks.items() if not v]
        return "  %-22s %s%s%s" % ("ssh-" + tag, "PASS" if not bad else "FAIL",
                                 " (command = dos: hosted only)" if not bad else " failed: " + " ".join(bad),
                                 info if bad else ""), not bad
    cfg = batfile("ssh-%s/GLOS.CFG" % tag, ["; jobs.py ssh, ownshell: the DOS's COMMAND.COM all the same", "[shell]",
                                            "command = dos"])
    st, serial = run("ssh-" + tag + "-dos", ["--machine", profile, "--boot-cfg", "glosshell"] + GLOS_FILES + [
        "--file", cfg + "=/TEST/GLOS.CFG", "--cmd", "SERSAY HX-START ownshell-dos",
        "--cmd", "SERSAY HX-SHELL autoexec comspec=%COMSPEC%", "--cmd", "SERSAY HX-DONE 0", "--cmd", "UTEXIT 0"])
    checks["command-dos"] = st == "PASS" and "GLOS-VM shell comspec=" in serial \
        and "HX-SHELL autoexec comspec=A:\\FREEDOS\\BIN\\COMMAND.COM" in serial and "GLOS-SHELL autoexec" not in serial
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("ssh-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad),
                             info if bad else ""), not bad


def member_case(profile, card, par=False):
    """A cable's far PC as a member of the near PC's network (kernel/net/member.c; docs/v1/cable-network.md, N1;
    par: N3, over a parallel cable: each PC's LPT1 has 86Box's PLIP device, the two joined by 86Box's local
    network switch, which stands for the LapLink cable; the near PC answers the far one's ARP requests for the
    network's addresses, and "the cable pulled out" is the far PC switched off):
    two PCs with their COM2 ports joined on the host. The near one has a network card and [net] cable = server
    COM2; the far one has no card and cable = client COM2. The far PC's request for an address goes through the
    near one to the network's DHCP server (SLiRP's), which gives it an address of its own; the near PC says so
    (GLOS-NET member) and lists it (glos net); the far PC, at that address, sets its clock by a server on the
    host, there and back through the near PC, which answers for the far one's address on the Ethernet; the far
    PC's announcements of its name are copied to the network; a file fetched at the far PC's own prompt from a
    web server on the host comes whole (TCP through the near PC, both ways, in segments the cable's size);
    datagrams between the two PCs' programs, found by broadcast in both directions (API 2.2); and
    the cable pulled out, the far PC is forgotten within two minutes; and with cable_share = off the near PC
    says it shares nothing."""
    import hashlib
    import http.server
    import socket
    import threading
    tag = "member-%s%s-%s" % ("par-" if par else "", profile, card)
    port = "lpt1" if par else "com2"
    wire = "glos%d" % os.getpid()               # (the switch's name: this run's alone)
    ntp = NtpServer()
    blob, got = os.urandom(40000), []

    class Web(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            self.send_response(200)
            self.send_header("Content-Length", str(len(blob)))
            self.end_headers()
            self.wfile.write(blob)
            got.append(self.client_address)

        def log_message(self, *a):
            pass
    web = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Web)
    threading.Thread(target=web.serve_forever, daemon=True).start()
    fetch = "c:\\test\\fetch --quiet http://10.0.2.2:%d/blob c:\\test\\blob.bin\n" % web.server_address[1]
    cfg_a = batfile(tag + "/near/GLOS.CFG", ["; jobs.py ssh, membership: the PC with the card", "[time]", "sntp = off",
                                             "[net]", "hostname = near", "cable = server " + port])
    cfg_b = batfile(tag + "/far/GLOS.CFG", ["; jobs.py ssh, membership: the PC at the cable's far end", "[time]",
                                            "server = 10.0.2.2:%d" % ntp.port, "[net]", "hostname = far",
                                            "cable = client " + port])
    serve = "c:\\test\\nettest udpserve 47010 240\n"
    near = Agent("ssh-" + tag, profile, card, (["--net2", "plip:" + wire] if par else ["--com2"])
                                              + ["--file", cfg_a + "=/TEST/GLOS.CFG",
                                               "--file", "build/dj/NETTEST.EXE=/TEST/NETTEST.EXE",
                                               "--cmd", "SERSAY HX-START member", "--cmd", "C:\\TEST\\GLOS.EXE",
                                               "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    far = run("ssh-" + tag + "-far", ["--machine", profile] + (["--net", "plip", "--net-switch", wire] if par else ["--com2"])
              + ["--timeout", "900", "--idle", "600",
                                      "--file", cfg_b + "=/TEST/GLOS.CFG", "--file", "build/apps/FETCH.EXE=/TEST/FETCH.EXE",
                                      "--file", "build/dj/NETTEST.EXE=/TEST/NETTEST.EXE",
                                      "--keys", "@GLOS-TIME set by=sntp," + typed_keys(fetch, 3.0) + ","
                                      + typed_keys(serve, 45.0)] + GLOS_FILES + KEYS
              + ["--cmd", "SERSAY HX-START far", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"],
              background=True)
    fserial = os.path.join(ROOT, "out", "ssh-" + tag + "-far", "serial.log")
    flog = lambda: open(fserial, "rb").read().decode("latin-1").replace("\r", "") if os.path.exists(fserial) else ""
    checks, info, stop = {"listen": near.listening()}, "", []
    seen = []                                   # the packets that crossed the cable: (from, source, to, what)

    def note(who, raw):                         # a SLIP frame as it passed: its IP header's addresses, its ports
        d = raw.replace(b"\xdb\xdc", b"\xc0").replace(b"\xdb\xdd", b"\xdb")
        if len(d) < 20 or d[0] >> 4 != 4:
            return
        ihl = (d[0] & 15) * 4
        what = {1: "icmp", 2: "igmp", 6: "tcp", 17: "udp"}.get(d[9], str(d[9]))
        if d[9] in (6, 17) and len(d) >= ihl + 4:
            what += ":%d>%d" % (int.from_bytes(d[ihl:ihl + 2], "big"), int.from_bytes(d[ihl + 2:ihl + 4], "big"))
        seen.append((who, ".".join(map(str, d[12:16])), ".".join(map(str, d[16:20])), what))

    def join(pa, pb):                           # the cable: bytes from each COM2 bridge to the other
        try:
            sa = socket.create_connection(("127.0.0.1", pa), timeout=10)
            sb = socket.create_connection(("127.0.0.1", pb), timeout=10)
        except OSError:
            return
        for s in (sa, sb):
            s.settimeout(0.2)
        part = {sa: b"", sb: b""}
        while not stop:
            for src, dst in ((sa, sb), (sb, sa)):
                try:
                    d = src.recv(4096)
                    if d:
                        dst.sendall(d)
                        *frames, part[src] = (part[src] + d).split(b"\xc0")
                        for fr in frames:
                            note("near" if src is sa else "far", fr)
                except socket.timeout:
                    pass
                except OSError:
                    return

    def until(test, limit):
        t0 = time.time()
        while time.time() - t0 < limit:
            r = test()
            if r:
                return r
            time.sleep(1)
        return test()

    try:
        if not par:
            pa, pb = cable_port("ssh-" + tag), cable_port("ssh-" + tag + "-far")
            checks["ports"] = bool(pa and pb)
            threading.Thread(target=join, args=(pa, pb), daemon=True).start()
        m = until(lambda: re.search(r"GLOS-NET member ip=(10\.0\.2\.\d+) mac=02:47:4c:\S+ lease=(\d+)", near.log()), 300)
        checks["member"] = bool(m) and m.group(1) != "10.0.2.15"
        ip = m.group(1) if m else "?"
        checks["far-member"] = bool(until(lambda: "GLOS-NET cable member ip=%s gw=10.0.2.2 mask=255.255.255.0" % ip
                                          in flog(), 60))
        rc, out, _ = near.ssh("glos net")
        checks["listed"] = rc == 0 and ("member ip=%s mac=02:47:4c" % ip) in out and "share=on relayed=" in out \
            and "cable=server" in out
        # The far PC's clock, set by the host's server: its packets out through the near PC, the answers back to
        # the near PC's card (which answers for the far one's address) and down the cable
        checks["clock"] = bool(until(lambda: "GLOS-TIME set by=sntp" in flog(), 180)) and ntp.asked >= 1
        out = until(lambda: (lambda o: o if re.search(r"copied_out=[1-9]", o) else "")(near.ssh("glos net")[1]), 60)
        checks["names-copied"] = bool(out)      # (the far PC's announcements of its name, copied to the network)
        checks["forwarded"] = bool(re.search(r"forwarded=([2-9]|\d\d)", out or "")) and (par or (
            ("far", ip, "10.0.2.2", "udp") in [(w, s_, d, x.split(":")[0]) for w, s_, d, x in seen]
            and ("near", "10.0.2.2", ip, "udp") in [(w, s_, d, x.split(":")[0]) for w, s_, d, x in seen]))
        if par:                                 # (the far PC's ARP requests for the gateway, answered by the near PC)
            checks["cable-arp"] = bool(re.search(r"cable_arp_answers=[1-9]", out or ""))
        # (SLiRP learns where the far PC is from the near PC's announcement of it and never asks: the answer to
        # an ARP request for a member's address is the benches' to show, with a real router)
        # TCP: FETCH typed at the far PC's own prompt (the test's keys, once its clock is set) takes 40 KB from
        # the host's web server through the near PC, about five seconds of the cable
        done = until(lambda: re.search(r"GLOS-APP end id=\d+ prog=FETCH\.EXE code=(\d+)", flog()), 180)
        checks["tcp"] = bool(done) and done.group(1) == "0" and len(got) == 1
        if not checks["tcp"]:
            info += " fetch=%r got=%d far-tail=%r" % (done and done.group(0), len(got), flog().split("\n")[-6:])
        # Datagrams between the two PCs (API 2.2), broadcasts both ways: the far PC, a program typed at its prompt,
        # serves a UDP port and announces itself to everyone each second; the near PC's program finds it by a
        # broadcast of its own (copied down the cable from the near PC, which is where its apps' broadcasts
        # start), is answered from the far PC's address, hears its announcement, and tells it to end
        up = until(lambda: "via=C:\\TEST\\NETTEST.EXE" in flog(), 150)
        rc, o, _ = near.ssh("C:\\TEST\\NETTEST.EXE udpfind 47010", timeout=90) if up else (1, "the far PC's program never started", "")
        checks["udp-found"] = ("NETTEST find-reply ok from=%s " % ip) in o
        checks["udp-announced"] = ("NETTEST find-announce ok from=%s " % ip) in o
        checks["udp-long"] = "NETTEST find-long ok " in o      # (1400 bytes each way: in fragments over the cable)
        checks["udp-source"] = "NETTEST find-source ok seen=10.0.2.15 " in o      # (the near PC's packets to the far one
                                                                                 # come from its address on the network)
        # NET's STATE on each PC: the near one's card and its cable link; the far one's cable link alone, with the
        # address the network gave it (its announcement says so)
        link = "2:LPT1" if par else "1:COM2"
        checks["ifs-near"] = bool(re.search(r"NETTEST find-ifs ok n=2 ifs=0:\w+:10\.0\.2\.15:3,%s:192\.168\.250\.1:1\b" % link, o))
        checks["ifs-far"] = bool(re.search(r"NETTEST find-announce ok .* ifs=%s:%s:3\b" % (link, re.escape(ip)), o))
        checks["udp-ended"] = bool(until(lambda: re.search(r"GLOS-APP end id=\d+ prog=NETTEST\.EXE code=0", flog()), 30))
        if not all(checks[k] for k in ("udp-found", "udp-announced", "udp-long", "udp-source", "udp-ended", "ifs-near", "ifs-far")):
            info += " udp=%r far-tail=%r" % (o[-300:], flog().split("\n")[-5:])
        if not all(checks.values()):
            info += " asked=%d cable=%r near=%r far=%r net=%r" % (ntp.asked, seen[-24:], [l for l in near.log().split("\n") if "member" in l or "cable" in l][-4:],
                                                [l for l in flog().split("\n") if "cable" in l or "GLOS-TIME" in l][-4:],
                                                near.ssh("glos net")[1][-400:])
        # The cable pulled out (the test stops carrying it): asked for an echo and silent, the far PC has gone
        # within two minutes, and the near PC answers for its address no more
        # (first, idle but there: asked for an echo after half a minute's silence, it answers and stays)
        out = until(lambda: (lambda o: o if re.search(r"probes=[2-9]", o) else "")(near.ssh("glos net")[1]), 150)
        checks["stays"] = bool(out) and ("member ip=%s " % ip) in out and "member gone" not in near.log() \
            and (par or ("far", ip, "10.0.2.15", "icmp") in seen)
        stop.append(1)
        if par:
            power_off("ssh-" + tag + "-far")    # (no cable to pull: the far PC switched off)
        gone = until(lambda: "GLOS-NET member gone ip=%s why=silent" % ip in near.log(), 200)
        out = near.ssh("glos net")[1]
        checks["unplugged"] = bool(gone) and "member ip=" not in out and bool(re.search(r"probes=[1-9]", out))
        if not checks["unplugged"]:
            info += " unplugged=%r" % out[-200:]
        checks["share-off"] = near.ssh("glos config set net cable_share off")[0] == 0 \
            and "share=off" in near.ssh("glos net")[1]
        checks["share-on"] = near.ssh("glos config set net cable_share on")[0] == 0 \
            and "share=on" in near.ssh("glos net")[1]
        checks["exit"] = near.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    stop.append(1)
    ntp.stop = True
    web.shutdown()
    text = near.wait()
    far.kill()
    far.wait()
    checks["clean"] = not re.search(r"GLOS-PANIC|GLOS-WARN|GLOS-CRASH", text + flog())
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("ssh-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad) + info), not bad


def cable_case(profile, card):
    """The cable link (kernel/net/slip.c, kernel/drv/uart.c; docs/cable.md): IP over a serial cable, on COM2
    (Loop A's bridge to a TCP port; the other end is made here by hand). With a network card, GLOS.CFG's [net]
    cable = client COM2: echo requests of several sizes answered whole, the SSH port answering a SYN over the
    cable, `glos net` showing the link and its counts; switched off (nothing answers) and on again as the
    server (the addresses the other way round) while GLOS runs; SSH over Ethernet all the while, and COM2 the
    DOS's again after `glos exit`. Without a card (card "none"): [net] cable = server COM2 alone starts the
    network, and the PC answers on the cable (echo, the SSH port). Card "off": the same on a PC that has a
    network card (an RTL8029) and [net] card = off: the card is not looked for, and the two cable settings
    that are the kernel's draw no warning from the loader."""
    tag = "cable-%s-%s" % (profile, card)
    checks, why = {}, ""
    if card in ("none", "off"):
        cfg = batfile(tag + "/GLOS.CFG", ["; jobs.py ssh, the cable link alone", "[net]", "cable = server com2"]
                      + (["card = off", "cable_share = on", "cable_join = on"] if card == "off" else []))
        proc = run("ssh-" + tag, ["--machine", profile, "--com2", "--timeout", "300", "--idle", "200",
                                  "--file", cfg + "=/TEST/GLOS.CFG"] + (["--net", "ne2kpci"] if card == "off" else [])
                   + GLOS_FILES + KEYS
                   + ["--cmd", "SERSAY HX-START cable", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"],
                   background=True)
        serial = os.path.join(ROOT, "out", "ssh-" + tag, "serial.log")
        log = lambda: open(serial, "rb").read().decode("latin-1").replace("\r", "") if os.path.exists(serial) else ""
        want = ("GLOS-NET cable role=server com=2 io=2f8 irq=3 baud=115200", "GLOS-SSH listen")
        t0 = time.time()                        # (both: the cable's line comes just after the listen line, and on a
        while time.time() - t0 < 240 and not all(w in log() for w in want):    # busy host a moment later: a gate
            time.sleep(1)                       # on devserver, 2026-11-16, read the log between the two)
        text = log()
        checks["up"] = all(w in text for w in want)
        if card == "off":
            checks["no-card"] = "GLOS-NET refuse reason=config" in text and "GLOS-NET card=" not in text
        port = cable_port("ssh-" + tag)
        try:
            line = Slip(port, [192, 168, 250, 2], [192, 168, 250, 1])
            echo = [line.ping(56), line.ping(500)]
            checks["echo"] = all(echo)
            if not all(echo):                   # (once in a gate on devserver, 2026-11-15, never alone: what then?)
                why = " echo=%r again=%r" % (echo, [line.ping(56), line.ping(500)])
            checks["ssh-port"] = line.syn(22)
            checks["refused-port"] = not line.syn(23, 2)
        except OSError:
            checks["bridge"] = False
        proc.kill()
        proc.wait()
        text = log()
        checks["clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
        bad = [k for k, v in checks.items() if not v]
        return "  %-22s %s%s" % ("ssh-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad) + why), \
            not bad
    cfg = batfile(tag + "/GLOS.CFG", ["; jobs.py ssh, the cable link beside a card", "[time]", "sntp = off", "[net]",
                                      "cable = client com2 57600"])
    agent = Agent("ssh-" + tag, profile, card, ["--com2", "--file", cfg + "=/TEST/GLOS.CFG",
                                                "--cmd", "SERSAY HX-START cable", "--cmd", "C:\\TEST\\GLOS.EXE",
                                                "--cmd", "SERSAY HX-DONE 0"])
    checks["listen"] = agent.listening()
    try:
        checks["up"] = "GLOS-NET cable role=client com=2 io=2f8 irq=3 baud=57600" in agent.log()
        line = Slip(cable_port("ssh-" + tag), [192, 168, 250, 1], [192, 168, 250, 2])
        checks["echo"] = all(line.ping(n) for n in (0, 56, 300, 548))
        checks["ssh-port"] = line.syn(22)
        rc, out, _ = agent.ssh("glos net")
        m = re.search(r"cable=client com=2 io=2f8 irq=3 baud=57600 fifo=\d ip=192\.168\.250\.2 peer=192\.168\.250\.1\n"
                      r"cable rx=(\d+) tx=(\d+) rx_bad=0 tx_dropped=0 ", out.replace("\r", ""))
        checks["stat"] = rc == 0 and bool(m) and int(m.group(1)) >= 5 and int(m.group(2)) >= 5
        rc, out, _ = agent.ssh("glos net cable off")
        checks["off"] = rc == 0 and "off" in out and not line.ping(56, 3)
        rc, out, _ = agent.ssh("NETWORK SERVER COM2")          # (the shell's name for it; 115200 unless said)
        checks["on-again"] = rc == 0 and "cable=server com=2" in out and "baud=115200" in out
        back = line
        back.me, back.peer, back.buf = bytes([192, 168, 250, 2]), bytes([192, 168, 250, 1]), b""     # (the other way round)
        checks["echo-server"] = back.ping(56) and back.ping(400)
        checks["usage"] = agent.ssh("glos net server com9")[0] == 2 and agent.ssh("glos net client com1 1000")[0] == 1
        checks["still-on"] = back.ping(56)
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except (subprocess.TimeoutExpired, OSError):
        checks["timeout"] = False
    text = agent.wait()
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("ssh-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad)), \
        not bad


def devices_case(profile, card):
    """The devices GLOS finds and what serves each (kernel/drv/devlist.c; the Control Panel's Devices page; API
    2.12). Over SSH: glos devices (and the shell's DEVICES, the same) has a line for every PCI function glos pci
    lists, at the same places; the network card GLOS took is on, with its driver and its details (the address
    it has); a Sound Blaster 16 (BLASTER set) is on; on the Pentium II the USB controller too; a PCI bridge has
    no ranges of a device's (glos pci wrote nonsense there once); the keyboard's controller and GLOS's clock.
    [devices] off set over SSH names the SB16 and the USB controller from the next start (listed=1) while they
    stay on; after glos restart (RUN.BAT loops on it) they are off, left to DOS. Then GLOS started with [devices]
    off naming the network card, and DEVLIST (GLOS /RUN: no SSH without the card) prints the list: the card is
    off, its driver says why it left it, and nobody else took it."""
    import time
    tag = "devices-%s-%s" % (profile, card)
    checks, info = {}, ""
    sb = ["--sound", "sb16", "--pre", "SET BLASTER=A220 I5 D1 H5 T6"]
    agent = Agent("ssh-" + tag, profile, card, sb + ["--cmd", "SERSAY HX-START devices", "--cmd", ":again",
                                                    "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "IF ERRORLEVEL 200 GOTO again",
                                                    "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks["listen"] = agent.listening()
    net = usb = None
    try:
        rc, out, _ = agent.ssh("glos devices")
        out = out.replace("\r", "")
        rc2, again, _ = agent.ssh("DEVICES")
        pci = [l.split()[0] for l in agent.ssh("glos pci")[1].replace("\r", "").split("\n") if l[:1].isdigit()]
        lines = [l for l in out.split("\n") if l and not l.startswith(" ")]
        ids = [l.split()[0] for l in lines]
        checks["pci"] = rc == 0 and len(pci) >= 3 and [i for i in ids if i[:1].isdigit()] == pci
        checks["shell"] = rc2 == 0 and [l.split()[0] for l in again.replace("\r", "").split("\n") if l and l[0] != " "] == ids
        m = re.search(r"^(\S+) kind=net state=on driver=(\w+) can=1 .*\n  card=\2 .*\n  ip=10\.0\.2\.15 ", out, re.M)
        checks["net"] = bool(m)
        net = m.group(1) if m else None
        checks["sb16"] = bool(re.search(r"^sb16 kind=sound state=on driver=sb16 can=1 io=0220-022f irq=5 dma=1,5\n  audio ", out, re.M))
        off = ["sb16"]
        if profile == "bf6":
            m = re.search(r"^(\S+) kind=usb state=on driver=uhci can=1 vendor=8086 .* io=[0-9a-f]{4}-[0-9a-f]{4}\n  2 ports", out, re.M)
            checks["usb"] = bool(m)
            usb = m.group(1) if m else None
            off += [usb] if usb else []
            checks["bridge"] = all(" io=" not in l and " mem=" not in l for l in lines if "class=0604" in l)
        checks["own"] = "\nkbd kind=input state=on driver=8042 name=Keyboard_controller io=0060,0064 irq=1\n" in out \
            and "\nrtc kind=system state=on driver=glos " in out and "\npic kind=system state=on " in out
        if not all(checks.values()):
            info += " out=%r" % out[-900:]
        # turned off: named now, off from the next start
        rc = agent.ssh("glos config set devices off %s" % " ".join(off))[0]
        now = agent.ssh("glos devices")[1].replace("\r", "")
        checks["listed"] = rc == 0 and all(re.search(r"^%s kind=\w+ state=on driver=\w+ listed=1 can=1 " % re.escape(x), now, re.M)
                                           for x in off)
        checks["restart"] = agent.ssh("glos restart")[0] == 0
        t0 = time.time()
        while time.time() - t0 < 300 and (agent.log().count("GLOS-SSH listen") < 2 or agent.log().count("GLOS-NET dhcp") < 2):
            time.sleep(1)
        after = agent.ssh("glos devices")[1].replace("\r", "")
        checks["off"] = all(re.search(r"^%s kind=\w+ state=off driver=\w+ listed=1 can=1 " % re.escape(x), after, re.M) for x in off) \
            and agent.log().split("GLOS-EXIT code=200")[-1].count("GLOS-DEV off id=") == len(off)
        if not checks["off"] or not checks["listed"]:
            info += " now=%r after=%r" % ([l for l in now.split("\n") if "listed" in l], [l for l in after.split("\n") if "listed" in l])
        checks["unset"] = agent.ssh("glos config unset devices off")[0] == 0 and "listed=1" not in agent.ssh("glos devices")[1]
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    # GLOS again, with [devices] off naming the network card: DEVLIST under GLOS /RUN says how it is
    if net:
        cfg = batfile(tag + "/GLOS.CFG", ["; jobs.py ssh, the network card left to DOS", "[devices]", "off = " + net])
        st, gl = run("ssh-" + tag + "-off", ["--machine", profile, "--net", card, "--timeout", "300",
                                             "--file", cfg + "=/TEST/GLOS.CFG", "--file", "build/dj/DEVLIST.EXE=/TEST/DEVLIST.EXE"]
                     + GLOS_FILES + ["--cmd", "SERSAY HX-START devoff", "--cmd", "C:\\TEST\\GLOS.EXE /RUN C:\\TEST\\DEVLIST.EXE",
                                     "--cmd", "SERSAY HX-DONE 0"])
        gl = gl.replace("\r", "")
        dv = "\n".join(l[7:] for l in gl.split("\n") if l.startswith("HX-DEV "))
        checks["off-net"] = bool(re.search(r"^%s kind=net state=off driver=\w+ listed=1 can=1(?: |$)" % re.escape(net), dv, re.M)) \
            and bool(re.search(r"GLOS-NET refuse card=\w+ reason=off", gl)) and "GLOS-NET card=" not in gl
        checks["off-run"] = st == "PASS" and "HX-DEVS lines=" in gl and "GLOS-PANIC" not in gl
        if not checks["off-net"] or not checks["off-run"]:
            info += " off=%r" % [l for l in dv.split("\n") if "kind=net" in l]
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("ssh-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad) + info), \
        not bad


def restart_case(profile, card):
    """glos restart: GLOS leaves with ERRORLEVEL 200 (AGENT_RESTART), and RUN.BAT, as bench-g400's AUTOEXEC.BAT does,
    loops back on it to start GLOS.EXE again: no reset, GLOS answering again in seconds; then glos exit (0) falls
    through. VECCHK clean after both."""
    import time
    if NATIVE:                                  # (natively glos restart restarts the PC, as when GLOS is DOS's shell)
        raise HostedOnly("glos restart's loop in a DOS's batch file")
    tag = "restart-%s-%s" % (profile, card)
    agent = Agent("ssh-" + tag, profile, card, ["--cmd", "SERSAY HX-START restart", "--cmd", "VECCHK save",
                                                "--cmd", ":again", "--cmd", "C:\\TEST\\GLOS.EXE",
                                                "--cmd", "IF ERRORLEVEL 200 GOTO again", "--cmd", "VECCHK check",
                                                "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks = {"listen": agent.listening()}
    try:
        checks["restart"] = agent.ssh("glos restart")[0] == 0
        t0 = time.time()
        while time.time() - t0 < 300 and (agent.log().count("GLOS-SSH listen") < 2
                                          or agent.log().count("GLOS-NET dhcp") < 2):
            time.sleep(1)
        checks["seconds"] = time.time() - t0 < 120
        rc, out, _ = agent.ssh("glos ver")
        checks["again"] = rc == 0 and out.startswith("GLOS ")
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["codes"] = text.count("GLOS-EXIT code=200") == 1 and text.count("GLOS-EXIT code=0") == 1
    checks["no-reset"] = text.count("HX-START restart") == 1
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and hx_vecchk(text)
    checks["done"] = hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("ssh-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad)), \
        not bad


def ssh_case(profile, card):
    import time
    tag = "%s-%s%s" % (profile, card, os.environ.get("SSH_TAG", ""))
    agent = Agent("ssh-" + tag, profile, card, [
        "--file", "build/ow/dos/ECHOARGS.EXE=/TEST/ECHOARGS.EXE",
        "--cmd", "SERSAY HX-START ssh", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"], timeout=1500)
    serial, tmp, key, port, base, opts, ssh = (agent.serial, agent.tmp, agent.key, agent.port, agent.base,
                                               agent.opts, agent.ssh)
    checks, info = {}, ""
    agent.listening()
    try:
        t1 = time.time()
        rc, out, _ = ssh("glos ver")
        info = " first=%.1fs" % (time.time() - t1)
        checks["ver"] = rc == 0 and out.startswith("GLOS 1.0 preview (API ")
        rc, out, _ = ssh("glos echo hello from " + tag)
        checks["echo"] = rc == 0 and out == "hello from %s\n" % tag
        rc, out, err = ssh("glos nosuch")
        checks["unknown-127"] = rc == 127 and "no such command" in err
        ps = [subprocess.Popen(opts + ["glos@127.0.0.1", "glos echo par%d" % i], stdout=subprocess.PIPE)
              for i in range(3)]
        outs = [p.communicate(timeout=300)[0].decode() for p in ps]
        checks["three-at-once"] = sorted(outs) == ["par0\n", "par1\n", "par2\n"]
        # DOS commands through the agent: every capture path, exactly, and the exit code.
        rc, out, err = ssh("C:\\TEST\\ECHOARGS.EXE a b c")
        checks["dos-capture"] = (rc == 7 and out == "a b c\r\nnine two six int29\r\n"
                                 and err == "echoargs: 3 arguments\r\n")
        if not checks["dos-capture"]:
            info += " capture=%r/%r/%d" % (out, err, rc)
        rc, out, _ = ssh("cd \\TEST")
        rc2, out2, _ = ssh("echoargs found")       # the current directory, no extension
        checks["dos-lookup"] = rc == 0 and rc2 == 7 and out2.startswith("found\r\n")
        rc, out, _ = ssh("dir C:\\TEST")           # an internal command: COMMAND.COM
        checks["dos-internal"] = rc == 0 and "ECHOARGS" in out
        ps = [subprocess.Popen(opts + ["glos@127.0.0.1", "echoargs q%d" % i], stdout=subprocess.PIPE,
                               stderr=subprocess.DEVNULL) for i in range(3)]
        outs = [(p.communicate(timeout=300)[0].decode("latin-1"), p.returncode) for p in ps]
        checks["dos-queued"] = sorted(outs) == [("q%d\r\nnine two six int29\r\n" % i, 7) for i in range(3)]
        # SFTP on the DOS server: 1 MB there and back by sftp and by scp, intact; a listing,
        # a rename, a removal, a directory made and removed.
        import hashlib
        big = os.path.join(tmp, "big.bin")
        open(big, "wb").write(os.urandom(1 << 20))
        want = hashlib.sha256(open(big, "rb").read()).hexdigest()
        fx = ["-P", str(port)] + base[3:] + ["-i", key]
        batch = os.path.join(tmp, "batch")
        open(batch, "w").write("cd /C/TEST\nput %s\nls -l\nget BIG.BIN %s\nrename BIG.BIN OLD.BIN\nrm OLD.BIN\n"
                               "mkdir NEWDIR\nrmdir NEWDIR\nls\n" % (big, os.path.join(tmp, "back.bin")))
        t3 = time.time()
        p = subprocess.run(["sftp"] + fx + ["-b", batch, "glos@127.0.0.1"], capture_output=True, timeout=600)
        info += " sftp=%.1fs" % (time.time() - t3)
        lsout = p.stdout.decode("latin-1")
        back = os.path.join(tmp, "back.bin")
        checks["sftp"] = (p.returncode == 0 and os.path.exists(back)
                          and hashlib.sha256(open(back, "rb").read()).hexdigest() == want
                          and "BIG.BIN" in lsout and "1048576" in lsout)
        if not checks["sftp"]:
            info += " sftp-rc=%d err=%r" % (p.returncode, p.stderr.decode("latin-1")[-200:])
        sback = os.path.join(tmp, "sback.bin")
        p1 = subprocess.run(["scp"] + fx + [big, "glos@127.0.0.1:/C/TEST/S.BIN"], capture_output=True, timeout=600)
        p2 = subprocess.run(["scp"] + fx + ["glos@127.0.0.1:/C/TEST/S.BIN", sback], capture_output=True, timeout=600)
        checks["scp"] = (p1.returncode == 0 and p2.returncode == 0 and os.path.exists(sback)
                         and hashlib.sha256(open(sback, "rb").read()).hexdigest() == want)
        rc, _, _ = ssh("del C:\\TEST\\S.BIN")
        # Built-ins: a known screen in a PNG, the COM1 mirror, the process list, and a kill.
        def text_rows(want, limit=30):         # the PC's text screen, once its rows are these (lcon.c's prompt
            t9, got = time.time(), None         # comes back a moment after a program has ended)
            while time.time() - t9 < limit:
                got = [l for l in ssh("glos shot --text")[1].split("\n") if l and not l.startswith("cursor=")]
                if got == want:
                    return True
                time.sleep(0.5)
            return False

        ssh("cls")                              # (the DOS's CLS, as a job: the prompt again on the cleared screen)
        checks["shot-cls"] = text_rows([home_prompt()])
        ssh("echoargs GOLDEN")
        checks["shot-rows"] = text_rows([home_prompt(), "GOLDEN", "nine two six int29", "echoargs: 1 arguments",
                                         home_prompt()])
        p = subprocess.run(opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=180)
        open(os.path.join(ROOT, "out", "ssh-" + tag, "shot.png"), "wb").write(p.stdout)
        px = png_pixels(p.stdout)
        checks["shot"] = p.returncode == 0 and px is not None and px[:2] == (640, 400) \
            and (NATIVE or golden("shot-" + profile, px[2]))   # (the golden picture has the hosted prompt, A:\\>)
        rc, out, _ = ssh("glos log")
        checks["log"] = rc == 0 and "GLOS-SSH exec=\"glos shot\"" in out and vm_line() in out
        # glos log sync (2026-11-25, for runs that may freeze the PC): on, a line or two written at once, off again
        on, off = ssh("glos log sync on"), None
        ssh("glos ver")
        off = ssh("glos log sync off")
        checks["log-sync"] = on[0] == 0 and on[1].strip() == "log sync on" and off[0] == 0 \
            and off[1].strip() == "log sync off" and "GLOS-SSH exec=\"glos ver\"" in ssh("glos log")[1]
        rc, out, _ = ssh("glos ps")
        checks["ps"] = rc == 0 and "thread vm normal" in out and "dos psp=" in out
        slow = subprocess.Popen(opts + ["glos@127.0.0.1", "WAITSEC 120"], stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL)
        t2 = time.time()
        while time.time() - t2 < 120 and 'cmd="WAITSEC 120"' not in open(serial, "rb").read().decode("latin-1"):
            time.sleep(0.5)
        time.sleep(2)
        rc, _, _ = ssh("glos kill")
        checks["kill"] = rc == 0 and slow.wait(timeout=120) == 255
        # Telemetry (M5 A5). glos stat: a line of JSON, its counters moving; with --follow a line a second,
        # and the log's --follow shows a command as it comes; glos mem and glos net.
        import json

        def stat():
            rc, out, _ = ssh("glos stat")
            try:
                return json.loads(out) if rc == 0 else None
            except ValueError:
                return None
        s1, s2 = stat(), stat()
        checks["stat"] = bool(s1 and s2 and s2["ticks"] > s1["ticks"] and s1["hz"] == 1024
                              and {"vm", "ssh", "net"} <= set(s1["threads"]) and s1["mem"]["free_kb"] > 0
                              and len(s1["irq"]) == 16 and s2["irq"][8] > s1["irq"][8] and s2["net"]["rx"] > s1["net"]["rx"]
                              and s1["session"] is None and s1["dpmi"] is None)
        if not checks["stat"] or os.environ.get("SSH_SHOW"):
            info += " stat=%r" % (s1,)
        fstat = subprocess.Popen(opts + ["glos@127.0.0.1", "glos stat --follow"], stdout=subprocess.PIPE,
                                 stderr=subprocess.DEVNULL)
        flog = subprocess.Popen(opts + ["glos@127.0.0.1", "glos log --follow"], stdout=subprocess.PIPE,
                                stderr=subprocess.DEVNULL)
        t2 = time.time()                        # (both are in once the log shows them)
        while time.time() - t2 < 120 and 'exec="glos log --follow"' not in agent.log():
            time.sleep(0.5)
        ssh("glos echo marker-" + tag)
        ssh("glos echo marker2-" + tag)
        time.sleep(3)
        fstat.terminate()
        flog.terminate()
        lines = fstat.communicate(timeout=60)[0].decode("latin-1").splitlines()
        followed = flog.communicate(timeout=60)[0].decode("latin-1")
        try:
            ticks = [json.loads(l)["ticks"] for l in lines]
        except ValueError:
            ticks = []
        # A second apart, or more: the ssh thread is a bulk one, and on a 486 a key exchange beside it (the
        # commands below) has held a line back by half a second.
        checks["stat-follow"] = len(ticks) >= 2 and all(900 <= b - a <= 3000 for a, b in zip(ticks, ticks[1:]))
        checks["log-follow"] = (vm_line() in followed          # the log so far, then as it grows
                                and 'GLOS-SSH exec="glos echo marker2-%s"' % tag in followed)
        if not (checks["stat-follow"] and checks["log-follow"]):
            info += " follow=%r/%d" % (ticks, len(followed))
        rc, out, _ = ssh("glos mem")
        checks["mem"] = rc == 0 and bool(re.search(r"memory total_kb=\d+ free_kb=\d+\nkernel image_kb=\d+ ", out)) \
            and "dpmi null" in out
        rc, out, _ = ssh("glos net")
        checks["net"] = rc == 0 and "ip=10.0.2.15 mask=255.255.255.0 gw=10.0.2.2" in out and "card=" in out
        # glos pci: every function GLOS found, a line each, the card GLOS took as its own; one function's
        # configuration space, its first word the identity the list gave; a bad address refused.
        rc, out, _ = ssh("glos pci")
        rows = re.findall(r"^([0-9a-f]{2}:[0-9a-f]{2}\.[0-7]) ([0-9a-f]{4}):([0-9a-f]{4}) class=[0-9a-f]{6} rev=[0-9a-f]{2} "
                          r"irq=\d+ pin=\d keeper=(dos|glos|quiet)(?: (?:io|mem)\d=[0-9a-f]+)*$", out, re.M)
        claim = re.search(r"GLOS-PCI claim=(\S+) ", agent.log())
        checks["pci"] = rc == 0 and len(rows) >= 1 and len(rows) == len(out.strip().splitlines()) \
            and (not claim or (claim.group(1), "glos") in [(r[0], r[3]) for r in rows])
        if checks["pci"]:
            rc, one, _ = ssh("glos pci " + rows[0][0])
            checks["pci"] = rc == 0 and len(one.splitlines()) == 16 \
                and one.startswith("00: %s%s " % (rows[0][2], rows[0][1])) and ssh("glos pci 0:zz")[0] == 2
        if not checks["pci"]:
            info += " pci=%r" % out[:300]
        # glos mtrr (the write-combining trial): the CPU's ranges; on a CPU that has them the video card's
        # framebuffer made write-combining, listed as GLOS's, and off again; on one that has none, said so.
        rc, out, _ = ssh("glos mtrr")
        if "write-combining possible" in out:
            rc1, on, _ = ssh("glos mtrr lfb on")
            listed = ssh("glos mtrr")[1]
            rc2, off, _ = ssh("glos mtrr off")
            checks["mtrr"] = rc == 0 and rc1 == 0 and "Write-combining is on for " in on and "(GLOS's)" in listed \
                and "conventional memory 00000-" in out and "not as GLOS set it" not in out \
                and "write-combining" in listed and rc2 == 0 and "(GLOS's)" not in ssh("glos mtrr")[1] \
                and ssh("glos mtrr off")[0] == 1 and ssh("glos mtrr wc 12345 3")[0] == 1 \
                and ssh("glos mtrr bogus")[0] == 2 \
                and ssh("glos mtrr vga on")[0] == 0 and "window (a0000, 64 KB): write-combining" in ssh("glos mtrr")[1] \
                and ssh("glos mtrr vga off")[0] == 0 and "window (a0000, 64 KB): uncached" in ssh("glos mtrr")[1]
            # ... and a page of the video card's own memory (glos mtrr page): 4 KB at the start of one of its
            # ranges (its second, if it has two: the first is the framebuffer) taken, listed as GLOS's page, and
            # off again, by its own word and by glos mtrr off; memory that is no video card's, a size that is no
            # power of two and a base off its step refused.
            vid = [l for l in ssh("glos pci")[1].split("\n") if "class=03" in l]
            mems = [int(x, 16) & ~15 for x in re.findall(r" mem\d=([0-9a-f]+)", vid[0])] if vid else []
            mems = [x for x in mems if x >= 0x100000]
            if checks["mtrr"] and mems:
                at = "%x" % (mems[1] if len(mems) > 1 else mems[0])
                rc3, pg, _ = ssh("glos mtrr page " + at)
                listed = ssh("glos mtrr")[1]
                checks["mtrr"] = rc3 == 0 and "on for the 4 KB at " in pg and "(GLOS's page)" in listed \
                    and ssh("glos mtrr page off")[0] == 0 and "(GLOS's page)" not in ssh("glos mtrr")[1] \
                    and ssh("glos mtrr page off")[0] == 1 and ssh("glos mtrr page 200000")[0] == 1 \
                    and ssh("glos mtrr page %s 12" % at)[0] == 1 and ssh("glos mtrr page %s800 4" % at[:-3])[0] == 1 \
                    and ssh("glos mtrr page %s 8" % at)[0] == 0 and ", 8 KB, write-combining (GLOS's page)" in ssh("glos mtrr")[1] \
                    and ssh("glos mtrr off")[0] == 0 and "(GLOS's page)" not in ssh("glos mtrr")[1]
                on = pg
        else:
            checks["mtrr"] = rc == 0 and "no MTRRs" in out and ssh("glos mtrr lfb on")[0] == 1 \
                and ssh("glos mtrr page e0000000")[0] == 1
        if not checks["mtrr"]:
            info += " mtrr=%r on=%r listed=%r pci=%r" % (out[:200], locals().get("on"), locals().get("listed"),
                                                        [l for l in ssh("glos pci")[1].split("\n") if "class=03" in l])
        # glos kill SEQ: a job that waits its turn is taken out, then the one that runs is killed; and the
        # session shows in glos stat while it does.
        slow = subprocess.Popen(opts + ["glos@127.0.0.1", "WAITSEC 100"], stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL)
        t2 = time.time()
        while time.time() - t2 < 120 and 'cmd="WAITSEC 100"' not in agent.log():
            time.sleep(0.5)
        waiting = subprocess.Popen(opts + ["glos@127.0.0.1", "echoargs waiting"], stdout=subprocess.DEVNULL,
                                   stderr=subprocess.DEVNULL)
        t2, seqs = time.time(), {}
        while time.time() - t2 < 120 and len(seqs) < 2:
            seqs = {m[1]: int(m[0]) for m in re.findall(r"^job (\d+) (queued|running) ", ssh("glos ps")[1], re.M)}
        s3 = stat()
        checks["stat-session"] = bool(s3 and s3["session"] and s3["session"]["program"].startswith("WAITSEC"))
        checks["kill-queued"] = len(seqs) == 2 and ssh("glos kill %d" % seqs["queued"])[0] == 0 \
            and waiting.wait(timeout=120) == 255
        checks["kill-seq"] = len(seqs) == 2 and ssh("glos kill %d" % seqs["running"])[0] == 0 \
            and slow.wait(timeout=120) == 255
        rc, _, err = ssh("glos kill 9999")
        checks["kill-none"] = rc == 1 and "no such job" in err
        stranger = os.path.join(tmp, "stranger")
        subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", stranger], check=True)
        rc, _, _ = ssh("glos ver", keyfile=stranger)
        checks["stranger-refused"] = rc == 255
        rc, _, _ = ssh("glos exit")
        checks["exit"] = rc == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["strict-kex"] = "GLOS-SSH kex done strict=1" in text
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-EXIT code=0" in text
    checks["done"] = hx_done(text) and hx_vecchk(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("ssh-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


SESS_FILES = ["--file", "build/ow/dos/SESSTEST.EXE=/TEST/SESSTEST.EXE",
              "--file", "build/ow/dos/TIMECHK.EXE=/TEST/TIMECHK.EXE"]
SESS_STEPS = ["C:\\TEST\\TIMECHK.EXE", "VECCHK save", "C:\\TEST\\SESSTEST.EXE", "VECCHK check", "VMODE",
              "C:\\TEST\\TIMECHK.EXE"]
SESS_AGENT = [("bf6", "ne2kpci"), ("486dx2", "ne2k")]


def sess_left(text):
    """What SESSTEST changed and left changed, from the HX lines around it: each of
    the PIC mask (VECCHK), the video mode, the DOS clock, INT 60h and the lock
    bits, True when it is as before."""
    a = text.find("HX-SESS done")
    before = re.search(r"HX-TIME rtc=\S+ dos=\S+ diff=(\d+) vec60=(\w+) kbd=(\w+)", text[:a] if a >= 0 else "")
    after = re.search(r"HX-TIME rtc=\S+ dos=\S+ diff=(\d+) vec60=(\w+) kbd=(\w+)", text[a:] if a >= 0 else "")
    if not before or not after:
        return None
    return {"pic": hx_vecchk(text[a:]), "mode": "HX-VMODE bios=03" in text[a:],
            "clock": int(after.group(1)) <= 2, "int60": after.group(2) == before.group(2),
            "locks": after.group(3) == before.group(3)}


def sess_checks(text, prog="SESSTEST.EXE"):
    """GLOS's own account of the session: it began and ended, with the mode put back and INT 60h's hook
    taken out."""
    end = re.search(r"GLOS-SESSION end n=\d+ prog=%s why=(\w+) mode=13 remode=1 vectors=(\d+)" % re.escape(prog),
                    text)
    return {"begin": "GLOS-SESSION begin n=" in text and " prog=%s " % prog in text,
            "end": bool(end and int(end.group(2)) >= 1),
            "no-panic": "GLOS-PANIC" not in text and "GLOS-WARN" not in text}


def sess(profile, boot, how):
    """SESSTEST natively (base: every change must show), under GLOS /RUN and
    with GLOS as the shell (none may)."""
    tag = "%s-%s-%s" % (how, profile, boot)
    cfg = boot if how != "shell" else "glosshell" + ("-himemx" if boot == "himemx" else "")
    steps = list(SESS_STEPS)
    if how == "run":
        steps[2] = "C:\\TEST\\GLOS.EXE /RUN " + steps[2]
    args = ["--machine", profile, "--boot-cfg", cfg] + SESS_FILES + (GLOS_FILES_DOS if how == "shell" else GLOS_FILES)
    for c in ["SERSAY HX-START sess"] + steps + ["SERSAY HX-DONE 0"]:
        args += ["--cmd", c]
    st, serial = run("sess-" + tag, args)
    left = sess_left(serial)
    checks = {"status": st == "PASS", "ran": "HX-SESS done" in serial and left is not None}
    if how == "base":                           # the test changes each of these
        checks.update({"changed-" + k: not v for k, v in (left or {}).items()})
    else:
        checks.update({"kept-" + k: v for k, v in (left or {}).items()})
        checks.update(sess_checks(serial))
        if how == "run":
            checks["exit0"] = "GLOS-EXIT code=0" in serial
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("sess-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


PROF_CFG = ["; profiles, for jobs.py sess", "[program PROFCHK.EXE]", "env = GLOSPROF=yes", "env = PATH=C:\\PROF",
            "memory = 4096"]


def sess_prof(profile, boot):
    """Profiles (E2), with GLOS as the shell: PROFCHK gets its profile's environment (a variable added and PATH
    replaced) and a DPMI context capped at 4 MB; the same program as NOPROF.EXE gets neither."""
    tag = "prof-%s-%s" % (profile, boot)
    cfg = batfile("sess-%s/GLOS.CFG" % tag, PROF_CFG)
    args = ["--machine", profile, "--boot-cfg", "glosshell" + ("-himemx" if boot == "himemx" else "")] + GLOS_FILES_DOS + [
        "--file", cfg + "=/TEST/GLOS.CFG", "--file", "build/dj/PROFCHK.EXE=/TEST/PROFCHK.EXE",
        "--file", "build/dj/PROFCHK.EXE=/TEST/NOPROF.EXE"]
    for c in ["SERSAY HX-START sess-prof", "C:\\TEST\\PROFCHK.EXE", "C:\\TEST\\NOPROF.EXE", "SERSAY HX-DONE 0"]:
        args += ["--cmd", c]
    st, serial = run("sess-" + tag, args)
    lines = re.findall(r"HX-PROF var=(\S+) path=(\S*) largest=(\d+) got=(\d+)", serial)
    checks = {"status": st == "PASS", "ran": len(lines) == 2,
              "profile": bool(re.search(r"GLOS-SESSION begin n=\d+ prog=PROFCHK.EXE .* profile=PROFCHK.EXE", serial)),
              "clean": "GLOS-PANIC" not in serial and "GLOS-WARN" not in serial}
    info = ""
    if len(lines) == 2:
        (v1, p1, l1, g1), (v2, p2, l2, g2) = lines
        checks["env"] = v1 == "yes" and p1 == "C:\\PROF"
        checks["memory"] = int(l1) <= 4096 and 2048 <= int(g1) <= 4096
        checks["none"] = v2 == "-" and p2 != "C:\\PROF" and int(g2) > 8192
        info = " got=%s/%s" % (g1, g2)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("sess-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


DIRECT_CFG = ["; direct mode, for jobs.py sess", "[program ENABLE.EXE]", "direct = 1", "[program DIRTEST.EXE]",
              "direct = 1", "[program SESSTEST.EXE]", "direct = 1"]
ENABLE_OK = ["1(=1?) -> enable  -> 1(=1?)", "1(=1?) -> disable -> 0(=0?)", "0(=0?) -> disable -> 0(=0?)",
             "0(=0?) -> enable  -> 1(=1?)", "1(=1?) -> enable  -> 1(=1?)", "1(=1?) -> disable -> 0(=0?)",
             "0(=0?) -> enable  -> 1(=1?)"]


def sess_direct(profile, boot):
    """Direct mode (E3), with GLOS as the shell: djtst205's ENABLE (PUSHF after
    CLI) passes under a direct profile and, as ENABLE0.EXE, still stops at its
    first check without one; DIRTEST sees IOPL 3, keeps its IRQ 0 handler
    that EOIs the PIC itself, and loses its writes to GLOS's keyboard line
    and RTC rate (DIRTEST0.EXE, without a profile, at IOPL 0); its own IRQ 1
    handler, reading the 8042 itself, gets a tapped key's bytes (both ways);
    SESSTEST at IOPL 3 leaves nothing behind, and is killed with the hotkey
    there too (typed as a person would: supervisor.md §9.7)."""
    tag = "direct-%s-%s" % (profile, boot)
    cfg = batfile("sess-%s/GLOS.CFG" % tag, DIRECT_CFG)
    args = ["--machine", profile, "--boot-cfg", "glosshell" + ("-himemx" if boot == "himemx" else "")] + GLOS_FILES_DOS + \
        SESS_FILES + ["--file", cfg + "=/TEST/GLOS.CFG"]
    for f in ("ENABLE", "ENABLE0"):
        args += ["--file", "build/dj/djtst/ENABLE.EXE=/TEST/%s.EXE" % f]
    for f in ("DIRTEST", "DIRTEST0"):
        args += ["--file", "build/dj/DIRTEST.EXE=/TEST/%s.EXE" % f]
    cmds = ["SERSAY HX-START sess-direct", "C:\\TEST\\ENABLE.EXE > C:\\OUT\\ENABLE.TXT",
            "IF NOT ERRORLEVEL 1 SERSAY HX-ENABLE code=0", "C:\\TEST\\ENABLE0.EXE > C:\\OUT\\ENABLE0.TXT",
            "IF ERRORLEVEL 1 SERSAY HX-ENABLE0 code=1", "SERSAY HX-DIRTEST", "C:\\TEST\\DIRTEST.EXE",
            "SERSAY HX-DIRTEST0", "C:\\TEST\\DIRTEST0.EXE", "SERSAY HX-SESSTEST"] + SESS_STEPS + [
            "SERSAY HX-KILL", "C:\\TEST\\SESSTEST.EXE hang", "VMODE", "SERSAY HX-DONE 0"]
    for c in cmds:
        args += ["--cmd", c]
    st, serial = run("sess-" + tag, args + ["--keys", "@HX-DIRECT armed-key,1:0x1c,@HX-DIRECT armed-key,1:0x1c,"
                                            "@HX-SESS armed," + KILL_KEYS_SPACED])
    files = os.path.join(ROOT, "out", "sess-" + tag, "files")

    def read(n):
        p = os.path.join(files, n)
        return open(p, "rb").read().decode("latin-1").replace("\r", "").splitlines() if os.path.exists(p) else []

    def dirtest(part):
        return dict(kv for l in part.splitlines() if l.startswith("HX-DIRECT ") for kv in re.findall(r"(\w+)=(\w+)", l))
    d = serial.split("HX-DIRTEST0")
    d1, d0 = (dirtest(d[0].split("HX-DIRTEST")[-1]), dirtest(d[1].split("HX-SESSTEST")[0])) if len(d) == 2 else ({}, {})
    sess_part = serial[serial.find("HX-SESSTEST"):serial.find("HX-KILL")]
    kill_part = serial[serial.find("HX-KILL"):]
    left = sess_left(sess_part)
    checks = {
        "status": st == "PASS",
        "enable": read("ENABLE.TXT") == ENABLE_OK and "HX-ENABLE code=0" in serial,
        "enable0": "HX-ENABLE0 code=1" in serial and any("incorrect" in l for l in read("ENABLE0.TXT")),
        "direct": d1.get("iopl") == "3" and int(d1.get("n", 0)) >= 10 and d1.get("irq5") == "1"
                  and d1.get("irq1") == "0" and d1.get("a") == "26",
        "direct-keys": d1.get("keys") == "1c9c",
        "control": d0.get("iopl") == "0" and int(d0.get("n", 0)) >= 10 and d0.get("keys") == "1c9c",
        "sesstest": left is not None and all(left.values()) and "direct=1" in sess_part
                    and all(sess_checks(sess_part).values()),
        "direct-kill": bool(re.search(r"GLOS-KILL psp=\w+ at=\S+ ticks=\d+ reason=hotkey", kill_part))
                       and "GLOS-SESSION kill-restore mode=03 remode=1" in kill_part and "HX-VMODE bios=03" in kill_part,
        "direct-ends": serial.count("GLOS-SESSION direct-end") == 4,
        "clean": "GLOS-PANIC" not in serial and "GLOS-WARN" not in serial,
    }
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("sess-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad) + " direct=%s control=%s" % (d1, d0)), not bad


def sess_kill(profile, boot):
    """Kills (E5): SESSTEST hang under GLOS /RUN COMMAND /C, killed with the hotkey once armed; the batch goes on
    in the same session, and VECCHK, VMODE and TIMECHK must find everything put back by the kill alone.
    Natively %COMSPEC% is GLOS's own COMMAND.COM, which asks "Terminate batch job (Y/N)?" after a kill in a batch
    file, as DOS does after Ctrl+Break (cmdcom_killed): N is typed, and the batch goes on as under FreeCOM, which
    never asks (N7, 2026-11-29: the question waited for ever)."""
    tag = "kill-%s-%s" % (profile, boot)
    steps = list(SESS_STEPS)
    steps[2] = "C:\\TEST\\SESSTEST.EXE hang"
    bat = batfile("sess-%s/KILL.BAT" % tag, ["@ECHO OFF"] + steps + ["SERSAY HX-KILLBAT end"])
    args = ["--machine", profile, "--boot-cfg", boot] + SESS_FILES + GLOS_FILES + ["--file", bat + "=/TEST/KILL.BAT"]
    for c in ["SERSAY HX-START sess-kill", "C:\\TEST\\GLOS.EXE /RUN %COMSPEC% /C C:\\TEST\\KILL.BAT",
              "SERSAY HX-DONE 0"]:
        args += ["--cmd", c]
    keys = "@HX-SESS armed," + KILL_KEYS + (",@GLOS-KILL psp=,2:0x31" if NATIVE else "")
    st, serial = run("sess-" + tag, args + ["--keys", keys])
    a = serial.find("HX-SESS armed")
    left = sess_left(serial[:serial.find("HX-KILLBAT end")] if "HX-KILLBAT end" in serial else "")
    checks = {"status": st == "PASS", "ran": a >= 0 and left is not None,
              "kill": bool(re.search(r"GLOS-KILL psp=\w+ at=\S+ ticks=\d+ reason=hotkey", serial[a:])),
              "restore": "GLOS-SESSION kill-restore mode=03 remode=1" in serial,
              "batch-on": "HX-KILLBAT end" in serial and "GLOS-EXIT code=0" in serial,
              "clean": "GLOS-PANIC" not in serial and "GLOS-WARN" not in serial}
    checks.update({"kept-" + k: v for k, v in (left or {}).items()})
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("sess-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


# RetroGPU's wavcheck.py reads a recording whole, into Python's lists: some twenty bytes of memory a byte of it.
# A run that stood long records a big one: gate 45's stuck panic (2026-11-22) stood 31 minutes while devserver
# was stalled, its 353 MB recording took wavcheck past 4.5 GB in 25 s, on a machine production shares. So a
# recording over WAV_MAX is checked by its last two minutes (a copy beside it), and the check may not take more
# than WAV_MEM: a check that would is a failure, not a stall. The silence at its end is cut off first: 86Box's
# ES1371 goes on recording silence after the last sound (2026-11-23: 87 MB, its tones all in the first 41), so
# the last two minutes of the file were silent.
WAV_MAX = 64 << 20
WAV_MEM = 3 << 30


def wav_for_check(wav):
    """The recording wavcheck.py is given: wav itself, or (wav-tail.wav) if it is over WAV_MAX, the same without
    its silent end, and only the last two minutes of that if it is still over. The RIFF chunks are read as
    wavcheck reads them; the copy has the same fmt chunk."""
    import struct
    try:
        size = os.path.getsize(wav)
    except OSError:
        return wav
    if size <= WAV_MAX:
        return wav
    with open(wav, "rb") as f:
        head = f.read(12)
        if head[:4] != b"RIFF" or head[8:12] != b"WAVE":
            return wav
        pos, fmt, data_at, data_len = 12, None, None, 0
        while pos + 8 <= size and data_at is None:
            f.seek(pos)
            cid, n = f.read(4), struct.unpack("<I", f.read(4))[0]
            if cid == b"fmt ":
                fmt = f.read(n)
            elif cid == b"data":
                data_at, data_len = pos + 8, min(n, size - pos - 8)
            pos += 8 + n + (n & 1)
        if fmt is None or data_at is None or len(fmt) < 16:
            return wav
        rate, align = struct.unpack("<I", fmt[4:8])[0], struct.unpack("<H", fmt[12:14])[0] or 1
        end = data_len // align * align
        if struct.unpack("<H", fmt[14:16])[0] == 16:       # (16-bit samples: a second at a time from the end, while
            import array                                    # none is louder than 8)
            sec = rate * align
            while end > 0:
                at = max(0, end - sec)
                f.seek(data_at + at)
                a = array.array("h")
                a.frombytes(f.read((end - at) // 2 * 2))
                if a and (max(a) > 8 or min(a) < -8):
                    break
                end = at
        keep = end if end <= WAV_MAX else min(end, rate * align * 120) // align * align
        f.seek(data_at + end - keep)
        tail = f.read(keep)
    out = wav[:-4] + "-tail.wav"
    with open(out, "wb") as g:
        g.write(b"RIFF" + struct.pack("<I", 4 + 8 + len(fmt) + (len(fmt) & 1) + 8 + len(tail)) + b"WAVE")
        g.write(b"fmt " + struct.pack("<I", len(fmt)) + fmt + (b"\0" if len(fmt) & 1 else b""))
        g.write(b"data" + struct.pack("<I", len(tail)) + tail)
    return out


def wav_limit():
    """(preexec_fn) The check's memory held to WAV_MEM."""
    import resource
    resource.setrlimit(resource.RLIMIT_AS, (WAV_MEM, WAV_MEM))


def wavcheck_run(args, **kw):
    return subprocess.run(args, preexec_fn=wav_limit, **kw)


def panic_case(profile, card, how="asked"):
    """A panic's last words at the PC (kernel/arch/cpu.c, 2026-11-19: the 486 bench stood dead twice with no
    serial cable and nothing to say why). Asked for under GLOS /SELFTEST (glos panic), the log has its line,
    the PC answers no more, and its speaker sounds two notes every seven seconds: 86Box's recording has their
    880 Hz. The line is on the text screen too: the screenshots in out/panic-TAG are for the eye.
    how "stuck": a thread of the kernel's that never lets go (glos stuck: the network's, which outranks every
    other, goes round for ever) is found by the scheduler's watch after half a minute and is a panic that names
    it (kernel/core/sched.c): what stood still with no word, the bench's NE2000 driver in its receive ring.
    how "fault": a page fault in the kernel (glos fault, 2026-11-24: the 486's audio case died once writing the
    framebuffer, its page not present): the panic names the thread, lists returns into the kernel's code, and
    says what the tables held for the address; before it, the guard refuses to unmap a kernel address."""
    import time
    tag = "%s-%s%s" % (profile, card, "" if how == "asked" else "-" + how)
    why = {"asked": "asked", "stuck": "thread-stuck", "fault": "exception"}[how]
    agent = Agent("panic-" + tag, profile, card, ["--sound", "sb16", "--wav", "--shots", "100,130",
        "--cmd", "SERSAY HX-START panic", "--cmd", "C:\\TEST\\GLOS.EXE /SELFTEST", "--cmd", "SERSAY HX-DONE 0"],
        timeout=150 if how == "asked" else 480)
    checks = {"listen": agent.listening()}
    try:
        try:
            agent.ssh({"asked": "glos panic", "stuck": "glos stuck", "fault": "glos fault"}[how], timeout=20)
        except subprocess.TimeoutExpired:
            pass
        t0 = time.time()
        while time.time() - t0 < (30 if how == "asked" else 360) and "GLOS-PANIC why=" + why not in agent.log():
            time.sleep(1)
        checks["said"] = "GLOS-PANIC why=" + why in agent.log()
        if how == "stuck":
            checks["named"] = bool(re.search(r"GLOS-SCHED stuck thread=net class=0 same=\d+ starved=\d+ eip=", agent.log()))
        if how == "fault":
            lg = agent.log()
            checks["guard"] = re.search(r"GLOS-WARN mm-kernel-lin unmap lin=c0c00000 from=c0[0-9a-f]{6}", lg) is not None
            m_g = re.search(r"GLOS-SELFTEST pmm-guard loose=([0-9a-f]+) got=([0-9a-f]+) kept=1", lg)
            checks["frames"] = (m_g is not None and m_g.group(1) != m_g.group(2)
                                and "GLOS-WARN pmm-free-kernel frame phys=%s " % m_g.group(1) in lg
                                and "GLOS-WARN pmm-take-kernel run phys=%s " % m_g.group(1) in lg)
            checks["told"] = (re.search(r"GLOS-PANIC why=exception vec=e err=2 .* thread=\S+ user=\d+\n", lg) is not None
                              and re.search(r"GLOS-PANIC calls sp=c[0-9a-f]{7} top=c[0-9a-f]{7}:( c0[0-9a-f]{6})+\n", lg) is not None
                              and re.search(r"GLOS-PANIC fault lin=c13ffffc cr3=[0-9a-f]{8} kernel=[0-9a-f]{8} "
                                            r"kpde=[0-9a-f]{8} kpte=00000000 fb_mapped=\d+\n", lg) is not None
                              and "GLOS-PANIC fault loaded-pde=" in lg)
            if not (checks["guard"] and checks["told"] and checks["frames"]):
                print("    panic-%s: %r" % (tag, re.findall(r"GLOS-(?:PANIC|WARN mm)[^\n]*", lg)[:8]))
        try:
            checks["stopped"] = agent.ssh("glos ver", timeout=20)[0] != 0
        except subprocess.TimeoutExpired:
            checks["stopped"] = True
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()                         # (the run's own time limit ends it: the PC stands)
    wav = os.path.join(ROOT, "out", "panic-" + tag, "audio.wav")
    checks["sounded"] = os.path.exists(wav) and wavcheck_run(
        [sys.executable, os.path.join(MGA, "tools/loopa/wavcheck.py"), wav_for_check(wav), "--tone", "880"],
        capture_output=True).returncode == 0
    checks["once"] = text.count("GLOS-PANIC why=") == 1 and "HX-DONE" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("panic-" + tag, "PASS" if not bad else "FAIL", " failed: " + " ".join(bad) if bad else ""), not bad


def sess_agent(profile, card):
    """SESSTEST and the checks as agent jobs, through ssh: each job is a session (the agent EXECs a program
    directly, trying each place along PATH; only the one found begins a session). Then glos run (E4):
    --direct runs ENABLE at IOPL 3, --profile gives NOPROF.EXE PROFCHK's profile, --exclusive and --app
    run it as plain does, and an unknown profile and no command are refused with status 2."""
    tag = "agent-%s-%s" % (profile, card)
    cfg = batfile("sess-%s/GLOS.CFG" % tag, PROF_CFG)
    agent = Agent("sess-" + tag, profile, card, SESS_FILES + [
        "--file", cfg + "=/TEST/GLOS.CFG", "--file", "build/dj/djtst/ENABLE.EXE=/TEST/ENABLE.EXE",
        "--file", "build/dj/PROFCHK.EXE=/TEST/NOPROF.EXE",
        "--cmd", "SERSAY HX-START sess", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"])
    checks = {"listen": agent.listening()}
    try:
        rcs = [agent.ssh(c)[0] for c in SESS_STEPS]
        checks["jobs"] = rcs == [0] * len(SESS_STEPS)
        rc, out, _ = agent.ssh("glos run --direct C:\\TEST\\ENABLE.EXE")
        checks["run-direct"] = rc == 0 and out.replace("\r", "").splitlines() == ENABLE_OK
        if not checks["run-direct"]:
            print("    run --direct: rc=%d out=%r" % (rc, out[:300]))
        rc, out, _ = agent.ssh("glos run --exclusive C:\\TEST\\ENABLE.EXE")
        checks["run-plain"] = rc == 1 and "incorrect" in out
        checks["run-profile"] = agent.ssh("glos run --profile profchk C:\\TEST\\NOPROF.EXE")[0] == 0
        rc, out, _ = agent.ssh("glos run --app C:\\TEST\\ENABLE.EXE")        # (M6: as without it)
        checks["run-app"] = rc == 1 and "incorrect" in out
        rc, _, err = agent.ssh("glos run --profile NOSUCH.EXE C:\\TEST\\ENABLE.EXE")
        checks["run-noprofile"] = rc == 2 and "NOSUCH.EXE" in err
        checks["run-usage"] = agent.ssh("glos run --direct")[0] == 2
        import time
        hang = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\SESSTEST.EXE hang"],
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        t0 = time.time()
        while time.time() - t0 < 120 and "HX-SESS armed" not in agent.log():
            time.sleep(0.5)
        checks["kill"] = agent.ssh("glos kill")[0] == 0 and hang.wait(timeout=120) == 255
        checks["panic-refused"] = agent.ssh("glos panic")[0] == 2      # (the suites' own, under /SELFTEST alone)
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    left = sess_left(text)
    checks["ran"] = "HX-SESS done" in text and left is not None
    checks.update({"kept-" + k: v for k, v in (left or {}).items()})
    checks.update(sess_checks(text))
    # (natively RUN.BAT's own lines are sessions too, before the case's: counted from AUTOEXEC.BAT's end)
    mine = text[text.find("GLOS-SHELL autoexec done"):] if NATIVE else text
    checks["one-each"] = len(re.findall(r"GLOS-SESSION begin ", mine)) == len(SESS_STEPS) + 5   # no failed EXECs
    checks["kill-reason"] = bool(re.search(r"GLOS-KILL psp=\w+ at=\S+ ticks=\d+ reason=agent", text))
    checks["run-sessions"] = bool(re.search(r"GLOS-SESSION begin n=\d+ prog=ENABLE.EXE \S+ mode=03 direct=1", text)) \
        and bool(re.search(r"GLOS-SESSION begin n=\d+ prog=NOPROF.EXE \S+ mode=03 profile=PROFCHK.EXE\n", text)) \
        and "HX-PROF var=yes path=C:\\PROF" in text and text.count("GLOS-SESSION direct-end") == 1
    # (VECCHK check: the case's own, and RUN.BAT's after GLOS.EXE where a DOS runs it)
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text) and text.count("HX-VECCHK ok") == (1 if NATIVE else 2)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("sess-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


# ---- glos shot in every video mode (M5 A2)

SHOT_MODES = ["text", "textb", "text50", "cga4", "cga2", "ega0d", "ega0e", "ega10", "vga12", "vga13", "vga13c", "x",
              "xpage",
              "xsplit", "v101", "v101l", "v101s", "v101d", "v103", "v102", "v105", "v110", "v110l", "v111", "v111l",
              "v112", "v112l", "v118l", "v111p", "v111z"]
# (machine, video card, network card, the program: SHOTTEST in real mode, SHOTDJ a DPMI client)
SHOT_CASES = [("bf6", "g200", "ne2kpci", "SHOTTEST"), ("bf6", "vbe", "ne2kpci", "SHOTTEST"),
              ("486dx2", "vbe", "ne2k", "SHOTTEST"), ("bf6", "g200", "ne2kpci", "SHOTDJ"),
              ("bf6", "vbe", "ne2kpci", "SHOTDJ")]


def caps_of(text):
    """The capability bits an app's "caps=X" line says, in hex (0 if none): tests check their own bits, as API 1.3
    added GLOS_CAP_NET to every run with a network."""
    m = re.search(r"caps=([0-9a-fA-F]+)\b", text)
    return int(m.group(1), 16) if m else 0


def png_rgb(data):
    """(width, height, RGB bytes) of one of glos shot's PNGs (indexed or RGB, no scanline filter), or None."""
    import struct
    import zlib
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        return None
    p, idat, pal, head = 8, b"", b"", None
    while p + 12 <= len(data):
        n = struct.unpack(">I", data[p:p + 4])[0]
        kind, body = data[p + 4:p + 8], data[p + 8:p + 8 + n]
        if zlib.crc32(kind + body) != struct.unpack(">I", data[p + 8 + n:p + 12 + n])[0]:
            return None
        if kind == b"IHDR":
            head = struct.unpack(">IIBB", body[:10])
        elif kind == b"PLTE":
            pal = body
        elif kind == b"IDAT":
            idat += body
        p += 12 + n
    if not head or p != len(data):
        return None
    w, h, depth, ctype = head
    try:
        raw = zlib.decompress(idat)
    except zlib.error:
        return None
    row = 1 + (w * 3 if ctype == 2 else w if depth == 8 else (w + 1) // 2)
    if len(raw) != row * h or any(raw[y * row] for y in range(h)):
        return None
    colours = [pal[i:i + 3] for i in range(0, len(pal), 3)]
    out = bytearray()
    for y in range(h):
        line = raw[y * row + 1:(y + 1) * row]
        if ctype == 2:
            out += line
        elif depth == 8:
            out += b"".join(colours[i] for i in line)
        else:
            out += b"".join(colours[b >> 4] + colours[b & 15] for b in line)[:w * 3]
    return w, h, bytes(out)


def shot_want(f):
    """The picture SHOTTEST drew, from its HX-SHOT line's fields (tests/dos/shottest.c): RGB bytes."""
    w, h, kind = int(f["w"]), int(f["h"]), f["kind"]

    def six(v):
        return ((v & 63) << 2) | ((v & 63) >> 4)

    def dac(i, wide=False):
        return bytes((i, (5 * i + 9) & 255, 255 - i)) if wide else bytes((six(i), six(5 * i + 9), six((255 - i) >> 2)))

    def pat(x, y):
        return (x + 3 * y + 5 * ((x >> 4) ^ (y >> 3))) & 255

    out = bytearray()
    if kind == "pal256":
        table, split = [dac(i, f.get("wide") == "1") for i in range(256)], int(f.get("split", h))
        for y in range(h):
            if y < split:
                out += b"".join(table[pat(x, y)] for x in range(w))
            else:
                out += b"".join(table[pat(x, y - split) ^ 255] for x in range(w))
    elif kind == "pal16":
        table, n = [dac(0x50 + 3 * v) for v in range(16)], int(f["colours"])
        for y in range(h):
            if n == 2:
                out += b"".join(table[(pat(x, y) >> 1) & 1] for x in range(w))
            else:
                out += b"".join(table[pat(x, y) & (n - 1)] for x in range(w))
    elif kind == "text":
        table, rows, blink = [dac(0x50 + 3 * v) for v in range(16)], int(f["rows"]), f["blink"] == "1"
        for cy in range(rows):
            line = b""
            for cx in range(80):
                a = (7 * cx + 13 * cy) & 255
                line += table[a & 15 if (cx + cy) & 1 else (a >> 4) & 7 if blink else a >> 4] * 8
            out += line * (h // rows)
    elif kind == "rgb":
        def cut(v, size):
            c, bits = (v >> (8 - size)) << (8 - size), size
            while bits < 8:
                c |= c >> bits
                bits *= 2
            return c & 255
        rs, gs, bs = (int(f[k].split("/")[0]) for k in "rgb")
        red, green, blue = ([cut(v, s) for v in range(256)] for s in (rs, gs, bs))
        sx, sy = 37 * int(f.get("shift", 0)), 11 * int(f.get("shift", 0))      # (the exit job's later pictures)
        for y in range(h):
            v = (y + sy) & 255
            out += b"".join(bytes((red[(x + sx) & 255], green[v], blue[((x + sx) ^ (y + sy)) & 255]))
                            for x in range(w))
    return bytes(out)


def shot_case(profile, vcard, card, prog):
    """SHOTTEST's picture in each video mode against glos shot's, as a PNG and raw, over ssh while the program
    waits; then the program is killed, and the session's end puts text mode back. A mode the card's BIOS hasn't
    is skipped, but each kind of picture must have been taken. Real mode (SHOTTEST) goes through the V86
    monitor's INT 10h, a DPMI client (SHOTDJ) through the host's real-mode calls. vga13c keeps its
    interrupts off for five seconds and calls no one: its picture must come while it does (GLOS waits a
    quarter of a second for a program to take interrupts, then stops it where it is)."""
    import time
    tag = "%s-%s-%s" % (prog.lower(), profile, vcard)
    exe = "build/ow/dos/SHOTTEST.EXE" if prog == "SHOTTEST" else "build/dj/SHOTDJ.EXE"
    files = ["--file", "%s=/TEST/%s.EXE" % (exe, prog)]
    agent = Agent("shot-" + tag, profile, card, ["--card", vcard] + files + [
        "--cmd", "SERSAY HX-START shot", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"], timeout=2400 if profile == "bf6" else 4800)
    out = os.path.join(ROOT, "out", "shot-" + tag)
    checks, info, taken, skipped = {"listen": agent.listening()}, "", set(), []
    # One connection for every command (OpenSSH's ControlMaster): a key exchange takes a 486 seconds.
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=900"]
    try:
        checks["ver"] = agent.ssh("glos ver")[0] == 0
        for mode in SHOT_MODES:
            job = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\%s.EXE %s" % (prog, mode)],
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            t0, line = time.time(), None
            while time.time() - t0 < 180 and not line:
                m = re.findall(r"^HX-SHOT mode=%s (.*)\n" % mode, agent.log(), re.M)    # (a whole line)
                line = m[0] if m else None
                if not line:
                    time.sleep(0.3)
            if not line or " skip" in " " + line:
                skipped.append(mode + ("" if line else "?"))
                checks[mode] = bool(line)
                job.wait(timeout=120)
                continue
            f = dict(kv.split("=", 1) for kv in line.split() if "=" in kv)
            want = shot_want(f)
            p = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=180)
            if mode == "vga13c":
                checks["deaf"] = "HX-SHOT mode=vga13c resumed" not in agent.log()
            open(os.path.join(out, mode + ".png"), "wb").write(p.stdout)
            got = png_rgb(p.stdout)
            r = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot --raw"], capture_output=True, timeout=180)
            head = b"GLOSRAW1" + int(f["w"]).to_bytes(4, "little") + int(f["h"]).to_bytes(4, "little")
            checks[mode] = (p.returncode == 0 and got is not None and got[:2] == (int(f["w"]), int(f["h"]))
                            and got[2] == want)
            if mode != "vga13c":                # (its five seconds may be over by now)
                checks[mode + "-raw"] = r.returncode == 0 and r.stdout == head + want
            if not checks[mode]:
                open(os.path.join(out, mode + ".want"), "wb").write(want)
                bad = sum(1 for i in range(0, min(len(want), len(got[2])), 3) if want[i:i + 3] != got[2][i:i + 3]) \
                    if got else -1
                info += " %s:%s" % (mode, "%s differ=%d" % (got[:2], bad) if got else p.stderr.decode("latin-1")[:80])
            taken.add(f["kind"] + (f.get("bpp", "")))
            if mode == "vga13c":
                checks[mode + "-end"] = job.wait(timeout=120) == 0
            else:
                checks[mode + "-kill"] = agent.ssh("glos kill")[0] == 0 and job.wait(timeout=120) == 255
        rc, _, _ = agent.ssh("glos shot")       # text mode is back: a picture of the DOS screen
        checks["after"] = rc == 0
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    subprocess.run(agent.opts + ["-O", "exit", "glos@127.0.0.1"], capture_output=True, timeout=30)
    text = agent.wait()
    checks["kinds"] = {"text", "pal16", "pal256"} <= taken and any(k.startswith("rgb") for k in taken)
    checks["clean"] = not re.search(r"GLOS-PANIC|GLOS-CRASH|GLOS-WARN (?!vif-stuck)|DPMI-UNIMPL", text)   # (vga13c)
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text) and hx_vecchk(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-26s %s modes=%d skipped=%s%s%s" % (
        "shot-" + tag, "PASS" if not bad else "FAIL", len(SHOT_MODES) - len(skipped), ",".join(skipped) or "none",
        "" if not bad else " failed: " + " ".join(bad), info), not bad


# ---- glos key, type and mouse (M5 A4)

INPUT_CASES = [("bf6", "ne2kpci", True), ("486dx2", "ne2k", False)]      # (the 486 board has no PS/2 mouse port)
MOUSE_KEYS = "1:mouse:40:-20:1,2:mouse:40:-20:0"        # MGA-Glide's selftest-mouse: right and up, the left button held


# glos type on a British keyboard, and the line a DOS that reads keys as a US keyboard's makes of those keys.
UK_TEXT = 'a"b@c#d~e\\\\f|g\u00a3h'
UK_READ = 'a@b"c\\d|e\\f|g#h'
UK_NATIVE = 'a"b@c#d~e\\f|g\x9ch'                # (natively GLOS's own KEYB: the British characters, the pound
                                                # sign as code page 437 has it)


def input_case(profile, card, mouse_too):
    """Input injected over ssh against the same input from Loop A's --keys (86Box's keyboard and mouse), in one
    run: KEYWAIT's key (Enter; the grey Up arrow, an E0 code) must be the same from both, and MGA-Glide's
    MOUSETST (CuteMouse on the PS/2 mouse) must pass with both. Then glos type's line through DOS, a list that makes no sense
    refused, the kill hotkey typed with glos key (the list jobs.py gives --keys elsewhere), and DIRTEST's own
    IRQ 1 handler in a direct-mode session, where an injected byte goes into the 8042 itself."""
    import time
    tag = "%s-%s" % (profile, card)
    agent = Agent("input-" + tag, profile, card, SESS_FILES + [
        "--file", "build/ow/dos/TYPEIN.EXE=/TEST/TYPEIN.EXE", "--file", "build/dj/DIRTEST.EXE=/TEST/DIRTEST.EXE",
        "--file", os.path.join(MGA, "build/djgpp/MOUSETST.EXE") + "=/TEST/MOUSETST.EXE",
        "--file", "build/ow/dos/MOUSEHND.EXE=/TEST/MOUSEHND.EXE",
        "--mouse", "ps2" if mouse_too else "none",
        "--keys", "@HX-KEYWAIT ready,0.5:0x1c,@HX-KEYWAIT ready,0.5:0x148,@HX-TEST driver," + MOUSE_KEYS,
        "--cmd", "SERSAY HX-START input", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"], timeout=900 if profile == "bf6" else 1800)
    checks, info = {"listen": agent.listening()}, ""
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=900"]

    def job(cmd, mark, n, then=None, limit=120):
        """cmd as an agent job; when its n-th `mark` is on COM1, the ssh command `then`; the job's exit code."""
        p = subprocess.Popen(agent.opts + ["glos@127.0.0.1", cmd], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        t0 = time.time()
        while time.time() - t0 < limit and agent.log().count(mark) < n and p.poll() is None:
            time.sleep(0.3)
        rc = agent.ssh(then)[0] if then else 0
        return p.wait(timeout=limit), rc

    try:
        checks["ver"] = agent.ssh("glos ver")[0] == 0
        # From 86Box (--keys), then from glos key: the same programs, the same lists.
        job("KEYWAIT 20", "HX-KEYWAIT ready", 1)
        job("KEYWAIT 20", "HX-KEYWAIT ready", 2)
        if mouse_too:
            job("C:\\TEST\\MOUSETST.EXE --noexit", "HX-TEST driver", 99, limit=60)    # (or its end stops 86Box)
        checks["key-rc"] = job("KEYWAIT 20", "HX-KEYWAIT ready", 3, "glos key 0.5:0x1c") == (0, 0)
        checks["ext-rc"] = job("KEYWAIT 20", "HX-KEYWAIT ready", 4, "glos key 0.5:0x148") == (0, 0)
        if mouse_too:
            checks["mouse-rc"] = job("C:\\TEST\\MOUSETST.EXE --noexit", "HX-TEST driver", 2,
                                     "glos key " + MOUSE_KEYS)[1] == 0
            # The driver's event routine (INT 33h 0Ch): a move, a left press and a release reach the program's own
            # far routine (GLOS's INT 33h natively, vmouse.c's step 2; CuteMouse hosted)
            checks["mouse-handler"] = job("C:\\TEST\\MOUSEHND.EXE", "HX-MOUSEHND ready", 1,
                                          "glos key " + MOUSE_KEYS) == (0, 0)
            # The text cursor (04h, 01h, 02h; the cells read back): drawn, moved and taken away
            rc, out, _ = agent.ssh("C:\\TEST\\MOUSEHND.EXE cursor")
            checks["mouse-cursor"] = rc == 0
            info += " " + " ".join(l.strip() for l in out.splitlines() if "MOUSECUR" in l)
            if NATIVE:                          # the graphics cursor: GLOS's own driver's pixels (CuteMouse's differ)
                rc, out, _ = agent.ssh("C:\\TEST\\MOUSEHND.EXE gcursor")
                checks["mouse-gcursor"] = rc == 0
                info += " " + " ".join(l.strip() for l in out.splitlines() if "MOUSEGFX" in l)
        else:                                   # no mouse, so no program has it on
            rc, _, err = agent.ssh("glos mouse 5 5")
            checks["mouse-off"] = rc == 1 and "mouse" in err
        text = "Hello, World! 1+2=3 (ok) <a_b> ~x^y \"q\" z|w"
        checks["type-rc"] = job("C:\\TEST\\TYPEIN.EXE", "HX-TYPE ready", 1, "glos type " + text + "\\n") == (0, 0)
        # The same with a British keyboard ([region] layout = uk): the keys such a keyboard has the characters
        # on. DOS here reads keys as a US keyboard's (no KEYB), so the line it gets says which keys they were:
        # Shift-2, Shift-', the key beside Enter alone and with Shift, the 102nd key the same, Shift-3.
        checks["uk-set"] = agent.ssh("glos config set region layout uk")[0] == 0
        checks["uk-rc"] = job("C:\\TEST\\TYPEIN.EXE", "HX-TYPE ready", 2, "glos type " + UK_TEXT + "\\n") == (0, 0)
        if NATIVE:                              # AltGr: GLOS's own KEYB gives the accented letter (CP437's 82h)
            checks["uk-altgr"] = job("C:\\TEST\\TYPEIN.EXE", "HX-TYPE ready", 3, "glos type caf\xe9\\n") == (0, 0)
        checks["uk-refuse"] = agent.ssh("glos type \u03b1")[0] == 2    # (no key for an alpha)
        checks["uk-unset"] = agent.ssh("glos config set region layout us")[0] == 0 \
            and agent.ssh("glos config set region layout xx")[0] != 0
        rc, _, err = agent.ssh("glos key 1:0x1c,bogus")
        checks["refuse"] = rc == 2 and "bogus" in err
        rc, _, err = agent.ssh("glos type caf\xe9")
        checks["refuse-char"] = rc == 2
        checks["hotkey"] = job("C:\\TEST\\SESSTEST.EXE hang", "HX-SESS armed", 1, "glos key " + KILL_KEYS) == (255, 0)
        checks["direct-rc"] = job("glos run --direct C:\\TEST\\DIRTEST.EXE", "HX-DIRECT armed-key", 1,
                                  "glos key 1:0x1c")[1] == 0
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    subprocess.run(agent.opts + ["-O", "exit", "glos@127.0.0.1"], capture_output=True, timeout=30)
    log = agent.wait()
    keys = re.findall(r"^HX-KEY (.*)$", log, re.M)
    checks["key"] = len(keys) == 4 and keys[0] == keys[2] and keys[0].startswith("scan=1c")
    checks["ext"] = len(keys) == 4 and keys[1] == keys[3] and keys[1].startswith("scan=48")
    mouse = re.findall(r"^HX-STAT mouse (.*)$", log, re.M)
    tests = re.findall(r"^HX-TEST (motion|buttons) (\S+)", log, re.M)
    if mouse_too:
        checks["mouse"] = len(mouse) == 2 and tests == [("motion", "PASS"), ("buttons", "PASS")] * 2
        # 86Box scales its monitor's mickeys by the window (270 by -110 and 270 by -122 seen for 80 by -40), so the
        # counts are not compared: GLOS's must keep the proportion they were given in (CuteMouse triples them).
        ours = re.match(r"dx=(-?\d+) dy=(-?\d+) ", mouse[1]) if len(mouse) == 2 else None
        checks["mouse-exact"] = bool(ours) and int(ours.group(1)) > 0 and int(ours.group(1)) == -2 * int(ours.group(2))
    checks["type"] = "HX-TYPE got=" + text + "\n" in log
    checks["type-uk"] = "HX-TYPE got=" + (UK_NATIVE if NATIVE else UK_READ) + "\n" in log
    if NATIVE:
        checks["type-altgr"] = "HX-TYPE got=caf\x82\n" in log
    if not checks["type-uk"]:
        info += " uk=%r" % re.findall(r"HX-TYPE got=(.*)", log)[1:]
    checks["hotkey-reason"] = bool(re.search(r"GLOS-KILL psp=\w+ at=\S+ ticks=\d+ reason=hotkey", log))
    checks["direct"] = "HX-DIRECT keys=1c9c" in log
    checks["clean"] = not re.search(r"GLOS-PANIC|GLOS-CRASH|GLOS-WARN|DPMI-UNIMPL", log)
    checks["done"] = "GLOS-EXIT code=0" in log and hx_done(log) and hx_vecchk(log)
    if not (checks["key"] and checks["ext"] and checks.get("mouse", True) and checks.get("mouse-exact", True)):
        info = " keys=%r mouse=%r tests=%r" % (keys, mouse, tests)
    bad = [k for k, v in checks.items() if not v]
    return "  %-26s %s%s%s" % ("input-" + tag, "PASS" if not bad else "FAIL",
                               "" if not bad else " failed: " + " ".join(bad), info), not bad


# ---- glos gdb (M5 A7)

def gdb_case(profile, card):
    """The host's gdb on GDBME through an ssh direct-tcpip channel (ssh -W). glos gdb arms the debugger and
    the program stops in its start-up code; gdb sets a breakpoint at main, runs to it, reads counter (42),
    sets it to 1000, steps an instruction and lets go, and the program then says 2001. Twice more: let go
    at once, and run to its end under gdb, which hears that it has gone. The host's gdb reads no DJGPP
    executable, so the addresses are nm's (build/dj/GDBME.sym). A forward to anything else is refused, and
    so is one to the debugger when nothing is armed."""
    import shlex
    import time
    tag = "%s-%s" % (profile, card)
    sym = dict((l.split()[2], int(l.split()[0], 16)) for l in open(os.path.join(ROOT, "build/dj/GDBME.sym"))
               if len(l.split()) == 3)
    agent = Agent("gdb-" + tag, profile, card, ["--file", "build/dj/GDBME.EXE=/TEST/GDBME.EXE",
                                                "--cmd", "SERSAY HX-START gdb", "--cmd", "VECCHK save",
                                                "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "VECCHK check",
                                                "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    out = os.path.join(ROOT, "out", "gdb-" + tag)
    checks, info = {"listen": agent.listening()}, ""
    try:
        fwd = agent.opts + ["-W", "localhost:2345", "glos@127.0.0.1"]
        p = subprocess.run(fwd, stdin=subprocess.DEVNULL, capture_output=True, timeout=120)
        checks["unarmed-refused"] = p.returncode != 0
        rc, text, _ = agent.ssh("glos gdb")
        checks["arm"] = rc == 0 and "2345" in text
        p = subprocess.run(agent.opts + ["-W", "localhost:80", "glos@127.0.0.1"], stdin=subprocess.DEVNULL,
                           capture_output=True, timeout=120)
        checks["other-refused"] = p.returncode != 0
        job = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\GDBME.EXE"], stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL)
        t0 = time.time()
        while time.time() - t0 < 120 and "GLOS-GDB stop" not in agent.log():
            time.sleep(0.5)
        checks["stopped"] = "GLOS-GDB stop" in agent.log() and "HX-GDBME start" not in agent.log()
        script = ["set architecture i386", "set pagination off", "set confirm off",
                  "target remote | " + " ".join(shlex.quote(a) for a in fwd),
                  "info registers eip", "break *0x%x" % sym["_main"], "continue", "info registers eip",
                  "x/dw 0x%x" % sym["_counter"], "set {int}0x%x = 1000" % sym["_counter"],
                  "x/dw 0x%x" % sym["_counter"], "stepi", "info registers eip", "delete", "detach"]
        g = subprocess.run(["gdb", "-q", "-batch"] + [x for s in script for x in ("-ex", s)], capture_output=True,
                           timeout=300, stdin=subprocess.DEVNULL)
        text = g.stdout.decode("latin-1") + g.stderr.decode("latin-1")
        open(os.path.join(out, "gdb.log"), "w").write(text)
        eips = [int(x, 16) for x in re.findall(r"^eip\s+0x([0-9a-f]+)", text, re.M)]
        checks["breakpoint"] = bool(re.search(r"Breakpoint 1, 0x0*%x in" % sym["_main"], text))
        checks["eip"] = len(eips) == 3 and eips[1] == sym["_main"] and eips[2] != eips[1]
        vals = re.findall(r"^0x[0-9a-f]+:\s+(-?\d+)", text, re.M)
        checks["read"] = vals[:1] == ["42"]
        checks["write"] = vals[1:2] == ["1000"]
        checks["end"] = job.wait(timeout=120) == (2001 & 0x7F)
        if not all(checks[k] for k in ("breakpoint", "eip", "read", "write", "end")):
            info = " eips=%r vals=%r" % (eips, vals)
        # Again, untouched: armed, attached, let go at once.
        checks["arm2"] = agent.ssh("glos gdb")[0] == 0
        job = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\GDBME.EXE"], stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL)
        t0 = time.time()
        while time.time() - t0 < 120 and agent.log().count("GLOS-GDB stop") < 2:
            time.sleep(0.5)
        g = subprocess.run(["gdb", "-q", "-batch", "-ex", "set architecture i386", "-ex", script[3], "-ex", "detach"],
                           capture_output=True, timeout=300, stdin=subprocess.DEVNULL)
        checks["detach"] = job.wait(timeout=120) == 85
        # And run to its end under gdb, which is told that it has gone.
        checks["arm3"] = agent.ssh("glos gdb")[0] == 0
        job = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\GDBME.EXE"], stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL)
        t0 = time.time()
        while time.time() - t0 < 120 and agent.log().count("GLOS-GDB stop") < 3:
            time.sleep(0.5)
        g = subprocess.run(["gdb", "-q", "-batch", "-ex", "set architecture i386", "-ex", script[3], "-ex", "continue"],
                           capture_output=True, timeout=300, stdin=subprocess.DEVNULL)
        text3 = g.stdout.decode("latin-1") + g.stderr.decode("latin-1")
        open(os.path.join(out, "gdb3.log"), "w").write(text3)
        checks["ran-out"] = job.wait(timeout=120) == 85 and "exited normally" in text3
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    log = agent.wait()
    checks["said"] = "HX-GDBME counter=2001" in log and log.count("HX-GDBME counter=85") == 2
    checks["clean"] = not re.search(r"GLOS-PANIC|GLOS-CRASH|GLOS-WARN|DPMI-UNIMPL", log)
    checks["done"] = "GLOS-EXIT code=0" in log and hx_done(log) and hx_vecchk(log)
    bad = [k for k, v in checks.items() if not v]
    return "  %-26s %s%s%s" % ("gdb-" + tag, "PASS" if not bad else "FAIL",
                               "" if not bad else " failed: " + " ".join(bad), info), not bad


# ---- M5's exit: a job driven over SSH against its --keys/--shots twin

EXIT_KEYS = [0x1E, 0x30, 0x2E]                  # a, b, c
EXIT_CASES = [("bf6", "g200"), ("bf6", "vbe")]


# ---- the display and the 2D library (M6 step C)

# (machine, video card, network card, GLOS.CFG's [display] mode or none)
DISPLAY_CASES = [("bf6", "vbe", "ne2kpci", ""), ("bf6", "g200", "ne2kpci", "800x600x16"), ("486dx2", "vbe", "ne2k", "640x480x8"),
                 ("bf6", "g400", "ne2kpci", ""), ("bf6", "g450", "ne2kpci", "1024x768x32"),
                 ("bf6", "g200", "ne2kpci", "640x480x8", "off"),
                 ("486dx2", "g200pci", "ne2k", ""), ("486dx2", "g450pci", "ne2k", "640x480x16")]   # (M7 step G)
MATROX_CARDS = ("g100", "g200", "g400", "g450", "g200pci", "g400pci", "g450pci")


def display_case(profile, vcard, card, cfg_mode, accel="on"):
    """The desktop's screen (kernel/gfx/display.c): at 640x480 in 8, 16 and 32 bits a pixel, the kernel draws the
    2D library's test card on the real screen, and glos shot's picture of it must be the host's own rendering
    (tests/host/gfx_test.c wrote it: build/host/gfx-card-N.png), pixel for pixel; at 8 bits through the DAC's
    6 bits a colour where the BIOS can't give 8. Then: a DOS program (a session) gets text mode and the card
    is back after it; a program marked as a GLOS app starts, writes to the console and ends with the card
    untouched; while a mode asked for is not yet on the screen glos display says "display changing", and one
    asked for while another is being made waits its turn; glos display off is text mode; a mode no card has is
    refused; GLOS leaves in text mode. With a [display] mode in GLOS.CFG the desktop is there from the start,
    one colour above its task bar.
    On a Matrox card the drawing engine is up on every desktop mode (M7 step C: glos display says "accel on",
    and the card is let go of for a session and with the desktop off), unless GLOS.CFG's accel = off."""
    import time
    tag = "%s-%s%s" % (profile, vcard, "" if accel == "on" else "-accel-" + accel)
    cfg = ["--file", batfile("display-%s/GLOS.CFG" % tag, ["[display]", "mode = " + cfg_mode, "accel = " + accel]) +
           "=/TEST/GLOS.CFG"] if cfg_mode else []
    engine = vcard in MATROX_CARDS and accel == "on"
    want_accel = "accel on " if engine else "accel off" if accel != "on" else "accel none"
    agent = Agent("display-" + tag, profile, card, ["--card", vcard] + cfg + [
        "--file", "build/dj/APPTEST.EXE=/TEST/APPTEST.EXE", "--file", "build/ow/dos/ECHOARGS.EXE=/TEST/ECHOARGS.EXE",
        "--cmd", "SERSAY HX-START display", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "VECCHK check", "--cmd", "VMODE", "--cmd", "SERSAY HX-DONE 0"], timeout=1800)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    out = os.path.join(ROOT, "out", agent.proc.run_name)   # (LOOPA_SUFFIX: the run's own folder)
    checks, info = {"listen": agent.listening()}, ""

    def state(want, limit=60):                  # glos display's line once it starts with `want`
        t0 = time.time()
        while time.time() - t0 < limit:
            line = agent.ssh("glos display")[1]
            if line.startswith(want):
                return line
            time.sleep(0.5)
        return ""

    def shot(name):
        p = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=300)
        open(os.path.join(out, name + ".png"), "wb").write(p.stdout)
        return png_rgb(p.stdout) if p.returncode == 0 else None

    def card(bits, line):                       # the host's picture, as this screen shows it
        w, h, rgb = png_rgb(open(os.path.join(ROOT, "build/host/gfx-card-%d.png" % bits), "rb").read())
        if bits == 8 and " dac=6" in line:      # (what glos shot makes of a 6-bit DAC's colours)
            rgb = bytes((((v >> 2) << 2) | (v >> 6)) for v in rgb)
        return w, h, rgb

    def same(got, want, what):
        if got == want:
            return True
        if not got or got[:2] != want[:2]:
            print("    %s %s: %s" % (tag, what, "no picture" if not got else "%dx%d" % got[:2]))
            return False
        bad = [i // 3 for i in range(0, len(want[2]), 3) if got[2][i:i + 3] != want[2][i:i + 3]]
        print("    %s %s: %d pixels differ, the first at %d,%d: %s for %s" % (
            tag, what, len(bad), bad[0] % want[0], bad[0] // want[0], got[2][bad[0] * 3:bad[0] * 3 + 3].hex(),
            want[2][bad[0] * 3:bad[0] * 3 + 3].hex()))
        return False

    try:
        checks["ver"] = agent.ssh("glos ver")[0] == 0
        if cfg_mode:                            # the desktop from the start, as GLOS.CFG asks
            line = state("display on mode=")
            first = shot("first")
            w, h = [int(v) for v in cfg_mode.split("x")[:2]]
            checks["from-cfg"] = (" %s " % cfg_mode) in line and bool(first) and first[:2] == (w, h) \
                and first[2][:w * (h - 20) * 3] == first[2][:3] * (w * (h - 20))   # (above the task bar)
        else:
            checks["off-first"] = agent.ssh("glos display")[1].startswith("display off")
        line = ""
        for bits in (8, 16, 32):
            checks["ask-%d" % bits] = agent.ssh("glos display card 640x480x%d" % bits)[0] == 0
            # (Until the mode is on the screen the answer is "display changing": it was "display on" with the
            # new mode's numbers from the asking on, and gate 29's pictures were taken by it, a mode too early.)
            first = agent.ssh("glos display")[1]
            checks["changing-%d" % bits] = first.startswith("display changing") or (
                first.startswith("display on mode=") and "mode=0 " not in first and (" 640x480x%d " % bits) in first)
            if not checks["changing-%d" % bits]:
                info += " after-ask-%d=%r" % (bits, first[:60])
            line = state("display on mode=")
            checks["on-%d" % bits] = " 640x480x%d " % bits in line
            checks["accel-%d" % bits] = want_accel in line and (not engine or int((re.findall(r"draws=(\d+)", line)
                                                                                    or ["0"])[0]) > 0)
            if checks["on-%d" % bits]:
                checks["card-%d" % bits] = same(shot("card-%d" % bits), card(bits, line), "card at %d bits" % bits)
        info += " " + " ".join(w for w in line.split() if w.startswith(("mode=", "rgb=", "lfb=")))
        # One asked for while another is being made waits its turn (gate 29: it changed the first's numbers under
        # the VM thread's hands, and the log said "mode=0 640x480x32 pitch=1280 rgb=5.6.5").
        agent.ssh("glos display card 640x480x16")
        time.sleep(1)
        t0 = time.time()
        while agent.ssh("glos display card 640x480x8")[0] != 0 and time.time() - t0 < 20:   # (busy: not begun yet)
            time.sleep(0.3)
        queued = state("display on mode=")
        checks["queued"] = " 640x480x8 " in queued and "GLOS-DISPLAY on mode=0 " not in agent.log()
        if not checks["queued"]:
            info += " queued=%r" % queued[:60]
        agent.ssh("glos display card 640x480x32")       # (as it was, for what follows)
        line = state("display on mode=")
        # A session takes the screen and gives it back; an app doesn't take it.
        rc, o, _ = agent.ssh("C:\\TEST\\ECHOARGS.EXE on the screen")
        checks["session"] = rc == 7 and "on the screen" in o
        line = state("display on mode=")
        checks["back"] = bool(line) and same(shot("after-session"), card(32, line), "the card after a session")
        checks["accel-back"] = want_accel in line
        if engine:                              # (let go of for the session, up again after it)
            checks["accel-session"] = agent.log().count("GLOS-MGA down") >= 1 and agent.log().count("GLOS-MGA up") >= 4
        n = agent.log().count("GLOS-DISPLAY on ")
        rc, o, _ = agent.ssh("C:\\TEST\\APPTEST.EXE run A 2", timeout=600)     # (it writes to the console, and files)
        checks["app"] = rc == 40 and "APP-OK" in o and agent.log().count("GLOS-DISPLAY on ") == n \
            and same(shot("after-app"), card(32, line), "the card after an app")
        rc, _, err = agent.ssh("glos display on 640x480x24")
        checks["usage"] = rc == 2 and "usage" in err
        agent.ssh("glos display on 1234x567x8")         # (no such mode on any card)
        time.sleep(3)
        checks["no-mode"] = "GLOS-DISPLAY error=no-mode want=1234x567x8" in agent.log()
        agent.ssh("glos display card 640x480x8")
        checks["again"] = bool(state("display on mode="))
        checks["off"] = agent.ssh("glos display off")[0] == 0 and bool(state("display off"))
        checks["accel-off"] = ("accel idle" if engine else want_accel) in agent.ssh("glos display")[1]
        t = shot("text")
        checks["text"] = bool(t) and t[:2] == (640, 400)
        agent.ssh("glos display card 640x480x16")
        checks["on-again"] = bool(state("display on mode="))
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["text-at-exit"] = text_at_exit(text)
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text) and hx_vecchk(text)
    if vcard.startswith("g4"):                  # a G400: GLOS looked at its clocks once its settings were read, and
        # left them (86Box's BIOS has not the table of the card this was tried with; the bench shows the rest)
        checks["clocks"] = len(re.findall(r"GLOS-DISPLAY clocks=bios why=\S+\n", text)) == 1 \
            and "GLOS-DISPLAY clocks=fast" not in text
    elif "GLOS-MGA found" in text:
        checks["clocks"] = "GLOS-DISPLAY clocks=" not in text   # (another Matrox card: not looked at)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("display-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


REFRESH_CASES = [("bf6", "g400", "ne2kpci"), ("bf6", "vbe", "ne2kpci")]


def refresh_case(profile, vcard, card):
    """[display] refresh (phase G's G2, the owner's choice of 2026-11-25: VBE 3.0 and the monitor's limits): the
    desktop at 800x600x16 with refresh = 75 in GLOS.CFG. Where the card's BIOS takes CRTC timings (VBE 3.0) the
    log has the timings set (GLOS-DISPLAY refresh=75.xx, the monitor's EDID asked first) and the retraces glos
    display hz counts are 75 a second within 1%; glos config set display refresh 85, 70 and 60 each set the mode
    again at that rate, counted the same; auto gives the BIOS's own timings back (no refresh line for that mode
    set). Where the BIOS can't, the log says why, and the rate counted is the BIOS's own whatever is asked. GLOS
    leaves cleanly (the BIOS's VBE 3.0 calls overran the stub's stack at first, and the way out hung)."""
    import time
    tag = "%s-%s" % (profile, vcard)
    cfg = ["--file", batfile("refresh-%s/GLOS.CFG" % tag, ["[display]", "mode = 800x600x16", "refresh = 75"]) +
           "=/TEST/GLOS.CFG"]
    agent = Agent("refresh-" + tag, profile, card, ["--card", vcard] + cfg + [
        "--cmd", "SERSAY HX-START refresh", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks, info = {"listen": agent.listening()}, ""

    def hz():                                   # the retraces counted: Hz, 0.0 if none
        m = re.search(r"hz=(\d+)\.(\d+)", agent.ssh("glos display hz")[1])
        return int(m.group(1)) + int(m.group(2)) / 100.0 if m else 0.0

    def until(what, n=1, limit=60):             # the n-th line with `what` is in the log
        t0 = time.time()
        while time.time() - t0 < limit:
            if agent.log().count(what) >= n:
                return True
            time.sleep(0.5)
        return False

    def sets(n):                                # the n-th desktop mode set
        return until("GLOS-DISPLAY on mode=", n)

    try:
        # (The first mode set comes before GLOS.CFG is read: the second, at the rate asked for, after it.)
        checks["on"] = until("GLOS-DISPLAY refresh=") and sets(2)
        log = agent.log()
        n0 = log.count("GLOS-DISPLAY on mode=")
        vbe3 = "GLOS-DISPLAY refresh=75." in log
        h = hz()
        info += " %s hz=%.2f" % ("crtc" if vbe3 else "bios", h)
        if vbe3:
            # (Each rate within 1%: the card's nearest clock moves it a little, 70 to 69.75 and 85 to 84.74 on 86Box's
            # G400; the BIOS's own 800x600 is 60.45 there.)
            checks["edid-asked"] = "GLOS-DISPLAY edid " in log
            got, n = {75: h}, n0
            for rate in (85, 70, 60):
                n += 1
                checks["set-%d" % rate] = agent.ssh("glos config set display refresh %d" % rate)[0] == 0 and sets(n)
                got[rate] = hz()
                checks["log-%d" % rate] = ("GLOS-DISPLAY refresh=%d." % rate) in agent.log() \
                    or ("GLOS-DISPLAY refresh=%d." % (rate - 1)) in agent.log()
            info += " " + " ".join("%d:%.2f" % (r, got[r]) for r in sorted(got))
            checks["rates"] = all(abs(got[r] - r) < r * 0.01 for r in got)
            refreshes = agent.log().count("GLOS-DISPLAY refresh=")
            checks["auto"] = agent.ssh("glos config set display refresh auto")[0] == 0 and sets(n + 1) \
                and agent.log().count("GLOS-DISPLAY refresh=") == refreshes \
                and "refresh=bios" in agent.ssh("glos display")[1]
            info += " auto:%.2f" % hz()
        else:
            checks["why"] = re.search(r'GLOS-DISPLAY refresh=bios want=75 reason="[^"]+"', log) is not None
            checks["bios-rate"] = 55 < h < 90         # (the BIOS's own: 60 to 85 Hz at 800x600)
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("refresh-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


DESK_CASES = [("bf6", "vbe", "ne2kpci"), ("bf6", "g200", "ne2kpci"), ("486dx2", "vbe", "ne2k"), ("bf6", "g400", "ne2kpci"),
              ("bf6", "g450", "ne2kpci"), ("486dx2", "g200pci", "ne2k"), ("486dx2", "g450pci", "ne2k")]


def desk_case(profile, vcard, card):
    """The desktop (kernel/wm): the demonstration's windows, task bar and pointer composed on the real screen at
    640x480 in 8, 16 and 32 bits, each screenshot equal to the host's composition (tests/host/wm_test.c wrote
    build/host/wm-desk-N.png). A DOS program (a session) takes the screen and the desktop is back after it as
    it was, from the windows' own pixels; the windows taken down leave the bare desktop and its bar."""
    import time
    tag = "%s-%s" % (profile, vcard)
    agent = Agent("desk-" + tag, profile, card, ["--card", vcard,
        "--file", "build/ow/dos/ECHOARGS.EXE=/TEST/ECHOARGS.EXE",
        "--cmd", "SERSAY HX-START desk", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "VECCHK check", "--cmd", "VMODE", "--cmd", "SERSAY HX-DONE 0"], timeout=1800)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    out = os.path.join(ROOT, "out", "desk-" + tag)
    checks, info = {"listen": agent.listening()}, ""

    def state(want, limit=60):
        t0 = time.time()
        while time.time() - t0 < limit:
            line = agent.ssh("glos display")[1]
            if line.startswith(want):
                return line
            time.sleep(0.5)
        return ""

    def shot(name):
        p = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=300)
        open(os.path.join(out, name + ".png"), "wb").write(p.stdout)
        return png_rgb(p.stdout) if p.returncode == 0 else None

    def golden(bits, line, ptr=""):
        w, h, rgb = png_rgb(open(os.path.join(ROOT, "build/host/wm-desk-%s%d.png" % (ptr, bits)), "rb").read())
        if bits == 8 and " dac=6" in line:
            rgb = bytes((((v >> 2) << 2) | (v >> 6)) for v in rgb)
        return w, h, rgb

    def same(name, want, what, tries=6):         # (the composer has its own thread: a moment)
        got = None
        for _ in range(tries):
            got = shot(name)
            if got == want:
                return True
            time.sleep(1)
        if not got or got[:2] != want[:2]:
            print("    %s %s: %s" % (tag, what, "no picture" if not got else "%dx%d" % got[:2]))
            return False
        bad = [i // 3 for i in range(0, len(want[2]), 3) if got[2][i:i + 3] != want[2][i:i + 3]]
        print("    %s %s: %d pixels differ, the first at %d,%d: %s for %s" % (
            tag, what, len(bad), bad[0] % want[0], bad[0] // want[0], got[2][bad[0] * 3:bad[0] * 3 + 3].hex(),
            want[2][bad[0] * 3:bad[0] * 3 + 3].hex()))
        return False

    try:
        checks["ver"] = agent.ssh("glos ver")[0] == 0
        line = ""
        for bits in (8, 16, 32):
            agent.ssh("glos desk clear")
            checks["ask-%d" % bits] = agent.ssh("glos display on 640x480x%d" % bits)[0] == 0
            line = state("display on mode=")
            checks["on-%d" % bits] = " 640x480x%d " % bits in line
            checks["demo-%d" % bits] = agent.ssh("glos desk demo")[0] == 0
            if checks["on-%d" % bits]:
                checks["desk-%d" % bits] = same("desk-%d" % bits, golden(bits, line), "the desktop at %d bits" % bits)
        st = agent.ssh("glos desk")[1]
        checks["stat"] = st.startswith("desk 640x480x32 windows=4 ") and len(re.findall(r"^window \d+ shown", st, re.M)) == 4
        rc, o, _ = agent.ssh("C:\\TEST\\ECHOARGS.EXE over the desktop")
        checks["session"] = rc == 7 and "over the desktop" in o
        line = state("display on mode=")
        checks["back"] = bool(line) and same("after-session", golden(32, line), "the desktop after a session")
        # The pointer at 200,150: drawn by the composer, or the card's cursor (M7 step F, a Matrox card), which
        # glos shot draws into its picture where the monitor shows it: the same picture either way.
        m = re.search(r"pointer=(-?\d+),(-?\d+)", agent.ssh("glos desk")[1])
        if m:
            agent.ssh("glos mouse %d %d" % (200 - int(m.group(1)), 150 - int(m.group(2))))
        checks["pointer"] = bool(m) and same("pointer", golden(32, line, "ptr-"), "the desktop with the pointer")
        if vcard in MATROX_CARDS:
            checks["cursor"] = "GLOS-MGA cursor at=" in agent.log()
            # The desktop's windows' pixels in the card's memory (M7 step E): out of it for the session (vram-out),
            # back after it; then with room for some only, the same picture from some of each.
            v = re.search(r" vram=(\d+)/", agent.ssh("glos desk")[1])
            checks["vram-stores"] = bool(v) and int(v.group(1)) == 4 and "GLOS-DESK vram-out windows=4" in agent.log()
            agent.ssh("glos display vram 300")
            agent.ssh("glos desk clear")
            agent.ssh("glos desk demo")
            v = re.search(r" vram=(\d+)/", agent.ssh("glos desk")[1])
            checks["vram-some"] = bool(v) and int(v.group(1)) == 2 \
                and same("vram-some", golden(32, line), "the desktop from VRAM and memory")
            agent.ssh("glos display vram 0")
        checks["clear"] = agent.ssh("glos desk clear")[0] == 0
        time.sleep(2)
        bare = shot("bare")
        checks["bare"] = bool(bare) and bare[:2] == (640, 480) and bare[2][:3] * 640 == bare[2][:640 * 3] \
            and bare[2][:3] == bytes((0x66, 0x66, 0x66))
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["text-at-exit"] = text_at_exit(text)
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text) and hx_vecchk(text)
    if vcard in MATROX_CARDS:                   # (M7 step C: the engine up on each mode, drawing nothing yet)
        checks["accel"] = text.count("GLOS-MGA up ") >= 4 and "GLOS-MGA down" in text and "GLOS-MGA error" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("desk-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


# ---- windows, input and the API (M6 steps E and F)

# (machine, video card, network card, bits a pixel, the bits to change to)
WIN_CASES = [("bf6", "vbe", "ne2kpci", 32, 16), ("bf6", "g200", "ne2kpci", 16, 8), ("486dx2", "vbe", "ne2k", 8, 16),
             ("bf6", "g400", "ne2kpci", 32, 8), ("bf6", "g450", "ne2kpci", 8, 32),
             ("486dx2", "g200pci", "ne2k", 8, 16), ("486dx2", "g450pci", "ne2k", 8, 32)]
# (On the 486 the busy phase is at 8 bits: a screenshot at 16 or 32 takes seconds there, too few probes fit in
# its ten, on the S3 as on a Matrox card.)
WIN_COLOUR = {"A": (0xCC, 0x33, 0x33), "B": (0x33, 0x33, 0xCC), "C": (0x33, 0xCC, 0x33)}


def win_case(profile, vcard, card, bits, bits2):
    """Apps with windows (tests/dos/wintest.c; kernel/wm/deskin.c, deskapp.c; the API's events and windows):
    two apps' windows on the real screen, each with its own picture; keys go to the one with the focus, Alt-Tab
    moves it; the mouse moves a window by its title bar and sizes it by its corner (the app draws again in its
    new pixels), a task-bar button gives the focus, the close box closes; the keys do the same (Alt-F7, Alt-F8,
    Alt-F4). Three apps read the keyboard three ways (the API's events, INT 16h, port 60h from their own IRQ 1
    handler) and each gets the keys typed while it had the focus, and no others; one reads the mouse with
    INT 33h. The exit's first half: an app that draws at a steady rate beside one that draws in a busy loop
    makes at least a third of the steps it makes alone, the agent answering throughout, and the kill hotkey
    ends the busy one, which had the focus. A session beside a window; another depth, which the app is told
    of; ten apps that make a window and end, after which the kernel has the memory it had; glos exit with a
    window up."""
    import time
    tag = "%s-%s" % (profile, vcard)
    sound = (profile, vcard) == ("bf6", "vbe")   # (one PC with a sound card: the tray's volume icon, phase D)
    agent = Agent("win-" + tag, profile, card, ["--card", vcard]
        + (["--sound", "sb16", "--pre", "SET BLASTER=A220 I5 D1 H5 T6"] if sound else []) + [
        "--file", "build/dj/WINTEST.EXE=/TEST/WINTEST.EXE", "--file", "build/ow/dos/ECHOARGS.EXE=/TEST/ECHOARGS.EXE",
        "--file", "build/apps/CONTROL.EXE=/TEST/CONTROL.EXE", "--file", "build/apps/PCIIDS.DAT=/TEST/PCIIDS.DAT", "--file", "build/apps/USBIDS.DAT=/TEST/USBIDS.DAT",  # (the clock's double press opens it: phase D)
        "--file", "build/apps/MIXER.EXE=/TEST/MIXER.EXE",      # (... and the volume icon's the Mixer: phase F)
        "--cmd", "SERSAY HX-START win", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "VECCHK check", "--cmd", "VMODE", "--cmd", "SERSAY HX-DONE 0"], timeout=2400)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    out = os.path.join(ROOT, "out", "win-" + tag)
    app = "C:\\TEST\\WINTEST.EXE "
    checks, info = {"listen": agent.listening()}, ""
    BORDER, TITLE = 1, 18                       # the look's sizes (kernel/wm/wm.c)
    ALT_TAB, ALT_F4 = "0x38:down,0x0F,0x38:up", "0x38:down,0x3E,0x38:up"

    def start(cmd):
        return subprocess.Popen(agent.opts + ["glos@127.0.0.1", cmd], stdout=subprocess.PIPE, stderr=subprocess.PIPE)

    def finish(p, limit=600):
        o, e = p.communicate(timeout=limit)
        return p.returncode, o.decode("latin-1").replace("\r", ""), e.decode("latin-1")

    def state(want, limit=60):
        t0 = time.time()
        while time.time() - t0 < limit:
            line = agent.ssh("glos display")[1]
            if line.startswith(want):
                return line
            time.sleep(0.5)
        return ""

    def desk():                                 # the focus, the pointer, and each window by its title
        text = agent.ssh("glos desk")[1].replace("\r", "")
        m = re.search(r"focus=(\d+) pointer=(-?\d+),(-?\d+)", text)
        d = {"focus": int(m.group(1)) if m else -1, "ptr": (int(m.group(2)), int(m.group(3))) if m else (0, 0), "win": {}}
        for w in re.finditer(r'^window (\d+) (\w+)(?: \w+)? at (-?\d+),(-?\d+) (\d+)x(\d+) "(.*)"$', text, re.M):
            d["win"][w.group(7)] = {"id": int(w.group(1)), "x": int(w.group(3)), "y": int(w.group(4)),
                                    "w": int(w.group(5)), "h": int(w.group(6)), "shown": w.group(2) == "shown"}
        return d

    def until(test, limit=30):                  # the desktop once `test` holds for it (the composer and the apps
        t0 = time.time()                        # have their own threads: a moment)
        d = desk()
        while not test(d) and time.time() - t0 < limit:
            time.sleep(0.3)
            d = desk()
        return d if test(d) else None

    def has(name):
        return lambda d: "WINTEST " + name in d["win"]

    def focus(name):
        return lambda d: "WINTEST " + name in d["win"] and d["focus"] == d["win"]["WINTEST " + name]["id"]

    def point(x, y, buttons=None):              # the pointer to a place on the screen
        px, py = desk()["ptr"]
        agent.ssh("glos mouse %d %d%s" % (x - px, y - py, "" if buttons is None else " %d" % buttons))

    def click(x, y, button=1):
        point(x, y)
        agent.ssh("glos mouse 0 0 %d" % button)
        agent.ssh("glos mouse 0 0 0")

    def shot(name):
        p = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=300)
        open(os.path.join(out, name + ".png"), "wb").write(p.stdout)
        return png_rgb(p.stdout) if p.returncode == 0 else None

    def pixel(pic, x, y):
        return tuple(pic[2][(y * pic[0] + x) * 3:(y * pic[0] + x) * 3 + 3]) if pic else None

    def near(a, b):                             # (5 or 6 bits a colour, on the screen or in the DAC)
        return bool(a) and all(abs(a[i] - b[i]) <= 8 for i in range(3))

    def picture(name, tries=8):                 # the app's colour in the middle of its client area
        got = None
        for _ in range(tries):
            w = desk()["win"].get("WINTEST " + name)
            pic = shot("%s-%d" % (name, _))
            got = w and pixel(pic, w["x"] + BORDER + w["w"] // 2, w["y"] + BORDER + TITLE + BORDER + w["h"] // 2)
            if near(got, WIN_COLOUR[name]):
                return True
            time.sleep(1)
        print("    %s window %s: its middle is %r, should be %r" % (tag, name, got, WIN_COLOUR[name]))
        return False

    def mem():
        m = re.search(r"free_kb=(\d+)\n.*heap_kb=(\d+)", agent.ssh("glos mem")[1])
        return (int(m.group(1)), int(m.group(2))) if m else None

    def said(res, rc, *lines):
        ok = res[0] == rc and all(l in res[1].split("\n") for l in lines)
        if not ok:
            print("    %s: rc=%d (want %d), wanted %r in %r" % (tag, res[0], rc, lines, res[1][-900:]))
        return ok

    try:
        checks["ver"] = agent.ssh("glos ver")[0] == 0
        checks["on"] = agent.ssh("glos display on 640x480x%d" % bits)[0] == 0 and (" 640x480x%d " % bits) in state("display on mode=")

        # Two windows; keys to the focus; Alt-Tab.
        a = start(app + "show A 900 40 40 200 120")
        checks["a-up"] = bool(until(focus("A")))
        b = start(app + "show B 900 300 60 200 120")
        d = until(focus("B"))
        checks["b-up"] = bool(d)
        wa, wb = (d or desk())["win"].get("WINTEST A"), (d or desk())["win"].get("WINTEST B")
        checks["placed"] = bool(wa and wb) and (wa["x"], wa["y"], wa["w"], wa["h"]) == (40, 40, 200, 120) \
            and (wb["x"], wb["y"]) == (300, 60)
        checks["pictures"] = picture("A") and picture("B")
        agent.ssh("glos key 0x1E")              # a: B's
        agent.ssh("glos key " + ALT_TAB)
        checks["alt-tab"] = bool(until(focus("A")))
        agent.ssh("glos key 0x2A:down,0x30,0x2A:up")    # B: A's
        # The mouse: A by its title bar, then by its corner; B by its task-bar button; a press in B; B's close box.
        point(wa["x"] + 100, wa["y"] + BORDER + 8)
        agent.ssh("glos mouse 0 0 1")
        agent.ssh("glos mouse 100 150")
        ghost = shot("drag")                    # (the outline, not the window: its corner is black, the window is where it was)
        checks["outline"] = pixel(ghost, wa["x"] + 100, wa["y"] + 150) == (0, 0, 0) and near(
            pixel(ghost, wa["x"] + 100, wa["y"] + BORDER + TITLE + BORDER + 60), WIN_COLOUR["A"])
        agent.ssh("glos mouse 0 0 0")
        d = until(lambda d: has("A")(d) and (d["win"]["WINTEST A"]["x"], d["win"]["WINTEST A"]["y"]) == (140, 190))
        checks["moved"] = bool(d)
        point(140 + 202 - 5, 190 + 141 - 5)
        agent.ssh("glos mouse 0 0 1")
        agent.ssh("glos mouse 30 20")
        agent.ssh("glos mouse 0 0 0")
        d = until(lambda d: has("A")(d) and (d["win"]["WINTEST A"]["w"], d["win"]["WINTEST A"]["h"]) == (230, 140))
        checks["sized"] = bool(d) and picture("A")

        # A's states (v1, phase B step 2): its maximise box and back; a double click on its title and back; dragged
        # by its title to the left edge (the left half of the work area) and out again (its own size); minimised by
        # its box (no window, its button still on the bar) and back by the button; sized by its left edge; Alt-F10.
        def win_a():
            return desk()["win"].get("WINTEST A")

        def box(w, k):                          # the title bar's boxes from the right: 0 close, 1 maximise, 2 minimise
            return w["x"] + w["w"] + BORDER - 9 - 18 * k, w["y"] + BORDER + 9

        def a_is(x, y, w, h, shown=True):
            return lambda d: has("A")(d) and tuple(d["win"]["WINTEST A"][k] for k in ("x", "y", "w", "h", "shown")) \
                == (x, y, w, h, shown)
        MAXED = (0, 0, 640 - 2 * BORDER, 480 - 20 - TITLE - 3 * BORDER)
        click(*box(win_a(), 1))
        checks["maximised"] = bool(until(a_is(*MAXED))) and picture("A")
        click(*box(win_a(), 1))
        checks["restored"] = bool(until(a_is(140, 190, 230, 140)))
        point(140 + 60, 190 + BORDER + 9)
        agent.ssh("glos key mouse:0:0:1,mouse:0:0:0,mouse:0:0:1,mouse:0:0:0")
        checks["double-click"] = bool(until(a_is(*MAXED)))
        agent.ssh("glos key 0x38:down,0x44,0x38:up")            # Alt-F10: back
        checks["alt-f10"] = bool(until(a_is(140, 190, 230, 140)))
        point(140 + 60, 190 + BORDER + 9)
        agent.ssh("glos mouse 0 0 1")
        agent.ssh("glos mouse -300 40")                         # (to the screen's left edge)
        agent.ssh("glos mouse 0 0 0")
        checks["snapped"] = bool(until(a_is(0, 0, 320 - 2 * BORDER, 480 - 20 - TITLE - 3 * BORDER)))
        point(100, BORDER + 9)
        agent.ssh("glos mouse 0 0 1")
        agent.ssh("glos mouse 150 100")
        agent.ssh("glos mouse 0 0 0")
        d = until(lambda d: has("A")(d) and (d["win"]["WINTEST A"]["w"], d["win"]["WINTEST A"]["h"]) == (230, 140))
        checks["unsnapped"] = bool(d) and d["win"]["WINTEST A"]["y"] == 100
        wa = win_a()
        point(wa["x"] - 2, wa["y"] + 80)                        # its left edge, from just outside the frame
        agent.ssh("glos mouse 0 0 1")
        agent.ssh("glos mouse -20 0")
        agent.ssh("glos mouse 0 0 0")
        checks["left-edge"] = bool(until(a_is(wa["x"] - 20, wa["y"], 250, 140))) and picture("A")
        wa = win_a()
        click(*box(wa, 2))
        checks["minimised"] = bool(until(a_is(wa["x"], wa["y"], 250, 140, False))) and bool(until(focus("B")))
        ids = sorted(w["id"] for t, w in desk()["win"].items() if t.startswith("WINTEST"))
        click(62 + 120 * ids.index(wa["id"]) + 10, 470)        # its button on the bar: back, with the focus
        checks["unminimised"] = bool(until(a_is(wa["x"], wa["y"], 250, 140))) and bool(until(focus("A")))
        point(wa["x"] + 252, wa["y"] + 80)                      # (its right edge, back to 230 wide, for what follows)
        agent.ssh("glos mouse 0 0 1")
        agent.ssh("glos mouse -20 0")
        agent.ssh("glos mouse 0 0 0")
        checks["right-edge"] = bool(until(a_is(wa["x"], wa["y"], 230, 140)))
        point(wa["x"] + 60, wa["y"] + BORDER + 9)               # ... and to where it was, by its title
        agent.ssh("glos mouse 0 0 1")
        agent.ssh("glos mouse %d %d" % (140 - wa["x"], 190 - wa["y"]))
        agent.ssh("glos mouse 0 0 0")
        checks["back"] = bool(until(a_is(140, 190, 230, 140)))

        # Phase D, D1: A's window menu by Alt+Space (Maximise, then Restore, by their letters); B's by its task-bar
        # button's right button (Minimise); Alt+Tab's strip up while Alt is held, given up by Esc, and a whole
        # Alt+Tab switching. (The desktop's own windows have no title: the bar is one, a pop-up or the strip another.)
        def bare():
            return len(re.findall(r'^window \d+ shown.* ""$', agent.ssh("glos desk")[1].replace("\r", ""), re.M))

        def bare_is(n, limit=20):
            t0 = time.time()
            while bare() != n and time.time() - t0 < limit:
                time.sleep(0.3)
            return bare() == n
        base = bare()
        agent.ssh("glos key 0x38:down,0x39,0x38:up")            # Alt+Space: A's menu
        checks["alt-space"] = bare_is(base + 1)
        agent.ssh("glos key 0x2D")                              # x: Maximise
        checks["menu-max"] = bool(until(a_is(*MAXED))) and bare_is(base) and bool(until(focus("A")))
        agent.ssh("glos key 0x38:down,0x39,0x38:up")
        bare_is(base + 1)
        agent.ssh("glos key 0x13")                              # r: Restore
        checks["menu-restore"] = bool(until(a_is(140, 190, 230, 140))) and bare_is(base)
        ids = sorted(w["id"] for t, w in desk()["win"].items() if t.startswith("WINTEST"))
        click(62 + 120 * ids.index(wb["id"]) + 10, 470, 2)     # B's button, the right button: its menu
        checks["bar-menu"] = bare_is(base + 1)
        agent.ssh("glos key 0x31")                              # n: Minimise
        checks["menu-min"] = bool(until(lambda d: has("B")(d) and not d["win"]["WINTEST B"]["shown"])) and bare_is(base)
        click(62 + 120 * ids.index(wb["id"]) + 10, 470)        # back by its button
        until(focus("B"))
        agent.ssh("glos key 0x38:down,0x0F")                    # Alt held, Tab: the strip; the focus where it was
        checks["strip"] = bare_is(base + 1) and bool(until(focus("B")))
        agent.ssh("glos key 0x01")                              # Esc: given up
        agent.ssh("glos key 0x38:up")
        checks["strip-esc"] = bare_is(base) and bool(until(focus("B")))
        agent.ssh("glos key " + ALT_TAB)                        # the whole of it: to A, the strip gone
        checks["strip-switch"] = bool(until(focus("A"))) and bare_is(base)

        # D1's second part: the clock's calendar (a press, Esc), its double press (the Control Panel at Date and
        # Time); the bar at the top (A maximised under it) and back; hidden until the pointer reaches the edge.
        CLOCK = (640 - 20, 470)
        click(*CLOCK)
        checks["calendar"] = bare_is(base + 1)
        agent.ssh("glos key 0x01")
        checks["calendar-esc"] = bare_is(base) and bool(until(focus("A")))
        point(*CLOCK)
        agent.ssh("glos key mouse:0:0:1,mouse:0:0:0,mouse:0:0:1,mouse:0:0:0")
        d = until(lambda d: "Control Panel" in d["win"] and d["focus"] == d["win"]["Control Panel"]["id"], 90)
        checks["clock-control"] = bool(d)
        if d:
            agent.ssh("glos key " + ALT_F4)
            until(lambda d: "Control Panel" not in d["win"], 30)
        until(focus("A"))

        def bar_at():
            m = re.search(r'^window \d+ shown bar at (\d+),(\d+) 640x20 ""$', agent.ssh("glos desk")[1].replace("\r", ""), re.M)
            return (int(m.group(1)), int(m.group(2))) if m else None

        def bar_is(want, limit=20):
            t0 = time.time()
            while bar_at() != want and time.time() - t0 < limit:
                time.sleep(0.3)
            return bar_at() == want
        agent.ssh("glos config set desktop bar top")
        checks["bar-top"] = bar_is((0, 0))
        agent.ssh("glos key 0x38:down,0x44,0x38:up")            # Alt-F10: A maximised, under the bar
        checks["max-under-top"] = bool(until(a_is(0, 20, MAXED[2], MAXED[3])))
        if not checks["max-under-top"]:
            print("    %s max-under-top: %s" % (tag, agent.ssh("glos desk")[1].replace("\r", "")))
        agent.ssh("glos key 0x38:down,0x44,0x38:up")
        until(a_is(140, 190, 230, 140))
        agent.ssh("glos config set desktop bar bottom")
        checks["bar-bottom"] = bar_is((0, 460))
        agent.ssh("glos config set desktop bar_hide on")
        checks["bar-hidden"] = bar_is(None)
        point(320, 479)                                         # the screen's bottom edge: out
        checks["bar-out"] = bar_is((0, 460))
        point(320, 200)                                         # away: in again
        checks["bar-in"] = bar_is(None)
        if not checks["bar-in"]:
            print("    %s bar-in: %s" % (tag, agent.ssh("glos desk")[1].replace("\r", "")))
        agent.ssh("glos config unset desktop bar_hide")
        agent.ssh("glos config unset desktop bar")
        checks["bar-back"] = bar_is((0, 460))

        # Phase D, D2: GLOS's own tray icons (glos desk lists the tray: whose, where, the tooltip). The network's,
        # with the guest's address; a pad plugged in (glos joy pad=): its icon and GLOS's notification; taken out:
        # gone. With a sound card the volume's: its slider by a press, a step lower by Down, kept in [sound] volume
        # when Esc closes it; the right button mutes, and again.
        def tray():
            return {m.group(4): (m.group(1), int(m.group(2)), int(m.group(3))) for m in re.finditer(
                r'^tray \d+ (\w+) at (-?\d+),(-?\d+) "(.*)"$', agent.ssh("glos desk")[1].replace("\r", ""), re.M)}

        def tray_has(tip, exact=False, limit=20):
            t0 = time.time()
            while time.time() - t0 < limit:
                for t, v in tray().items():
                    if v[0] == "own" and (t == tip if exact else t.startswith(tip)):
                        return v
                time.sleep(0.5)
            return None

        def tray_gone(tip, limit=20):
            t0 = time.time()
            while any(t.startswith(tip) for t in tray()) and time.time() - t0 < limit:
                time.sleep(0.5)
            return not any(t.startswith(tip) for t in tray())
        checks["tray-net"] = bool(tray_has("Network: 10."))
        base = bare()
        agent.ssh("glos joy pad=0,128,128,128,128,0")
        checks["tray-pad"] = bool(tray_has("Pad: joystick A", True)) and bare_is(base + 1)     # (and its notification)
        agent.ssh("glos joy pad=0,off")
        checks["tray-pad-out"] = tray_gone("Pad")
        checks["notes-gone"] = bare_is(base, 40)                # (the two notifications, six seconds each)
        if sound:
            v = tray_has("Volume: 100%", True)
            checks["tray-volume"] = bool(v)
            if v:
                vx, vy = v[1] + 8, v[2] + 8
                click(vx, vy)
                checks["vol-slider"] = bare_is(base + 1)
                agent.ssh("glos key 0x150")                     # Down: a step lower (8 of 256)
                checks["vol-down"] = bool(tray_has("Volume: 97%", True))
                agent.ssh("glos key 0x01")
                checks["vol-kept"] = bare_is(base) and agent.ssh("glos config get sound volume")[1].strip() == "97"
                click(vx, vy, 2)                                # the right button: muted, and not
                checks["vol-mute"] = bool(tray_has("Volume: 97%, muted", True))
                click(vx, vy, 2)
                checks["vol-unmute"] = bool(tray_has("Volume: 97%", True))
                point(vx, vy)                                   # twice: the Mixer (phase F), with the keyboard
                agent.ssh("glos key mouse:0:0:1,mouse:0:0:0,mouse:0:0:1,mouse:0:0:0")
                d = until(lambda d: "Mixer" in d["win"] and d["focus"] == d["win"]["Mixer"]["id"], 90)
                checks["vol-mixer"] = bool(d)
                if d:
                    agent.ssh("glos key 0x01")                  # (Esc closes it)
                    checks["vol-mixer-gone"] = bool(until(lambda d: "Mixer" not in d["win"], 30))
                agent.ssh("glos config unset sound mute")
                agent.ssh("glos config unset sound volume")
                until(focus("A"))

        ids = sorted(w["id"] for t, w in desk()["win"].items() if t.startswith("WINTEST"))
        click(62 + 120 * ids.index(wb["id"]) + 10, 470)        # (the bar's buttons: from 62, 120 wide)
        checks["bar-button"] = bool(until(focus("B")))
        click(wb["x"] + BORDER + 50, wb["y"] + BORDER + TITLE + BORDER + 30)
        click(wb["x"] + wb["w"] + BORDER - 9, wb["y"] + BORDER + 9)    # (its close box: the title bar's right end)
        rb = finish(b)
        checks["close-box"] = said(rb, 40, "EV B key 01E ch=97 down=1 mods=0", "EV B key 01E ch=0 down=0 mods=0",
                                   "EV B mouse 50,30 buttons=1 button=1 down=1", "EV B mouse 50,30 buttons=0 button=1 down=0",
                                   "EV B close", "WIN-OK B closed") and "key 030" not in rb[1]
        # The keys: A moved and sized by the arrows, left alone with Esc, closed with Alt-F4.
        checks["focus-back"] = bool(until(focus("A")))
        agent.ssh("glos key 0x38:down,0x41,0x38:up,0x14B,0x14B,0x148,0x1C")
        d = until(lambda d: has("A")(d) and (d["win"]["WINTEST A"]["x"], d["win"]["WINTEST A"]["y"]) == (124, 182))
        checks["key-move"] = bool(d)
        agent.ssh("glos key 0x38:down,0x42,0x38:up,0x14D,0x150,0x150,0x1C")
        d = until(lambda d: has("A")(d) and (d["win"]["WINTEST A"]["w"], d["win"]["WINTEST A"]["h"]) == (238, 156))
        checks["key-size"] = bool(d)
        agent.ssh("glos key 0x38:down,0x41,0x38:up,0x14D,0x14D,0x01")
        time.sleep(1)
        d = desk()
        checks["key-esc"] = has("A")(d) and (d["win"]["WINTEST A"]["x"], d["win"]["WINTEST A"]["y"]) == (124, 182)
        agent.ssh("glos key " + ALT_F4)
        ra = finish(a)
        checks["alt-f4"] = said(ra, 40, "EV A key 030 ch=66 down=1 mods=1", "EV A resize 230x140 now=230x140 bpp=%d" % bits,
                                "EV A resize 238x156 now=238x156 bpp=%d" % bits, "EV A close", "WIN-OK A closed") \
            and "key 01E" not in ra[1]
        checks["none-up"] = bool(until(lambda d: not any(t.startswith("WINTEST") for t in d["win"])))

        # The keyboard three ways: q for the first to have the focus, w for the second, e for the third.
        ways = [("A", "ev"), ("B", "bios"), ("C", "port")]
        progs = {}
        for name, how in ways:
            progs[name] = start(app + "keys %s %s 900" % (name, how))
            checks["keys-%s-up" % how] = bool(until(focus(name)))
        order = []
        ALT_TAB_TAB = "0x38:down,0x0F,0x0F,0x38:up"   # (one Alt+Tab goes back to the window before, as Windows' does
        for k, code in enumerate((0x10, 0x11, 0x12)):   # (phase D): with three, Tab twice goes round all of them)
            d = desk()
            order.append([t[8:] for t, w in d["win"].items() if w["id"] == d["focus"]][0])
            agent.ssh("glos key 0x%02X,0x148" % code)   # (and the grey up arrow: a key with a prefix)
            time.sleep(1)
            agent.ssh("glos key " + ALT_TAB_TAB)
            time.sleep(1)
        checks["each-had-it"] = sorted(order) == ["A", "B", "C"]
        for name, how in ways:
            for keys in (ALT_TAB, ALT_TAB_TAB, ALT_TAB):        # (the one before; the one before that)
                if focus(name)(desk()):
                    break
                agent.ssh("glos key " + keys)
                time.sleep(1)
            agent.ssh("glos key 0x01")
            res = finish(progs[name])
            k = order.index(name) if name in order else 0
            code, ch = (0x10, 0x11, 0x12)[k], "qwe"[k]
            mine = {"ev": ["KEY A ev %03X %d 1" % (code, ord(ch)), "KEY A ev 148 0 1", "KEY A ev 001 27 1"],
                    "bios": ["KEY B bios %02X%02X shift=00" % (code, ord(ch)), "KEY B bios 48E0 shift=00",
                             "KEY B bios 011B shift=00"],
                    "port": ["KEY C port %03X 1" % code, "KEY C port %03X 0" % code, "KEY C port 148 1",
                             "KEY C port 001 1"]}[how]
            others = [c for c in (0x10, 0x11, 0x12) if c != code]
            theirs = [l for l in res[1].split("\n") if l.startswith("KEY") and any(
                re.search(r" (0%02X|%02X[0-9A-F][0-9A-F])( |$)" % (c, c), l) for c in others)]
            checks["keys-" + how] = said(res, 42, *mine) and not theirs
            if theirs:
                print("    %s keys %s: another's keys %r" % (tag, how, theirs))

        # INT 33h: the mouse in the app's own window.
        c = start(app + "mouse C 900")
        d = until(focus("C"))
        checks["mouse-up"] = bool(d)
        wc = d["win"]["WINTEST C"] if d else {"x": 0, "y": 0}
        cx, cy = wc["x"] + BORDER, wc["y"] + BORDER + TITLE + BORDER
        point(cx + 20, cy + 30)
        time.sleep(1)
        agent.ssh("glos mouse 15 10 1")
        time.sleep(1)
        agent.ssh("glos mouse 0 0 0")
        time.sleep(1)
        agent.ssh("glos mouse 0 0 2")
        rc_ = finish(c)
        checks["int33"] = said(rc_, 42, "MOUSE C driver=FFFF buttons=2", "WIN-OK C right") \
            and bool(re.search(r"^MOUSE C at=20,30 b=0 ", rc_[1], re.M)) \
            and bool(re.search(r"^MOUSE C at=35,40 b=1 ", rc_[1], re.M)) \
            and bool(re.search(r"^MOUSE C at=35,40 b=2 moved=-?\d+,-?\d+$", rc_[1], re.M))
        agent.ssh("glos mouse 0 0 0")

        # The exit's first half: one draws at its own pace, alone and then beside one that never stops.
        alone = finish(start(app + "draw A 6"))
        m = re.search(r"^WIN-OK A frames=(\d+) ms=(\d+)$", alone[1], re.M)
        f_alone = int(m.group(1)) * 1000.0 / int(m.group(2)) if m and alone[0] == 41 else 0
        spin = start(app + "spin C")
        checks["spin-up"] = bool(until(focus("C")))
        beside = start(app + "draw B 14")
        checks["draw-up"] = bool(until(focus("B")))
        agent.ssh("glos key " + ALT_TAB)        # (the busy one in front: the hotkey is for it)
        worst, probes, moving = 0.0, 0, []
        while beside.poll() is None:
            t = time.time()
            rc, o, _ = agent.ssh("glos tick")
            worst = max(worst, time.time() - t)
            probes += rc == 0 and o.startswith("ticks=")
            if len(moving) < 6 and len(set(moving)) < 2:    # (a slow host gives the guest little time between two)
                pic, w = shot("spin-%d" % len(moving)), desk()["win"].get("WINTEST C")
                if pic and w:
                    row = (w["y"] + BORDER + TITLE + BORDER + 30) * pic[0] + w["x"] + BORDER
                    moving.append(pic[2][row * 3:(row + w["w"]) * 3])
                    # (the square goes round its 23 places in a second or two, about as long as a shot takes: shots
                    # evenly apart can all find it in one place, so each wait is longer than the last)
                    time.sleep(0.45 * len(moving))
            time.sleep(0.2)
        res = finish(beside)
        m = re.search(r"^WIN-OK B frames=(\d+) ms=(\d+)$", res[1], re.M)
        f_beside = int(m.group(1)) * 1000.0 / int(m.group(2)) if m and res[0] == 41 else 0
        checks["two-at-once"] = f_alone > 5 and f_beside >= f_alone / 3
        checks["agent-answers"] = probes >= 5 and worst < 2.0
        # (its picture moves, and its square is in it; not in every one: the composer may copy the band between
        # the app's clearing it and drawing the square, graphics.md 5.2)
        checks["busy-draws"] = len(set(moving)) >= 2 and any(bytes((255, 255, 255)) in row for row in moving)
        if not checks["busy-draws"]:
            print("    %s busy-draws: %d rows, %d different, white in %d; %s" % (
                tag, len(moving), len(set(moving)), sum(bytes((255, 255, 255)) in row for row in moving),
                agent.ssh("glos desk")[1].replace("\r", "")))
        info += " %dbpp steps/s alone=%.1f beside=%.1f probes=%d worst=%.2fs" % (bits, f_alone, f_beside, probes, worst)
        checks["busy-in-front"] = bool(until(focus("C")))
        agent.ssh("glos key 0x1D:down,0x38:down,0x2A:down,0x01,0x2A:up,0x38:up,0x1D:up")
        checks["hotkey"] = spin.wait(timeout=300) == 255 and "GLOS-APP kill id=" in agent.log() \
            and " reason=hotkey" in agent.log()

        # A session beside a window: the screen is the program's, then the desktop's again with the window as it was.
        a = start(app + "show A 900 60 50 240 160")
        checks["a-again"] = bool(until(focus("A"))) and picture("A")
        rc, o, _ = agent.ssh("C:\\TEST\\ECHOARGS.EXE beside a window")
        checks["session"] = rc == 7 and "beside a window" in o and bool(state("display on mode=")) and picture("A")
        # Another depth: the app is told its pixels are elsewhere, and draws again.
        checks["depth"] = agent.ssh("glos display on 640x480x%d" % bits2)[0] == 0 \
            and (" 640x480x%d " % bits2) in state("display on mode=") and picture("A")
        agent.ssh("glos key " + ALT_F4)
        ra = finish(a)
        checks["told"] = said(ra, 40, "EV A resize 240x160 now=240x160 bpp=%d" % bits2, "WIN-OK A closed")
        # Apps that end with a window up: the window goes, and the memory comes back.
        finish(start(app + "draw B 1"))
        bare_is(1, 60)                          # (none of GLOS's own notifications up: their windows are memory too)
        d0 = agent.ssh("glos desk")[1].replace("\r", "")
        m0 = mem()
        for i in range(10):
            checks["again-%d" % i] = finish(start(app + "draw %s 1" % "ABC"[i % 3]))[0] == 41
        bare_is(1, 60)
        m1 = mem()
        checks["memory-back"] = bool(m0) and m0 == m1
        if m0 != m1:
            print("    %s memory: %r then %r; before: %s after: %s" % (tag, m0, m1, d0, agent.ssh("glos desk")[1].replace("\r", "")))
        checks["windows-gone"] = not any(t.startswith("WINTEST") for t in desk()["win"])
        last = start(app + "show B 900")
        checks["last-up"] = bool(until(focus("B")))
        checks["exit"] = agent.ssh("glos exit")[0] == 0
        last.wait(timeout=120)
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["text-at-exit"] = text_at_exit(text)
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text) and hx_vecchk(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("win-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


# (machine, video card, network card): the GPU lock and apps' VRAM (M8 steps B and C)
GPU_CASES = [("bf6", "g200", "ne2kpci"), ("bf6", "g400", "ne2kpci"), ("bf6", "g450", "ne2kpci"),
             ("486dx2", "g450pci", "ne2k")]


def gpu_case(profile, vcard, card):
    """The Matrox engine shared with apps (M8 steps B and C; kernel/gfx/gpu.c, tests/dos/gputest.c): GPUTEST draws
    with the engine from its own copy of the HAL into two buffers of its own VRAM and checks every frame's pixels
    through its view of VRAM; its window shows the buffers in turn. Two at once, while the desktop moves their
    windows (the composer takes the engine between their frames): no frame wrong, each had its turn taken from it
    and resynchronised. A session between frames: the apps' VRAM goes out to memory and comes back, and the frames
    go on right. A touch of the registers without the lock takes it. An app that keeps the lock in a loop is
    ended by the watchdog when the desktop needs the engine, and the next app draws right. Blocks of VRAM come
    back when their apps end. On an 8-bit desktop GLOS says there is no windowed GL, and a window can't show
    VRAM."""
    import time
    tag = "%s-%s" % (profile, vcard)
    agent = Agent("gpu-" + tag, profile, card, ["--card", vcard,
        "--file", "build/dj/GPUTEST.EXE=/TEST/GPUTEST.EXE", "--file", "build/ow/dos/ECHOARGS.EXE=/TEST/ECHOARGS.EXE",
        "--cmd", "SERSAY HX-START gpu", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "VECCHK check", "--cmd", "VMODE", "--cmd", "SERSAY HX-DONE 0"], timeout=3000)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    out = os.path.join(ROOT, "out", "gpu-" + tag)
    app = "C:\\TEST\\GPUTEST.EXE "
    checks, info = {"listen": agent.listening()}, ""
    BORDER, TITLE = 1, 18

    def start(cmd):
        return subprocess.Popen(agent.opts + ["glos@127.0.0.1", cmd], stdout=subprocess.PIPE, stderr=subprocess.PIPE)

    def finish(p, limit=900):
        o, e = p.communicate(timeout=limit)
        return p.returncode, o.decode("latin-1").replace("\r", ""), e.decode("latin-1")

    def display():
        return agent.ssh("glos display")[1].replace("\r", "")

    def state(want, limit=60):
        t0 = time.time()
        while time.time() - t0 < limit:
            line = display()
            if line.startswith(want):
                return line
            time.sleep(0.5)
        return ""

    def desk():
        text = agent.ssh("glos desk")[1].replace("\r", "")
        d = {}
        for w in re.finditer(r'^window (\d+) (\w+)(?: \w+)? at (-?\d+),(-?\d+) (\d+)x(\d+) "(.*)"$', text, re.M):
            d[w.group(7)] = {"id": int(w.group(1)), "x": int(w.group(3)), "y": int(w.group(4)), "w": int(w.group(5)),
                             "h": int(w.group(6))}
        return d

    def until(name, limit=60):
        t0 = time.time()
        while time.time() - t0 < limit:
            if "GPUTEST " + name in desk():
                return True
            time.sleep(0.5)
        return False

    def shot(name):
        p = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=300)
        open(os.path.join(out, name + ".png"), "wb").write(p.stdout)
        return png_rgb(p.stdout) if p.returncode == 0 else None

    def picture(name, tries=6):                 # the app's colour near its client area's bottom (no square there)
        got = None
        for i in range(tries):
            w = desk().get("GPUTEST " + name)
            pic = shot("%s-%d" % (name, i))
            if w and pic:
                x, y = w["x"] + BORDER + w["w"] // 2, w["y"] + BORDER + TITLE + BORDER + w["h"] - 10
                got = tuple(pic[2][(y * pic[0] + x) * 3:(y * pic[0] + x) * 3 + 3])
                if all(abs(got[k] - WIN_COLOUR[name][k]) <= 8 for k in range(3)):
                    return True
            time.sleep(1)
        print("    %s window %s: %r, should be %r" % (tag, name, got, WIN_COLOUR[name]))
        return False

    def ok_line(res, name, closed=False):
        m = re.search(r"^GPU-OK %s frames=(\d+) bad=(\d+) worst=(\d+) lost=(\d+) resyncs=(\d+)" % name, res[1], re.M)
        good = bool(m) and res[0] == (40 if closed else 41) and m.group(2) == "0" and int(m.group(1)) >= 10
        if not good:
            print("    %s GPUTEST %s: rc=%d %r" % (tag, name, res[0], res[1][-600:]))
        return (good, int(m.group(4)) if m else 0, int(m.group(1)) if m else 0)

    def free_kb():
        m = re.search(r" free=(\d+)K", display())
        return int(m.group(1)) if m else -1

    try:
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0 and " 640x480x16 " in state("display on mode=")
        rc, o, _ = agent.ssh(app + "info")
        checks["info"] = rc == 0 and caps_of(o) & 3 == 3 and re.search(r"GPU-INFO device=05(20|21|25) ", o) is not None
        checks["stat"] = "gpu owner=" in display()
        free0 = free_kb()

        # Two at once while the desktop moves their windows: every frame right, turns taken from both.
        a = start(app + "draw A 40 40 40 200 120")
        b = start(app + "draw B 40 300 60 200 120")
        checks["up"] = until("A") and until("B")
        checks["pictures"] = picture("A") and picture("B")
        for i in range(6):                      # (Alt-F7 and arrows: the composer redraws as each window moves)
            agent.ssh("glos key 0x38:down,0x41,0x38:up")
            agent.ssh("glos key %s,0x1C" % ",".join(["0x14D" if i % 2 else "0x14B"] * 4))
            agent.ssh("glos key 0x38:down,0x0F,0x38:up")
        ra, rb = finish(a), finish(b)
        (oka, lost_a, fa), (okb, lost_b, fb) = ok_line(ra, "A"), ok_line(rb, "B")
        checks["two"] = oka and okb
        checks["turns-taken"] = lost_a > 0 and lost_b > 0
        info += " frames=%d,%d lost=%d,%d" % (fa, fb, lost_a, lost_b)

        # A session between frames: their VRAM out and back, the frames still right.
        a = start(app + "draw A 40 40 40 200 120")
        checks["a-again"] = until("A")
        rc, o, _ = agent.ssh("C:\\TEST\\ECHOARGS.EXE beside a GL window")
        checks["session"] = rc == 7 and bool(state("display on mode="))
        checks["after-session"] = picture("A")
        checks["vram-out-in"] = "GLOS-MGA vram-out app=" in agent.log() and "GLOS-MGA vram-in app=" in agent.log()
        checks["a-right"] = ok_line(finish(a), "A")[0]

        # The registers touched without the lock.
        rc, o, _ = agent.ssh(app + "raw")
        checks["raw"] = rc == 0 and re.search(r"^GPU-RAW status=\w+ held=1", o, re.M) is not None
        checks["faults"] = re.search(r"gpu owner=\S+ turns=\d+ faults=[1-9]", display()) is not None

        # Kept in a loop: the watchdog, when the desktop needs the engine.
        h = start(app + "hang H")
        t0 = time.time()
        while time.time() - t0 < 60 and "owner=app" not in display():
            time.sleep(0.5)
        checks["hang-holds"] = "owner=app" in display()
        shot("hang")                            # (glos shot syncs the engine: the desktop wants it)
        checks["watchdog"] = h.wait(timeout=300) == 255 and "GLOS-GPU watchdog app=" in agent.log() \
            and "reason=gpu-watchdog" in agent.log()
        checks["after-watchdog"] = ok_line(finish(start(app + "draw C 6 300 200 160 100")), "C")[0]

        # Blocks of VRAM come back when their apps end.
        for i in range(10):
            checks["vram-%d" % i] = agent.ssh(app + "vram 512")[0] == 0
        free1 = free_kb()
        checks["vram-back"] = free0 > 0 and free1 == free0
        info += " free=%d,%d" % (free0, free1)

        # A full-screen window's buffers are shown as they are (docs/v1/fullscreen-apps.md, F1): the display is
        # pointed at them, nothing is copied. A screenshot has the app's picture all the same (its colour over the
        # whole screen, the white squares); another app's window in front and it is copied as any window, with
        # that window over it; alone in front again, shown as it is again; and when it ends the desktop is back
        # as it was. Every frame of both apps right throughout.
        def scan(what, n, limit=60):
            t0 = time.time()
            while time.time() - t0 < limit and agent.log().count("GLOS-DESK scanout " + what) < n:
                time.sleep(0.5)
            return agent.log().count("GLOS-DESK scanout " + what) == n

        def whole(pic, colour, most_other):     # the app's colour, but for the squares and what lies over it
            if not pic or pic[:2] != (640, 480):
                return False
            other = sum(1 for i in range(0, len(pic[2]), 3)
                        if any(abs(pic[2][i + k] - colour[k]) > 8 for k in range(3)))
            return other <= most_other

        base = agent.log().count("GLOS-DESK scanout on")
        time.sleep(2)
        before = shot("full-before")
        f = start(app + "full C 100")
        checks["full-on"] = scan("on", base + 1)
        time.sleep(1)
        pic = shot("full-1")
        checks["full-picture"] = whole(pic, WIN_COLOUR["C"], 2 * 120 * 120 + 2000)      # (two squares of 120 by 120)
        offs = agent.log().count("GLOS-DESK scanout off")
        d = start(app + "draw A 8 60 60 200 120")
        checks["full-covered"] = until("A") and scan("off", offs + 1, 30) \
            and "why=window" in agent.log().split("GLOS-DESK scanout off")[-1][:40]
        checks["full-copied"] = picture("A")                    # (A's window is seen over it, in A's colour)
        res = finish_a = finish(d)
        checks["full-A"] = ok_line(res, "A")[0]
        checks["full-on-again"] = scan("on", base + 2)
        time.sleep(1)
        checks["full-picture-2"] = whole(shot("full-2"), WIN_COLOUR["C"], 2 * 120 * 120 + 2000)
        # A session meanwhile: the card is its program's, and the desktop's again after, the window shown as it is
        # once more (its buffers went out to memory and came back).
        checks["full-session"] = agent.ssh("C:\\TEST\\ECHOARGS.EXE over the full-screen window")[0] == 7
        checks["full-on-after-session"] = scan("on", base + 3)
        time.sleep(1)
        checks["full-picture-3"] = whole(shot("full-3"), WIN_COLOUR["C"], 2 * 120 * 120 + 2000)
        res = finish(f)
        checks["full-C"] = ok_line(res, "C")[0]
        m = re.search(r"^GPU-OK C frames=(\d+) .* shown=(\d+)", res[1], re.M)     # (API 2.7: WINVRAM says so)
        checks["full-told"] = bool(m) and int(m.group(1)) // 3 < int(m.group(2)) < int(m.group(1))
        m = re.search(r"^GPU-OK A frames=\d+ .* shown=(\d+)", finish_a[1], re.M)
        checks["window-told"] = bool(m) and m.group(1) == "0"
        checks["full-off"] = agent.log().count("GLOS-DESK scanout on") == base + 3 and scan("off", offs + 2, 30)
        # (off said twice: covered, and at its end; the session's start takes the screen without a word)
        time.sleep(2)
        after = shot("full-after")
        checks["full-as-it-was"] = bool(before) and bool(after) and before[2][:640 * 440 * 3] == after[2][:640 * 440 * 3]

        # Full screen at a size of its own (API 2.8, GLOS_WF_OWN_MODE; F3's first half): 320 by 240 on the 640 by
        # 480 desktop is in the middle of the screen, black round it, composed (no mode of its own yet).
        def own_picture(pic, colour):
            if not pic or pic[:2] != (640, 480):
                return False
            black = inside = 0
            for y in range(0, 480, 2):
                for x in range(0, 640, 2):
                    i = (y * 640 + x) * 3
                    p = pic[2][i:i + 3]
                    if 160 <= x < 480 and 120 <= y < 360:
                        inside += all(abs(p[k] - colour[k]) <= 8 for k in range(3))
                    else:
                        black += p[0] < 8 and p[1] < 8 and p[2] < 8
            return black >= (320 * 240 - 160 * 120) - 400 and inside >= 160 * 120 - 2 * 30 * 30 - 400

        ons = agent.log().count("GLOS-DESK scanout on")
        g = start(app + "full B 14 0 0 320 240")
        checks["own-up"] = until("B")
        time.sleep(2)
        checks["own-picture"] = own_picture(shot("own-1"), WIN_COLOUR["B"])
        w = desk().get("GPUTEST B")
        checks["own-size"] = bool(w) and (w["w"], w["h"]) == (320, 240)
        res = finish(g)
        checks["own-B"] = ok_line(res, "B")[0]
        m = re.search(r"^GPU-OK B frames=\d+ .* shown=(\d+)", res[1], re.M)
        checks["own-composed"] = bool(m) and m.group(1) == "0" and agent.log().count("GLOS-DESK scanout on") == ons
        time.sleep(2)
        after = shot("own-after")
        checks["own-as-it-was"] = bool(before) and bool(after) and before[2][:640 * 440 * 3] == after[2][:640 * 440 * 3]

        # ... and in a mode of its own (F3's second half): 640 by 480 on an 800 by 600 desktop. GLOS sets the card to
        # 640 by 480 while the window is alone in front and points the display at its buffers: the screenshot is
        # 640 by 480 and all the app's; the app is told its frames are shown; at its end the desktop's mode and
        # picture are back.
        checks["on-800"] = agent.ssh("glos display on 800x600x16")[0] == 0 and " 800x600x16 " in state("display on mode=")
        time.sleep(3)
        b800 = shot("mode-before")
        ons = agent.log().count("GLOS-DESK scanout on")
        g = start(app + "full A 40 0 0 640 480")
        checks["mode-set"] = scan("on", ons + 1, 90) and "GLOS-DISPLAY app mode=" in agent.log() \
            and " 640x480x16 " in agent.log().split("GLOS-DISPLAY app mode=")[-1][:40]
        checks["mode-said"] = "app mode 640x480" in display()
        time.sleep(1)
        pic = shot("mode-1")
        checks["mode-picture"] = whole(pic, WIN_COLOUR["A"], 2 * 120 * 120 + 2000)
        res = finish(g)
        checks["mode-A"] = ok_line(res, "A")[0]
        m = re.search(r"^GPU-OK A frames=(\d+) .* shown=(\d+)", res[1], re.M)
        checks["mode-told"] = bool(m) and int(m.group(2)) > int(m.group(1)) // 3
        t0 = time.time()
        while time.time() - t0 < 60 and "GLOS-DISPLAY app off" not in agent.log().split("GLOS-DISPLAY app mode=")[-1]:
            time.sleep(0.5)
        checks["mode-off"] = "GLOS-DISPLAY app off" in agent.log().split("GLOS-DISPLAY app mode=")[-1] \
            and "app mode" not in display()
        time.sleep(3)
        a800 = shot("mode-after")
        checks["mode-as-it-was"] = bool(b800) and bool(a800) and a800[:2] == (800, 600) \
            and b800[2][:800 * 500 * 3] == a800[2][:800 * 500 * 3]      # (above the bar and a notification's place)

        # 8 bits: no windowed GL, and no window shows VRAM.
        checks["on-8"] = agent.ssh("glos display on 640x480x8")[0] == 0 and " 640x480x8 " in state("display on mode=")
        rc, o, _ = agent.ssh(app + "info")
        checks["info-8"] = rc == 0 and caps_of(o) & 3 == 1
        rc, o, _ = agent.ssh(app + "draw A 3")
        checks["refused-8"] = rc == 45 and "GPU-ERR A winvram error=8" in o
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["text-at-exit"] = text_at_exit(text)
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text) and hx_vecchk(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("gpu-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


# (machine, video card, network card): GLOS's mixer (M8 step E); it is the desktop's, on any card
AUDIO_CASES = [("bf6", "g200", "ne2kpci"), ("486dx2", "vbe", "ne2k"),
               ("bf6", "g200", "ne2kpci", "cs4236b"), ("bf6", "g200", "ne2kpci", "cs4232"),
               ("bf6", "g200", "ne2kpci", "cs4235"),      # (docs/crystal-audio.md: GLOS sets the chip up; 86Box
               ("bf6", "g200", "ne2kpci", "cmi8738"),     # offers these three Crystal cards, given MGA-Glide's
               ("bf6", "g200", "ne2kpci", "es1371"),      # sound/crystal ROMs) (phase H's PCI cards: kernel/drv/
               ("bf6", "g200", "ne2kpci", "ess_es1688"),  # (... and an ESS AudioDrive, kernel/drv/ess.c)
               ("bf6", "g200", "ne2kpci", "acermagic_s20"),       # (... and an OPTi 82C929, kernel/drv/opti.c)
               ("bf6", "g200", "ne2kpci", "opti_82c930"),         # (... and an 82C930)
               ("bf6", "g200", "ne2kpci", "es1371", True, True)]  # (... and the ES1371 on the network card's line:
#   GLOS.EXE /SHAREIRQ, two of GLOS's drivers on one line, docs/devices.md step D2)
#   cmi8738.c and es1371.c; their lost edges on IRQ 12 are the mixer's watchdog's: docs/v1/phase-h.md)


def vsb_case(profile, vcard, card, sound="sb16", virtual=True):
    """The virtual Sound Blaster (kernel/vm/vsb.c, vdma.c, vsbdev.c; docs/v1/vsb.md): SBTEST (tests/dos/sbtest.c)
    finds a Sound Blaster by BLASTER and plays it as a DOS game does, in a session: the reset and version, the
    identification, an interrupt asked for, one 8-bit block by a time constant, auto-initialised blocks and
    their end, single blocks one after another from the interrupt's handler, the SB16's 16 bits by the high DMA
    channel; every case in its time. With the virtual card (the
    rule) GLOS's mixer plays it all on whatever card it has (an SB16, a Crystal chip's codec) and keeps that
    card through the session; GLOS's log says what was played, how loud. With [sound] virtual = off the program
    has 86Box's own SB16, and the same cases pass: the test itself is right. And with the virtual card on but
    the program in direct mode (virtual "direct": its ports are not trapped), it has the real card too, which
    the mixer hands over for the session and takes back."""
    direct = virtual == "direct"
    virtual = virtual is True
    tag = "%s-%s-%s%s" % (profile, vcard, sound, "-direct" if direct else "" if virtual else "-real")
    cfg = batfile("vsb-%s/GLOS.CFG" % tag, ["; jobs.py audio, the virtual Sound Blaster", "[time]", "sntp = off"]
                  + (["[program SBTEST.EXE]", "direct = 1"] if direct else [] if virtual else ["[sound]", "virtual = off"]))
    agent = Agent("vsb-" + tag, profile, card, ["--card", vcard, "--sound", sound]
        + (["--pre", "SET BLASTER=A220 I5 D1 H5 T6"] if sound == "sb16" else []) + [
        "--file", cfg + "=/TEST/GLOS.CFG", "--file", "build/ow/dos/SBTEST.EXE=/TEST/SBTEST.EXE",
        "--cmd", "SERSAY HX-START vsb", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks, info = {"listen": agent.listening()}, ""
    try:
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0
        m = len(agent.log())
        rc, o, _ = agent.ssh("C:\\TEST\\SBTEST.EXE", timeout=240)
        cases = re.findall(r"SBTEST case=(\S+) ok=(\d) ?([^\r\n]*)", o)
        checks["run"] = rc == 0 and {"found", "ident", "irq", "single", "auto", "chain", "sb16"} <= {c for c, k, w in cases} \
            and all(k == "1" for c, k, w in cases)
        if not checks["run"]:
            info += " rc=%d %s" % (rc, " | ".join("%s (%s)" % (c, w) for c, k, w in cases if k != "1"))
        t0 = time.time()                        # (the session's end and its line come a moment after the answer)
        while time.time() - t0 < 20 and "GLOS-SESSION end" not in agent.log()[m:]:
            time.sleep(0.5)
        t = agent.log()[m:]
        if virtual:
            end = re.search(r"GLOS-VSB end starts=(\d+) irqs=(\d+) played=(\d+) peak=(\d+)", t)
            checks["said"] = "GLOS-VSB on blaster=\"A220 I5 D1 H5 T6\"" in agent.log() \
                and "GLOS-VSB play rate=10989 bits=8 channels=1 block=4096 auto=0" in t \
                and "GLOS-VSB play rate=22050 bits=16 channels=2 block=4096 auto=1" in t
            # eleven blocks asked for (the single one, the auto-initialised ones' start, the eight in a row, the
            # SB16's start); an interrupt asked for and a score of blocks' ends; over a second and a half of
            # frames; as loud as the square waves are (the 8-bit one's 112 steps of 256: 28672)
            checks["played"] = bool(end) and int(end.group(1)) == 11 and int(end.group(2)) >= 22 \
                and int(end.group(3)) > 33000 and 24000 <= int(end.group(4)) <= 28672
            if end:
                info += " played=%s peak=%s" % (end.group(3), end.group(4))
            checks["kept"] = "GLOS-SB stop" not in t        # (the real card stayed the mixer's through the session)
        elif direct:                            # handed over for the session, nothing of the virtual card's played,
            checks["handed"] = "GLOS-SB stop" in t and "GLOS-VSB play" not in t and "GLOS-VSB end" not in t   # and back
            t0 = time.time()
            while time.time() - t0 < 20 and not agent.ssh("glos audio")[1].startswith("audio on "):
                time.sleep(0.5)
            checks["back"] = agent.ssh("glos audio")[1].startswith("audio on ")
        else:
            checks["real"] = "GLOS-VSB" not in agent.log()
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-26s %s%s" % ("vsb-" + tag, "PASS" if not bad else "FAIL", info + (" failed: " + " ".join(bad) if bad else "")), not bad


def audio_case(profile, vcard, card, sound="sb16", virtual=True, share=False):
    """GLOS's mixer (M8 step E; kernel/drv/mixer.c, sb16.c, tests/dos/audtest.c): with the desktop up GLOS plays
    the SB16 itself; AUDTEST's tone through a stream, then two streams of other rates and channels at once, then
    one while a session (a DOS program) has the card: no underrun in any while it was fed, the card given to the
    session and taken back, every tone in 86Box's recording, the card stopped when GLOS leaves (SBCHK).
    A Crystal CS423x (crystal.c, docs/crystal-audio.md) instead of the SB16: no BLASTER, GLOS sets the chip up by
    itself (the data sheet's resources), plays through its codec, and gives sessions BLASTER for its SB Pro."""
    import math
    import struct
    import time
    crystal = sound.startswith("cs42")
    cmi = sound == "cmi8738"                    # (phase H: a PCI card GLOS finds by itself; no BLASTER of its own)
    es = sound in ("es1371", "es1373", "ct5880")     # (... another, with an AC'97 codec and no FM synthesiser)
    ess = sound.startswith("ess_")              # (... an ESS AudioDrive, ISA, BLASTER's: ess.c; no recording yet)
    opti = {"acermagic_s20": ("29", 7), "opti_82c930": ("30", 5)}.get(sound)   # (... an OPTi 82C929 or 82C930, ISA,
    #   found by its password: opti.c; BLASTER as its Sound Blaster Pro side starts in 86Box: 220h, its IRQ, DMA 1)
    tag = "%s-%s" % (profile, vcard) + ("-" + sound if sound != "sb16" else "")
    # (Then phase F's Mixer, Sound Recorder and Player, the real programs: below.)
    # With the virtual Sound Blaster (the rule since 2026-11-19; docs/v1/vsb.md) the mixer plays from GLOS's
    # start and keeps the card through a session, and BLASTER is the virtual card's; with [sound] virtual = off
    # (virtual False) it is as it was: the mixer idle with no desktop, the card handed to a session and taken
    # back, a Crystal chip's own BLASTER.
    if not virtual:
        tag += "-real"
    if share:                                   # (GLOS.EXE /SHAREIRQ: the sound card's line made the network card's)
        tag += "-share"
    blaster = ("A220 I5 D1 T4" if (crystal and not virtual) or ess else "A220 I%d D1 T3" % opti[1] if opti
               else "A220 I5 D1 H5 T6")
    # The Player's files (phase F): five seconds of 1175 Hz as a WAV (16 bits, one channel, 22050 Hz), and a
    # module of one long note: a sine of 32 bytes at the period 428, 259 Hz, for a pattern (7.7 seconds).
    snd = os.path.join(ROOT, "out", "bat", "audio-" + tag)       # (beside the case's other inputs: its own folder
    os.makedirs(snd, exist_ok=True)                             # under out/ is made anew when its PC starts)
    tone = b"".join(struct.pack("<h", int(12000 * math.sin(2 * math.pi * 1175 * i / 22050))) for i in range(22050 * 5))
    body = b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, 22050, 44100, 2, 16) + b"data" + struct.pack("<I", len(tone)) + tone
    open(os.path.join(snd, "PTONE.WAV"), "wb").write(b"RIFF" + struct.pack("<I", len(body)) + body)
    song = bytearray(b"one note".ljust(20, b"\0") + b"a sine".ljust(22, b"\0") + struct.pack(">HBBHH", 16, 0, 64, 0, 16))
    for _ in range(30):
        song += bytes(22) + struct.pack(">HBBHH", 0, 0, 0, 0, 1)
    song += bytes([1, 127]) + bytes(128) + b"M.K."
    for r in range(64):                         # (a cell: sample 1 at the period 428 on the first row)
        song += (bytes([0x01, 0xAC, 0x10, 0x00]) if r == 0 else bytes(4)) + bytes(12)
    song += bytes(int(round(127 * math.sin(2 * math.pi * i / 32))) & 0xFF for i in range(32))
    open(os.path.join(snd, "PSONG.MOD"), "wb").write(bytes(song))
    # ... and a MIDI file: a flute's F sharp (370 Hz) for two and a half seconds, on a tick of 5.208 ms (96 to the
    # quarter note, 120 of those a minute); its track ends at three seconds
    tune = bytes([0, 0xC0, 73, 0, 0x90, 66, 127, 0x83, 0x60, 0x80, 66, 0, 0x60, 0xFF, 0x2F, 0])
    open(os.path.join(snd, "PTUNE.MID"), "wb").write(b"MThd" + struct.pack(">IHHH", 6, 0, 1, 96) + b"MTrk"
                                                     + struct.pack(">I", len(tune)) + tune)
    # ... and one for MIDI Studio to play: the flute's D (294 Hz), as long
    tune = tune.replace(bytes([0x90, 66]), bytes([0x90, 62])).replace(bytes([0x80, 66]), bytes([0x80, 62]))
    open(os.path.join(snd, "STUNE.MID"), "wb").write(b"MThd" + struct.pack(">IHHH", 6, 0, 1, 96) + b"MTrk"
                                                     + struct.pack(">I", len(tune)) + tune)
    off_cfg = [] if virtual else ["--file", batfile("audio-%s/GLOS.CFG" % tag, [
        "; jobs.py audio, the virtual Sound Blaster off", "[time]", "sntp = off", "[sound]", "virtual = off"])
        + "=/TEST/GLOS.CFG"]
    agent = Agent("audio-" + tag, profile, card, ["--card", vcard, "--sound", sound, "--wav"] + off_cfg
        + ([] if sound != "sb16" and not ess and not opti else ["--pre", "SET BLASTER=" + blaster]) + [
        "--file", "build/dj/AUDTEST.EXE=/TEST/AUDTEST.EXE", "--file", "build/ow/dos/ECHOARGS.EXE=/TEST/ECHOARGS.EXE",
        "--file", "build/ow/dos/FMTEST.EXE=/TEST/FMTEST.EXE", "--file", "build/apps/MIXER.EXE=/TEST/MIXER.EXE",
        "--file", "build/apps/RECORDER.EXE=/TEST/RECORDER.EXE", "--file", "build/apps/PLAYER.EXE=/TEST/PLAYER.EXE",
        "--file", os.path.join(snd, "PTONE.WAV") + "=/TEST/PTONE.WAV",
        "--file", os.path.join(snd, "PSONG.MOD") + "=/TEST/PSONG.MOD",
        "--file", os.path.join(snd, "PTUNE.MID") + "=/TEST/PTUNE.MID",
        "--file", os.path.join(snd, "STUNE.MID") + "=/TEST/STUNE.MID", "--file", "build/apps/STUDIO.EXE=/TEST/STUDIO.EXE",
        "--file", "tests/host/sndfix/PS3M.S3M=/TEST/PS3M.S3M", "--file", "tests/host/sndfix/PXM.XM=/TEST/PXM.XM",
        "--file", "tests/host/sndfix/PMP3.MP3=/TEST/PMP3.MP3", "--file", "tests/host/sndfix/POGG.OGG=/TEST/POGG.OGG",
        "--file", "sdk/gui/fonts/SMOOTH.DAT=/TEST/SMOOTH.DAT", "--file", "sdk/gui/fonts/FONTS.DAT=/TEST/FONTS.DAT",
        "--file", "sdk/gui/fonts/ICONS.DAT=/TEST/ICONS.DAT",
        "--cmd", "SERSAY HX-START audio", "--cmd", "VECCHK save",
        "--cmd", "C:\\TEST\\GLOS.EXE" + (" /SHAREIRQ" if share else ""),
        "--cmd", "VECCHK check"] + (["--cmd", "SET BLASTER=" + blaster] if crystal else []) + [
        "--cmd", "SBCHK", "--cmd", "VMODE", "--cmd", "SERSAY HX-DONE 0"], timeout=2400)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    app = "C:\\TEST\\AUDTEST.EXE "
    checks, info = {"listen": agent.listening()}, ""

    def start(cmd):
        return subprocess.Popen(agent.opts + ["glos@127.0.0.1", cmd], stdout=subprocess.PIPE, stderr=subprocess.PIPE)

    def finish(p, limit=600):
        o, e = p.communicate(timeout=limit)
        return p.returncode, o.decode("latin-1").replace("\r", "")

    def played(res, name):
        m = re.search(r"^AUD-OK %s periods=(\d+) underruns=(\d+)" % name, res[1], re.M)
        good = res[0] == 41 and bool(m) and int(m.group(1)) >= 100 and m.group(2) == "0"
        if not good:
            print("    %s AUDTEST %s: rc=%d %r" % (tag, name, res[0], res[1][-400:]))
        return good, (int(m.group(1)) if m else 0)

    try:
        want = "audio on " if virtual else "audio idle "
        t0 = time.time()                        # (the virtual card comes on with GLOS.CFG, a moment after the agent)
        while time.time() - t0 < 30 and not agent.ssh("glos audio")[1].startswith(want):
            time.sleep(0.5)
        checks["idle"] = agent.ssh("glos audio")[1].startswith(want)
        checks["said"] = ("blaster virtual " + (blaster if not ess and not opti else "A220 I%d D1 T6" % opti[1] if opti
                                                else "A220 I5 D1 T6")        # (an ESS, an OPTi: the virtual
                          in agent.ssh("glos audio")[1]) == virtual    # SB16's 16-bit on its 8-bit channel, no H)
        if crystal:                             # (GLOS set it up: the data sheet's resources, BLASTER for sessions)
            checks["setup"] = "GLOS-SOUND crystal wss=534 sb=220 fm=388 irq=5 dma=1 " in agent.log()
            checks["blaster"] = "BLASTER=" + blaster in agent.ssh("SET")[1]
        if cmi or es:                           # (found on the PCI bus, its I/O and its line)
            checks["setup"] = re.search(r"GLOS-(CMI|ES) found io=[0-9a-f]+ irq=\d+", agent.log()) is not None
        if share:                               # (docs/devices.md, step D2: the network card took the line with the
            # sound chip made quiet; the sound driver's handler then chained to the network's; the whole case
            # after this is both of them at work on the one line)
            lg = agent.log()
            m_sh = re.search(r"GLOS-PCI shareirq irq=(\d+) was=\d+", lg)
            checks["share"] = (m_sh is not None and re.search(r"GLOS-DEV quiet \S+ id=1274:1371 class=es1371 irq=%s how="
                                                              % m_sh.group(1), lg) is not None
                               and "GLOS-DEV line irq=%s drivers=2" % m_sh.group(1) in lg)
            if not checks["share"]:
                print("    %s share: %r" % (tag, re.findall(r"GLOS-(?:PCI shareirq|DEV)[^\n]*", lg)[:8]))
        if ess:                                 # (found at BLASTER's port: an AudioDrive by its E7h answer)
            checks["setup"] = re.search(r"GLOS-ESS found port=220 irq=5 dma=1 dsp=3\.\d+ id=688", agent.log()) is not None
        if opti:                                # (found by its password, put in WSS mode at 530h; not Crystal's)
            checks["setup"] = (re.search(r"GLOS-OPTI found chip=82c9%s mc1=\w\w mc3=\w\w sb=220 wss=530 irq=%d dma=1 "
                                         r"cap=0" % opti, agent.log()) is not None and "GLOS-SOUND crystal wss=" not in agent.log())
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0
        t0 = time.time()
        while time.time() - t0 < 60 and not agent.ssh("glos audio")[1].startswith("audio on "):
            time.sleep(0.5)
        checks["mixer"] = agent.ssh("glos audio")[1].startswith("audio on rate=22050 ")
        rc, o, _ = agent.ssh(app + "info")
        checks["caps"] = rc == 0 and caps_of(o) & 4 == 4
        ok, n = played(finish(start(app + "tone A 440 6")), "A")
        checks["one"] = ok
        b, c = start(app + "tone B 1000 6 44100 2 32768"), start(app + "tone C 784 6 11025 1 8192")
        checks["two"] = played(finish(b), "B")[0] and played(finish(c), "C")[0]
        d = start(app + "tone D 523 20")
        time.sleep(4)
        rc, o, _ = agent.ssh("C:\\TEST\\ECHOARGS.EXE beside the mixer")
        checks["session"] = rc == 7
        checks["after-session"] = played(finish(d), "D")[0]
        # The Mixer (phase F; apps/mixer, docs/v1/apps/mixer.md), the real one on a tone that plays: what its
        # sliders and checks set is what the mixer does (AUDTEST levels reads it back, and the output's level).
        # Its window opens with the keyboard on the master's slider; Shift+Tab from there is the last strip's
        # mute, the tone's own; two more, that strip's volume.
        def levels():
            o = agent.ssh(app + "levels")[1]
            m = re.search(r"AUD-LEVELS out=(\d+),\d+ master=(\d+) mute=(\d+) streams=(\d+)(.*)", o)
            st = re.search(r"\[id=\d+ vol=(\d+) bal=-?\d+ mute=(\d+) level=(\d+)\]", m.group(5)) if m else None
            if not m or not st:
                print("    %s AUDTEST levels: %r" % (tag, o[-300:]))
                return {"out": -1, "master": -1, "mute": -1, "streams": -1, "vol": -1, "smute": -1, "level": -1}
            return {"out": int(m.group(1)), "master": int(m.group(2)), "mute": int(m.group(3)), "streams": int(m.group(4)),
                    "vol": int(st.group(1)), "smute": int(st.group(2)), "level": int(st.group(3))}

        def keys(*specs):
            agent.ssh("glos key " + gui_key_list(list(specs)))
            time.sleep(1.5)

        tone = start(app + "tone M 880 90")
        mix = start("C:\\TEST\\MIXER.EXE")
        g = GuiDriver(agent, os.path.join(ROOT, "out", "audio-" + tag + os.environ.get("LOOPA_SUFFIX", "")), 16, False,
                      "C:\\TEST\\")      # (the run's own folder: LOOPA_SUFFIX's copies side by side don't share it)
        checks["mixer-window"] = bool(g.until(lambda d: g.window("Mixer", d) is not None, 120))
        time.sleep(2)
        a = levels()
        checks["mixer-sees"] = a["streams"] == 1 and a["master"] == 100 and a["vol"] == 256 and a["out"] > 3000
        keys("home")                            # the master down to nothing
        b = levels()
        checks["mixer-master"] = b["master"] == 0 and b["out"] == 0 and b["level"] > 3000
        keys("end")
        keys("shift+tab", "space")              # the tone's strip: muted
        c = levels()
        checks["mixer-mute"] = c["master"] == 100 and c["smute"] == 1 and c["out"] == 0
        keys("space")
        keys("shift+tab", "shift+tab", "pgdn")  # its volume: ten steps down of twenty
        d2 = levels()
        checks["mixer-volume"] = (d2["smute"] == 0 and 100 <= d2["vol"] <= 160 and a["out"] > 0
                                  and abs(d2["out"] * 256 - a["out"] * d2["vol"]) < a["out"] * 40)
        keys("esc")
        rc_mix, o_mix = finish(mix, 60)
        checks["mixer-said"] = (rc_mix == 0 and "MIXER streams 1 AUDTEST" in o_mix and "MIXER master 0 mute 0" in o_mix
                                and "MIXER stream AUDTEST volume 256 balance 0 mute 1" in o_mix and "MIXER end" in o_mix)
        if not all(checks[k] for k in ("mixer-sees", "mixer-master", "mixer-mute", "mixer-volume", "mixer-said")):
            print("    %s mixer: %r %r %r %r %r" % (tag, a, b, c, d2, o_mix[-300:]))
        checks["mixer-tone"] = played(finish(tone), "M")[0]
        # The Sound Recorder (phase F; apps/recorder), the real one: some seconds recorded from the card's input
        # while a tone plays, stopped and saved; the WAV fetched has as many frames as it said, at its rate. (86Box's
        # SB16 records silence, peak=0 in this case's line: the sound in the samples is the bench's to hear.)
        tone = start(app + "tone R 660 45")
        rec = start("C:\\TEST\\RECORDER.EXE")
        checks["rec-window"] = bool(g.until(lambda d: g.window("New take - Sound Recorder", d) is not None, 120))
        time.sleep(2)
        keys("ctrl+r")
        time.sleep(4)
        if ess:                                 # (ess.c can't record yet: the Recorder says so in a message)
            checks["rec-dialog"] = bool(g.until(lambda d: g.window("Sound Recorder", d) is not None, 60))
            keys("enter")
        keys("f6")
        if not es and not ess:                  # (86Box's ES1371 never runs its ADC: nothing recorded, nothing to save)
            keys("ctrl+s")
            checks["rec-dialog"] = bool(g.until(lambda d: g.window("Save As", d) is not None, 60))
            agent.ssh("glos type C:\\\\OUT\\\\TAKE\\n")
            checks["rec-saved"] = bool(g.until(lambda d: g.window("TAKE.WAV - Sound Recorder", d) is not None, 60))
        keys("alt+f4")
        rc_rec, o_rec = finish(rec, 60)
        m = re.search(r"RECORDER recorded (\d+) at 22050 Hz 2 channels peak (\d+)", o_rec)
        n_rec = int(m.group(1)) if m else 0
        checks["rec-said"] = (rc_rec == 0 and 22050 * 2 <= n_rec <= 22050 * 15
                              and "RECORDER saved TAKE.WAV %d pcm16" % n_rec in o_rec and "RECORDER end" in o_rec)
        take = os.path.join(ROOT, "out", "audio-" + tag + os.environ.get("LOOPA_SUFFIX", ""), "TAKE.WAV")
        if os.path.exists(take):
            os.remove(take)
        p = subprocess.run(["scp", "-q", "-P", str(agent.port)] + agent.opts[agent.opts.index("-o"):]
                           + ["glos@127.0.0.1:/C/OUT/TAKE.WAV", take], capture_output=True, timeout=300)
        wav = open(take, "rb").read() if p.returncode == 0 and os.path.exists(take) else b""
        checks["rec-file"] = (len(wav) == 44 + n_rec * 4 and wav[:4] == b"RIFF" and wav[8:16] == b"WAVEfmt "
                              and struct.unpack_from("<HHIIHH", wav, 20) == (1, 2, 22050, 88200, 4, 16)
                              and wav[36:40] == b"data" and struct.unpack_from("<I", wav, 40)[0] == n_rec * 4)
        if es:                                  # (... the Recorder says so and ends; recording is a bench's to prove)
            checks["rec-said"] = rc_rec == 0 and "RECORDER recorded 0 at 22050 Hz" in o_rec and "RECORDER end" in o_rec
            checks["rec-file"] = True
        if ess:
            checks["rec-said"] = rc_rec == 0 and "RECORDER refused record" in o_rec and "RECORDER end" in o_rec
            checks["rec-file"] = True
        if not (checks["rec-said"] and checks["rec-file"]):
            print("    %s recorder: rc=%d %r file=%d bytes" % (tag, rc_rec, o_rec[-300:], len(wav)))
        info += " recorded=%d peak=%s" % (n_rec, m.group(2) if m else "?")
        checks["rec-tone"] = played(finish(tone), "R")[0]
        # The Player (phase F; apps/player), the real one: the WAV and the modules of its command line (a MOD, an
        # S3M and an XM: tests/host/sndfix/modules.py) played one after the other through a stream of its own,
        # the next begun by itself, and then a MIDI file through the card's FM chip (AUDIO's MIDI port, GLOS's
        # own driver); their tones are in 86Box's recording (checked with the others at the end).
        # On the Pentium, an MP3 and an Ogg Vorbis file after them (minimp3 and stb_vorbis under packed.c: three
        # seconds each of a tone of its own); the 486 is not asked to (docs/v1/apps/audio-player.md: a Pentium's).
        packed = profile == "bf6"
        ply = start("C:\\TEST\\PLAYER.EXE C:\\TEST\\PTONE.WAV C:\\TEST\\PSONG.MOD C:\\TEST\\PS3M.S3M C:\\TEST\\PXM.XM C:\\TEST\\PTUNE.MID"
                    + (" C:\\TEST\\PMP3.MP3 C:\\TEST\\POGG.OGG" if packed else ""))
        ply.said = bytearray()
        heard = threading.Thread(target=GuiDriver._listen, args=(ply,), daemon=True)
        heard.start()
        checks["player-window"] = bool(g.until(lambda d: g.window("Player", d) is not None, 120))
        t0 = time.time()
        while time.time() - t0 < 240 and b"PLAYER through" not in ply.said:
            time.sleep(1)
        keys("alt+f4")
        try:
            rc_p = ply.wait(60)
        except subprocess.TimeoutExpired:
            rc_p = -1
        heard.join(10)
        o_p = bytes(ply.said).decode("latin-1").replace("\r", "")
        # (On the ES1371, no FM synthesiser and no MIDI port: the MIDI file is passed over, said, and the list goes
        # on by itself.)
        checks["player-said"] = rc_p == 0 and all(l in o_p for l in (
            "PLAYER added PTONE.WAV WAV 0:05", "PLAYER added PSONG.MOD MOD 0:07", "PLAYER playing 1 PTONE.WAV",
            "PLAYER ended PTONE.WAV", "PLAYER playing 2 PSONG.MOD", "PLAYER ended PSONG.MOD", "PLAYER through", "PLAYER end",
            "PLAYER added PS3M.S3M S3M 0:03", "PLAYER added PXM.XM XM 0:03", "PLAYER playing 3 PS3M.S3M",
            "PLAYER ended PS3M.S3M", "PLAYER playing 4 PXM.XM", "PLAYER ended PXM.XM", "PLAYER added PTUNE.MID MID 0:03")
            + (("PLAYER refused midi",) if es else ("PLAYER playing 5 PTUNE.MID", "PLAYER ended PTUNE.MID"))
            + (("PLAYER added PMP3.MP3 MP3 0:03", "PLAYER added POGG.OGG OGG 0:03", "PLAYER playing 6 PMP3.MP3",
                "PLAYER ended PMP3.MP3", "PLAYER playing 7 POGG.OGG", "PLAYER ended POGG.OGG") if packed else ())) \
            and "PLAYER slow" not in o_p
        if not checks["player-said"]:
            print("    %s player: rc=%d %r" % (tag, rc_p, o_p[-400:]))
        # PLAYER -time: no window, each file's sound made as fast as the PC can and the time said (86Box's own speed:
        # the line's shape is what is looked at, not its numbers).
        rc_t, o_t, _ = agent.ssh("C:\\TEST\\PLAYER.EXE -time -rate 22050 C:\\TEST\\PSONG.MOD C:\\TEST\\PS3M.S3M C:\\TEST\\PXM.XM "
                                 "C:\\TEST\\NONE.MOD", timeout=900)
        o_t = o_t.replace("\r", "")
        checks["player-time"] = rc_t == 1 and "PLAYER timed NONE.MOD refused -1\n" in o_t and all(
            re.search(r"PLAYER timed %s %s rate=22050 channels=2 lasts=%s s took=\d+\.\d\d s share=\d+%%\n" % t, o_t)
            for t in (("PSONG.MOD", "MOD", r"7\.6"), ("PS3M.S3M", "S3M", r"3\.0"), ("PXM.XM", "XM", r"3\.0")))
        if not checks["player-time"]:
            print("    %s player -time: rc=%d %r" % (tag, rc_t, o_t[-400:]))
        # MIDI Studio (phase F; apps/studio), the real one: a MIDI file of its command line opened as a song (a
        # track, a note), played by F5 through the card's FM chip to its end; its tone is in the recording.
        stu = start("C:\\TEST\\STUDIO.EXE C:\\TEST\\STUNE.MID")
        stu.said = bytearray()
        heard = threading.Thread(target=GuiDriver._listen, args=(stu,), daemon=True)
        heard.start()
        checks["studio-window"] = bool(g.until(lambda d: g.window("MIDI Studio", d) is not None, 120))
        keys("f5")
        t0 = time.time()
        while time.time() - t0 < 120 and b"STUDIO ended" not in stu.said:
            time.sleep(1)
        keys("alt+f4")
        try:
            rc_s = stu.wait(60)
        except subprocess.TimeoutExpired:
            rc_s = -1
        heard.join(10)
        o_s = bytes(stu.said).decode("latin-1").replace("\r", "")
        checks["studio-said"] = rc_s == 0 and all(l in o_s for l in (
            "STUDIO opened STUNE.MID tracks=1 notes=1", "STUDIO playing 5", "STUDIO ended", "STUDIO end"))
        if es:                                  # (no FM synthesiser and no MIDI port: Studio says it can't play)
            checks["studio-said"] = "STUDIO opened STUNE.MID tracks=1 notes=1" in o_s and "STUDIO refused midi" in o_s
        if not checks["studio-said"]:
            print("    %s studio: rc=%d %r" % (tag, rc_s, o_s[-400:]))
        if crystal or cmi:                      # the FM synthesiser in a session, at the AdLib's ports and the SB Pro's
            agent.ssh("C:\\TEST\\FMTEST.EXE 388 330 400")          # (86Box: the first notes after power-on are faint)
            rc1, o1, _ = agent.ssh("C:\\TEST\\FMTEST.EXE 388 330 1500")
            rc2, o2, _ = agent.ssh("C:\\TEST\\FMTEST.EXE 220 659 1500")
            checks["fm"] = rc1 == 0 and rc2 == 0 and "found=1 notes=1" in o1 and "found=1 notes=1" in o2
        log = agent.log()
        on, off = ("GLOS-SOUND start", "GLOS-SOUND stop") if crystal else ("GLOS-CMI start", "GLOS-CMI stop") if cmi \
            else ("GLOS-ES start", "GLOS-ES stop") if es else ("GLOS-ESS start", "GLOS-ESS stop") if ess \
            else ("GLOS-SB start", "GLOS-SB stop")
        checks["handed-over"] = (log.count(on) >= 2 and off in log) if not virtual else off not in log
        info += " periods=%d" % n
        if crystal:                             # (phase H: 86Box's Crystal cards are ISA Plug and Play cards: GLOS's
            rc_pnp, o_pnp, _ = agent.ssh("glos pnp")       # own scan finds the card, its devices as crystal.c set them)
            checks["pnp"] = (rc_pnp == 0 and "pnp cards=1 " in o_pnp and re.search(
                r"id=CSC0000 compat=\S+ on io0=534 io1=388 io2=220 irq0=5 dma0=1", o_pnp) is not None)
            if not checks["pnp"]:
                print("    %s pnp: rc=%d %r" % (tag, rc_pnp, o_pnp[-400:]))
            # (... and the device list then has its logical devices, the audio one GLOS's Crystal driver's)
            o_dv = agent.ssh("glos devices")[1].replace("\r", "")
            checks["pnp-list"] = re.search(r"^pnp1\.0 kind=sound state=on driver=crystal name=CSC\w+ irq=5 dma=1,\d "
                                           r"io=0534-", o_dv, re.M) is not None
            if not checks["pnp-list"]:
                print("    %s pnp-list: %r" % (tag, [l for l in o_dv.split("\n") if l.startswith("pnp")][:6]))
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    wav = os.path.join(ROOT, "out", "audio-" + tag + os.environ.get("LOOPA_SUFFIX", ""), "audio.wav")
    checks["recorded"] = os.path.exists(wav) and wavcheck_run(
        [sys.executable, os.path.join(MGA, "tools/loopa/wavcheck.py"), wav_for_check(wav), "--tone", "440", "--tone", "1000",
         "--tone", "784", "--tone", "523", "--tone", "1175", "--tone", "259",       # (the last two: the Player's;
         "--tone", "1319.8", "--tone", "1862.6"]                                    # its S3M's, its XM's, ...)
        + ([] if es else ["--tone", "370", "--tone", "293.7"])                     # (... its MIDI file's; MIDI Studio's)
        + (["--tone", "1568", "--tone", "2093"] if profile == "bf6" else [])      # (... and its MP3's and its Ogg's)
        + (["--tone", "330", "--tone", "659"] if crystal or cmi else []),
        capture_output=True).returncode == 0
    checks["sb-stopped"] = hx_sbchk(text) if not (cmi or es) \
        else ("GLOS-CMI left" if cmi else "GLOS-ES left") in text     # (a PCI bus master stopped at glos exit)
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text) and hx_vecchk(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("audio-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


# (machine, video card, network card): the virtual game port (docs/gamepad.md J1): the TSC times it on bf6, PIT
# channel 0 on the 486 (no TSC), and counted reads once a program has set the PIT to another rate
JOY_CASES = [("bf6", "g200", "ne2kpci"), ("486dx2", "vbe", "ne2k")]
JOY_SET = (0, 255, 128, 64)                      # a=0,255 b=128,64


def joy_line(out):
    """HX-JOY's fields: buttons, count and us (lists, None for "-"), bios ((buttons, axes) or None for CF)."""
    m = re.search(r"HX-JOY buttons=(\d{4}) count=(\S+) us=(\S+) bios=(\S+) reads=(\d+)", out)
    if not m:
        return None
    nums = lambda s: [None if x == "-" else int(x) for x in s.split(",")]
    b = m.group(4).split(":")
    return {"buttons": m.group(1), "count": nums(m.group(2)), "us": nums(m.group(3)),
            "bios": None if b[0] == "cf" else (b[1], [int(x) for x in b[2].split(",")])}


def joy_case(profile, vcard, card):
    """The virtual game port (docs/gamepad.md J1, kernel/vm/vjoy.c): with no source 201h is the PC's own (86Box has
    no joystick here: every axis times out); glos joy a=0,255 b=128,64 buttons=1010 makes it GLOS's, read by
    JOYTEST in real mode, as a DPMI client and as an app: each axis's one-shot as long as 24 + 1100 * v / 255 µs by
    the PIT, the reads it takes in the axes' order, the buttons, and INT 15h AH=84h's buttons and axes (in 4 µs);
    b=none unplugs joystick B; a program that sets the PIT to 100 Hz gets counted reads (time=reads), still in the
    axes' order and near their lengths; glos joy off gives the port back; [joystick] port = virtual with no source:
    nothing connected."""
    tag = "%s-%s" % (profile, vcard)
    agent = Agent("joy-" + tag, profile, card, ["--card", vcard,
        "--file", "build/ow/dos/JOYTEST.EXE=/TEST/JOYTEST.EXE", "--file", "build/dj/JOYTEST.EXE=/TEST/JOYDJ.EXE",
        "--cmd", "SERSAY HX-START joy", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"], timeout=1800)
    checks, info = {"listen": agent.listening()}, []
    want = [24 + 1100 * v // 255 for v in JOY_SET]
    order = sorted(range(4), key=lambda i: JOY_SET[i])

    def run(cmd):
        rc, o, _ = agent.ssh(cmd)
        j = joy_line(o)
        if j is None:
            print("    %s %s: rc=%d %r" % (tag, cmd, rc, o[-300:]))
        return j

    def near(j, frac, axes=range(4)):
        """Each axis as long as it should be: a bit is seen to drop at the read after it did, so up to a read's
        interval longer (that interval measured from the reading itself: its longest axis's time by its reads)."""
        if j is None or any(j["us"][i] is None or j["count"][i] is None for i in axes):
            return False
        step = max(j["us"][i] / j["count"][i] for i in axes)
        return all(want[i] * (1 - frac) - 10 <= j["us"][i] <= want[i] * (1 + frac) + 1.5 * step + 20 for i in axes)

    def ordered(j, axes):
        c = [j["count"][i] for i in order if i in axes] if j else [None]
        return None not in c and all(c[k] < c[k + 1] for k in range(len(c) - 1))

    try:
        checks["real-first"] = agent.ssh("glos joy")[1].startswith("joy port=real source=none ")
        j = run("C:\\TEST\\JOYTEST.EXE 3")
        checks["real-none"] = j is not None and j["count"] == [None] * 4 and j["buttons"] == "0000"
        checks["set"] = agent.ssh("glos joy a=0,255 b=128,64 buttons=1010")[0] == 0
        st = agent.ssh("glos joy")[1]
        checks["virtual"] = st.startswith("joy port=virtual source=ssh a=0,255 b=128,64 buttons=1010 ")
        bios = ("1010", [w // 4 for w in want])
        for name, cmd in (("v86", "C:\\TEST\\JOYTEST.EXE"), ("dpmi", "C:\\TEST\\JOYDJ.EXE"),
                          ("app", "C:\\TEST\\JOYDJ.EXE 5 app")):
            j = run(cmd)                        # (an app's PIT goes in kernel ticks of 976 µs: no lengths there)
            checks[name] = (name == "app" or near(j, 0.05)) and ordered(j, range(4)) and j["buttons"] == "1010" \
                and j["bios"] == bios
            info.append("%s us=%s count=%s" % (name, j and ",".join(map(str, j["us"])),
                                               j and ",".join(map(str, j["count"]))))
        how = re.search(r" time=(\w+) ", agent.ssh("glos joy")[1])
        checks["time"] = bool(how) and how.group(1) == ("pit" if profile.startswith("486") else "tsc")
        checks["unplug"] = agent.ssh("glos joy b=none")[0] == 0
        j = run("C:\\TEST\\JOYTEST.EXE 3")
        checks["b-none"] = near(j, 0.05, (0, 1)) and j["count"][2:] == [None, None] \
            and j["bios"] is not None and j["bios"][1][2:] == [0, 0]
        agent.ssh("glos joy b=128,64")
        j = run("C:\\TEST\\JOYTEST.EXE 5 pit 11932")
        st = agent.ssh("glos joy")[1]
        how = re.search(r" time=(\w+) .* read_us=([\d.]+) ", st)
        info.append("pit us=%s count=%s read_us=%s" % (j and ",".join(map(str, j["us"])),
                                                       j and ",".join(map(str, j["count"])), how and how.group(2)))
        if profile.startswith("486"):           # (no TSC: the reads, counted)
            checks["counted"] = bool(how) and how.group(1) == "reads" and near(j, 0.5) and ordered(j, range(4))
        else:
            checks["counted"] = bool(how) and how.group(1) == "tsc" and near(j, 0.05)
        checks["off"] = agent.ssh("glos joy off")[0] == 0 and agent.ssh("glos joy")[1].startswith("joy port=real ")
        j = run("C:\\TEST\\JOYTEST.EXE 3")
        checks["real-again"] = j is not None and j["count"] == [None] * 4
        checks["cfg-virtual"] = agent.ssh("glos config set joystick port virtual")[0] == 0 \
            and agent.ssh("glos joy")[1].startswith("joy port=virtual source=none ")
        j = run("C:\\TEST\\JOYTEST.EXE 3")
        checks["nothing"] = j is not None and j["count"] == [None] * 4 and j["bios"] == ("0000", [0, 0, 0, 0])
        checks["cfg-auto"] = agent.ssh("glos config set joystick port auto")[0] == 0 \
            and agent.ssh("glos joy")[1].startswith("joy port=real ")
        checks["bad"] = agent.ssh("glos joy a=300,1")[0] == 2 and agent.ssh("glos joy buttons=12")[0] == 2
        # (phase D) a USB pad through [joystick] map: as a rule; the sticks and the buttons moved about, an axis the
        # other way round; a setting that is not a map is not taken
        agent.ssh("glos joy pad=0,10,20,30,40,5")
        checks["pad"] = " source=usb a=10,20 b=30,40 buttons=1010 " in agent.ssh("glos joy")[1]
        checks["map"] = agent.ssh("glos config set joystick map rx -ry lx ly 2 1 none 3")[0] == 0 \
            and " source=usb a=30,215 b=10,20 buttons=0101 " in agent.ssh("glos joy")[1]
        checks["map-not"] = agent.ssh("glos config set joystick map lx ly")[0] == 0 \
            and " source=usb a=10,20 b=30,40 buttons=1010 " in agent.ssh("glos joy")[1]
        agent.ssh("glos config unset joystick map")
        # (phase F) a program's own mapping (its profile's joymap): the port's while it runs, [joystick] map's after
        agent.ssh("glos config set program:JOYTEST.EXE joymap rx -ry lx ly 2 1 none 3")
        j = run("C:\\TEST\\JOYTEST.EXE 3")
        c = j["count"] if j else [None]
        u = j["us"] if j else [None]
        # (the axes in the map's order by their timings; the loop's counts may tie on the 486 under load, 20 and
        # 30 read 3 each: gate 56, 2026-11-24, counts 3,21,2,3, times 205,1019,121,166 us)
        checks["program-map"] = (j is not None and j["buttons"] == "0101" and None not in c and None not in u
                                 and u[2] < u[3] < u[0] < u[1] and c[2] <= c[3] <= c[0] <= c[1])
        checks["program-map-ends"] = " source=usb a=10,20 b=30,40 buttons=1010 " in agent.ssh("glos joy")[1]
        if not checks["program-map"]:
            info.append("program-map %r" % (j,))
        agent.ssh("glos config unset program:JOYTEST.EXE joymap")
        agent.ssh("glos joy pad=0,off")
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text) and hx_vecchk(text)
    bad = [k for k, v in checks.items() if not v]
    print("    joy-%s: %s" % (tag, "; ".join(info)))
    return "  %-22s %s%s" % ("joy-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


def share_dos_case(profile, vcard, card):
    """docs/devices.md, step D2's second half: a line GLOS shares with a device a DOS program drives. The CMI8738 is
    DOS's ([devices] off: made quiet at the start), GLOS.EXE /SHAREIRQ leads its line to the network card's, and
    SHAREDOS (tests/dos/sharedos.c) plays silence on it by bus master with its interrupt at each half, counting
    them in its own handler, five seconds over SSH: its configuration write gives the card back to DOS, and the
    line is then passed to the VM as well as to GLOS's network card. Its interrupts all come (22050 / 256 a second),
    the network on the same line goes on (the SSH session the program runs in), and no storm is said."""
    tag = "sharedos-%s-%s" % (profile, vcard)
    cfg = batfile(tag + "/GLOS.CFG", ["; jobs.py audio: the CMI8738 DOS's", "[time]", "sntp = off", "[devices]",
                                      "off = 00:08.0"])
    agent = Agent(tag, profile, card, ["--card", vcard, "--sound", "cmi8738", "--file", cfg + "=/TEST/GLOS.CFG",
        "--file", "build/ow/dos/SHAREDOS.EXE=/TEST/SHAREDOS.EXE",
        "--cmd", "SERSAY HX-START sharedos", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE /SHAREIRQ",
        "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"], timeout=600)
    checks = {"listen": agent.listening()}
    try:
        rc, out, _ = agent.ssh("C:\\TEST\\SHAREDOS.EXE 5", timeout=90)
        m = re.search(r"HX-SHAREDOS irq=(\d+) io=\w+ seconds=5 irqs=(\d+) others=(\d+)", out)
        checks["dos-irqs"] = rc == 0 and m is not None and 380 <= int(m.group(2)) <= 480
        lg = agent.log()
        line = m.group(1) if m else "?"
        checks["shared"] = (re.search(r"GLOS-PCI shareirq irq=%s was=\d+" % line, lg) is not None
                            and re.search(r"GLOS-DEV given-back \S+ id=13f6:0111 to=dos irq=%s" % line, lg) is not None
                            and "GLOS-DEV line irq=%s dos=1" % line in lg
                            and re.search(r"GLOS-NET card=\w+ base=\w+ irq=%s " % line, lg) is not None)
        checks["net"] = agent.ssh("glos ver")[0] == 0     # (the network card, on the same line, still answering)
        checks["exit"] = agent.ssh("glos exit")[0] == 0
        if not (checks["dos-irqs"] and checks["shared"]):
            print("    %s: %r %r" % (tag, out.strip()[:200], re.findall(r"GLOS-(?:PCI shareirq|DEV|NET card)[^\n]*", lg)[:8]))
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["no-storm"] = "irq-storm" not in text and "GLOS-PANIC" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text) and hx_vecchk(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % (tag, "PASS" if not bad else "FAIL", " failed: " + " ".join(bad) if bad else ""), not bad


def mpu_hidden_case(profile, vcard, card):
    """The MPU-401 of GLOS's own card (a CMI8738's, as the P3's) is hidden from sessions (2026-11-26): on the P3 a
    session's MPU probe (Echoes' music; tests/dos/mpustep.c) reset the PC twice, its reset command FFh answered by
    a byte nobody read, whose interrupt on GLOS's PCI line came again for ever. With 86Box's CMI8738 GLOS finds its
    MPU-401 and says it hidden; MPUSTEP's whole probe there, over SSH in a session, reads FFh (no card: the probe
    gives up), its first write is logged as dropped, and GLOS goes on: no storm, the network answering."""
    tag = "mpuhide-%s-%s" % (profile, vcard)
    cfg = batfile(tag + "/GLOS.CFG", ["; jobs.py audio: the CMI8738's MPU-401 hidden", "[time]", "sntp = off"])
    agent = Agent(tag, profile, card, ["--card", vcard, "--sound", "cmi8738", "--file", cfg + "=/TEST/GLOS.CFG",
        "--file", "build/dj/MPUSTEP.EXE=/TEST/MPUSTEP.EXE",
        "--cmd", "SERSAY HX-START mpuhide", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"], timeout=600)
    checks = {"listen": agent.listening()}
    port = None
    try:
        # (MIDI's ports are found late in GLOS's start: SSH can answer first under a gate's load, gate 71)
        t0 = time.time()
        while True:
            lg = agent.log()
            m = re.search(r"GLOS-MIDI mpu port=(\w+) hidden", lg)
            if m or time.time() - t0 > 60:
                break
            time.sleep(2)
        checks["found"] = m is not None
        port = m.group(1) if m else "330"
        rc, out, _ = agent.ssh("C:\\TEST\\MPUSTEP.EXE %s all" % port, timeout=90)
        checks["reads-ff"] = (rc == 0 and "MPUSTEP status s=" + ",".join(["FF"] * 16) in out
                              and "MPUSTEP ack status=FF data=FF" in out and "MPUSTEP done" in out)
        lg = agent.log()
        checks["logged"] = re.search(r"GLOS-DEV hidden-port-write port=%x val=ff" % (int(port, 16) + 1), lg) is not None
        checks["net"] = agent.ssh("glos ver")[0] == 0
        checks["exit"] = agent.ssh("glos exit")[0] == 0
        if not (checks["found"] and checks["reads-ff"] and checks["logged"]):
            print("    %s: %r %r" % (tag, out.strip()[:300], re.findall(r"GLOS-(?:MIDI|DEV hidden|CMI)[^\n]*", lg)[:8]))
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["no-storm"] = "irq-storm" not in text and "GLOS-PANIC" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text) and hx_vecchk(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % (tag, "PASS" if not bad else "FAIL", " failed: " + " ".join(bad) if bad else ""), not bad


def crystal_off_case(profile, vcard, card):
    """[sound] crystal = off (docs/crystal-audio.md): with 86Box's CS4236B there, GLOS leaves the chip alone and has
    no sound card; `glos config set` takes the key's other values (the schema has it: before 2026-11-05 it didn't,
    and the driver read whatever its buffer held)."""
    tag = "%s-%s-crystal-off" % (profile, vcard)
    cfg = batfile("audio-%s/GLOS.CFG" % tag, ["; jobs.py audio, [sound] crystal = off", "[time]", "sntp = off",
                                              "[sound]", "crystal = off"])
    agent = Agent("audio-" + tag, profile, card, ["--card", vcard, "--sound", "cs4236b",
        "--file", cfg + "=/TEST/GLOS.CFG", "--cmd", "SERSAY HX-START audio", "--cmd", "VECCHK save",
        "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks = {"listen": agent.listening()}
    try:
        t0 = time.time()                        # (the line comes with GLOS.CFG, a moment after the network's; the
        while time.time() - t0 < 30 and not re.search(r"GLOS-SOUND crystal [^\n]*\n", agent.log()):     # whole line:
            time.sleep(0.5)                     # its first words alone were there at one look, 2026-11-19)
        checks["off"] = "GLOS-SOUND crystal off\n" in agent.log() and "GLOS-SOUND crystal wss=" not in agent.log()
        checks["no-card"] = " card=crystal " not in agent.ssh("glos audio")[1]
        checks["get"] = agent.ssh("glos config get sound crystal")[1].strip() == "off"
        checks["set"] = all(agent.ssh("glos config set sound crystal " + v)[0] == 0
                            for v in ("auto", "wss=534 irq=5 dma=1", "off"))
        checks["refused"] = agent.ssh("glos config set sound crystal " + "x" * 96)[0] != 0     # (too long)
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text) and hx_vecchk(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("audio-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


def crystal_wss_case(profile, vcard, card):
    """Crystal's automatic look and another maker's Windows Sound System card (86Box's "wss": an AD1848 at 530h,
    its codec at 534h where a Crystal part's is put): the codec answers, but no Crystal control port does, so the
    card is not taken for a Crystal part (it was, and played silence: docs/v1/phase-h.md's open fault, 2026-11-25),
    and GLOS has no card of Crystal's."""
    tag = "%s-%s-crystal-wss" % (profile, vcard)
    cfg = batfile("audio-%s/GLOS.CFG" % tag, ["; jobs.py audio, another maker's WSS card", "[time]", "sntp = off"])
    agent = Agent("audio-" + tag, profile, card, ["--card", vcard, "--sound", "wss",
        "--file", cfg + "=/TEST/GLOS.CFG", "--cmd", "SERSAY HX-START audio", "--cmd", "VECCHK save",
        "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks = {"listen": agent.listening()}
    try:
        t0 = time.time()
        while time.time() - t0 < 30 and not re.search(r"GLOS-SOUND crystal [^\n]*\n", agent.log()):
            time.sleep(0.5)
        checks["not-crystal"] = "GLOS-SOUND crystal none wss=534 reason=no-control-port\n" in agent.log() \
            and "GLOS-SOUND crystal wss=" not in agent.log()
        checks["no-card"] = " card=crystal " not in agent.ssh("glos audio")[1]
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text) and hx_vecchk(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("audio-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


# (machine, video card, network card, desktop): windowed DOS-GL (M8 step D)
GLWIN_CASES =[("bf6", "g200", "ne2kpci", "800x600x16"), ("bf6", "g400", "ne2kpci", "1024x768x16"),
               ("bf6", "g450", "ne2kpci", "1024x768x16")]


def glwin_case(profile, vcard, card, desk):
    """Windowed DOS-GL (M8 step D; DOS-GL's src/dgl/glos.c, kernel/gfx/gpu.c): DOS-GL's conformance programs
    (build/dosgl/conform, from DOSGL_DIR: make dosgl-inputs), the same EXEs, run full-screen on plain DOS (with
    DGL_WARP=0, as in a window) and then each in a window on a GLOS desktop, which it opens itself; every frame each
    writes (glReadPixels of its own buffer) identical between the two. Under GLOS each is an app with a window and its turns with the engine. Then
    a forced GL hang: TEXCUBE --hang keeps the engine in the middle of a frame until the watchdog ends it, and the
    next program draws right."""
    import time
    tag = "%s-%s" % (profile, vcard)
    src = os.path.join(ROOT, "build/dosgl/conform")
    tests = sorted(f for f in os.listdir(src) if re.match(r"T\d\d\.EXE$", f)) if os.path.isdir(src) else []
    if os.environ.get("GLWIN_TESTS"):            # e.g. GLWIN_TESTS=T01,T05
        tests = [t for t in tests if t[:-4] in os.environ["GLWIN_TESTS"].split(",")]
    files = []
    for t in tests:
        files += ["--file", "%s=/TEST/%s" % (os.path.join(src, t), t)]
    checks, info = {"tests": bool(tests)}, " tests=%d" % len(tests)
    texcube = os.path.join(ROOT, "build/dosgl/sdl/TEXCUBE.EXE")
    # Full-screen, on plain DOS, with the CPU's setup (DGL_WARP=0), as in a window, where DOS-GL never uses the
    # G400's WARP (its src/dgl/glos.c): the WARP draws some edges a little differently (t10, t28-t31).
    dos = []
    for t in tests:
        dos += ["--cmd", "C:\\TEST\\%s --noexit" % t]
    name = "glwin-dos-" + tag
    run(name, ["--machine", profile, "--card", vcard, "--timeout", "2400", "--idle", "240", "--pre", "SET DGL_WARP=0"]
        + files + ["--cmd", "SERSAY HX-START glwin"] + dos + ["--cmd", "SERSAY HX-DONE 0"])
    dos_log = open(os.path.join(ROOT, "out", name, "serial.log"), "rb").read().decode("latin-1") \
        if os.path.exists(os.path.join(ROOT, "out", name, "serial.log")) else ""
    checks["dos-ran"] = dos_log.count("HX-DONE 0") == len(tests) + 1
    # Windowed, on GLOS's desktop.
    agent = Agent("glwin-" + tag, profile, card, ["--card", vcard] + files + [
        "--file", texcube + "=/TEST/TEXCUBE.EXE", "--cmd", "SERSAY HX-START glwin", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "VECCHK check", "--cmd", "VMODE", "--cmd", "SERSAY HX-DONE 0"], timeout=3600)
    checks["listen"] = agent.listening()
    try:
        checks["on"] = agent.ssh("glos display on " + desk)[0] == 0
        t0 = time.time()
        while time.time() - t0 < 60 and not agent.ssh("glos display")[1].startswith("display on mode="):
            time.sleep(0.5)
        bad_rc = []
        for t in tests:
            rc, o, e = agent.ssh("C:\\TEST\\%s --noexit" % t, timeout=900)
            if rc != 0:
                bad_rc.append("%s:%d" % (t[:-4], rc))
        checks["windowed-ran"] = not bad_rc
        if bad_rc:
            print("    %s windowed: %s" % (tag, " ".join(bad_rc)))
        gpu = agent.ssh("glos display")[1]
        m = re.search(r"gpu owner=\S+ turns=(\d+)", gpu)
        checks["turns"] = bool(m) and int(m.group(1)) > len(tests)
        # A forced GL hang (the exit's fourth check): TEXCUBE begins a frame and never finishes it; the desktop
        # wants the engine (glos shot), the watchdog ends the program and resets the engine, and GL draws right
        # again after.
        mark = len(agent.log())
        h = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\TEXCUBE.EXE --frames 300 --hang --noexit"],
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        t0 = time.time()
        while time.time() - t0 < 300 and "HX-TEXCUBE hang" not in agent.log()[mark:]:
            time.sleep(1)
        time.sleep(2)
        subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=300)
        try:
            hrc = h.wait(timeout=300)
        except subprocess.TimeoutExpired:
            h.kill()
            hrc = None
        t = agent.log()[mark:]
        checks["hang-ended"] = hrc == 255 and "GLOS-GPU watchdog" in t and "reason=gpu-watchdog" in t
        if tests:
            again = agent.ssh("C:\\TEST\\%s --noexit" % tests[0], timeout=900)[0] == 0
            checks["after-hang"] = again
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["apps"] = text.count("GLOS-APP start id=") >= len(tests)
    checks["windowed-done"] = text.count("HX-DONE 0") >= len(tests) + 1
    # The frames: the same bytes.
    a_dir, b_dir = os.path.join(ROOT, "out", name, "files"), os.path.join(ROOT, "out", "glwin-" + tag, "files")
    frames = sorted(f for f in os.listdir(a_dir) if f.upper().endswith(".PPM")) if os.path.isdir(a_dir) else []
    differ = [f for f in frames if not os.path.exists(os.path.join(b_dir, f))
              or open(os.path.join(a_dir, f), "rb").read() != open(os.path.join(b_dir, f), "rb").read()]
    checks["frames"] = bool(frames) and not differ
    info += " frames=%d" % len(frames)
    if differ:
        print("    %s frames that differ: %s" % (tag, " ".join(differ)))
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_vecchk(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("glwin-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


# (machine, video card, network card, desktop): SDL3 windowed (M8 step F)
def sdlsess_case(profile, vcard, card):
    """SDL3 full-screen and GLOS's sound (API 2.5 with DOS-GL's SDL patch 0010; the virtual Sound Blaster,
    docs/v1/vsb.md): DOS-GL's SDL examples with SDL's vesa video driver (asked for by SDL_VIDEO_DRIVER on a
    Matrox desktop, where SDL would take a window; SDL's own choice on a card that is none), each a session.
    SDLINFO says SDL's audio driver is glos; SDLBEEP plays through GLOS's mixer as a program that is no app (its
    stream a session's), with no underrun by SDL's count or the mixer's, also with a main thread that yields once
    in 37 ms. Then the same SDLBEEP told to use SDL's Sound Blaster driver (SDL_AUDIO_DRIVER) plays through the
    virtual card, 16 bits at 44100 a second in auto-initialised blocks, with no underrun. 86Box's recording has
    the beeps."""
    import time
    tag = "%s-%s" % (profile, vcard)
    src = os.path.join(ROOT, "build/dosgl/sdl")
    env = ["env = SDL_VIDEO_DRIVER=vesa"] if vcard != "vbe" else []
    cfg = batfile("sdlsess-%s/GLOS.CFG" % tag, ["; jobs.py sdlwin, full-screen", "[time]", "sntp = off"]
                  + ["[program SDLINFO.EXE]"] + env + ["[program SDLBEEP.EXE]"] + env
                  + ["[program SDLBEEPS.EXE]"] + env + ["env = SDL_AUDIO_DRIVER=soundblaster"])
    checks, info = {"inputs": all(os.path.exists(os.path.join(src, e + ".EXE")) for e in ("SDLINFO", "SDLBEEP"))}, ""
    agent = Agent("sdlsess-" + tag, profile, card, ["--card", vcard, "--sound", "sb16", "--wav",
        "--pre", "SET BLASTER=A220 I5 D1 H5 T6", "--file", cfg + "=/TEST/GLOS.CFG",
        "--file", "%s=/TEST/SDLINFO.EXE" % os.path.join(src, "SDLINFO.EXE"),
        "--file", "%s=/TEST/SDLBEEP.EXE" % os.path.join(src, "SDLBEEP.EXE"),
        "--file", "%s=/TEST/SDLBEEPS.EXE" % os.path.join(src, "SDLBEEP.EXE"),
        "--cmd", "SERSAY HX-START sdlsess", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1200)
    checks["listen"] = agent.listening()
    try:
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0
        t0 = time.time()
        while time.time() - t0 < 60 and not agent.ssh("glos audio")[1].startswith("audio on "):
            time.sleep(0.5)
        m = len(agent.log())
        rc, o, _ = agent.ssh("C:\\TEST\\SDLINFO.EXE --noexit", timeout=120)
        d = re.search(r"drivers video=(\S+) audio=(\S+)", agent.log()[m:])
        checks["drivers"] = rc == 0 and bool(d) and d.group(1) == "vesa" and d.group(2) == "glos"
        if not checks["drivers"]:
            info += " info=%s" % (d.group(0) if d else "?")
        for what, exe, args in (("beep", "SDLBEEP", ""), ("busy", "SDLBEEP", " --busy 37"), ("blaster", "SDLBEEPS", "")):
            m = len(agent.log())
            rc, o, _ = agent.ssh("C:\\TEST\\%s.EXE%s --noexit" % (exe, args), timeout=180)
            t0 = time.time()                    # (the session's end and its lines come a moment after the answer)
            while time.time() - t0 < 20 and "GLOS-SESSION end" not in agent.log()[m:]:
                time.sleep(0.5)
            t = agent.log()[m:]
            lines = [l for l in t.split("\n") if l.startswith("HX-TEST")]
            u = re.search(r"HX-TEST underruns (\w+) (\d+) of (\d+)", t)
            good = rc == 0 and bool(u) and u.group(2) == "0" and int(u.group(3)) > 50 \
                and not any("FAIL" in l for l in lines) and "GLOS-APP start" not in t
            if what == "blaster":               # SDL's own driver, at the virtual card
                end = re.search(r"GLOS-VSB end starts=(\d+) irqs=(\d+) played=(\d+) peak=(\d+)", t)
                good = good and "GLOS-VSB play rate=44100 bits=16 channels=2 " in t and "GLOS-AUDIO open" not in t \
                    and bool(end) and int(end.group(2)) > 50 and int(end.group(3)) > 22050
            else:                               # GLOS's mixer, by a program that is no app
                c = re.findall(r"GLOS-AUDIO close app=0 stream=\d+ periods=(\d+) underruns=(\d+)", t)
                good = good and " session=1" in t and "GLOS-VSB play" not in t \
                    and max([int(p) for p, _ in c] or [0]) > 50 and all(x == "0" for _, x in c)   # (SDL's trial stream too)
            checks[what] = good
            info += " %s=%s" % (what, "%s/%s" % (u.group(2), u.group(3)) if u else "?")
            if not good:
                print("    sdlsess-%s %s: rc=%d %r" % (tag, what, rc, " | ".join(lines)[:400]))
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    wav = os.path.join(ROOT, "out", "sdlsess-" + tag, "audio.wav")
    checks["recorded"] = os.path.exists(wav) and wavcheck_run(
        [sys.executable, os.path.join(MGA, "tools/loopa/wavcheck.py"), wav_for_check(wav), "--tone", "440"],
        capture_output=True).returncode == 0
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-CRASH" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("sdlsess-" + tag, "PASS" if not bad else "FAIL", info,
                               " failed: " + " ".join(bad) if bad else ""), not bad


SDLWIN_CASES = [("bf6", "g450", "ne2kpci", "800x600x16"), ("bf6", "g200", "ne2kpci", "800x600x16")]


def sdlwin_case(profile, vcard, card, desk):
    """SDL3 windowed (M8 step F; DOS-GL's SDL patches 0008 and 0009, build/dosgl/sdl from DOSGL_DIR): DOS-GL's SDL
    examples on a GLOS desktop with the SB16 the mixer's. SDLINFO finds SDL's glos video and audio drivers; SDLKEYS
    gets the keys typed into its window; SDLBEEP plays through the mixer with no underrun, also with a main thread
    that yields once in 37 ms; SDLGL's 150th frame, drawn through SDL in a window, equals TEXCUBE's in a window and
    TEXCUBE's full-screen on plain DOS (DOS-GL's snapshots, DGL_SNAP in GLOS.CFG profiles); SDLGL makes a window in
    each size SDL lists; SDLCRASH dies and GLOS ends it, its stream and window gone, and the next program plays;
    DOS-GL's exit() inside a swap ends the app cleanly."""
    import time
    tag = "%s-%s" % (profile, vcard)
    src = os.path.join(ROOT, "build/dosgl/sdl")
    exes = ["SDLINFO", "SDLKEYS", "SDLBEEP", "SDLGL", "SDLCRASH", "TEXCUBE"]
    out = os.path.join(ROOT, "out", "sdlwin-" + tag)
    os.makedirs(out, exist_ok=True)
    files = []
    for e in exes:
        files += ["--file", "%s=/TEST/%s.EXE" % (os.path.join(src, e + ".EXE"), e)]
    files += ["--file", "%s=/TEST/SDLGLX.EXE" % os.path.join(src, "SDLGL.EXE")]
    cfg = os.path.join(ROOT, "out", "sdlwin-%s.cfg" % tag)        # (not in the run's own directory: run.py empties it)
    with open(cfg, "w") as f:
        f.write("[program SDLGL.EXE]\nenv = DGL_SNAP=150\nenv = DGL_STATS=1\n"
                "[program TEXCUBE.EXE]\nenv = DGL_SNAP=150\n"
                "[program SDLGLX.EXE]\nenv = DGL_EXIT_AFTER=30\n")
    checks, info = {"inputs": all(os.path.exists(os.path.join(src, e + ".EXE")) for e in exes)}, ""
    blaster = "SET BLASTER=A220 I5 D1 H5 T6"
    # TEXCUBE full-screen on plain DOS: the reference frame, with the CPU's setup (DGL_WARP=0), as in a window
    # (glwin_case).
    name = "sdlwin-dos-" + tag
    run(name, ["--machine", profile, "--card", vcard, "--timeout", "900", "--idle", "120",
               "--file", "%s=/TEST/TEXCUBE.EXE" % os.path.join(src, "TEXCUBE.EXE"), "--pre", "SET DGL_SNAP=150",
               "--pre", "SET DGL_WARP=0",
               "--cmd", "SERSAY HX-START sdlwin", "--cmd", "C:\\TEST\\TEXCUBE.EXE --frames 150 --noexit",
               "--cmd", "SERSAY HX-DONE 0"])
    ref = os.path.join(ROOT, "out", name, "files", "F00150.PPM")
    checks["reference"] = os.path.exists(ref)
    agent = Agent("sdlwin-" + tag, profile, card, ["--card", vcard, "--sound", "sb16", "--wav", "--pre", blaster,
        "--file", cfg + "=/TEST/GLOS.CFG"] + files + [
        "--cmd", "SERSAY HX-START sdlwin", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "VECCHK check", "--cmd", "SBCHK", "--cmd", "VMODE", "--cmd", "SERSAY HX-DONE 0"], timeout=3600)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    checks["listen"] = agent.listening()

    def start(cmd):
        return subprocess.Popen(agent.opts + ["glos@127.0.0.1", cmd], stdout=subprocess.PIPE, stderr=subprocess.PIPE)

    def since(mark):                            # the log from a point on
        return agent.log()[mark:]

    def fetch(remote, local):
        p = subprocess.run(["scp", "-q", "-P", str(agent.port)] + agent.opts[agent.opts.index("-o"):] +
                           ["glos@127.0.0.1:" + remote, local], capture_output=True, timeout=300)
        return p.returncode == 0 and os.path.exists(local)

    try:
        checks["on"] = agent.ssh("glos display on " + desk)[0] == 0
        t0 = time.time()
        while time.time() - t0 < 60 and not agent.ssh("glos audio")[1].startswith("audio on "):
            time.sleep(0.5)
        # info
        m = len(agent.log())
        rc, o, _ = agent.ssh("C:\\TEST\\SDLINFO.EXE --noexit")
        t = since(m)
        checks["info"] = rc == 0 and "drivers video=glos audio=glos" in t and "HX-TEST modes PASS" in t
        # keys
        m = len(agent.log())
        k = start("C:\\TEST\\SDLKEYS.EXE --noexit")
        t0 = time.time()
        while time.time() - t0 < 120 and "HX-TEST ready" not in since(m):
            time.sleep(0.5)
        time.sleep(1)
        for key in ("0x1C", "0x1E", "0x01"):
            agent.ssh("glos key " + key)
        k.wait(timeout=120)
        checks["keys"] = "HX-TEST escape PASS" in since(m)
        # beep, busy
        for what, args in (("beep", ""), ("busy", " --busy 37")):
            m = len(agent.log())
            rc, o, _ = agent.ssh("C:\\TEST\\SDLBEEP.EXE%s --noexit" % args)
            u = re.search(r"HX-TEST underruns (\w+) (\d+) of (\d+)", since(m))
            checks[what] = rc == 0 and bool(u) and u.group(1) == "PASS" and int(u.group(3)) > 0
            info += " %s=%s" % (what, "%s/%s" % (u.group(2), u.group(3)) if u else "?")
        # gl: TEXCUBE and SDLGL windowed, their 150th frames
        a, b = os.path.join(out, "texcube-150.ppm"), os.path.join(out, "sdlgl-150.ppm")
        rc1 = agent.ssh("C:\\TEST\\TEXCUBE.EXE --frames 150 --noexit", timeout=900)[0]
        got_a = fetch("/C/OUT/F00150.PPM", a)
        agent.ssh("del C:\\OUT\\F00150.PPM")
        m = len(agent.log())
        rc2 = agent.ssh("C:\\TEST\\SDLGL.EXE --frames 150 --noexit", timeout=900)[0]
        got_b = fetch("/C/OUT/F00150.PPM", b)
        hooks = re.findall(r"hooks=(\d+)", since(m))
        same = got_a and got_b and open(a, "rb").read() == open(b, "rb").read()
        checks["gl"] = rc1 == 0 and rc2 == 0 and same and bool(hooks) and int(hooks[-1]) > 0
        checks["gl-as-dos"] = same and os.path.exists(ref) and open(ref, "rb").read() == open(a, "rb").read()
        # modes
        m = len(agent.log())
        rc, o, _ = agent.ssh("C:\\TEST\\SDLGL.EXE --modes --noexit", timeout=900)
        mm = re.search(r"HX-TEST modes (\w+) (.*)", since(m))
        checks["modes"] = rc == 0 and bool(mm) and mm.group(1) == "PASS"
        info += " modes=%s" % (mm.group(2).strip() if mm else "?")
        # crash, then a program that plays
        m = len(agent.log())
        rc, o, _ = agent.ssh("C:\\TEST\\SDLCRASH.EXE --noexit", timeout=600)
        checks["crash-ended"] = "GLOS-APP" in since(m) and ("GLOS-CRASH" in since(m) or "reason=crash" in since(m)
                                                             or rc != 0)
        checks["crash-stream-gone"] = "stream " not in agent.ssh("glos audio")[1]
        m = len(agent.log())
        rc, o, _ = agent.ssh("C:\\TEST\\SDLBEEP.EXE --noexit")
        checks["after-crash"] = rc == 0 and "HX-TEST underruns PASS" in since(m)
        # exit() inside a swap
        m = len(agent.log())
        rc, o, _ = agent.ssh("C:\\TEST\\SDLGLX.EXE --frames 300 --noexit", timeout=600)
        checks["exit"] = "DGL-EXIT frames=30" in since(m) and "stream " not in agent.ssh("glos audio")[1]
        checks["desk-left"] = not re.search(r'"(sdlgl|sdlcrash|sdlkeys)"', agent.ssh("glos desk")[1])
        checks["glos-exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    wav = os.path.join(ROOT, "out", "sdlwin-" + tag, "audio.wav")
    checks["recorded"] = os.path.exists(wav) and wavcheck_run(
        [sys.executable, os.path.join(MGA, "tools/loopa/wavcheck.py"), wav_for_check(wav), "--tone", "440"],
        capture_output=True).returncode == 0
    checks["sb-stopped"] = hx_sbchk(text)
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_vecchk(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("sdlwin-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


# (machine, video card, network card, desktop): the games windowed (M8 step G)
GAMES_CASES = [("bf6", "g450", "ne2kpci", "800x600x16"), ("bf6", "g200", "ne2kpci", "800x600x16")]


def games_case(profile, vcard, card, desk):
    """The games windowed (M8 step G; build/games from FIFTHWHEEL_DIR and DOSGL_DIR: make games-inputs): Fifth Wheel
    (its source unchanged, built against DOS-GL with SDL's glos drivers) driving itself for 1800 fixed-step frames,
    and PrBoom-plus's GL timedemo of DOOM's demo 1, each first full-screen on plain DOS (the same EXEs) and then in a
    window on a GLOS desktop with the SB16 the mixer's: Fifth Wheel's frame hashes the same, PrBoom's gametics, game-
    state checksum and frame 200 the same, no GL call refused, and on GLOS no chunk underran (SDL patch 0005's count:
    GLOS: U of N chunks underran)."""
    import time
    tag = "%s-%s" % (profile, vcard)
    g = os.path.join(ROOT, "build/games")
    out = os.path.join(ROOT, "out", "games-" + tag)
    os.makedirs(out, exist_ok=True)
    blaster = "SET BLASTER=A220 I5 D1 H5 T6"
    fw_args = "-test -fixed -autopilot -frames 1800 -hash -noexit"
    doom = "D:\\DOOM\\PRBOOMP.EXE -iwad D:\\DOOM\\DOOM.WAD -vidmode gl -timedemo demo1 -dosbench C:\\OUT D1GL1 " \
           "-dbshot 200 -checksum C:\\OUT\\D1GL1.SUM"
    doom_files = ["--games-file", os.path.join(g, "games.json"), "--game", "doom",
                  "--file", os.path.join(g, "PRBOOMP.EXE") + "=D:/DOOM/PRBOOMP.EXE",
                  "--file", os.path.join(g, "PRBOOM.WAD") + "=D:/DOOM/PRBOOM.WAD"]
    checks, info = {"inputs": all(os.path.exists(os.path.join(g, f)) for f in
                                  ("FWHEEL.EXE", "WORLD.PAK", "PRBOOMP.EXE", "PRBOOM.WAD", "games.json"))}, ""

    def hashes(text):
        return [l for l in text.split("\n") if l.startswith("FW-HASH")]

    def underran(text, what):
        m = re.findall(r"%s: (\d+) of (\d+) chunks underran" % what, text)
        return (int(m[-1][0]), int(m[-1][1])) if m else None

    def final(path):                            # the checksum file's last digest
        return [l.split()[-1] for l in open(path, errors="replace") if l.strip()][-1] if os.path.exists(path) else None

    only = os.environ.get("GAMES_GAME", "")            # fw or doom: that one alone (investigations)
    fw_on, doom_on = only in ("", "fw"), only in ("", "doom")
    # Full-screen, on plain DOS, with the CPU's setup (DGL_WARP=0), as in a window (glwin_case). Both runs at 16 bits
    # (DGL_COLOR_BITS=16): PrBoom-plus asks for 32 (its own default, honoured since RetroGPU 69ff125), which a Matrox
    # gives full-screen since 177dcfb, while in a window on GLOS's 16-bit desktop it gets 16, so the frames differed
    # (gate 73, 2026-11-29; DOSBench pins its PrBoom runs the same way, DOS-GL's 8930eeb).
    name = "games-dos-" + tag
    run(name, ["--machine", profile, "--card", vcard, "--sound", "sb16", "--pre", blaster, "--mem", "64",
               "--timeout", "3600", "--idle", "300", "--file", os.path.join(g, "FWHEEL.EXE") + "=/TEST/FWHEEL.EXE",
               "--file", os.path.join(g, "WORLD.PAK") + "=/TEST/WORLD.PAK", "--pre", "SET DOOM_SERIAL=1",
               "--pre", "SET LFN=n", "--pre", "SET DGL_WARP=0", "--pre", "SET DGL_COLOR_BITS=16"] + doom_files
        + ["--cmd", "SERSAY HX-START games"]
        + (["--cmd", "C:\\TEST\\FWHEEL.EXE " + fw_args] if fw_on else []) + (["--cmd", doom] if doom_on else [])
        + ["--cmd", "SERSAY HX-DONE 0"])
    dos = open(os.path.join(ROOT, "out", name, "serial.log"), "rb").read().decode("latin-1").replace("\r", "") \
        if os.path.exists(os.path.join(ROOT, "out", name, "serial.log")) else ""
    dos_hashes = hashes(dos)
    if fw_on:
        checks["dos-fw"] = len(dos_hashes) >= 30
    if doom_on:
        checks["dos-doom"] = "DOOM-TIMED gametics=1710" in dos
    dos_sum = final(os.path.join(ROOT, "out", name, "files", "D1GL1.SUM"))
    dos_shot = os.path.join(ROOT, "out", name, "files", "LD1GL1.PPM")
    # Windowed, on GLOS.
    cfg = os.path.join(ROOT, "out", "games-%s.cfg" % tag)         # (not in the run's own directory: run.py empties it)
    with open(cfg, "w") as f:
        f.write("[program PRBOOMP.EXE]\nenv = DOOM_SERIAL=1\nenv = LFN=n\nenv = DGL_COLOR_BITS=16\n")
    agent = Agent("games-" + tag, profile, card, ["--card", vcard, "--sound", "sb16", "--pre", blaster, "--mem", "64",
        "--file", cfg + "=/TEST/GLOS.CFG", "--file", os.path.join(g, "FWHEEL.EXE") + "=/TEST/FWHEEL.EXE",
        "--file", os.path.join(g, "WORLD.PAK") + "=/TEST/WORLD.PAK"] + doom_files + [
        "--cmd", "SERSAY HX-START games", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "VECCHK check", "--cmd", "SBCHK", "--cmd", "VMODE", "--cmd", "SERSAY HX-DONE 0"], timeout=7200)
    checks["listen"] = agent.listening()

    def fetch(remote, local):
        p = subprocess.run(["scp", "-q", "-P", str(agent.port)] + agent.opts[agent.opts.index("-o"):] +
                           ["glos@127.0.0.1:" + remote, local], capture_output=True, timeout=300)
        return p.returncode == 0 and os.path.exists(local)

    try:
        checks["on"] = agent.ssh("glos display on " + desk)[0] == 0
        t0 = time.time()
        while time.time() - t0 < 60 and not agent.ssh("glos audio")[1].startswith("audio on "):
            time.sleep(0.5)
        m = len(agent.log())
        if fw_on:
            rc, o, _ = agent.ssh("C:\\TEST\\FWHEEL.EXE " + fw_args, timeout=3600)
            t = agent.log()[m:]
            u = underran(t, "GLOS")
            checks["fw-ran"] = rc == 0 and "GLOS-APP start" in t
            checks["fw-hashes"] = bool(dos_hashes) and hashes(t) == dos_hashes
            checks["fw-underruns"] = bool(u) and u[0] == 0 and u[1] > 0
            info += " fw-hashes=%d fw-under=%s" % (len(hashes(t)), "%d/%d" % u if u else "?")
        m = len(agent.log())
        rc, o, _ = agent.ssh(doom, timeout=3600) if doom_on else (0, "", "")
        t = agent.log()[m:]
        u = underran(t, "GLOS")
        if not doom_on:
            t = "DOOM-TIMED gametics=1710 GLOS-APP start"
            u = (0, 1)
        checks["doom-ran"] = "DOOM-TIMED gametics=1710" in t and "GLOS-APP start" in t
        checks["doom-underruns"] = bool(u) and u[0] == 0 and u[1] > 0
        checks["doom-gl"] = "DGL-STUB" not in t and "DGL-GLERR" not in t
        info += " doom-under=%s" % ("%d/%d" % u if u else "?")
        s = os.path.join(out, "D1GL1.SUM")
        checks["doom-checksum"] = not doom_on or fetch("/C/OUT/D1GL1.SUM", s) and dos_sum is not None and final(s) == dos_sum
        shot = os.path.join(out, "LD1GL1.PPM")
        checks["doom-frame"] = not doom_on or fetch("/C/OUT/LD1GL1.PPM", shot) and os.path.exists(dos_shot) \
            and open(shot, "rb").read() == open(dos_shot, "rb").read()
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["sb-stopped"] = hx_sbchk(text)
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_vecchk(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("games-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


# (machine, video card, network card, the DOS mouse driver unloaded before GLOS starts)
WIN_PHYS_CASES = [("bf6", "vbe", "ne2kpci", False), ("486dx2", "vbe", "ne2k", True)]


def win_phys_case(profile, vcard, card, unload):
    """The desktop's keyboard and mouse as the PC has them: 86Box's own keyboard and PS/2 mouse (Loop A's --keys),
    through the 8042. The desktop is there from the start (GLOS.CFG); an app with a window starts; the mouse
    moves the pointer into the window and its button is pressed there, a key is typed, and Alt-F4 closes it.
    With CuteMouse loaded the mouse is on as DOS's driver set it; with CuteMouse unloaded before GLOS starts
    nobody has it on, and the desktop turns it on for itself."""
    import time
    tag = "%s-%s" % (profile, "nodriver" if unload else "ctmouse")
    script = ("@GLOS-APP start id=1,5:mouse:-100:-70,6:mouse:-100:-70,8:mouse:0:0:1,9:mouse:0:0:0,10:0x1E,"
              "12:0x38:down,12.5:0x3E,13:0x38:up")
    agent = Agent("winphys-" + tag, profile, card, ["--card", vcard, "--mouse", "ps2", "--keys", script,
        "--file", batfile("winphys-%s/GLOS.CFG" % tag, ["[display]", "mode = 640x480x8"]) + "=/TEST/GLOS.CFG",
        "--file", "build/dj/WINTEST.EXE=/TEST/WINTEST.EXE",
        "--cmd", "SERSAY HX-START winphys"] + (["--cmd", "CTMOUSE /U"] if unload else []) + [
        "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "VECCHK check", "--cmd", "VMODE", "--cmd", "SERSAY HX-DONE 0"], timeout=1200)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    checks, info = {"listen": agent.listening()}, ""
    try:
        t0 = time.time()
        while time.time() - t0 < 60 and not agent.ssh("glos display")[1].startswith("display on mode="):
            time.sleep(0.5)
        checks["desktop"] = agent.ssh("glos display")[1].startswith("display on mode=")
        p = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\WINTEST.EXE show A 300 40 40 200 120"],
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        o, _ = p.communicate(timeout=600)
        o = o.decode("latin-1").replace("\r", "")
        m = re.search(r"^EV A mouse (-?\d+),(-?\d+) buttons=1 button=1 down=1$", o, re.M)
        checks["closed"] = p.returncode == 40 and "WIN-OK A closed" in o
        # (from the middle of the screen by -200, -140: 79, 40 in the client area, if a count is a pixel)
        checks["mouse"] = bool(m) and abs(int(m.group(1)) - 79) <= 40 and abs(int(m.group(2)) - 40) <= 40 \
            and bool(re.search(r"^EV A mouse -?\d+,-?\d+ buttons=0 button=1 down=0$", o, re.M))
        checks["key"] = "EV A key 01E ch=97 down=1 mods=0" in o and "EV A key 01E ch=0 down=0 mods=0" in o
        if m:
            info = " pressed at %s,%s" % m.groups()
        if not all(checks.values()):
            print("    %s: rc=%s out=%r" % (tag, p.returncode, o[-700:]))
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["started"] = "GLOS-APP start id=1" in text
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text) and hx_vecchk(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("winphys-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


APPS_CASES = [("bf6", "ne2kpci"), ("486dx2", "ne2k")]


def apps_run(profile, boot):
    """GLOS.EXE /RUN with a program that becomes an app: GLOS stays until the app ends, and leaves with its
    exit code."""
    tag = "%s-%s" % (profile, boot)
    args = ["--machine", profile, "--boot-cfg", boot, "--file", "build/dj/APPTEST.EXE=/TEST/APPTEST.EXE"] + GLOS_FILES
    for c in ["SERSAY HX-START apps", "VECCHK save", "C:\\TEST\\GLOS.EXE /RUN C:\\TEST\\APPTEST.EXE run R 2",
              "VECCHK check", "SERSAY HX-DONE 0"]:
        args += ["--cmd", c]
    st, serial = run("apps-run-" + tag, args)
    checks = {"status": st == "PASS", "app": "GLOS-APP start id=1 prog=APPTEST.EXE" in serial,
              "end": bool(re.search(r"GLOS-APP end id=1 prog=APPTEST.EXE code=57 how=0", serial)),
              "exit": run_code(serial) == 57, "vectors": hx_vecchk(serial),
              # (natively /RUN is START /WAIT's, which waits for the app to its end: its code, as hosted)
              "no-panic": "GLOS-PANIC" not in serial}
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("apps-run-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


def api_case(profile, boot):
    """API 2.0's conformance (tests/api/apitest.c, grown each step of phase B): GLOS.EXE /RUN APITEST.EXE: the
    calls any program may make before INIT, then, an app, every case of each area built so far. Every case
    ok, the app's end with code 0, GLOS's with it, the vectors as they were."""
    tag = "%s-%s" % (profile, boot)
    # (step 7: a folder of 2,000 files made and listed; a scratch disk, the second, for the sectors written)
    args = ["--machine", profile, "--boot-cfg", boot, "--scratch-hdd", "16", "--timeout", "1500",
            "--file", "build/dj/APITEST.EXE=/TEST/APITEST.EXE"] + GLOS_FILES
    for c in ["SERSAY HX-START api", "VECCHK save", "C:\\TEST\\GLOS.EXE /RUN C:\\TEST\\APITEST.EXE many 2000",
              "VECCHK check", "SERSAY HX-DONE 0"]:
        args += ["--cmd", c]
    st, serial = run("api-" + tag, args)
    cases = re.findall(r"HX-APITEST case=(\S+) ok=(\d)(.*)", serial)
    done = re.search(r"HX-APITEST done pass=(\d+) fail=(\d+)", serial)
    bad_cases = [c + w.rstrip() for c, k, w in cases if k != "1"]
    checks = {"status": st == "PASS", "done": bool(done) and done.group(2) == "0", "cases": len(cases) >= 148,
              "app": bool(re.search(r"GLOS-APP start id=1 prog=APITEST.EXE", serial)),
              "end": bool(re.search(r"GLOS-APP end id=1 prog=APITEST.EXE code=0 ", serial)),
              "exit": "GLOS-EXIT code=0" in serial, "vectors": hx_vecchk(serial),
              "no-panic": "GLOS-PANIC" not in serial and "GLOS-CRASH" not in serial}
    bad = [k for k, v in checks.items() if not v]
    info = " cases=%d" % len(cases) + (" failed-cases=" + ",".join(bad_cases) if bad_cases else "")
    return "  %-22s %s%s" % ("api-" + tag, "PASS" if not bad else "FAIL",
                             info + ("" if not bad else " failed: " + " ".join(bad))), not bad


LFN = os.path.join(os.environ.get("MGA_CACHE", os.path.expanduser("~/.cache/mga-glide")), "glos", "doslfn")


def api_lfn_case(profile, boot):
    """Long file names through FS (APITEST lfn; phase B step 7): DOSLFN 0.41f (FreeDOS's package, pinned) loaded
    before GLOS, as a user's own boot would have it. GLOS passes DOS's long-name calls through: the drive says it
    has them; a folder and files made by their long names are listed with both names, and by their 8.3 names
    when asked; INFO takes long paths; a watch of the long-named folder is told of a file made there. DOSLFN
    stays resident under GLOS and after it (its interrupts hooked after GLOS's are passed on when GLOS leaves).
    Natively the same checks are of GLOS's own DOS's long names: DOSLFN is the AUTOEXEC's still, and GLOS's DOS
    doesn't run it ("long names are built into GLOS")."""
    tag = "%s-%s" % (profile, boot)
    # Natively the long names are GLOS's own DOS's, and DOSLFN is the user's AUTOEXEC's as before: GLOS's DOS doesn't
    # run it (EXEC says they are built in: kernel/ndos/dos21.c). (Run above GLOS's DOS, it took them over, making them
    # from sectors read by INT 21h 7305h, which GLOS's DOS doesn't do: every long-name call failed, 2026-11-29.)
    args = ["--machine", profile, "--boot-cfg", boot, "--file", "build/dj/APITEST.EXE=/TEST/APITEST.EXE",
            "--file", os.path.join(LFN, "DOSLFN.COM") + "=/TEST/DOSLFN.COM",
            "--file", os.path.join(LFN, "CP437UNI.TBL") + "=/TEST/CP437UNI.TBL"] + GLOS_FILES
    for c in ["SERSAY HX-START apilfn", "C:\\TEST\\DOSLFN.COM", "VECCHK save",
              "C:\\TEST\\GLOS.EXE /RUN C:\\TEST\\APITEST.EXE lfn", "VECCHK check", "SERSAY HX-DONE 0"]:
        args += ["--cmd", c]
    st, serial = run("apilfn-" + tag, args)
    cases = re.findall(r"HX-APITEST case=(\S+) ok=(\d)(.*)", serial)
    done = re.search(r"HX-APITEST done pass=(\d+) fail=(\d+)", serial)
    bad_cases = [c + w.rstrip() for c, k, w in cases if k != "1"]
    checks = {"status": st == "PASS", "done": bool(done) and done.group(2) == "0", "cases": len(cases) == 5,
              "end": bool(re.search(r"GLOS-APP end id=1 prog=APITEST.EXE code=0 ", serial)),
              "exit": "GLOS-EXIT code=0" in serial, "vectors": hx_vecchk(serial),
              "no-panic": "GLOS-PANIC" not in serial and "GLOS-CRASH" not in serial}
    bad = [k for k, v in checks.items() if not v]
    info = " cases=%d" % len(cases) + (" failed-cases=" + ";".join(bad_cases) if bad_cases else "")
    return "  %-22s %s%s" % ("apilfn-" + tag, "PASS" if not bad else "FAIL",
                             info + ("" if not bad else " failed: " + " ".join(bad))), not bad


def api_win_case(profile, vcard, card):
    """API 2.0's windows under the user's hands (APITEST win; phase B step 2): the app's window on the real screen,
    and each thing done to it told as an event: a key; a press and release in its client area; its left edge
    dragged (a new size); its maximise box (the work area, the state) and again (back); Alt-F9 (minimised, the
    focus lost) and its task-bar button (back, the focus); its close box. The app closes its window and ends."""
    import time
    tag = "%s-%s" % (profile, vcard)
    agent = Agent("apiwin-" + tag, profile, card, ["--card", vcard, "--file", "build/dj/APITEST.EXE=/TEST/APITEST.EXE",
        "--cmd", "SERSAY HX-START apiwin", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1200)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    checks, info, p = {"listen": agent.listening()}, "", None
    B, T = 1, 18                                # the look's border and title bar (kernel/wm/wm.c)

    def desk():
        text = agent.ssh("glos desk")[1].replace("\r", "")
        m = re.search(r"focus=(\d+) pointer=(-?\d+),(-?\d+)", text)
        d = {"focus": int(m.group(1)) if m else -1, "ptr": (int(m.group(2)), int(m.group(3))) if m else (0, 0), "win": None}
        w = re.search(r'^window (\d+) (\w+)(?: (\w+))? at (-?\d+),(-?\d+) (\d+)x(\d+) "APITEST W"$', text, re.M)
        if w:
            d["win"] = (int(w.group(4)), int(w.group(5)), int(w.group(6)), int(w.group(7)), w.group(2) == "shown")
            d["id"] = int(w.group(1))
            d["hung"] = w.group(3) == "hung"
        return d

    def until(test, limit=30):
        t0 = time.time()
        d = desk()
        while not test(d) and time.time() - t0 < limit:
            time.sleep(0.3)
            d = desk()
        return test(d)

    def at(*want):
        return lambda d: d["win"] == want

    def point(x, y):
        px, py = desk()["ptr"]
        agent.ssh("glos mouse %d %d" % (x - px, y - py))

    def click(x, y):
        point(x, y)
        agent.ssh("glos mouse 0 0 1")
        agent.ssh("glos mouse 0 0 0")

    try:
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0
        p = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\APITEST.EXE win"], stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE)
        checks["up"] = until(lambda d: d["win"] == (40, 40, 200, 120, True) and d["focus"] == d.get("id"))
        agent.ssh("glos key 0x1E")
        click(40 + B + 50, 40 + B + T + B + 30)
        # INPUT (step 3): a double click; raw keys (no text); the mouse captured (a press far outside is the
        # window's, and moves no focus) and let go; a pad plugged in, changed, taken out (glos joy pad=).
        point(40 + B + 80, 40 + B + T + B + 50)         # (elsewhere: not a third press of the click above)
        agent.ssh("glos key mouse:0:0:1,mouse:0:0:0,mouse:0:0:1,mouse:0:0:0")
        agent.ssh("glos key 0x13")              # r: raw
        agent.ssh("glos key 0x1E")
        agent.ssh("glos key 0x13")              # r: not raw
        agent.ssh("glos key 0x2E")              # c: captured
        click(500, 300)
        checks["capture-focus"] = until(lambda d: d["focus"] == d.get("id"), 5)
        agent.ssh("glos key 0x2E")              # c: let go
        agent.ssh("glos joy pad=0,128,128,128,128,0")
        agent.ssh("glos joy pad=0,255,128,128,128,1")
        agent.ssh("glos joy pad=0,off")
        point(40 - 2, 100)                      # its left edge, from just outside the frame
        agent.ssh("glos mouse 0 0 1")
        agent.ssh("glos mouse -20 0")
        agent.ssh("glos mouse 0 0 0")
        checks["edge"] = until(at(20, 40, 220, 120, True))
        click(20 + 220 + B - 9 - 18, 40 + B + 9)        # its maximise box
        checks["max"] = until(at(0, 0, 638, 439, True))
        click(638 + B - 9 - 18, B + 9)
        checks["back"] = until(at(20, 40, 220, 120, True))
        agent.ssh("glos key 0x38:down,0x43,0x38:up")    # Alt-F9
        checks["min"] = until(at(20, 40, 220, 120, False))
        click(62 + 10, 470)                             # its button on the task bar
        checks["unmin"] = until(lambda d: d["win"] == (20, 40, 220, 120, True) and d["focus"] == d.get("id"))
        agent.ssh("glos key 0:0x23,0.3:0x1E")             # h: the app takes no event for 14 seconds, while one (a) waits
                                                        # for it: "not answering", then answering. (One command: with two,
                                                        # a slow second one left less than the 3 seconds the flag is up)
        def logged(word, limit):                # (the kernel's log says it: the desktop's listing, asked for over
            t0 = time.time()                    # SSH, was too slow to catch it on a busy host)
            while time.time() - t0 < limit and word not in agent.log():
                time.sleep(0.5)
            return word in agent.log()
        checks["hung"] = logged(" not-answering", 30)
        checks["answering"] = logged(" answering", 150) and until(lambda d: d["win"] is not None and not d.get("hung"), 30)
        click(20 + 220 + B - 9, 40 + B + 9)             # its close box
        o, e = p.communicate(timeout=120)
        out = o.decode("latin-1").replace("\r", "").split("\n")
        want = ["EV focus 1", "EV key 01E ch=97 down=1 mods=0", "EV text 97", "EV key 01E ch=0 down=0 mods=0",
                "EV mouse 50,30 buttons=1 button=1 down=1 clicks=1", "EV mouse 50,30 buttons=0 button=1 down=0",
                "EV mouse 80,50 buttons=1 button=1 down=1 clicks=1", "EV mouse 80,50 buttons=0 button=1 down=0",
                "EV mouse 80,50 buttons=1 button=1 down=1 clicks=2", "EV mouse 80,50 buttons=0 button=1 down=0",
                "EV text 114", "EV raw 1 r=0", "EV key 01E ch=97 down=1 mods=0", "EV key 01E ch=0 down=0 mods=0",
                "EV key 013 ch=114 down=1 mods=0", "EV raw 0 r=0", "EV text 99", "EV capture 1 r=0",
                "EV mouse %d,%d buttons=1 button=1 down=1 clicks=1" % (500 - 41, 300 - 60),
                "EV mouse %d,%d buttons=0 button=1 down=0" % (500 - 41, 300 - 60), "EV capture 0 r=0",
                "EV pad 0 present=1 lx=0 buttons=0 changed=0", "EV pad 0 present=1 lx=127 buttons=1 changed=1",
                "EV pad 0 present=0 lx=0 buttons=0 changed=1", "EV size 220x120",
                "EV size 638x439", "EV state 3", "EV size 220x120", "EV state 1", "EV state 2", "EV focus 0", "EV state 1",
                "EV focus 1", "EV key 023 ch=104 down=1 mods=0", "EV woke", "EV key 01E ch=97 down=1 mods=0", "EV close",
                "WIN-OK closed"]
        k = 0
        for line in out:                        # each wanted line, in this order (others may lie between)
            if k < len(want) and line == want[k]:
                k += 1
        texts = [l for l in out if l.startswith("EV text")]
        checks["events"] = p.returncode == 40 and k == len(want)
        checks["texts"] = texts == ["EV text 97", "EV text 114", "EV text 99", "EV text 99", "EV text 104", "EV text 97"]
        if not checks["texts"]:
            info += " texts=%r" % texts
        if not checks["events"]:
            info += " rc=%s got %d of %d: %r" % (p.returncode, k, len(want), out[-24:])
        p = None
        checks["gone"] = until(lambda d: d["win"] is None)
        agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        info += " timeout"
    finally:
        if p:
            p.kill()
    text = agent.wait()
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("apiwin-" + tag, "PASS" if not bad else "FAIL", info + (" failed: " + " ".join(bad) if bad else "")), not bad


def api_set_case(profile, vcard, card):
    """API 2.0's settings, theme, region and saver as they change (APITEST set; phase B step 5), under the agent:
    the app sets and unsets settings itself (s); a watched section's change made over ssh is told (and one of a
    section it doesn't watch is not); the theme changed to dark and back, told to the app and drawn by the
    desktop; the region's clock; the saver: after its wait without input (glos idle +SECONDS pretends the time),
    ended by a key that the app never sees, not started while the app holds an AWAKE handle (a), started and
    ended by hand; then the screen's power off after its further wait where the card can, and on again."""
    import time
    tag = "%s-%s" % (profile, vcard)
    agent = Agent("apiset-" + tag, profile, card, ["--card", vcard, "--file", "build/dj/APITEST.EXE=/TEST/APITEST.EXE",
        "--cmd", "SERSAY HX-START apiset", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1200)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    checks, info, p, out = {"listen": agent.listening()}, "", None, []

    def said(word, limit=60):                   # a line the app wrote (all it has written is kept in `out`)
        import select
        t0 = time.time()
        while time.time() - t0 < limit:
            if any(l == word or (word.endswith("*") and l.startswith(word[:-1])) for l in out):
                return True
            if select.select([p.stdout], [], [], 0.5)[0]:
                data = os.read(p.stdout.fileno(), 4096).decode("latin-1").replace("\r", "")
                if not data:
                    return False
                said.rest += data
                *lines, said.rest = said.rest.split("\n")
                out.extend(lines)
        return False
    said.rest = ""

    def idle(arg=""):
        m = re.search(r"saver=(\w+) wait=(\d+) power=(\d+) awake=(\d+) screen=(\w+)", agent.ssh("glos idle" + arg)[1])
        return m.groups() if m else ()

    def saver(want, limit=20):
        t0 = time.time()
        while time.time() - t0 < limit and idle()[:1] != (want,):
            time.sleep(0.3)
        return idle()[:1] == (want,)

    try:
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0
        p = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\APITEST.EXE set"], stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE)
        checks["watch"] = said("SET watch r=0", 240)
        t0 = time.time()                        # (its window, with the keyboard)
        while time.time() - t0 < 30 and '"APITEST S"' not in agent.ssh("glos desk")[1]:
            time.sleep(0.3)
        agent.ssh("glos key 0x1F")              # s: the app's own sets and unsets
        checks["app-sets"] = said("SET ok=1") and said("SET refused r=10 why=*")
        # A watched section's change, and one of a section it doesn't watch.
        checks["theme-set"] = agent.ssh("glos config set desktop theme dark")[0] == 0
        checks["theme-told"] = said("EV setting desktop theme") and said("EV theme dark flags=1 face=333333 desk=000033")
        # [desktop] colour (2026-11-26): the theme's desktop colour replaced, told as a theme change; refused if
        # not a colour; the theme's own again when unset.
        checks["colour-set"] = agent.ssh("glos config set desktop colour 204060")[0] == 0
        checks["colour-told"] = said("EV setting desktop colour") and said("EV theme dark flags=1 face=333333 desk=204060")
        checks["colour-bad"] = agent.ssh("glos config set desktop colour 20406")[0] != 0
        agent.ssh("glos config unset desktop colour")
        checks["colour-back"] = said("EV theme dark flags=1 face=333333 desk=000033")
        agent.ssh("glos config set input pointer_speed 2")
        agent.ssh("glos config set desktop snap off")
        checks["snap-told"] = said("EV setting desktop snap")
        checks["unwatched"] = not any(l.startswith("EV setting input") for l in out)
        agent.ssh("glos config unset input pointer_speed")
        agent.ssh("glos config unset desktop snap")
        agent.ssh("glos config unset desktop theme")
        checks["theme-back"] = said("EV theme slate flags=0 face=cccccc desk=666666")
        checks["theme-bad"] = agent.ssh("glos config set desktop theme pink")[0] != 0
        agent.ssh("glos config set region clock 12")
        agent.ssh("glos config set region date dd/mm/yyyy")
        agent.ssh("glos config set region decimal comma")
        checks["region-told"] = said("EV setting region clock") and said("EV region date=1/ clock12=1 decimal=, thousands=44 first=1 cp=0")
        for k in ("clock", "date", "decimal"):
            agent.ssh("glos config unset region " + k)
        checks["region-back"] = said("EV region date=0- clock12=0 decimal=. thousands=44 first=1 cp=0")
        # The saver: after its wait; ended by a key nobody sees; kept off by an AWAKE handle; by hand.
        checks["idle-off"] = idle()[:2] == ("off", "0")
        agent.ssh("glos config set saver wait 1")
        checks["not-yet"] = idle(" +30")[:2] == ("off", "60")
        agent.ssh("glos idle +40")
        checks["saver-on"] = saver("on") and said("EV saver 1")
        n = len(out)
        agent.ssh("glos key 0x30")              # b: it ends the saver, and is nobody's
        checks["saver-off"] = saver("off") and said("EV saver 0")
        agent.ssh("glos key 0x2E")              # c: the app's
        checks["key-after"] = said("EV key 02E down=1")
        checks["key-used-up"] = not any(l.startswith("EV key 030") for l in out[n:])
        agent.ssh("glos key 0x1E")              # a: an AWAKE handle
        checks["awake"] = said("EV awake 1 r=1")
        agent.ssh("glos idle +200")
        time.sleep(2)
        checks["awake-holds"] = idle()[:1] == ("off",) and idle()[3:4] == ("1",)
        agent.ssh("glos key 0x1E")
        checks["awake-closed"] = said("EV awake 0 r=0")
        agent.ssh("glos idle +200")
        checks["saver-again"] = saver("on")
        checks["wake"] = agent.ssh("glos idle wake")[0] == 0 and saver("off")
        time.sleep(3)                           # (ended by hand, it stays off: its wait starts again)
        checks["stays-off"] = idle()[:1] == ("off",)
        checks["by-hand"] = agent.ssh("glos idle saver")[0] == 0 and saver("on")
        # The screen's power: off [saver] power minutes after the saver came on, where the card can; on with its end.
        agent.ssh("glos config set saver power 1")
        agent.ssh("glos idle +90")
        t0, m = time.time(), None
        while time.time() - t0 < 30 and not m:  # (the line whole: the twenty-second gate read it when half of it
            m = re.search(r"GLOS-DISPLAY power can=(\w+)\r?\n", agent.log())    # was there, and then found no value)
            if not m:
                time.sleep(0.5)
        can = int(m.group(1), 16) if m else -1
        info += " power-can=%x" % can if m else " power-can=?"
        time.sleep(2)
        checks["screen-off"] = bool(m) and idle()[4:5] == (("off",) if can & 8 else ("on",))
        agent.ssh("glos key 0x2E")
        checks["screen-on"] = saver("off") and idle()[4:5] == ("on",)
        agent.ssh("glos config unset saver power")
        agent.ssh("glos config unset saver wait")
        checks["wait-off"] = idle()[1:2] == ("0",)
        agent.ssh("glos key 0x10")              # q
        checks["end"] = said("SET-OK end") and p.wait(timeout=120) == 41
        p = None
        agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        info += " timeout"
    finally:
        if p:
            p.kill()
    text = agent.wait()
    checks["drawn"] = "GLOS-DESK theme=dark" in text and "GLOS-DESK theme=slate" in text
    checks["saver-log"] = text.count("GLOS-IDLE saver on") == 3 and text.count("GLOS-IDLE saver off") == 3
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text
    bad = [k for k, v in checks.items() if not v]
    if bad:
        info += " last=%r" % out[-12:]
    return "  %-22s %s%s" % ("apiset-" + tag, "PASS" if not bad else "FAIL", info + (" failed: " + " ".join(bad) if bad else "")), not bad


def api_dnd_case(profile, vcard, card):
    """API 2.0's drag and drop and its clipboard between apps (APITEST dnd; phase B step 6), under the agent: two
    APITESTs with a window each. A press in A's window starts a drag of A's text with a picture; moved over B it
    is told to B (enter, over), which answers copy in its left half and move in its right; dropped there, B
    reads the text and A is told the effect. A drag dropped on the bare desktop, and one given up with Esc, do
    nothing and tell the source so. The clipboard: A puts text and ends; B reads it after; the agent's glos clip
    reads and writes the same clipboard."""
    import select
    import time
    tag = "%s-%s" % (profile, vcard)
    agent = Agent("apidnd-" + tag, profile, card, ["--card", vcard, "--file", "build/dj/APITEST.EXE=/TEST/APITEST.EXE",
        "--cmd", "SERSAY HX-START apidnd", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1200)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    checks, info, procs = {"listen": agent.listening()}, "", {}
    B, T = 1, 18                                # the look's border and title bar
    AX, BX, Y = 40, 300, 60                     # the windows' corners
    CY = Y + B + T + B                          # their client areas' top

    class App:
        def __init__(self, name, x):
            self.p = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\APITEST.EXE dnd %s %d" % (name, x)],
                                      stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            self.out, self.rest, self.name = [], "", name

        def said(self, word, limit=60, after=0):
            word = "DND %s %s" % (self.name, word)
            t0 = time.time()
            while time.time() - t0 < limit:
                if any(l == word or (word.endswith("*") and l.startswith(word[:-1])) for l in self.out[after:]):
                    return True
                if select.select([self.p.stdout], [], [], 0.5)[0]:
                    data = os.read(self.p.stdout.fileno(), 4096).decode("latin-1").replace("\r", "")
                    if not data:
                        return False
                    self.rest += data
                    *lines, self.rest = self.rest.split("\n")
                    self.out.extend(lines)
            return False

    def desk():
        return agent.ssh("glos desk")[1].replace("\r", "")

    def point(x, y):
        m = re.search(r"pointer=(-?\d+),(-?\d+)", desk())
        px, py = int(m.group(1)), int(m.group(2))
        agent.ssh("glos mouse %d %d" % (x - px, y - py))

    def press():
        agent.ssh("glos mouse 0 0 1")

    def release():
        agent.ssh("glos mouse 0 0 0")

    try:
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0
        a = procs["a"] = App("A", AX)
        checks["a-up"] = a.said("target r=0", 240)
        b = procs["b"] = App("B", BX)
        checks["b-up"] = b.said("target r=0", 240)
        t0 = time.time()
        while time.time() - t0 < 30 and not ('"APITEST A"' in desk() and '"APITEST B"' in desk()):
            time.sleep(0.3)
        # A's text dragged to B's right half and dropped: moved.
        point(AX + B + 30, CY + 40)
        press()
        checks["drag"] = a.said("drag r=0") and a.said("enter at=30,40 allowed=3 formats=1:1 answer=0")
        checks["picture"] = bool(re.search(r'^window \d+ shown bare at \d+,\d+ 18x14 ""$', desk(), re.M))
        agent.ssh("glos mouse 130 0")
        agent.ssh("glos mouse 130 0")           # (over B's left half now: client 30,40)
        checks["leave-a"] = a.said("leave overs=*")
        checks["enter-b"] = b.said("enter at=30,40 allowed=3 formats=1:1 answer=0")
        agent.ssh("glos mouse 35 0")
        agent.ssh("glos mouse 35 0")            # (its right half: it answers move)
        release()
        checks["drop"] = b.said("drop at=100,40 effect=2 overs=1 text=from A got=6 close=0")
        checks["done"] = a.said("done effect=2")
        checks["picture-gone"] = not re.search(r'^window \d+ shown bare at \d+,\d+ 18x14 ""$', desk(), re.M)
        # B's text dropped on the bare desktop: nothing done. (B is a target itself: the drag enters it first.)
        nb = len(b.out)
        point(BX + B + 20, CY + 20)
        press()
        checks["drag-b"] = b.said("drag r=0", after=nb) and b.said("enter at=20,20 allowed=3 formats=1:1 answer=0", after=nb)
        point(560, 400)
        checks["leave-b"] = b.said("leave overs=*", after=nb)
        release()
        checks["nowhere"] = b.said("done effect=0", after=nb)
        # A's text over B, given up with Esc; the button's release afterwards is nobody's.
        na, nb = len(a.out), len(b.out)
        point(AX + B + 30, CY + 40)
        press()
        checks["drag-again"] = a.said("drag r=0", after=na)
        agent.ssh("glos mouse 130 0")
        agent.ssh("glos mouse 130 0")
        checks["enter-again"] = b.said("enter at=30,40 allowed=3 formats=1:1 answer=0", after=nb)
        agent.ssh("glos key 0x01")              # Esc
        checks["given-up"] = b.said("leave overs=*", after=nb) and a.said("done effect=0", after=na)
        release()
        point(560, 400)
        # The clipboard: A puts and ends; B reads it after; the agent reads and writes the same clipboard.
        point(AX + 60, Y + B + 9)               # A's title bar: the keyboard is A's
        press()
        release()
        agent.ssh("glos key 0x19")              # p
        checks["put"] = a.said("put r=0") and a.said("clip-changed") and b.said("clip-changed")
        agent.ssh("glos key 0x10")              # q
        checks["a-ended"] = a.said("end") and a.p.wait(timeout=120) == 42
        checks["agent-reads"] = agent.ssh("glos clip")[1] == "clip A"
        point(BX + 60, Y + B + 9)               # B's title bar
        press()
        release()
        agent.ssh("glos key 0x22")              # g
        checks["after-end"] = b.said("got r=0 text=clip A")
        nb = len(b.out)
        checks["agent-writes"] = agent.ssh("glos clip from-the-agent")[0] == 0 and b.said("clip-changed", after=nb)
        agent.ssh("glos key 0x22")
        checks["agent-text"] = b.said("got r=0 text=from-the-agent", after=nb)
        agent.ssh("glos key 0x10")
        checks["b-ended"] = b.said("end") and b.p.wait(timeout=120) == 42
        checks["no-stray"] = not any("button-up" in l for l in a.out + b.out)
        if not all(checks.values()):
            info += " A=%r B=%r" % (a.out[-10:], b.out[-10:])
        procs = {}
        agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        info += " timeout"
    finally:
        for x in procs.values():
            x.p.kill()
    text = agent.wait()
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("apidnd-" + tag, "PASS" if not bad else "FAIL", info + (" failed: " + " ".join(bad) if bad else "")), not bad


def api_shell_case(profile, vcard, card):
    """API 2.0's SHELL under the user's hands (APITEST shell; phase B step 8), under the agent. An APITEST from
    another folder is not GLOS's own: it may not be the shell, nor give the keyboard to another's window; one from
    GLOS's folder may. Each has an icon in the tray. The shell's icon: a press, two presses (a double click), its
    tooltip after the pointer has rested on it, the right button (its menu asked for: the test's next
    notification). Notifications: the second of two actions pressed, the one action of the next, one whose time
    runs out, one pressed away. The shell's events: the launcher (the Windows key, GLOS's mark), another app's
    window not answering and answering again, the task list (Ctrl-Alt-Del), at which it ends. At glos exit the
    apps that are left are asked to end (GLOS_EV_END), and do."""
    import select
    import time
    tag = "%s-%s" % (profile, vcard)
    agent = Agent("apishell-" + tag, profile, card, ["--card", vcard, "--file", "build/dj/APITEST.EXE=/TEST/APITEST.EXE",
        "--file", "build/dj/APITEST.EXE=/OTHER/APITEST.EXE",
        "--cmd", "SERSAY HX-START apishell", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1200)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    checks, info, procs = {"listen": agent.listening()}, "", {}

    class App:
        def __init__(self, command):
            self.p = subprocess.Popen(agent.opts + ["glos@127.0.0.1", command], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            self.out, self.rest = [], ""

        def said(self, word, limit=60, after=0):
            word = "SHELL " + word
            t0 = time.time()
            while time.time() - t0 < limit:
                for l in self.out[after:]:
                    if l == word or (word.endswith("*") and l.startswith(word[:-1])):
                        return l
                if select.select([self.p.stdout], [], [], 0.5)[0]:
                    data = os.read(self.p.stdout.fileno(), 4096).decode("latin-1").replace("\r", "")
                    if not data:
                        return None
                    self.rest += data
                    *lines, self.rest = self.rest.split("\n")
                    self.out.extend(lines)
            return None

    def desk():
        return agent.ssh("glos desk")[1].replace("\r", "")

    def bare():                                 # the desktop's own small windows: a tooltip, a notification
        return [tuple(int(v) for v in m) for m in
                re.findall(r'^window \d+ shown bare at (-?\d+),(-?\d+) (\d+)x(\d+) ""$', desk(), re.M)]

    def bare_when(test, limit=20):
        t0 = time.time()
        while time.time() - t0 < limit:
            b = bare()
            if test(b):
                return b
            time.sleep(0.3)
        return None

    def point(x, y):
        m = re.search(r"pointer=(-?\d+),(-?\d+)", desk())
        agent.ssh("glos mouse %d %d" % (x - int(m.group(1)), y - int(m.group(2))))

    def click(x, y, button=1):
        point(x, y)
        agent.ssh("glos key 0:mouse:0:0:%d,0.05:mouse:0:0:0" % button)

    try:
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0
        checks["double"] = agent.ssh("glos config set input double_click 1000")[0] == 0
        # What SHELL keeps and starts: kinds of file, verbs, OPEN, the recent documents, entries, the schedule.
        checks["store"] = agent.ssh("C:\\TEST\\APITEST.EXE store", timeout=900)[0] == 0
        other = procs["other"] = App("C:\\OTHER\\APITEST.EXE shell")
        checks["not-own"] = bool(other.said("ready shell=19 focus=19 tray=*", 240))
        a = procs["a"] = App("C:\\TEST\\APITEST.EXE shell")
        ready = a.said("ready shell=0 focus=3 tray=*", 240)
        checks["own"] = bool(ready)
        tx, ty, tw, th = [int(v) for v in re.search(r"tray=(-?\d+),(-?\d+),(\d+),(\d+)", ready or "tray=0,0,0,0").groups()]
        # (The tray has GLOS's own icons too, phase D: the network's here. The apps' two are found in glos desk's
        # lines, and a press on one of GLOS's would open its menu.)
        icons = re.findall(r'^tray \d+ (app|own) at (-?\d+),(-?\d+) "', desk(), re.M)
        mine = [(int(x), int(y)) for kind, x, y in icons if kind == "app"]
        checks["two-icons"] = len(mine) == 2 and tw == 20 * len(icons) and all(tx <= x < tx + tw for x, y in mine)
        # Which of the two icons is the shell's: the one whose press it hears of.
        slot = None
        for k, (x, y) in enumerate(mine):
            click(x + 8, ty + th // 2)
            if a.said("tray what=1 mine=1 at=*", 5):
                slot = k
                break
        checks["press"] = slot is not None
        ix, iy = (mine[slot][0] if slot is not None else tx + 2) + 8, ty + th // 2
        checks["others"] = bool(other.said("tray what=1 mine=1 at=*", 5)) == (slot == 1)
        time.sleep(1.5)                         # (the next press is no double click's second)
        na = len(a.out)
        agent.ssh("glos key 0:mouse:0:0:1,0.05:mouse:0:0:0,0.2:mouse:0:0:1,0.25:mouse:0:0:0")
        checks["double-click"] = bool(a.said("tray what=1 mine=1 at=*", 10, na)) and bool(a.said("tray what=2 mine=1 at=*", 10, na))
        # Its tooltip, once the pointer has rested there; gone when it leaves.
        point(300, 200)
        checks["no-tip"] = bare_when(lambda b: not b) is not None
        point(ix, iy)
        tip = bare_when(lambda b: len(b) == 1)
        checks["tip"] = bool(tip) and tip[0][1] + tip[0][3] <= ty and tip[0][3] < 24 and abs(tip[0][0] + tip[0][2] // 2 - ix) < 60
        point(300, 200)
        checks["tip-gone"] = bare_when(lambda b: not b) is not None

        def note(number):                       # the right button on the icon: the test's next notification
            click(ix, iy, 2)
            ok = bool(a.said("note %d r=0" % number, 10))
            point(300, 200)                     # (the tooltip is not in the way)
            b = bare_when(lambda b: len(b) == 1 and b[0][2] == 240)
            return b[0] if ok and b else None

        # Two actions: the second pressed (the rightmost, at the bottom).
        n = note(1)
        checks["note-1"] = bool(n) and n[0] + n[2] <= 640 and n[1] + n[3] <= ty and n[0] > 320
        if n:
            click(n[0] + n[2] - 14, n[1] + n[3] - 14)
        checks["action-2"] = bool(a.said("notify what=2 mine=1", 10)) and bare_when(lambda b: not b) is not None
        # One action: pressed.
        n = note(2)
        checks["note-2"] = bool(n)
        if n:
            click(n[0] + n[2] - 14, n[1] + n[3] - 14)
        checks["action-1"] = bool(a.said("notify what=1 mine=1", 10))
        # Its time runs out.
        n = note(3)
        checks["note-3"] = bool(n)
        checks["timeout"] = bool(a.said("notify what=4 mine=1", 15)) and bare_when(lambda b: not b) is not None
        # Pressed away.
        n = note(4)
        checks["note-4"] = bool(n)
        if n:
            click(n[0] + 60, n[1] + 14)
        na = len(a.out)
        checks["dismissed"] = bool(a.said("notify what=3 mine=1", 10))
        # The launcher: the Windows key, GLOS's mark.
        agent.ssh("glos key 0x15B")
        checks["launch-key"] = bool(a.said("shell what=1 at=0,%d window=0 app=0" % ty, 10, na))
        na = len(a.out)
        click(5, ty + 8)
        checks["launch-mark"] = bool(a.said("shell what=1 at=0,%d window=0 app=0" % ty, 10, na))
        # Another app's window not answering, and answering again.
        w = procs["w"] = App("C:\\TEST\\APITEST.EXE win")
        t0 = time.time()
        while time.time() - t0 < 240:           # (its window up, and the keyboard its: the keys below are for it)
            d = desk()
            m = re.search(r'^window (\d+) shown\b.* "APITEST W"$', d, re.M)
            f = re.search(r"focus=(\d+)", d)
            if m and f and m.group(1) == f.group(1):
                break
            time.sleep(0.5)
        checks["w-up"] = time.time() - t0 < 240
        agent.ssh("glos key 0:0x23,0.3:0x1E")     # h: it takes no event for 14 seconds, while one (a) waits for it
        hung = a.said("shell what=3 at=0,0 window=*", 30)
        checks["hung"] = bool(hung)
        # (9 seconds of the guest's time on: a loaded host runs it several times slower, so the wait is long)
        checks["answers"] = bool(hung) and bool(a.said(hung.replace("what=3", "what=4")[6:], 150))
        agent.ssh("glos key 0x38:down,0x3E,0x38:up")
        w.p.wait(timeout=120)
        # The task list: the shell's, which ends at it.
        agent.ssh("glos key 0x1D:down,0.05:0x38:down,0.1:0x153,0.25:0x38:up,0.3:0x1D:up")
        checks["tasks"] = bool(a.said("shell what=2 at=*", 10)) and bool(a.said("end", 10)) and a.p.wait(timeout=120) == 42
        # With the shell gone another may be it; the one left is asked to end with GLOS.
        again = procs["again"] = App("C:\\TEST\\APITEST.EXE shell")
        checks["shell-again"] = bool(again.said("ready shell=0 focus=3 tray=*", 240))
        if not all(checks.values()):
            info += " A=%r OTHER=%r" % (a.out[-12:], other.out[-6:])
        agent.ssh("glos exit")                  # (the apps left are asked to end: they say so and leave)
        ended = [bool(other.said("end", 60)), bool(again.said("end", 60))]
        codes = []
        for x in (other, again):
            try:
                codes.append(x.p.wait(timeout=120))
            except subprocess.TimeoutExpired:
                codes.append(None)
        checks["ended"] = all(ended) and codes == [42, 42]
        if not checks["ended"]:                 # (seen now and then on devserver's 486: which of them, and what came)
            info += " ended=%r codes=%r other=%r again=%r err=%r" % (ended, codes, other.out[-3:] + [other.rest], again.out[-3:] + [again.rest],
                                                                    [x.p.stderr.read()[-120:] for x in (other, again) if x.p.poll() is not None])
        procs = {}
    except subprocess.TimeoutExpired:
        info += " timeout"
    finally:
        for x in procs.values():
            x.p.kill()
    text = agent.wait()
    cases = re.findall(r"HX-APITEST case=(\S+) ok=(\d)(.*)", text)
    checks["store-cases"] = len(cases) >= 21 and all(k == "1" for c, k, w in cases)
    if not checks["store-cases"]:
        info += " cases=%d failed-cases=%s" % (len(cases), ";".join(c + w.rstrip() for c, k, w in cases if k != "1"))
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("apishell-" + tag, "PASS" if not bad else "FAIL", info + (" failed: " + " ".join(bad) if bad else "")), not bad


def api_job_case(profile, vcard, card):
    """API 2.0's JOB (APITEST job; phase B step 9), under the agent with the desktop on: programs run for the app
    (JOBTOOL): arguments, folder and environment; the two outputs apart and the exit code; the standard input
    written by the app, a line and a character at a time; Ctrl+C and Ctrl+Break half way through a long run; one
    ended; one waiting behind another; one that isn't there; one that is nobody's; one in the app's window, typed
    to. Every case ok."""
    tag = "%s-%s" % (profile, vcard)
    agent = Agent("apijob-" + tag, profile, card, ["--card", vcard, "--file", "build/dj/APITEST.EXE=/TEST/APITEST.EXE",
        "--file", "build/dj/JOBTOOL.EXE=/TEST/JOBTOOL.EXE",
        "--cmd", "SERSAY HX-START apijob", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1500)
    checks, info = {"listen": agent.listening()}, ""
    try:
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0
        checks["run"] = agent.ssh("C:\\TEST\\APITEST.EXE job", timeout=900)[0] == 0
        agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        info += " timeout"
    text = agent.wait()
    cases = re.findall(r"HX-APITEST case=(\S+) ok=(\d)(.*)", text)
    checks["cases"] = len(cases) >= 24 and all(k == "1" for c, k, w in cases)    # (5 of them 2.1's shell as a job)
    if not checks["cases"]:
        info += " cases=%d failed-cases=%s" % (len(cases), ";".join(c + w.rstrip() for c, k, w in cases if k != "1"))
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("apijob-" + tag, "PASS" if not bad else "FAIL", info + (" failed: " + " ".join(bad) if bad else "")), not bad


def api_audio_case(profile, vcard, card, sound="sb16"):
    """API 2.0's AUDIO (APITEST audio; phase B step 10), under the agent with the desktop on and a sound card (an
    SB16, or a Crystal chip GLOS sets up): a stream out played at its rate with nothing short; its volume, balance,
    mute and pause seen in its level and position; told when it runs low; the master halved and muted; a second
    stream beside it and the mixer's list; the chip's channels and input; the devices. Every case ok."""
    crystal = sound != "sb16"
    tag = "%s-%s" % (profile, vcard) + ("-" + sound if crystal else "")
    agent = Agent("apiaudio-" + tag, profile, card, ["--card", vcard, "--sound", sound]
        + ([] if crystal else ["--pre", "SET BLASTER=A220 I5 D1 H5 T6"]) + [
        "--file", "build/dj/APITEST.EXE=/TEST/APITEST.EXE",
        "--cmd", "SERSAY HX-START apiaudio", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1500)
    checks, info = {"listen": agent.listening()}, ""
    try:
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0
        # First a program that is not an app (API 2.5, APITEST sndsess): its stream plays beside the desktop, and
        # on when it takes the PC's own screen (the card was the session's alone until then); closed and opened
        # anew there; left open at its end, which GLOS closes. Then the app's cases: the desktop's mixer plays
        # again after such a session as it did before one.
        checks["sess-run"] = agent.ssh("C:\\TEST\\APITEST.EXE sndsess", timeout=300)[0] == 0
        log = agent.log().split("APITEST.EXE sndsess")[-1]
        checks["sess-logged"] = "GLOS-AUDIO session psp=" in log and " session=1" in log and "GLOS-APP start" not in log
        checks["sess-closed"] = len(re.findall(r"GLOS-AUDIO close app=0 stream=", log)) == 2
        checks["run"] = agent.ssh("C:\\TEST\\APITEST.EXE audio", timeout=900)[0] == 0
        cfg = agent.ssh("type C:\\TEST\\GLOS.CFG")[1].replace("\r", "")       # (the master is kept there: as the test left it)
        checks["kept"] = "volume = 50" not in cfg and "mute = on" not in cfg
        agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        info += " timeout"
    text = agent.wait()
    cases = re.findall(r"HX-APITEST case=(\S+) ok=(\d)(.*)", text)
    checks["cases"] = len(cases) >= 14 + 8 and all(k == "1" for c, k, w in cases)
    checks["sess-cases"] = {"sess-open", "sess-plays", "sess-full-plays", "sess-volume", "sess-close", "sess-again",
                            "sess-again-plays"} <= {c for c, k, w in cases if k == "1"}
    checks["recorded"] = ("GLOS-SOUND record " if crystal else "GLOS-SB record ") in text
    if not checks["cases"]:
        info += " cases=%d failed-cases=%s" % (len(cases), ";".join(c + w.rstrip() for c, k, w in cases if k != "1"))
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("apiaudio-" + tag, "PASS" if not bad else "FAIL", info + (" failed: " + " ".join(bad) if bad else "")), not bad


def api_cap_case(profile, vcard, card):
    """API 2.0's CAPTURE (APITEST cap; phase B step 12), under the agent with the desktop on and another app's
    window on it: APITEST runs a child as its job, sees its window's picture, types a key and presses the mouse
    in it and sees what it did, and is refused the other app's window. Its PNG of the child's window is the
    same picture as that part of glos shot's (to the 16-bit screen's precision). Every case ok."""
    import time
    BORDER, TITLE = 1, 18                       # the look's sizes (kernel/wm/wm.c)
    tag = "%s-%s" % (profile, vcard)
    agent = Agent("apicap-" + tag, profile, card, ["--card", vcard, "--file", "build/dj/APITEST.EXE=/TEST/APITEST.EXE",
        "--cmd", "SERSAY HX-START apicap", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1500)
    checks, info, p, other = {"listen": agent.listening()}, "", None, None
    out = os.path.join(ROOT, "out", agent.proc.run_name)    # (LOOPA_SUFFIX's too)

    def desk():
        return agent.ssh("glos desk")[1].replace("\r", "")

    try:
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0
        other = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\APITEST.EXE win"],
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        t0 = time.time()
        while time.time() - t0 < 240 and '"APITEST W"' not in desk():
            time.sleep(1)
        checks["other-up"] = '"APITEST W"' in desk()
        p = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\APITEST.EXE cap"],
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        t0, m = time.time(), None
        while time.time() - t0 < 600 and not m and p.poll() is None:
            m = re.search(r"HX-APITEST cap-shot window=(\d+)", agent.log())
            time.sleep(0.5)
        checks["png-made"] = bool(m)
        if m:                                   # the screen now, and the child's window on it
            d = re.search(r'^window %s shown\b.* at (-?\d+),(-?\d+) (\d+)x(\d+) "CAPCHILD"$' % m.group(1), desk(), re.M)
            pointer = re.search(r"pointer=(-?\d+),(-?\d+)", desk())
            if pointer:                         # (the pointer out of the picture)
                agent.ssh("glos mouse %d %d" % (600 - int(pointer.group(1)), 440 - int(pointer.group(2))))
            shot = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=180)
            open(os.path.join(out, "shot.png"), "wb").write(shot.stdout)
            got = os.path.join(out, "CAP.PNG")
            batch = os.path.join(out, "batch")
            open(batch, "w").write("get /C/TEST/CAP.PNG %s\n" % got)
            subprocess.run(["sftp", "-P", str(agent.port)] + agent.base[3:] + ["-i", agent.key, "-b", batch, "glos@127.0.0.1"],
                           capture_output=True, timeout=300)
            cap = png_rgb(open(got, "rb").read()) if os.path.exists(got) else None
            scr = png_rgb(shot.stdout)
            checks["png"] = bool(cap) and cap[:2] == (120, 80)
            same = False
            if d and cap and scr and cap[:2] == (120, 80):
                x0, y0 = int(d.group(1)) + BORDER, int(d.group(2)) + 2 * BORDER + TITLE    # (the bar, and its edge)
                worst = 0
                for y in range(80):
                    a = cap[2][y * 360:(y + 1) * 360]
                    b = scr[2][((y0 + y) * scr[0] + x0) * 3:((y0 + y) * scr[0] + x0 + 120) * 3]
                    worst = max([worst] + [abs(u - v) for u, v in zip(a, b)]) if len(b) == 360 else 255
                same = worst <= 8
                info += " worst=%d" % worst
            checks["as-the-screen"] = same
        checks["run"] = p.wait(timeout=600) == 0
        agent.ssh("glos exit")                  # (the other app is asked to end with GLOS)
        try:
            other.wait(timeout=120)
        except subprocess.TimeoutExpired:
            other.kill()
    except (subprocess.TimeoutExpired, OSError) as e:
        info += " %s" % type(e).__name__
        for q in (p, other):
            if q and q.poll() is None:
                q.kill()
    text = agent.wait()
    cases = re.findall(r"HX-APITEST case=(\S+) ok=(\d)(.*)", text)
    checks["cases"] = len(cases) >= 8 and all(k == "1" for c, k, w in cases)
    if not checks["cases"]:
        info += " cases=%d failed-cases=%s" % (len(cases), ";".join(c + w.rstrip() for c, k, w in cases if k != "1"))
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text and "GLOS-WARN" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("apicap-" + tag, "PASS" if not bad else "FAIL", info + (" failed: " + " ".join(bad) if bad else "")), not bad


def api_sec_case(profile, vcard, card):
    """API 2.0's SECRETS (APITEST sec; phase B step 13), under the agent, over three starts of GLOS. First:
    secrets put, got, replaced and removed, what is refused; the file is written, and has nothing of them in the
    clear. Second: they are still there; a copy of APITEST outside GLOS's folder is refused the shared one until
    `glos secrets allow`, and again after `deny`; a master password is set. Third: the store is locked: with no
    desktop the app is refused; with one, GLOS's dialog asks: Esc refuses, a wrong password asks again, the right
    one opens the store and the app has its secret. The password taken away, it is the PC's key again."""
    import time
    tag = "%s-%s" % (profile, vcard)
    agent = Agent("apisec-" + tag, profile, card, ["--card", vcard, "--file", "build/dj/APITEST.EXE=/TEST/APITEST.EXE",
        "--file", "build/dj/APITEST.EXE=/OTHER/APITEST.EXE",
        "--cmd", "SERSAY HX-START apisec", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-AGAIN",
        "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-THIRD", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "SERSAY HX-DONE 0"], timeout=1800)
    checks, info = {"listen": agent.listening()}, ""
    out = os.path.join(ROOT, "out", agent.proc.run_name)    # (LOOPA_SUFFIX's too)
    app = "C:\\TEST\\APITEST.EXE sec "

    def ran(mode, where=app):
        return agent.ssh(where + mode, timeout=300)[0] == 0

    def stat():
        return agent.ssh("glos secrets")[1].replace("\r", "")

    def logged(word, limit=60):
        t0 = time.time()
        while time.time() - t0 < limit and word not in agent.log():
            time.sleep(0.5)
        return word in agent.log()

    def case(name, limit=120):                  # APITEST's line for a case, once it has said it
        t0 = time.time()
        while time.time() - t0 < limit:
            # (whole lines alone: the log is read as the PC writes it, and a line caught half written, right
            # after the line before it was waited for, was taken for the answer: apisec-486dx2 "right" failed
            # two runs in four, 2026-11-14, with the unlock done in six seconds)
            m = re.findall(r"HX-APITEST case=%s ok=(\d)([^\r\n]*)\r?\n" % name, agent.log())
            if len(m) > case.seen.get(name, 0):
                case.seen[name] = len(m)
                return m[-1][0] + m[-1][1].rstrip()
            time.sleep(0.5)
        return ""
    case.seen = {}

    try:
        t0 = time.time()                        # (the store opens a moment after GLOS starts: "secrets none" until
        while time.time() - t0 < 60 and stat().startswith("secrets none"):     # then; a loaded devserver took
            time.sleep(0.5)                     # longer than the first ask, and every call after it was refused,
                                                # apisec-bf6-g200, 2026-11-17)
        checks["none-yet"] = stat().startswith("secrets open key=pc secrets=0 ")
        checks["first"] = ran("first")
        checks["written"] = logged("GLOS-SECRETS written secrets=2")
        got = os.path.join(out, "SECRETS.DAT")
        batch = os.path.join(out, "batch")
        open(batch, "w").write("get /C/TEST/SECRETS.DAT %s\nget /C/TEST/KEYS/SECRETS.KEY %s.key\n" % (got, got))
        subprocess.run(["sftp", "-P", str(agent.port)] + agent.base[3:] + ["-i", agent.key, "-b", batch, "glos@127.0.0.1"],
                       capture_output=True, timeout=300)
        data = open(got, "rb").read() if os.path.exists(got) else b""
        checks["scrambled"] = data[:8] == b"GLOSSEC1" and len(data) > 60 and b"across a restart" not in data \
            and b"keep-me" not in data and b"APITEST" not in data and os.path.exists(got + ".key") \
            and os.path.getsize(got + ".key") == 32
        agent.ssh("glos exit")
        checks["again"] = agent.listening(after="HX-AGAIN")
        checks["loaded"] = logged("GLOS-SECRETS loaded secrets=2")
        checks["second"] = ran("second")
        other = "C:\\OTHER\\APITEST.EXE sec "
        ran("shared", other)                    # a program that isn't GLOS's own: the shared one by leave only
        first = case("sec-shared")
        checks["shared-refused"] = first.startswith("0 r=19 ") and first.endswith(" own=0")
        checks["allow"] = agent.ssh("glos secrets allow APITEST.EXE wifi")[0] == 0 and " grants=1 " in stat()
        ran("shared", other)
        checks["shared-allowed"] = case("sec-shared").startswith("1 r=0 value=shared-value")
        checks["deny"] = agent.ssh("glos secrets deny APITEST.EXE wifi")[0] == 0 and " grants=0 " in stat()
        ran("shared", other)
        checks["shared-denied"] = case("sec-shared").startswith("0 r=19 ")
        ran("store")                            # (phase D) the store itself: open, no master password yet
        checks["store-open"] = case("sec-store").startswith("1 r=0 state=1 password=0")
        ran("store-pw", other)                  # its password's change is not for another's program to ask
        checks["store-other"] = case("sec-store-pw").startswith("1 r=19 ")
        n = agent.log().count("GLOS-SECRETS written")
        rc, o, _ = agent.ssh("glos secrets password - sesame")
        checks["password"] = rc == 0 and "secrets open key=password " in o and logged("GLOS-SECRETS password set rounds=")
        t0 = time.time()                        # (the file under its new key before GLOS leaves)
        while time.time() - t0 < 60 and agent.log().count("GLOS-SECRETS written") <= n:
            time.sleep(0.5)
        checks["rewritten"] = agent.log().count("GLOS-SECRETS written") > n
        agent.ssh("glos exit")
        checks["third"] = agent.listening(after="HX-THIRD")
        checks["locked"] = logged("GLOS-SECRETS locked") and stat().startswith("secrets locked key=password ")
        ran("get")                              # no desktop: nobody to ask
        checks["no-desk"] = case("sec-get").startswith("0 r=19 ")
        ran("store")
        checks["store-locked"] = case("sec-store").startswith("1 r=0 state=2 password=1")
        rc, o, _ = agent.ssh("glos secrets unlock nope")
        checks["wrong-ssh"] = rc == 1 and "wrong password" in o and stat().startswith("secrets locked ")
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0

        def asks():                             # the app run, and GLOS's dialog up
            p = subprocess.Popen(agent.opts + ["glos@127.0.0.1", app + "get"], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            t0 = time.time()
            while time.time() - t0 < 120 and '"Secrets"' not in agent.ssh("glos desk")[1]:
                time.sleep(0.5)
            return p

        p = asks()
        checks["dialog"] = '"Secrets"' in agent.ssh("glos desk")[1]
        agent.ssh("glos key 0x01")              # Esc: not now
        checks["esc"] = case("sec-get").startswith("0 r=19 ")
        p.wait(timeout=120)
        checks["dialog-gone"] = '"Secrets"' not in agent.ssh("glos desk")[1]
        p = asks()
        n = agent.log().count("GLOS-SECRETS unlock wrong")     # (one already: the ssh's, above)
        agent.ssh("glos type wrong\\n")
        t0 = time.time()                        # (the key is made of the password first: seconds on a 486, more
        while time.time() - t0 < 180 and agent.log().count("GLOS-SECRETS unlock wrong") <= n:  # on a busy host)
            time.sleep(0.5)
        checks["wrong"] = agent.log().count("GLOS-SECRETS unlock wrong") > n and '"Secrets"' in agent.ssh("glos desk")[1]
        agent.ssh("glos type sesame\\n")
        checks["right"] = logged("GLOS-SECRETS unlock ok", 180) and case("sec-get").startswith("1 r=0 value=across a restart")
        p.wait(timeout=120)
        checks["open"] = stat().startswith("secrets open key=password ") and '"Secrets"' not in agent.ssh("glos desk")[1]
        ran("get")                              # open for the rest of this run: nothing asked
        checks["no-more-asked"] = case("sec-get").startswith("1 r=0 ")
        rc, o, _ = agent.ssh("glos secrets password nope -")
        rc2, o2, _ = agent.ssh("glos secrets password sesame -")
        checks["password-off"] = rc == 1 and rc2 == 0 and "secrets open key=pc " in o2
        ran("clean")
        agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        info += " timeout"
    text = agent.wait()
    # (the password is in the log only where the test itself typed it: glos type's own command line)
    checks["no-password-in-log"] = not any("sesame" in l and 'exec="glos type ' not in l for l in text.split("\n"))
    if not all(checks.values()):
        info += " " + " | ".join(re.findall(r"HX-APITEST case=sec-\S+ ok=0.*", text))[:300]
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text and "GLOS-WARN" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("apisec-" + tag, "PASS" if not bad else "FAIL", info + (" failed: " + " ".join(bad) if bad else "")), not bad


def api_dbg_case(profile, vcard, card):
    """API 2.0's DEBUG (APITEST dbg; phase B step 12), under the agent with the desktop on: APITEST is a small
    debugger, by gdb's remote protocol over its channel: GDBME run stopped at its start, the debugger's own files
    written and read meanwhile, a breakpoint at main, a step, its counter read and set, run to its end (it says
    2001); then a program that becomes an app, interrupted as an app and let go. Every case ok."""
    tag = "%s-%s" % (profile, vcard)
    sym = dict((l.split()[2], int(l.split()[0], 16)) for l in open(os.path.join(ROOT, "build/dj/GDBME.sym"))
               if len(l.split()) == 3)
    agent = Agent("apidbg-" + tag, profile, card, ["--card", vcard, "--file", "build/dj/APITEST.EXE=/TEST/APITEST.EXE",
        "--file", "build/dj/GDBME.EXE=/TEST/GDBME.EXE",
        "--cmd", "SERSAY HX-START apidbg", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1500)
    checks, info = {"listen": agent.listening()}, ""
    try:
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0
        checks["run"] = agent.ssh("C:\\TEST\\APITEST.EXE dbg %x %x" % (sym["_main"], sym["_counter"]), timeout=900)[0] == 0
        agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        info += " timeout"
    text = agent.wait()
    cases = re.findall(r"HX-APITEST case=(\S+) ok=(\d)(.*)", text)
    checks["cases"] = len(cases) >= 7 and all(k == "1" for c, k, w in cases)
    if not checks["cases"]:
        info += " cases=%d failed-cases=%s" % (len(cases), ";".join(c + w.rstrip() for c, k, w in cases if k != "1"))
    checks["said"] = "HX-GDBME counter=2001" in text
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text and "GLOS-WARN" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("apidbg-" + tag, "PASS" if not bad else "FAIL", info + (" failed: " + " ".join(bad) if bad else "")), not bad


def api_net_case(profile, vcard, card):
    """API 2.0's NET (APITEST net; phase B step 11), under the agent: the network's state; a name; a connection
    out to an echo server on the host, 100,000 bytes through it; what is refused; events. Then APITEST listens on
    a port that SLiRP forwards from the host: the host connects, a line goes each way, 200,000 bytes come back
    as sent until the host closes its side; two connections at once are taken in the order they came; one that
    nobody takes is dropped when the port is closed. 2.9: the PC's own ports from the PC itself, at 127.0.0.1 and
    at its own address (50,000 bytes there and back by each, inside APITEST), and a port of its programs alone
    (GLOS_NETF_LOCAL): reached at 127.0.0.1, refused at the PC's own address, and nobody's for the host, which
    tries it through a second forward. Every case ok, and no connection left in the kernel's table."""
    import socket
    import threading
    import time
    tag = "%s-%s" % (profile, card)
    echo, closed, fwd, fwd2 = EchoServer(), free_port(), free_port(), free_port()
    agent = Agent("apinet-" + tag, profile, card, ["--card", vcard, "--net-fwd", "%d:7777" % fwd,
        "--net-fwd", "%d:7778" % fwd2,
        "--file", "build/dj/APITEST.EXE=/TEST/APITEST.EXE",
        "--cmd", "SERSAY HX-START apinet", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1500)
    checks, info, p = {"listen": agent.listening()}, "", None

    def said(word, limit=300):                  # a line of APITEST's on COM1: the host's turn
        t0 = time.time()
        while time.time() - t0 < limit and word not in agent.log() and (p is None or p.poll() is None):
            time.sleep(0.5)
        return word in agent.log()

    def dial():
        c = socket.create_connection(("127.0.0.1", fwd), timeout=60)
        c.settimeout(180)
        return c

    def read(c, n=None):                        # n bytes, or all there is until the other end closes
        got = b""
        try:
            while n is None or len(got) < n:
                d = c.recv(65536 if n is None else n - len(got))
                if not d:
                    break
                got += d
        except (socket.timeout, ConnectionResetError):
            pass
        return got

    try:
        p = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\APITEST.EXE net 10.0.2.2 %d %d 7777"
                                           % (echo.port, closed)], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        checks["listening"] = said("HX-APITEST net-listening", 600)
        c = dial()
        c.sendall(b"hello GLOS\n")
        checks["hello"] = read(c, 11) == b"hello host\n"
        data = bytes((i * 13 + (i >> 7)) & 255 for i in range(200000))

        def send():
            try:
                c.sendall(data)
                c.shutdown(socket.SHUT_WR)
            except OSError:
                pass
        threading.Thread(target=send, daemon=True).start()
        back = read(c)
        checks["echoed"] = back == data
        if not checks["echoed"]:
            info += " echoed=%d" % len(back)
        c.close()
        checks["two-asked"] = said("HX-APITEST net-two")
        a = dial()
        a.sendall(b"A")
        time.sleep(1)
        b = dial()
        b.sendall(b"B")
        ra, rb = read(a, 1), read(b, 1)
        checks["two"] = ra == b"1" and rb == b"2"
        a.close()
        b.close()
        checks["last-asked"] = said("HX-APITEST net-last")
        d = dial()
        d.sendall(b"Z")
        d.settimeout(60)
        try:
            checks["dropped"] = d.recv(16) == b""
        except ConnectionResetError:
            checks["dropped"] = True
        except socket.timeout:
            checks["dropped"] = False
        d.close()
        checks["local-asked"] = said("HX-APITEST net-local")
        try:                                        # (a port of the PC's own programs alone: nobody for the host)
            with socket.create_connection(("127.0.0.1", fwd2), timeout=30) as q:
                q.settimeout(30)
                q.sendall(b"anyone?")
                checks["local-shut"] = q.recv(16) == b""
        except (ConnectionResetError, BrokenPipeError):
            checks["local-shut"] = True
        except OSError as e:
            checks["local-shut"] = False
            info += " local-shut=%s" % type(e).__name__
        checks["run"] = p.wait(timeout=600) == 0
        checks["table-empty"] = "sockets=0" in agent.ssh("glos net")[1]
        agent.ssh("glos exit")
    except (subprocess.TimeoutExpired, OSError) as e:
        info += " %s" % type(e).__name__
        if p and p.poll() is None:
            p.kill()
    text = agent.wait()
    cases = re.findall(r"HX-APITEST case=(\S+) ok=(\d)(.*)", text)
    checks["cases"] = len(cases) >= 10 and all(k == "1" for c, k, w in cases)
    if not checks["cases"]:
        info += " cases=%d failed-cases=%s" % (len(cases), ";".join(c + w.rstrip() for c, k, w in cases if k != "1"))
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text and "GLOS-WARN" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("apinet-" + tag, "PASS" if not bad else "FAIL", info + (" failed: " + " ".join(bad) if bad else "")), not bad


def api_midi_case(profile, vcard, card, sound="sb16"):
    """API 2.0's MIDI ports (APITEST midi; phase B step 10), under the agent with the desktop on and a sound card:
    GLOS finds the FM chip and the MPU-401 (BLASTER's P, or the Crystal chip's); the FM port's notes play at their
    times while the app sleeps (an A, then an E, in 86Box's recording), late by a few milliseconds at most; the
    queue fills and is flushed; the MPU-401's ports out and in open, take notes and a system exclusive message,
    and close. Then the app plays a C twice a second while a session's program plays the FM chip itself
    (FMTEST's 330 Hz, as on any PC: the chip is an OPL2 for it); after it the port plays again (a G). Every case
    ok."""
    import time
    crystal = sound != "sb16"
    tag = "%s-%s" % (profile, vcard) + ("-" + sound if crystal else "")
    agent = Agent("apimidi-" + tag, profile, card, ["--card", vcard, "--sound", sound, "--wav"]
        + ([] if crystal else ["--pre", "SET BLASTER=A220 I5 D1 H5 P330 T6"]) + [
        "--file", "build/dj/APITEST.EXE=/TEST/APITEST.EXE", "--file", "build/ow/dos/FMTEST.EXE=/TEST/FMTEST.EXE",
        "--cmd", "SERSAY HX-START apimidi", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1500)
    checks, info, p = {"listen": agent.listening()}, "", None
    try:
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0
        t0 = time.time()                        # (a Crystal chip is set up once GLOS.CFG is read)
        while time.time() - t0 < 60 and "GLOS-MIDI mpu port=330" not in agent.log():
            time.sleep(1)
        checks["found"] = "GLOS-MIDI fm port=388 chip=opl3" in agent.log() and "GLOS-MIDI mpu port=330" in agent.log()
        checks["stat"] = "midi fm=opl3@388 mpu=330\n" in agent.ssh("glos audio")[1].replace("\r", "")
        p = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\APITEST.EXE midi mpu"],
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        t0 = time.time()
        while time.time() - t0 < 600 and "HX-APITEST midi-player" not in agent.log() and p.poll() is None:
            time.sleep(0.5)
        time.sleep(3)                           # (some Cs first)
        st = agent.ssh("glos audio")[1]
        checks["playing"] = re.search(r"midi out port=fm app=\d+ queued=\d+ played=\d+ late=\d+ voices=\d+", st) is not None
        rc, o, _ = agent.ssh("C:\\TEST\\FMTEST.EXE 388 330 1500")      # a session: the chip is its program's
        checks["session"] = rc == 0 and "found=1 notes=1" in o
        checks["run"] = p.wait(timeout=600) == 0
        agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        info += " timeout"
        if p and p.poll() is None:
            p.kill()
    text = agent.wait()
    cases = re.findall(r"HX-APITEST case=(\S+) ok=(\d)(.*)", text)
    checks["cases"] = len(cases) >= 7 and all(k == "1" for c, k, w in cases)
    if not checks["cases"]:
        info += " cases=%d failed-cases=%s" % (len(cases), ";".join(c + w.rstrip() for c, k, w in cases if k != "1"))
    checks["stood"] = re.search(r"HX-APITEST done pass=\d+ fail=0 stood=[1-9]", text) is not None
    m = re.search(r"GLOS-MIDI close app=\d+ port=fm dir=out played=(\d+) late=(\d+)", text)
    info += " played=%s late=%s" % (m.groups() if m else ("-", "-"))
    checks["played"] = bool(m) and int(m.group(1)) >= 30 and int(m.group(2)) <= 20
    m = re.search(r"GLOS-MIDI close app=\d+ port=mpu dir=out played=(\d+) late=(\d+)", text)
    checks["mpu-played"] = bool(m) and m.group(1) == "40" and int(m.group(2)) <= 20
    checks["mpu-in"] = re.search(r"GLOS-MIDI close app=\d+ port=mpu dir=in received=0 lost=0", text) is not None
    wav = os.path.join(ROOT, "out", agent.proc.run_name, "audio.wav")
    res = wavcheck_run([sys.executable, os.path.join(MGA, "tools/loopa/wavcheck.py"), wav_for_check(wav), "--tone", "440", "--tone", "659",
                          "--tone", "523", "--tone", "330", "--tone", "784"], capture_output=True, text=True) \
        if os.path.exists(wav) else None
    checks["recorded"] = res is not None and res.returncode == 0
    if not checks["recorded"] and res is not None:
        info += " wav=" + ";".join(l.split("tone ")[1] for l in res.stdout.split("\n") if "missing" in l)
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text and "GLOS-WARN" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("apimidi-" + tag, "PASS" if not bad else "FAIL", info + (" failed: " + " ".join(bad) if bad else "")), not bad


def api_sched_case(profile, card):
    """API 2.0's schedule run by the kernel (SHELL SCHEDULE; phase B step 8), over two starts of GLOS under the
    agent. In the first, APITEST schedules a command at each start and one daily at 03:00, and GLOS is told to
    exit at once: GLOS.DAT is written before it leaves. In the second, the start's command has run (nobody asked);
    the clock put years on, the daily one runs once for the times missed; set to just before 03:00, it runs at its
    time, once; set days on, once more for all the times missed. The schedule cleared, nothing runs."""
    import time
    tag = profile
    agent = Agent("apisched-" + tag, profile, card, ["--file", "build/dj/APITEST.EXE=/TEST/APITEST.EXE",
        "--cmd", "SERSAY HX-START apisched", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-AGAIN",
        "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1200)
    checks, info = {"listen": agent.listening()}, ""

    def runs(name, text=None):
        return len(re.findall(r"GLOS-SCHED run name=%s " % name, text if text is not None else agent.log()))

    def wait_runs(name, n, limit=90):
        t0 = time.time()
        while time.time() - t0 < limit and runs(name) < n:
            time.sleep(1)
        return runs(name) == n

    def opened(want, limit=120):               # what the scheduled program was given, once it has run
        t0 = time.time()
        while time.time() - t0 < limit:
            rc, out, _ = agent.ssh("type C:\\TEST\\OPENED.TXT")
            if rc == 0 and out.strip() == want:
                agent.ssh("del C:\\TEST\\OPENED.TXT")
                return True
            time.sleep(2)
        return False

    try:
        agent.ssh("glos config set time sntp off")      # (the clock is the test's)
        rc, out, _ = agent.ssh("C:\\TEST\\APITEST.EXE sched set", timeout=300)
        checks["set"] = rc == 0 and "SCHED set r=0 e=0" in out
        agent.ssh("glos exit")                          # at once: what was set is written before GLOS leaves
        checks["again"] = agent.listening(after="HX-AGAIN")
        def second():                                   # the second start's log on: after HX-AGAIN, or natively
            t = agent.log()                             # from the boot before it (N7: GLOS starts again at once,
            cut = t.find("HX-AGAIN")                    # RUN.BAT's HX-AGAIN after that)
            if NATIVE and cut >= 0:
                cut = max(t.rfind("GLOS-BOOT step=start", 0, cut), 0)
            return t[:cut] if cut >= 0 else t, t[cut:] if cut >= 0 else ""
        first = second()[0]
        checks["written"] = "GLOS-DATA written records=2" in first and runs("boot", first) == 0
        t0 = time.time()                                # (GLOS.DAT is read after GLOS.CFG, by a thread of low priority:
        while time.time() - t0 < 60 and "GLOS-DATA loaded records=2" not in second()[1]:      # SSH may listen first)
            time.sleep(1)
        checks["loaded"] = "GLOS-DATA loaded records=2" in second()[1]
        checks["start"] = wait_runs("boot", 1) and opened("said started")
        checks["not-yet"] = runs("nightly") == 0
        # The clock put years on: its times since it was set were missed, and are made up for by one run.
        checks["clock"] = agent.ssh("glos time set 2030-01-01T02:00:00")[0] == 0
        checks["missed"] = wait_runs("nightly", 1) and opened("said nightly")
        # Just before its time: not yet; then at its time, once.
        agent.ssh("glos time set 2030-01-01T02:59:35")
        time.sleep(12)
        checks["before"] = runs("nightly") == 1
        checks["daily"] = wait_runs("nightly", 2) and opened("said nightly")
        time.sleep(40)
        checks["once"] = runs("nightly") == 2 and runs("boot") == 1
        agent.ssh("glos time set 2030-01-05T12:00:00")  # four more of its times missed: one run
        checks["missed-days"] = wait_runs("nightly", 3) and opened("said nightly")
        time.sleep(40)
        checks["missed-once"] = runs("nightly") == 3
        rc, out, _ = agent.ssh("C:\\TEST\\APITEST.EXE sched clear", timeout=300)
        checks["clear"] = rc == 0 and "SCHED clear r=0 e=0" in out
        agent.ssh("glos time set 2030-01-06T02:59:50")
        time.sleep(40)
        checks["cleared"] = runs("nightly") == 3
        agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        info += " timeout"
    text = agent.wait()
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("apisched-" + tag, "PASS" if not bad else "FAIL", info + (" failed: " + " ".join(bad) if bad else "")), not bad


def ndos_nhello():
    """NHELLO.COM for the ndos suite: "Loaded from the native volume:" and its command tail by 09h and 02h, then 4Ch
    with the tail's length (PSP:80h)."""
    msg, crlf = b"Loaded from the native volume:$", b"\r\n$"
    body = [b"\xB4\x09", b"\xBA", None, b"\xCD\x21",                 # mov ah,9; mov dx,msg; int 21h
            b"\xBE\x81\x00", b"\x8A\x0E\x80\x00", b"\x30\xED",       # mov si,81h; mov cl,[80h]; xor ch,ch
            b"\xE3\x09",                                          # jcxz done (the loop's 9 bytes)
            b"\xAC\x88\xC2\xB4\x02\xCD\x21\xE2\xF7",                # next: lodsb; mov dl,al; ah=2; int 21h; loop
            b"\xB4\x09", b"\xBA", None, b"\xCD\x21",                 # done: mov ah,9; mov dx,crlf; int 21h
            b"\xA0\x80\x00", b"\xB4\x4C\xCD\x21"]                   # mov al,[80h]; mov ah,4Ch; int 21h
    size = sum(2 if p is None else len(p) for p in body)
    at_msg = 0x100 + size
    at_crlf = at_msg + len(msg)
    out, k = b"", 0
    for p in body:
        if p is None:
            p = (at_msg if k == 0 else at_crlf).to_bytes(2, "little")
            k += 1
        out += p
    return out + msg + crlf


# DOSDIFF's lines where GLOS's own DOS answers otherwise than MS-DOS 7.1 on purpose, or not yet
# (tests/dos/dosdiff.msdos71.txt is MS-DOS 7.1's, made by tools/ndos/msdos-image.sh's disk: docs/v1/native-dos.md).
DOSDIFF_KNOWN = {
    "5D06h": "GLOS's own swappable data area, 16 bytes",
    "71A0h": "long names: GLOS's own DOS answers the 71xxh calls, which MS-DOS 7.1 with no Windows refuses",
    "S5C0": "regions locked (5Ch): SHARE's call, built into GLOS's DOS; MS-DOS 7.1 says 01h until SHARE is loaded",
}


def dosdiff_compare(got_text):
    """DOSDIFF's output against MS-DOS 7.1's: the lines that differ, but for DOSDIFF_KNOWN's."""
    import difflib
    want = open(os.path.join(ROOT, "tests", "dos", "dosdiff.msdos71.txt")).read().splitlines()
    got = got_text.replace("\r", "").splitlines()
    out = []
    for op, a0, a1, b0, b1 in difflib.SequenceMatcher(None, want, got, autojunk=False).get_opcodes():
        if op == "equal":
            continue
        for w_, g_ in zip(want[a0:a1] + [""] * max(0, (b1 - b0) - (a1 - a0)),
                          got[b0:b1] + [""] * max(0, (a1 - a0) - (b1 - b0))):
            name = (w_ or g_)
            if not any(name.startswith(k) for k in DOSDIFF_KNOWN):
                out.append("%s | %s" % (w_, g_))
    return out


def text_at_exit(text):
    """The screen in text mode (BIOS mode 03h) once GLOS has ended: VMODE's word after GLOS.EXE under a DOS; a
    native GLOS's loader's (it gets the PC back from the kernel, and no DOS runs after it)."""
    return ("GLOS-NATIVE end mode=03" in text) if NATIVE else ("HX-VMODE bios=03" in text)


def nboot_case(profile, card):
    """Native boot, NB1 (docs/v1/native-dos.md, native boot): a disk with GLOS's MBR, a volume of GLOS's own
    formatter whose boot sector names GLOSLDR.SYS, and the kernel in \\GLOS (tools/ndos/native-image.sh), started
    with no DOS anywhere. GLOS's boot sector loads GLOSLDR.SYS; its prelude runs the loader built native (files by
    GLOS's FAT code over INT 13h, memory by E820h); the kernel enters, says it started native, measures its clock
    and comes back (NB1's round trip); the loader ends with 0. (No harness line ends the run yet, so it runs to
    its short timeout: NB2's AUTOEXEC.BAT will say HX-DONE.)"""
    del card
    img = os.path.join(ROOT, "out", "nboot-img-" + profile, "c.img")
    os.makedirs(os.path.dirname(img), exist_ok=True)
    cfg = batfile("nboot-%s/GLOS.CFG" % profile, ["; jobs.py nboot: NB1's round trip", "[shell]", "options = /ROUNDTRIP"])
    mk = subprocess.run(["sh", "tools/ndos/native-image.sh", img, cfg + "=\\GLOS\\GLOS.CFG"], cwd=ROOT,
                        capture_output=True)
    st, serial = run("nboot-" + profile, ["--hdd", img, "--machine", profile, "--timeout", "40"])
    checks = {
        "image": mk.returncode == 0,
        "prelude": "GLOS-BOOT step=prelude" in serial,
        "loader": re.search(r"GLOS-BOOT step=start build=\S+ native=1 disk=80", serial) is not None,
        "kernel-read": "GLOS-BOOT step=enter" in serial,
        "kernel": "GLOS-NATIVE step=kernel" in serial
                  and re.search(r"GLOS-RING0 step=entry mode=raw .*flags=1001", serial) is not None,
        "clock": re.search(r"GLOS-RING0 ticks=\d+", serial) is not None,
        "back": "GLOS-BOOT step=back ret=00000000" in serial and "GLOS-EXIT code=0" in serial,
        "clean": "GLOS-REFUSE" not in serial and "GLOS-PANIC" not in serial,
    }
    bad = [k for k, v in checks.items() if not v]
    info = " status=%s" % st if bad else ""
    if not checks["image"]:
        info += " image=%r" % mk.stderr.decode("latin-1")[-200:]
    return "  %-22s %s%s%s" % ("nboot-" + profile, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


def nboot_dos_case(profile, card, bios=False):
    """Native boot, NB2 (docs/v1/native-dos.md, native boot): GLOS started with no DOS, its own DOS in the system VM
    (kernel/vm/vdos.c): the loader adopted as the running program, the stub resident on GLOS's own DOS (4Ah, the
    master environment by 48h), the agent up and SSH listening; GLOS.CFG read by the kernel through the DOS server
    (the stub's INT 21h, GLOS's own DOS, C: the volume GLOS started from by GLOS's IDE driver); the shell's VER, a
    folder listed, a file written and read back on C:, GLOS's own COMMAND.COM run as a job (COMSPEC /C).

    bios: the loader's /BIOSDISK, so C: is read and written by the BIOS's INT 13h as a disk GLOS has no driver for
    is (a USB stick, a SCSI disk; 86Box has neither to start from), and the USB controller is left to the BIOS."""
    tag = "nboot2b" if bios else "nboot2"
    img = os.path.join(ROOT, "out", tag + "-img-" + profile, "c.img")
    os.makedirs(os.path.dirname(img), exist_ok=True)
    cfg = batfile("%s-%s/GLOS.CFG" % (tag, profile), ["; jobs.py nboot: NB2 (SNTP on: the clock, as every run's)"])
    mk = subprocess.run(["sh", "tools/ndos/native-image.sh", img, cfg + "=\\GLOS\\GLOS.CFG",
                         "build/glos/COMMAND.COM=\\GLOS\\COMMAND.COM", "tests/keys/hostkey=\\GLOS\\KEYS\\HOSTKEY",
                         "tests/keys/AUTHKEYS=\\GLOS\\KEYS\\AUTHKEYS", "build/ow/dos/TYPEIN.EXE=\\GLOS\\TYPEIN.EXE",
                         "build/ow/dos/CONTEST.EXE=\\GLOS\\CONTEST.EXE", "build/ow/dos/NDOSTEST.EXE=\\GLOS\\NDOSTEST.EXE",
                         "build/ow/dos/DOSDIFF.EXE=\\GLOS\\DOSDIFF.EXE", "build/dj/DOSCALLS.EXE=\\GLOS\\DOSCALLS.EXE"],
                        cwd=ROOT, capture_output=True, env=dict(os.environ, GLOS_CMDLINE="/BIOSDISK" if bios else ""))
    checks, info = {"image": mk.returncode == 0}, ""
    agent = Agent("%s-%s-%s" % (tag, profile, card), profile, card, ["--hdd", img], timeout=600, files=False)
    try:
        checks["listen"] = agent.listening()
        if checks["listen"]:
            ver = agent.ssh("ver")
            ls = agent.ssh("dir C:\\GLOS")
            wr = agent.ssh("echo written natively > C:\\NATIVE.TXT")
            rd = agent.ssh("type C:\\NATIVE.TXT")
            job = agent.ssh("C:\\GLOS\\COMMAND.COM /C VER")
            checks["ver"] = ver[0] == 0 and "GLOS" in ver[1]
            checks["dir"] = ls[0] == 0 and "GLOSK" in ls[1] and "COMMAND" in ls[1]
            checks["write-read"] = wr[0] == 0 and rd[0] == 0 and "written natively" in rd[1]
            checks["job"] = job[0] == 0 and "GLOS" in job[1]
            info += " ver=%r dir=%r rd=%r job=%r" % (ver[1][:60], ls[1][:160], rd[1][:60], (job[1] + job[2])[:120])
            # NB3: the console. TYPEIN reads a line through DOS (3Fh, cooked) as glos type types it at the VM's
            # keyboard (the BIOS's INT 09h, its buffer, GLOS's DOS taking a key at a time).
            import time
            text = "Typed natively 1+2=3"
            p = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\GLOS\\TYPEIN.EXE"], stdout=subprocess.DEVNULL,
                                 stderr=subprocess.DEVNULL)
            t0 = time.time()
            while time.time() - t0 < 120 and "HX-TYPE ready" not in agent.log() and p.poll() is None:
                time.sleep(0.3)
            agent.ssh("glos type " + text + "\\n")
            checks["typein"] = p.wait(timeout=120) == 0 and ("HX-TYPE got=" + text) in agent.log()
            # CONTEST: a line by 0Ah, then a key by the BIOS's own INT 16h (left in its buffer), 08h, Ctrl-C (the
            # keys) into its own INT 23h and the call made again, the timer; its words on the screen too.
            p = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\GLOS\\CONTEST.EXE"], stdout=subprocess.PIPE,
                                 stderr=subprocess.DEVNULL)
            time.sleep(3)
            agent.ssh("glos type Ada\\nkm")
            agent.ssh("glos key 0.1:0x1D:down,0.2:0x2E,0.3:0x1D:up")
            agent.ssh("glos type x")
            try:
                out = p.communicate(timeout=120)[0].decode("latin-1")
            except subprocess.TimeoutExpired:
                p.kill()
                out = "(timed out)"
            want = "CONTEST line=Ada key=256B ch=m c23=1 after=x ticks=ok bios=ok"
            checks["console"] = p.returncode == 0 and want in out
            shot = agent.ssh("glos shot --text")[1]
            checks["screen"] = want in shot
            if not checks["console"] or not checks["screen"]:
                info += " contest=%r/%s screen=%r" % (out[-160:], p.returncode, shot.replace("\n", "|")[-300:])
            # NB4: programs. NDOSTEST (Open Watcom's C library, spawning itself) and DOSDIFF (MS-DOS 7.1's answers)
            # as jobs; DOSCALLS (DJGPP: through the DPMI host's reflection) as a program and as a GLOS app (its calls
            # by app.c's serve, the SDA's PSP switched for it).
            t0 = time.time()                    # (NDOSTEST checks the date: the clock set first. Once in five
            while time.time() - t0 < 120 and "GLOS-TIME set by=sntp" not in agent.log():   # runs on a busy host the
                time.sleep(0.5)                 # answer came after it, 2026-11-23)
            agent.ssh("cd \\GLOS")
            nt = agent.ssh("NDOSTEST.EXE x two")
            agent.ssh("cd \\")
            dd = agent.ssh("C:\\GLOS\\DOSDIFF.EXE")
            diffs = dosdiff_compare(dd[1])
            dc = agent.ssh("C:\\GLOS\\DOSCALLS.EXE")
            dca = agent.ssh("C:\\GLOS\\DOSCALLS.EXE app")
            checks["ndostest"] = nt[0] == 0 and "NDOSTEST: 0 failures" in nt[1] and "child: 7 word" in nt[1]
            checks["long-names"] = "long names: ok" in nt[1]    # (71xxh, with no Windows: NDOSTEST's own check)
            checks["dosdiff"] = dd[0] == 0 and "DOSDIFF end" in dd[1] and not diffs
            checks["djgpp"] = dc[0] == 0 and "DOSCALLS as=dos" in dc[1]
            checks["app"] = dca[0] == 0 and "DOSCALLS as=app" in dca[1]
            if not checks["ndostest"]:
                info += " ndostest=%r/%d" % (nt[1][-300:], nt[0])
            if not checks["dosdiff"]:
                info += " dosdiff(%d)=%r" % (len(diffs), diffs[:8] if diffs else dd[1][-200:])
            if not checks["djgpp"] or not checks["app"]:
                info += " doscalls=%r/%d app=%r/%d" % ((dc[1] + dc[2])[-160:], dc[0], (dca[1] + dca[2])[-160:], dca[0])
            # LABEL by the shell, through GLOS's own DOS's extended-FCB 13h/16h (fsv_setlabel): VOL shows it. Last,
            # after DOSDIFF (its F11h lines find the disk's own label, and this disk has none to put back).
            lab = agent.ssh("label C:GLOS NAT")
            vol1 = agent.ssh("vol C:")
            checks["label"] = lab[0] == 0 and vol1[0] == 0 and "Volume in drive C is GLOS NAT" in vol1[1]
            if not checks["label"]:
                info += " label=%r" % ((lab[1] + lab[2])[:80] + "|" + vol1[1][:80])
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    agent.proc.kill()
    text = agent.log()
    m = re.search(r"GLOS-NATIVE step=c dl=80 disk=(\S+) .* mount=0", text)
    checks["native"] = "GLOS-NATIVE step=dos" in text and m is not None
    # C: by GLOS's IDE driver (the BIOS's disk found among its own, and USB GLOS's), or by the BIOS's calls (USB the
    # BIOS's: nothing says the disk isn't a USB one's).
    checks["disk"] = m is not None and (m.group(1) == "bios") == bios
    if profile == "bf6":                        # (it has a UHCI controller)
        checks["usb"] = ("GLOS-USB left to the BIOS" in text) == bios and ("GLOS-USB uhci" in text) != bios
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-REFUSE" not in text
    asked = sorted(set(re.findall(r"GLOS-NATIVE unanswered int=(\w+) ax=(\w+)", text)))
    if asked:
        info += " unanswered=%s" % ",".join("%s:%s" % a for a in asked[:16])
    bad = [k for k, v in checks.items() if not v]
    if not checks["image"]:
        info += " image=%r" % mk.stderr.decode("latin-1")[-200:]
    return "  %-22s %s%s%s" % (tag + "-" + profile, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


def nboot_install_case(profile, card, bios=False):
    """DISK n INSTALL (docs/v1/native-dos.md, the BIOS's disks): GLOS started with no DOS from one disk puts itself on
    another, which then starts it. The first disk is tools/ndos/native-image.sh's (GLOSLDR.SYS in its root, \\GLOS
    with the kernel, GLOS's COMMAND.COM, a test program and KEYS\\), the second a blank one (Loop A's
    --scratch-hdd). The disks listed, the first as the one GLOS runs from and never taken; INSTALL without /Y
    says and does nothing; with /Y the blank disk is laid out, formatted, made to start GLOSLDR.SYS and given the
    files; a second INSTALL wants /ERASE (the disk has a partition now), and with it starts afresh. The PC is then
    started from the second disk alone: the kernel says C: is its own, SSH answers with the same host key, the
    folder holds the same files with the same sizes, dates and times, and a program runs.

    bios: the first start with /BIOSDISK, the files read through the BIOS's calls, as from a USB stick."""
    import shutil
    tag = "ninst%s-%s" % ("b" if bios else "", profile)
    img = os.path.join(ROOT, "out", tag + "-img", "c.img")
    os.makedirs(os.path.dirname(img), exist_ok=True)
    cfg = batfile(tag + "/GLOS.CFG", ["; jobs.py nboot: DISK n INSTALL"])
    mk = subprocess.run(["sh", "tools/ndos/native-image.sh", img, cfg + "=\\GLOS\\GLOS.CFG",
                         "build/glos/COMMAND.COM=\\GLOS\\COMMAND.COM", "tests/keys/hostkey=\\GLOS\\KEYS\\HOSTKEY",
                         "tests/keys/AUTHKEYS=\\GLOS\\KEYS\\AUTHKEYS", "build/ow/dos/NDOSTEST.EXE=\\GLOS\\NDOSTEST.EXE",
                         "build/glos/COMMAND.COM=\\GLOS\\KEYS\\PKG\\DEEP.COM"],
                        cwd=ROOT, capture_output=True, env=dict(os.environ, GLOS_CMDLINE="/BIOSDISK" if bios else ""))
    checks, info = {"image": mk.returncode == 0}, ""
    # (an hour before ten has one digit: the gate of 2026-11-24 ran after midnight and found no line at all)
    listing = lambda out: sorted(re.findall(r"^(\S+ +\S*) +([\d,]+|<DIR>) (\d\d-\d\d-\d{4} +\d?\d:\d\d)", out, re.M))
    agent = Agent(tag + "-" + card, profile, card, ["--hdd", img, "--scratch-hdd", "64", "--keep-vm"], timeout=1500,
                  files=False)
    before = []

    def stopped(agent):                         # (a native end stops the PC: the run is ended here, not by its idle limit)
        import time
        t0 = time.time()
        while time.time() - t0 < 60 and "GLOS-EXIT code=" not in agent.log():
            time.sleep(0.5)

    def disk(args, timeout=180):                # (what DISK says, refusals too)
        rc, out, err = agent.ssh("disk " + args, timeout=timeout)
        return rc, (out + err).replace("\r", "")

    try:
        checks["listen"] = agent.listening()
        if checks["listen"]:
            rc, out = disk("")
            checks["list"] = rc == 0 and "GLOS or DOS runs from it" in out and "no partition table" in out
            rc, out = disk("1 install /erase /y")
            checks["own"] = rc == 1 and "runs from" in out
            rc, out = disk("2 install")
            checks["asks"] = rc == 2 and "Nothing was done" in out and "DISK 2 INSTALL /Y" in out
            checks["not-done"] = "no partition table" in disk("2")[1]
            rc, out = disk("2 install /y", 900)
            m = re.search(r"Done: (\d+) files, (\d+) KB, in (\d+) seconds", out)
            checks["install"] = rc == 0 and m is not None and int(m.group(1)) >= 8
            info += " first=%s" % (m.group(0) if m else repr(out[-300:]))
            rc, out = disk("2")
            checks["listed"] = rc == 0 and re.search(r"  1  FAT\d\d \[\w\w\] +\d+ MB  active .*GLOS", out) is not None
            rc, out = disk("2 install /y")
            checks["wants-erase"] = rc == 2 and "/ERASE" in out and "Nothing was done" in out
            rc, out = disk("2 install /erase /y", 900)
            m = re.search(r"Done: (\d+) files, (\d+) KB, in (\d+) seconds", out)
            checks["again"] = rc == 0 and m is not None and int(m.group(1)) >= 8
            info += " again=%s" % (m.group(0) if m else repr(out[-300:]))
            before = [listing(agent.ssh("dir " + d)[1]) for d in ("C:\\", "C:\\GLOS", "C:\\GLOS\\KEYS", "C:\\GLOS\\KEYS\\PKG")]
            agent.ssh("glos exit")
            stopped(agent)
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    agent.proc.kill()
    agent.proc.wait()
    text = agent.log()
    checks["clean-1"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["from-bios"] = ("step=c dl=80 disk=bios" in text) == bios
    # The second disk alone (in the run's own folder: LOOPA_SUFFIX's name, when a rerun has one).
    scratch = os.path.join(ROOT, "out", agent.proc.run_name, "vm", "scratch.img")
    disk2 = os.path.join(ROOT, "out", tag + "-img", "installed.img")
    checks["disk"] = os.path.exists(scratch)
    if checks["disk"] and checks.get("again"):
        shutil.copyfile(scratch, disk2)
        agent = Agent(tag + "x-" + card, profile, card, ["--hdd", disk2], timeout=600, files=False)
        try:
            checks["starts"] = agent.listening()
            if checks["starts"]:
                after = [listing(agent.ssh("dir " + d)[1]) for d in ("C:\\", "C:\\GLOS", "C:\\GLOS\\KEYS", "C:\\GLOS\\KEYS\\PKG")]
                checks["files"] = all(before) and before == after      # (names, sizes, dates and times; the folders' too)
                if not checks["files"]:
                    info += " before=%r after=%r" % (before, after)
                job = agent.ssh("C:\\GLOS\\KEYS\\PKG\\DEEP.COM /C VER")
                import time
                t0 = time.time()                # (the clock set first: NDOSTEST checks the date)
                while time.time() - t0 < 120 and "GLOS-TIME set by=sntp" not in agent.log():
                    time.sleep(0.5)
                agent.ssh("cd \\GLOS")
                nt = agent.ssh("NDOSTEST.EXE x two")
                checks["runs"] = job[0] == 0 and "GLOS" in job[1] and nt[0] == 0 and "NDOSTEST: 0 failures" in nt[1]
                attr = agent.ssh("attrib C:\\GLOSLDR.SYS")
                info += " attrib=%r" % attr[1][:60]
                agent.ssh("glos exit")
                stopped(agent)
        except subprocess.TimeoutExpired:
            checks["timeout-2"] = False
        agent.proc.kill()
        agent.proc.wait()
        text = agent.log()
        m = re.search(r"GLOS-NATIVE step=c dl=80 disk=(\S+) .* mount=0", text)
        # (the loader's command line is copied with it: /BIOSDISK there starts the installed disk so too)
        checks["own-driver"] = m is not None and (m.group(1) == "bios") == bios
        checks["clean-2"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-EXIT code=0" in text
    bad = [k for k, v in checks.items() if not v]
    if not checks["image"]:
        info += " image=%r" % mk.stderr.decode("latin-1")[-200:]
    return "  %-22s %s%s%s" % (tag, "PASS" if not bad else "FAIL", info, "" if not bad else " failed: " + " ".join(bad)), \
        not bad


# A floppy's boot code that starts the hard disk instead (itself moved to 0000:0600h, the disk's first sector read
# to 0000:7C00h and started with DL 80h, as the BIOS would): a data floppy in A: while the PC starts from its disk
# (Loop A's BIOS tries the floppy first). The same bytes as tools/ndos/msdos-ref.sh's.
CHAIN_TO_HDD = bytes([
    0xFA, 0x31, 0xC0, 0x8E, 0xD0, 0xBC, 0x00, 0x7C, 0x8E, 0xD8, 0x8E, 0xC0, 0xFB, 0xFC,
    0xBE, 0x00, 0x7C, 0xBF, 0x00, 0x06, 0xB9, 0x00, 0x01, 0xF3, 0xA5,
    0xEA, 0x5C, 0x06, 0x00, 0x00,
    0xB8, 0x01, 0x02, 0xBB, 0x00, 0x7C, 0xB9, 0x01, 0x00, 0xBA, 0x80, 0x00, 0xCD, 0x13,
    0x72, 0xFE,
    0xEA, 0x00, 0x7C, 0x00, 0x00,
])


def chain_to_hdd(img):
    """CHAIN_TO_HDD into a FAT12 floppy image's boot sector (its parameters kept; its code at 3Eh)."""
    with open(img, "r+b") as f:
        b = bytearray(f.read(512))
        assert b[0] == 0xEB and b[1] == 0x3C and b[510] == 0x55 and b[511] == 0xAA, "a FAT12 boot sector, code at 3Eh"
        b[0x3E:0x3E + len(CHAIN_TO_HDD)] = CHAIN_TO_HDD
        f.seek(0)
        f.write(b)


def nboot_fda_case(profile, card):
    """A real floppy drive as A: under a native GLOS (stage 3: docs/v1/native-dos.md, "Every hard disk's
    volumes"): GLOS starts from its hard disk (C:) with a data floppy in A:, whose boot code hands the start on to
    the disk. The loader lists the BIOS's floppy drive as a removable A:; GLOS's DOS mounts the disk in it when A:
    is first used (its geometry its boot sector's, read by the BIOS's calls). A file of the floppy's is read, one
    is written and read back, the folder listed."""
    tag = "nfda-" + profile
    d = os.path.join(ROOT, "out", tag + "-img")
    os.makedirs(d, exist_ok=True)
    img, fimg = os.path.join(d, "c.img"), os.path.join(d, "a.img")
    cfg = batfile(tag + "/GLOS.CFG", ["; jobs.py nboot: a floppy drive beside a native GLOS"])
    mk = subprocess.run(["sh", "tools/ndos/native-image.sh", img, cfg + "=\\GLOS\\GLOS.CFG",
                         "build/glos/COMMAND.COM=\\GLOS\\COMMAND.COM", "tests/keys/hostkey=\\GLOS\\KEYS\\HOSTKEY",
                         "tests/keys/AUTHKEYS=\\GLOS\\KEYS\\AUTHKEYS"], cwd=ROOT, capture_output=True)
    script = "\n".join([
        "set -e", "rm -f %s" % fimg, "mkfs.fat -C -n DATAFLOPPY %s 1440 > /dev/null" % fimg, "export MTOOLS_SKIP_CHECK=1",
        "printf 'on the floppy in A:' > %s/on.flp" % d, "mcopy -i %s %s/on.flp ::ON.FLP" % (fimg, d)])
    mf = subprocess.run(["sh", "-c", script], cwd=ROOT, capture_output=True)
    checks, info = {"image": mk.returncode == 0 and mf.returncode == 0}, ""
    if not checks["image"]:
        return "  %-22s FAIL image=%r" % (tag, (mk.stderr + mf.stderr).decode("latin-1")[-300:]), False
    chain_to_hdd(fimg)
    agent = Agent(tag + "-" + card, profile, card, ["--hdd", img, "--floppy", fimg], timeout=900, files=False)
    try:
        checks["listen"] = agent.listening()
        if checks["listen"]:
            ls = agent.ssh("dir A:\\")
            rd = agent.ssh("type A:\\ON.FLP")
            wr = agent.ssh("echo written to A: > A:\\W.TXT")
            back = agent.ssh("type A:\\W.TXT")
            own = agent.ssh("dir C:\\GLOS")
            checks["dir"] = ls[0] == 0 and "ON" in ls[1] and "FLP" in ls[1]
            checks["read"] = rd[0] == 0 and "on the floppy in A:" in rd[1]
            checks["write-read"] = wr[0] == 0 and back[0] == 0 and "written to A:" in back[1]
            checks["own-c"] = own[0] == 0 and "GLOSK" in own[1]
            info += " dir=%r rd=%r back=%r" % (ls[1][-160:], rd[1][:60], (back[1] + back[2])[:80])
            agent.ssh("glos exit")
            import time
            t0 = time.time()
            while time.time() - t0 < 60 and "GLOS-EXIT code=" not in agent.log():
                time.sleep(0.5)                 # (a native end stops the PC: the run is ended here)
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    agent.proc.kill()
    agent.proc.wait()
    text = agent.log()
    checks["listed"] = re.search(r"GLOS-BOOT volume A: dl=00 removable", text) is not None \
        and re.search(r"GLOS-NATIVE step=drive A: dl=00 removable", text) is not None
    checks["mounted"] = re.search(r"GLOS-NATIVE step=floppy A: mounted spt=18 heads=2", text) is not None
    checks["own"] = re.search(r"GLOS-NATIVE step=c dl=80 \S+ .* mount=0 drive=C", text) is not None \
        or re.search(r"GLOS-NATIVE step=c dl=80 disk=\S+ .* mount=0 drive=C", text) is not None
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-REFUSE" not in text
    bad = [k for k, v in checks.items() if not v]
    if bad:
        info += " log=%r" % [l for l in text.split("\n") if "volume" in l or "step=floppy" in l or "step=drive" in l
                              or "WARN" in l][:8]
    return "  %-22s %s%s%s" % (tag, "PASS" if not bad else "FAIL", info if bad else "",
                               "" if not bad else " failed: " + " ".join(bad)), not bad


def nboot_setup_text_case(profile, card):
    """Phase G's on-PC installer (tools/ndos/SETUP.BAT on nfloppy.py's floppy, text in GLOS's shell, CHOICE and SET
    /P): a PC with a blank hard disk started from the floppy. At the PC's own prompt, as a person types there
    (glos type, the screen read by glos shot --text): SETUP stopped at its first question (0), the disk still
    blank (CHOICE's answers for nobody at a keyboard are tests/shell/choice.txt's); then SETUP, disk 1, all of it, yes, the
    name setuppc, the UK keyboard, yes: DISK INSTALL with /SET. The disk alone then starts the installed GLOS, its
    GLOS.CFG with the name and the layout."""
    import shutil
    import time
    tag = "nsetupt-" + profile
    d = os.path.join(ROOT, "out", tag + "-img")
    keys = os.path.join(d, "keys")
    os.makedirs(keys, exist_ok=True)
    for src, dst in (("hostkey", "HOSTKEY"), ("hostkey.pub", "HOSTKEY.pub"), ("AUTHKEYS", "AUTHKEYS")):
        shutil.copyfile(os.path.join(ROOT, "tests/keys", src), os.path.join(keys, dst))
    fimg, disk = os.path.join(d, "a.img"), os.path.join(d, "c.img")
    mk = subprocess.run(["python3", "tools/ndos/nfloppy.py", fimg, "--keys", keys, "--name", "glos-setup"], cwd=ROOT,
                        capture_output=True)
    if os.path.exists(disk):
        os.unlink(disk)
    open(disk, "wb").truncate(130 * 16 * 63 * 512)     # (a blank disk of 64 MB)
    checks, info = {"image": mk.returncode == 0}, ""
    if not checks["image"]:
        return "  %-22s FAIL image=%r" % (tag, (mk.stdout + mk.stderr).decode("latin-1")[-300:]), False
    agent = Agent(tag + "a-" + card, profile, card, ["--hdd", disk, "--floppy", fimg], timeout=1500, files=False)

    def screen():
        return agent.ssh("glos shot --text")[1].replace("\r", "")

    def until(text, limit=120):
        t0 = time.time()
        while time.time() - t0 < limit:
            if text in screen():
                return True
            time.sleep(1)
        return False

    try:
        checks["listen"] = agent.listening()
        if checks["listen"]:
            # (stopped at the first question: nothing written; CHOICE's answers for nobody at a keyboard are
            # tests/shell/choice.txt's)
            checks["prompt"] = until("A:\\>", 180)          # (the PC's own prompt, after AUTOEXEC.BAT: keys typed
                                                    # before it are lost)
            agent.ssh("glos type SETUP\\n")
            checks["asks-disk"] = until("Which disk?")
            agent.ssh("glos type 0")
            checks["stop-unchanged"] = until("nothing was changed") and open(disk, "rb").read(512) == b"\0" * 512
            until("A:\\>", 30)
            steps = [("SETUP\\n", "Which disk?"), ("1", "How?"), ("2", "Erase it"), ("y", "name on the network"),
                     ("setuppc\\n", "Keyboard?"), ("2", "Put GLOS there now")]
            ok = True
            for keys_, want in steps:
                agent.ssh("glos type " + keys_)
                if not until(want):
                    ok = False
                    info += " stuck-before=%r screen=%r" % (want, screen()[-300:])
                    break
            checks["questions"] = ok
            if ok:
                agent.ssh("glos type y")
                t0 = time.time()
                while time.time() - t0 < 600 and not re.search(r"GLOS-DISK install disk=80 .* ok=1", agent.log()):
                    time.sleep(1)
                checks["installed"] = re.search(r"GLOS-DISK install disk=80 .* ok=1", agent.log()) is not None \
                    and "GLOS-DISK install settings=2" in agent.log() and until("press a key", 60)
            agent.ssh("glos exit")
            t0 = time.time()
            while time.time() - t0 < 60 and "GLOS-EXIT code=" not in agent.log():
                time.sleep(0.5)
    except subprocess.TimeoutExpired:
        checks["timeout-1"] = False
    agent.proc.kill()
    agent.proc.wait()
    text = agent.log()
    checks["clean-1"] = "GLOS-PANIC" not in text and "GLOS-REFUSE" not in text
    if not checks.get("installed"):
        bad = [k for k, v in checks.items() if not v]
        return "  %-22s FAIL%s failed: %s" % (tag, info, " ".join(bad)), False
    agent = Agent(tag + "b-" + card, profile, card, ["--hdd", disk], timeout=600, files=False)
    try:
        checks["from-disk"] = agent.listening()
        if checks["from-disk"]:
            cfg = agent.ssh("type C:\\GLOS\\GLOS.CFG")[1]
            checks["settings"] = "hostname = setuppc" in cfg and "layout = uk" in cfg
            if not checks["settings"]:
                info += " cfg=%r" % cfg[-300:]
            ed = agent.ssh("dir C:\\GLOS\\EDIT.EXE")[1]   # (the editor, from the 1440 KB floppy: no network needed)
            checks["editor"] = "EDIT     EXE" in ed
            if not checks["editor"]:
                info += " edit=%r" % ed[-200:]
            agent.ssh("glos exit")
            t0 = time.time()
            while time.time() - t0 < 60 and "GLOS-EXIT code=" not in agent.log():
                time.sleep(0.5)
    except subprocess.TimeoutExpired:
        checks["timeout-2"] = False
    agent.proc.kill()
    agent.proc.wait()
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % (tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad) + info), \
        not bad


def nboot_setup_case(profile, card):
    """GLOS's setup floppy with no DOS (stage 5: tools/ndos/nfloppy.py, docs/floppy.md "With no DOS"): a PC with a
    blank hard disk started from it; tools/floppy/install.py --native --new-disk from the host puts GLOS on the
    disk (GLOS's DISK, the PC restarted from the floppy, the programs over SFTP); then the PC started from its disk
    alone runs the installed GLOS, as the name given, with its programs."""
    import shutil
    import time
    tag = "nsetup-" + profile
    d = os.path.join(ROOT, "out", tag + "-img")
    keys = os.path.join(d, "keys")
    os.makedirs(keys, exist_ok=True)
    for src, dst in (("hostkey", "HOSTKEY"), ("hostkey.pub", "HOSTKEY.pub"), ("AUTHKEYS", "AUTHKEYS")):
        shutil.copyfile(os.path.join(ROOT, "tests/keys", src), os.path.join(keys, dst))
    fimg, disk = os.path.join(d, "a.img"), os.path.join(d, "c.img")
    mk = subprocess.run(["python3", "tools/ndos/nfloppy.py", fimg, "--keys", keys, "--name", "glos-setup"], cwd=ROOT,
                        capture_output=True)
    if os.path.exists(disk):
        os.unlink(disk)
    open(disk, "wb").truncate(130 * 16 * 63 * 512)     # (a blank disk of 64 MB)
    checks, info = {"image": mk.returncode == 0}, ""
    if not checks["image"]:
        return "  %-22s FAIL image=%r" % (tag, (mk.stdout + mk.stderr).decode("latin-1")[-300:]), False
    # (idle: the programs' copy by SFTP writes nothing to the serial line, and takes 8 minutes on the 486)
    agent = Agent(tag + "a-" + card, profile, card, ["--hdd", disk, "--floppy", fimg], timeout=3000, files=False,
                  idle=1500)
    out, copied = "", ""
    try:
        checks["listen"] = agent.listening()
        if checks["listen"]:
            p = subprocess.run(["python3", "tools/floppy/install.py", "--native", "127.0.0.1", "--port", str(agent.port),
                                "--key", agent.key, "--keys", keys, "--new-disk", "--name", "glos-tested"],
                               cwd=ROOT, capture_output=True, timeout=2700)
            out = (p.stdout + p.stderr).decode("latin-1")
            checks["install"] = p.returncode == 0 and "Done. Take the floppy out" in out and "GLOS's volume is C:" in out
            if not checks["install"]:
                info += " install=%r" % out[-600:]
            m = re.search(r"copied and checked in (\d+) seconds", out)
            copied = " copy=%ss (23.7 MB by SFTP)" % m.group(1) if m else ""
            agent.ssh("glos exit")
            t0 = time.time()
            while time.time() - t0 < 60 and agent.log().count("GLOS-EXIT code=") < 2:
                time.sleep(0.5)                 # (the second start's end: a native end stops the PC)
    except subprocess.TimeoutExpired:
        checks["timeout-1"] = False
    agent.proc.kill()
    agent.proc.wait()
    text = agent.log()
    checks["restarted"] = text.count("GLOS-BOOT step=start") >= 2
    checks["clean-1"] = "GLOS-PANIC" not in text and "GLOS-REFUSE" not in text
    if not checks.get("install"):
        bad = [k for k, v in checks.items() if not v]
        return "  %-22s FAIL%s failed: %s" % (tag, info, " ".join(bad)), False
    # the disk alone: the installed GLOS, its name, its programs
    agent = Agent(tag + "b-" + card, profile, card, ["--hdd", disk], timeout=600, files=False)
    try:
        checks["from-disk"] = agent.listening()
        if checks["from-disk"]:
            ls = agent.ssh("dir C:\\GLOS")
            name = agent.ssh("glos ver")
            checks["programs"] = ls[0] == 0 and "FILES" in ls[1] and "GLOSK" in ls[1] and "COMMAND" in ls[1]
            info += " ver=%r" % name[1][:80]
            agent.ssh("glos exit")
            t0 = time.time()
            while time.time() - t0 < 60 and "GLOS-EXIT code=" not in agent.log():
                time.sleep(0.5)
    except subprocess.TimeoutExpired:
        checks["timeout-2"] = False
    agent.proc.kill()
    agent.proc.wait()
    text = agent.log()
    checks["named"] = "glos-tested" in text
    checks["clean-2"] = "GLOS-PANIC" not in text and "GLOS-REFUSE" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % (tag, "PASS" if not bad else "FAIL", info if bad else copied,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


def nboot_floppy_case(profile, card):
    """A native start from a drive of the floppies' numbers (docs/v1/native-dos.md, the BIOS's disks): a 1.44 MB
    floppy of GLOS's own formatter with GLOS's boot code naming GLOSLDR.SYS, the kernel and GLOS's COMMAND.COM on
    it, a blank hard disk beside it. The BIOS starts the floppy (drive 00h); the loader reads it a track at a
    time; the kernel has no driver for it, so C: is the floppy by the BIOS's calls (cylinder, head and sector),
    though the PC has an IDE disk: the way the owner's PCChips M925G started a USB stick. A file is written and
    read back there, a program run. A real floppy drive is no USB disk: GLOS takes the USB controller (bf6)."""
    import time
    tag = "nfloppy-" + profile
    d = os.path.join(ROOT, "out", tag + "-img")
    os.makedirs(d, exist_ok=True)
    fimg, blank = os.path.join(d, "a.img"), os.path.join(d, "c.img")
    cfg = batfile(tag + "/GLOS.CFG", ["; jobs.py nboot: a native start from a floppy"])
    script = "\n".join([
        "set -e", "t=$(mktemp -d)", "trap 'rm -rf $t' EXIT",
        "gcc -m32 -O1 -Ikernel/include -Iinclude -o $t/mkvol tools/ndos/mkvol.c kernel/disk/fatfmt.c kernel/disk/mbr.c "
        "kernel/disk/mbrboot.S kernel/disk/fdboot.S sdk/config/cp.c sdk/config/cp_tables.c",
        "rm -f %s %s" % (fimg, blank), "truncate -s 1474560 %s" % fimg, "truncate -s %d %s" % (16 * 16 * 63 * 512, blank),
        "$t/mkvol %s 0 2880 GLOSFLOPPY 2 0" % fimg, "export MTOOLS_SKIP_CHECK=1",
        "mcopy -i %s build/ow/GLOSLDR.SYS ::GLOSLDR.SYS" % fimg, "mmd -i %s ::GLOS ::GLOS/KEYS" % fimg,
        # (the packed kernel, as nfloppy.py's and every install's: the plain one and GLOSLDR.SYS outgrew 1.44 MB with
        # C1's shell tools, gate 71, 2026-11-27)
        "mcopy -i %s build/kernel/GLOSK.PAK ::GLOS/GLOSK.BIN" % fimg,
        "mcopy -i %s build/glos/COMMAND.COM %s ::GLOS/" % (fimg, cfg),
        "mcopy -i %s tests/keys/hostkey ::GLOS/KEYS/HOSTKEY" % fimg,
        "mcopy -i %s tests/keys/AUTHKEYS ::GLOS/KEYS/AUTHKEYS" % fimg])
    mk = subprocess.run(["sh", "-c", script], cwd=ROOT, capture_output=True)
    checks, info = {"image": mk.returncode == 0}, ""
    if not checks["image"]:
        return "  %-22s FAIL image=%r" % (tag, mk.stderr.decode("latin-1")[-300:]), False
    agent = Agent(tag + "-" + card, profile, card, ["--hdd", blank, "--floppy", fimg], timeout=900, files=False)
    try:
        checks["listen"] = agent.listening()
        if checks["listen"]:
            ver = agent.ssh("ver")
            # (GLOS started from a floppy is on A:, as a DOS started from one is: stage 3's letters)
            ls = agent.ssh("dir A:\\GLOS")
            wr = agent.ssh("echo written on the floppy > A:\\FLOPPY.TXT")
            rd = agent.ssh("type A:\\FLOPPY.TXT")
            job = agent.ssh("A:\\GLOS\\COMMAND.COM /C VER")
            checks["ver"] = ver[0] == 0 and "GLOS" in ver[1]
            checks["dir"] = ls[0] == 0 and "GLOSK" in ls[1] and "COMMAND" in ls[1]
            checks["write-read"] = wr[0] == 0 and rd[0] == 0 and "written on the floppy" in rd[1]
            checks["job"] = job[0] == 0 and "GLOS" in job[1]
            info += " dir=%r rd=%r" % (ls[1][-120:], rd[1][:40])
            agent.ssh("glos exit")
            t0 = time.time()
            while time.time() - t0 < 60 and "GLOS-EXIT code=" not in agent.log():
                time.sleep(0.5)
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    agent.proc.kill()
    agent.proc.wait()
    text = agent.log()
    m = re.search(r"GLOS-BOOT step=disk dl=00 if=(\d) chs=(\d+)/2/18 ", text)
    checks["loader"] = m is not None and m.group(1) == "3"      # (a floppy drive: not a USB disk's)
    checks["c"] = re.search(r"GLOS-NATIVE step=c dl=00 disk=bios .* base=0 mount=0 drive=A", text) is not None
    if profile == "bf6":
        checks["usb"] = "GLOS-USB uhci" in text and "GLOS-USB left to the BIOS" not in text
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-REFUSE" not in text and "GLOS-WARN" not in text
    bad = [k for k, v in checks.items() if not v]
    if bad:
        info += " log=%r" % [l for l in text.split("\n") if "step=disk" in l or "step=c" in l][:4]
    return "  %-22s %s%s%s" % (tag, "PASS" if not bad else "FAIL", info, "" if not bad else " failed: " + " ".join(bad)), \
        not bad


def cdrom_runpy():
    """The run.py that has --cdrom (LOOPA_RUNPY's, or RETROGPU's once it has it): its path, or None."""
    p = os.environ.get("LOOPA_RUNPY", os.path.join(MGA, "tools/loopa/run.py"))
    return p if os.path.exists(p) and "--cdrom" in open(p).read() else None


def cdrom_case(profile, card):
    """N4's CD-ROM (docs/v1/native-dos.md, C1-C4): a disc of mkiso.py's making in 86Box's ATAPI drive (run.py
    --cdrom), GLOS started natively. Its driver finds the drive and mounts the disc; the drive is D:, after C:, as
    MSCDEX letters it; DIR of its root and of a folder of more than a sector of records, TYPE, VOL's label; a
    file copied from it to C: the same byte for byte (fetched by SFTP); a folder made on it refused. Skipped
    until RetroGPU's run.py has --cdrom (LOOPA_RUNPY names a branch's)."""
    tag = "cdrom-" + profile
    if not cdrom_runpy():
        return "  %-22s SKIP RetroGPU's run.py has no --cdrom (LOOPA_RUNPY)" % tag, True
    d = os.path.join(ROOT, "out", tag + "-img")
    src = os.path.join(d, "src")
    subprocess.run(["rm", "-rf", d])
    os.makedirs(os.path.join(src, "SUB", "DEEP"))
    open(os.path.join(src, "README.TXT"), "wb").write(b"hello from GLOS's CD\r\n")
    data = bytes((i * 131 + (i >> 7)) & 0xFF for i in range(70000))
    open(os.path.join(src, "SUB", "DATA.BIN"), "wb").write(data)
    open(os.path.join(src, "SUB", "DEEP", "X.TXT"), "wb").write(b"deep")
    for n in range(1, 91):
        open(os.path.join(src, "SUB", "F%d.TXT" % n), "wb").write(b"%d" % n)
    iso = os.path.join(d, "disc.iso")
    mk = subprocess.run([sys.executable, os.path.join(ROOT, "tools/ndos/mkiso.py"), iso, src, "--label", "GLOSTEST"],
                        capture_output=True)
    checks, info = {"image": mk.returncode == 0}, ""
    if not checks["image"]:
        return "  %-22s FAIL image=%r" % (tag, mk.stderr.decode("latin-1")[-300:]), False
    agent = Agent(tag + "-" + card, profile, card, ["--cdrom", iso, "--file", "build/ow/dos/CDTEST.EXE=/TEST/CDTEST.EXE",
                                                    "--file", "build/dj/DISKRD.EXE=/TEST/DISKRD.EXE",
                                                    "--cmd", "C:\\TEST\\GLOS.EXE"], timeout=900)
    try:
        checks["listen"] = agent.listening()
        if checks["listen"]:
            out = lambda c: (lambda r: (r[0], (r[1] + r[2]).replace("\r", "")))(agent.ssh(c))
            rc, o = out("dir D:\\")
            checks["dir"] = rc == 0 and "README   TXT" in o and "SUB" in o and "<DIR>" in o
            rc, o = out("dir D:\\SUB")
            checks["dir-sub"] = rc == 0 and "91 file(s)" in o and "DATA     BIN         70,000" in o
            rc, o = out("type D:\\README.TXT")
            checks["type"] = rc == 0 and "hello from GLOS's CD" in o
            rc, o = out("vol D:")
            checks["label"] = rc == 0 and "Volume in drive D is GLOSTEST" in o
            rc, o = out("copy D:\\SUB\\DATA.BIN C:\\DATA.BIN")
            got = os.path.join(d, "got.bin")
            batch = os.path.join(d, "batch")
            open(batch, "w").write("get /C/DATA.BIN %s\n" % got)
            subprocess.run(["sftp", "-P", str(agent.port)] + agent.base[3:] + ["-i", agent.key, "-b", batch, "glos@127.0.0.1"],
                           capture_output=True, timeout=300)
            checks["copy"] = rc == 0 and os.path.exists(got) and open(got, "rb").read() == data
            rc, o = out("md D:\\NEW")
            checks["md-refused"] = rc != 0
            # MSCDEX's INT 2Fh 15xxh as programs ask it (C5): tests/dos/cdtest.c's checks, each a line
            rc, o = out("C:\\TEST\\CDTEST.EXE")
            checks["mscdex"] = rc == 0 and "CDTEST done failures=0" in o
            # A DJGPP program's read (its library asks 71A0h, told "not supported" on a CD, and uses 3Dh there)
            rc2, o2 = out("C:\\TEST\\DISKRD.EXE D:\\SUB\\DATA.BIN")
            checks["djgpp-read"] = "DISKRD test=seq32 bytes=70000 " in o2
            if not checks["djgpp-read"]:
                info += " diskrd=%r" % o2[-300:]
            # ... and the SFTP server's
            got2 = os.path.join(d, "got2.txt")
            open(batch, "w").write("get /D/README.TXT %s\n" % got2)
            subprocess.run(["sftp", "-P", str(agent.port)] + agent.base[3:] + ["-i", agent.key, "-b", batch, "glos@127.0.0.1"],
                           capture_output=True, timeout=300)
            checks["sftp-get"] = os.path.exists(got2) and open(got2, "rb").read() == b"hello from GLOS's CD\r\n"
            if not checks["mscdex"]:
                info += " cdtest=%r" % [l for l in o.split("\n") if "FAIL" in l or "done" in l][:8]
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    log = agent.wait()
    checks["found"] = re.search(r'GLOS-CD drive=0 dev=\d+ model="', log) is not None \
        and "GLOS-NATIVE step=drive D: cdrom 0" in log and 'GLOS-CD drive=0 mount=0 label="GLOSTEST"' in log
    checks["clean"] = "GLOS-PANIC" not in log and "GLOS-WARN" not in log
    checks["mscdex-log"] = "GLOS-MSCDEX units=1 first=D header=" in log
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % (tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad) + info), \
        not bad


def cdimage_case(profile, card):
    """N4's images as CD drives (C7): an ISO 9660 image of mkiso.py's on C:, and a CUE sheet whose data track it
    is, mounted natively by glos cdrom mount as the next drive (D:: the PC has no CD-ROM drive here), with no
    CD drive before it. DIR, a file copied off it the same byte for byte, CDTEST's MSCDEX checks on it (the
    driver's header, IOCTL input, READ LONG, a file through DOS); glos cdrom eject: the drive gone; the CUE
    sheet mounted the same way. RetroGPU's run.py as it is (no --cdrom needed)."""
    tag = "cdimage-" + profile
    d = os.path.join(ROOT, "out", tag + "-img")
    src = os.path.join(d, "src")
    subprocess.run(["rm", "-rf", d])
    os.makedirs(os.path.join(src, "SUB"))
    open(os.path.join(src, "README.TXT"), "wb").write(b"hello from an image\r\n")
    data = bytes((i * 37 + (i >> 5)) & 0xFF for i in range(50000))
    open(os.path.join(src, "SUB", "DATA.BIN"), "wb").write(data)
    iso, cue = os.path.join(d, "GAME.ISO"), os.path.join(d, "GAME.CUE")
    mk = subprocess.run([sys.executable, os.path.join(ROOT, "tools/ndos/mkiso.py"), iso, src, "--label", "IMAGECD",
                         "--cue", cue], capture_output=True)
    checks, info = {"image": mk.returncode == 0}, ""
    if not checks["image"]:
        return "  %-22s FAIL image=%r" % (tag, mk.stderr.decode("latin-1")[-300:]), False
    agent = Agent(tag + "-" + card, profile, card, ["--file", iso + "=/TEST/GAME.ISO", "--file", cue + "=/TEST/GAME.CUE",
                                                    "--file", "build/ow/dos/CDTEST.EXE=/TEST/CDTEST.EXE",
                                                    "--cmd", "C:\\TEST\\GLOS.EXE"], timeout=900)
    try:
        checks["listen"] = agent.listening()
        if checks["listen"]:
            out = lambda c: (lambda r: (r[0], (r[1] + r[2]).replace("\r", "")))(agent.ssh(c))
            rc, o = out("glos cdrom")
            checks["none"] = rc == 0 and "No CD drives" in o
            rc, o = out("glos cdrom mount C:\\TEST\\GAME.ISO")
            checks["mount"] = rc == 0 and "D: is C:\\TEST\\GAME.ISO" in o
            if not checks["mount"]:
                info += " mount=%r" % o[-200:]
            rc, o = out("dir D:\\")
            checks["dir"] = rc == 0 and "README   TXT" in o
            rc, o = out("copy D:\\SUB\\DATA.BIN C:\\DATA.BIN")
            got = os.path.join(d, "got.bin")
            batch = os.path.join(d, "batch")
            open(batch, "w").write("get /C/DATA.BIN %s\n" % got)
            subprocess.run(["sftp", "-P", str(agent.port)] + agent.base[3:] + ["-i", agent.key, "-b", batch, "glos@127.0.0.1"],
                           capture_output=True, timeout=300)
            checks["copy"] = rc == 0 and os.path.exists(got) and open(got, "rb").read() == data
            rc, o = out("C:\\TEST\\CDTEST.EXE")
            checks["mscdex"] = rc == 0 and "CDTEST done failures=0" in o
            if not checks["mscdex"]:
                info += " cdtest=%r" % [l for l in o.split("\n") if "FAIL" in l][:6]
            rc, o = out("glos cdrom eject D:")
            rc2, o2 = out("dir D:\\")
            checks["eject"] = rc == 0 and "D: is gone" in o and rc2 != 0
            rc, o = out("glos cdrom mount C:\\TEST\\GAME.CUE")
            rc2, o2 = out("type D:\\README.TXT")
            checks["cue"] = rc == 0 and "hello from an image" in o2
            if not checks["cue"]:
                info += " cue=%r" % (o + o2)[-200:]
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    log = agent.wait()
    checks["clean"] = "GLOS-PANIC" not in log and "GLOS-WARN" not in log
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % (tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad) + info), \
        not bad


def cdimage_audio_case(profile, card):
    """N4's images' audio (C6 with C7): mkiso.py's mixed-mode disc (the data track, then two tone tracks each in
    a BIN of its own after a PREGAP) as files on C:, mounted by glos cdrom mount with no CD-ROM drive (cue.c lays
    the sheet out: three tracks); an SB16 for the mixer. CDTEST audio against it as against a drive: the TOC's
    tracks, PLAY AUDIO busy, the Q channel moving, STOP, RESUME, STOP twice; the play digital (the image's own
    files read by the reader), the card's output (--wav) with track 2's 440 Hz."""
    tag = "cdimgaud-" + profile
    d = os.path.join(ROOT, "out", tag + "-img")
    src = os.path.join(d, "src")
    subprocess.run(["rm", "-rf", d])
    os.makedirs(src)
    open(os.path.join(src, "README.TXT"), "wb").write(b"hello, an image with audio\r\n")
    iso, cue = os.path.join(d, "TONES.ISO"), os.path.join(d, "TONES.CUE")
    mk = subprocess.run([sys.executable, os.path.join(ROOT, "tools/ndos/mkiso.py"), iso, src, "--label", "TONES",
                         "--cue", cue, "--tone", "8", "--tone", "4"], capture_output=True)
    bins = sorted(f for f in os.listdir(d) if f.upper().endswith(".BIN"))
    checks, info = {"image": mk.returncode == 0 and len(bins) == 2}, ""
    if not checks["image"]:
        return "  %-22s FAIL image=%r bins=%r" % (tag, mk.stderr.decode("latin-1")[-300:], bins), False
    files = ["--file", iso + "=/TEST/TONES.ISO", "--file", cue + "=/TEST/TONES.CUE"]
    for b in bins:
        files += ["--file", os.path.join(d, b) + "=/TEST/" + b.upper()]
    agent = Agent(tag + "-" + card, profile, card, files + ["--sound", "sb16", "--wav",
                                                            "--file", "build/ow/dos/CDTEST.EXE=/TEST/CDTEST.EXE",
                                                            "--cmd", "C:\\TEST\\GLOS.EXE"], timeout=900)
    try:
        checks["listen"] = agent.listening()
        if checks["listen"]:
            out = lambda c: (lambda r: (r[0], (r[1] + r[2]).replace("\r", "")))(agent.ssh(c))
            rc, o = out("glos cdrom mount C:\\TEST\\TONES.CUE")
            for _ in range(20):                 # (the serial line can come after the command's answer)
                if "TONES.CUE bps=2048 tracks=3" in agent.log():
                    break
                time.sleep(0.5)
            checks["mount"] = rc == 0 and "D: is C:\\TEST\\TONES.CUE" in o and "tracks=3" in agent.log()
            if not checks["mount"]:
                info += " rc=%d" % rc
            if not checks["mount"]:
                info += " mount=%r" % o[-200:]
            rc, o = out("type D:\\README.TXT")
            checks["data"] = rc == 0 and "an image with audio" in o
            rc, o = out("C:\\TEST\\CDTEST.EXE audio")
            checks["audio"] = rc == 0 and "CDTEST done failures=0" in o
            info += " " + " ".join(l.split(" ", 1)[1] for l in o.split("\n") if l.startswith("CDTEST ") and "PASS" not in l)
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    log = agent.wait()
    checks["clean"] = "GLOS-PANIC" not in log and "GLOS-WARN" not in log
    checks["digital"] = "GLOS-CDAUDIO play digital drive=0" in log
    wav = os.path.join(ROOT, "out", agent.proc.run_name, "audio.wav")
    res = wavcheck_run([sys.executable, os.path.join(MGA, "tools/loopa/wavcheck.py"), wav_for_check(wav), "--tone", "440"],
                       capture_output=True, text=True) if os.path.exists(wav) else None
    checks["tone"] = res is not None and res.returncode == 0
    if not checks["tone"]:
        info += " wav=%r" % ((res.stdout + res.stderr)[-200:] if res else "none")
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % (tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad) + info), \
        not bad


def xdisk_case(profile, card):
    """Disks that come and go (vdos.c's vdos_disk_attach, detach and gone: what the GLOS session's USB mass storage
    calls), natively, with glos testdisk's disk image on C: as the device: a stick of 16 MB (a partition table, one
    FAT16 volume) attached as D:; DIR, TYPE, a file written to it; detach (D: gone); attached again, the file
    still there; gone (pulled out): D: not ready, then no drive."""
    tag = "xdisk-" + profile
    d = os.path.join(ROOT, "out", tag + "-img")
    subprocess.run(["rm", "-rf", d])
    os.makedirs(d)
    stick = os.path.join(d, "STICK.IMG")
    readme = batfile(tag + "/README.TXT", ["hello from a stick"])
    cyls = 32                                   # (32 x 16 x 63 sectors: 16 MB)
    script = "\n".join([
        "set -e", "t=$(mktemp -d)", "trap 'rm -rf $t' EXIT", "export MTOOLS_SKIP_CHECK=1",
        "gcc -m32 -O1 -Ikernel/include -Iinclude -o $t/mkvol tools/ndos/mkvol.c kernel/disk/fatfmt.c kernel/disk/mbr.c "
        "kernel/disk/mbrboot.S kernel/disk/fdboot.S sdk/config/cp.c sdk/config/cp_tables.c",
        "gcc -m32 -O1 -o $t/mkmbr tools/ndos/mkmbr.c kernel/disk/mbr.c kernel/disk/mbrboot.S",
        "$t/mkmbr %d 0 16 > $t/mbr 2> $t/part" % (cyls * 16 * 63), "read start sectors < $t/part",
        "truncate -s %d %s" % (cyls * 16 * 63 * 512, stick), "dd if=$t/mbr of=%s conv=notrunc status=none" % stick,
        "$t/mkvol %s $start $sectors STICK 16" % stick,
        "mcopy -i %s@@$((start * 512)) %s ::README.TXT" % (stick, readme)])
    mk = subprocess.run(["sh", "-c", script], cwd=ROOT, capture_output=True)
    checks, info = {"image": mk.returncode == 0}, ""
    if not checks["image"]:
        return "  %-22s FAIL image=%r" % (tag, mk.stderr.decode("latin-1")[-300:]), False
    agent = Agent(tag + "-" + card, profile, card, ["--file", stick + "=/TEST/STICK.IMG", "--cmd", "C:\\TEST\\GLOS.EXE"],
                  timeout=900)
    try:
        checks["listen"] = agent.listening()
        if checks["listen"]:
            out = lambda c: (lambda r: (r[0], (r[1] + r[2]).replace("\r", "")))(agent.ssh(c))
            rc, o = out("glos testdisk attach C:\\TEST\\STICK.IMG")
            checks["attach"] = rc == 0 and "D:" in o
            if not checks["attach"]:
                info += " attach=%r" % o[-200:]
            rc, o = out("type D:\\README.TXT")
            checks["read"] = rc == 0 and "hello from a stick" in o
            rc, o = out("copy D:\\README.TXT D:\\NEW.TXT")
            rc2, o2 = out("dir D:\\")
            checks["write"] = rc == 0 and "NEW      TXT" in o2
            rc, o = out("glos testdisk detach")
            rc2, o2 = out("dir D:\\")
            checks["detach"] = rc == 0 and rc2 != 0
            rc, o = out("glos testdisk attach C:\\TEST\\STICK.IMG")
            rc2, o2 = out("type D:\\NEW.TXT")
            checks["kept"] = rc == 0 and "hello from a stick" in o2
            rc, o = out("glos testdisk gone")
            rc2, o2 = out("dir D:\\")
            rc3, o3 = out("dir D:\\")
            checks["gone"] = rc == 0 and rc2 != 0 and rc3 != 0
            info += " gone=%r/%r" % (o2.strip()[-60:], o3.strip()[-60:])
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    log = agent.wait()
    checks["logged"] = "GLOS-DISK xdisk attach slot=0" in log and "GLOS-DISK xdisk gone" in log
    checks["clean"] = "GLOS-PANIC" not in log and "GLOS-WARN" not in log
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % (tag, "PASS" if not bad else "FAIL", " " + info if not bad else " failed: " + " ".join(bad) + info), \
        not bad


def ems_case(profile, card):
    """N4's EMS (docs/v1/native-dos.md, E1-E4), natively: GLOS's own LIM 4.0 manager (kernel/vm/ems.c, emsvm.c)
    found and used as programs find and use one: tests/dos/emstest.c's checks (EMMXXXX0 by INT 67h's segment and
    as a device, status, version, the frame, pages allocated, mapped and written through the frame, a page shown
    elsewhere by the page tables, 57h's move, the pages given back)."""
    tag = "ems-" + profile
    agent = Agent(tag + "-" + card, profile, card, ["--file", "build/ow/dos/EMSTEST.EXE=/TEST/EMSTEST.EXE",
                                                    "--cmd", "C:\\TEST\\GLOS.EXE"], timeout=900)
    checks, info = {}, ""
    try:
        checks["listen"] = agent.listening()
        if checks["listen"]:
            rc, o, e = agent.ssh("C:\\TEST\\EMSTEST.EXE")
            o = (o + e).replace("\r", "")
            checks["emstest"] = rc == 0 and "EMSTEST done failures=0" in o
            if not checks["emstest"]:
                info += " %r" % [l for l in o.split("\n") if "FAIL" in l or "done" in l][:6]
            # [memory] ems = 1024 at the next start (64 pages), then off (no EMM: EMSTEST's first check fails, the
            # log says why); the loader reads it into bootinfo v16 (EMS starts before the kernel reads GLOS.CFG)
            checks["set-kb"] = agent.ssh("glos config set memory ems 1024")[0] == 0
            agent.ssh("glos reboot --force", timeout=30)
            # (up again after the restart: the first start's lines come before its command's, which the 486 is
            # slow enough to show)
            checks["kb"] = agent.listening(limit=400, after='GLOS-SSH exec="glos reboot --force"') and \
                re.search(r"GLOS-EMS on frame=\w+ pages=64 kb=1024", agent.log()) is not None
            checks["set-off"] = agent.ssh("glos config set memory ems off")[0] == 0
            agent.ssh("glos reboot --force", timeout=30)
            if agent.listening(limit=400, after="pages=64 kb=1024"):
                rc, o, e = agent.ssh("C:\\TEST\\EMSTEST.EXE")
                checks["off"] = rc != 0 and "EMSTEST name FAIL" in (o + e) and "GLOS-EMS off reason=setting" in agent.log()
            else:
                checks["off"] = False
                info += " no-second-start"
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    log = agent.wait()
    m = re.search(r"GLOS-EMS on frame=(\w+) pages=(\d+)", log)
    checks["on"] = m is not None
    info += " frame=%s pages=%s" % (m.group(1), m.group(2)) if m else " ems=%r" % [l for l in log.split("\n") if "GLOS-EMS" in l][:3]
    checks["clean"] = "GLOS-PANIC" not in log and "GLOS-WARN" not in log
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % (tag, "PASS" if not bad else "FAIL", info if not bad else " failed: " + " ".join(bad) + info), \
        not bad


def card_case(profile, card):
    """N4's display card the BIOS couldn't start (docs/v1/native-dos.md, D1-D3), its setting's ways that need no
    second card: [display] card through the loader's bootinfo 17 to kernel/drv/pcicard.c at the next start, natively.
    A host bridge's address (00:00.0) refused as not a display, an address with nothing there refused as none, the
    display card the BIOS started (by glos pci) placed by the BIOS and its BIOS not run again, auto nothing at all:
    each start's desktop and network up as before. (A second card in Loop A waits for an 86Box that keeps
    gfxcard_2 with a Matrox PCI model; bench C's G450 is the start's own test.)"""
    tag = "card-" + profile
    agent = Agent(tag + "-" + card, profile, card, ["--cmd", "C:\\TEST\\GLOS.EXE"], timeout=1200)
    checks, info = {}, ""

    def start(value, want, none=False):
        """[display] card = value, a restart, and the start's GLOS-CARD lines: want's in them (none: no line)."""
        exec_line = 'GLOS-SSH exec="glos config set display card %s"' % value
        ok = agent.ssh("glos config set display card %s" % value)[0] == 0
        agent.ssh("glos reboot --force", timeout=30)
        up = agent.listening(limit=400, after=exec_line)
        log = agent.log()
        lines = [l for l in log[log.index(exec_line):].split("\n") if "GLOS-CARD" in l] if exec_line in log else []
        good = ok and up and (not lines if none else all(re.search(w, "\n".join(lines)) for w in want))
        return good, lines

    try:
        checks["listen"] = agent.listening()
        if checks["listen"]:
            pci = agent.ssh("glos pci")[1].replace("\r", "").split("\n")
            vga = [l.split()[0] for l in pci if " class=03" in l]
            checks["found"] = bool(vga)
            info += " display=%s" % (vga[0] if vga else "?")
            for key, value, want, none in (
                    ("host-bridge", "00:00.0", [r"GLOS-CARD refused card=00:00\.0 why=not-display"], False),
                    ("absent", "00:1e.7", [r"GLOS-CARD refused card=00:1e\.7 why=none"], False),
                    ("bios-card", vga[0] if vga else "00:00.0",
                     [r"GLOS-CARD placed card=%s by=bios" % re.escape(vga[0] if vga else "?"),
                      r"GLOS-CARD start-skipped card=%s why=the-bios-display" % re.escape(vga[0] if vga else "?")],
                     False),
                    ("auto", "auto", [], True)):
                checks[key], lines = start(value, want, none)
                if not checks[key]:
                    info += " %s=%r" % (key, lines[:4])
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    log = agent.wait()
    checks["clean"] = "GLOS-PANIC" not in log and "GLOS-WARN" not in log
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % (tag, "PASS" if not bad else "FAIL", info if not bad else " failed: " + " ".join(bad) + info), \
        not bad


def cdboot_case(profile, card, free=False):
    """N4's boot CD (C8: `make cd-image`, tools/ndos/cdimage.py): a PC with a blank hard disk and the CD in its
    drive, its BIOS set to start from a CD first (tests/loopa/nvr/cdboot, by run.py --nvr). The BIOS starts the
    CD's El Torito image, the setup floppy with no DOS, as A:; GLOS's own CD driver gives the CD C: (the disk has
    no volume yet). At the PC's own prompt, as setuptext types there: SETUP finds the CD by its GLOSCD.ID, then
    disk 1, all of it, yes, the name cdpc, the US keyboard, yes: DISK INSTALL /FROM:C:\\GLOS. The disk alone (no
    CD) then starts the installed GLOS: its GLOS.CFG the CD's with the name in it, the programs and data files
    there at their sizes. On the bf6 and the 486 (Award's 6.00PG and 4.51PG, each with its CMOS's boot order
    set). Skipped until RetroGPU's run.py has --nvr.

    free: the disk has a FAT volume on its first 32 MB (the CD is then D:) and SETUP's answer is "beside":
    DISK INSTALL /FREE, whose copy of the disk's first sector can't go on the CD nor on the floppy the CD emulates
    (both read-only), so it is kept on the new volume, D:\\GLOS\\DISK1.MBR when GLOS has started from the disk
    (the other volume still C:): the sector as it was before the install."""
    import shutil
    import time
    tag = ("cdbootf-" if free else "cdboot-") + profile
    runpy = cdrom_runpy()
    if not runpy or "--nvr" not in open(runpy).read():
        return "  %-22s SKIP RetroGPU's run.py has no --nvr (LOOPA_RUNPY)" % tag, True
    d = os.path.join(ROOT, "out", tag + "-img")
    subprocess.run(["rm", "-rf", d])
    keys = os.path.join(d, "keys")
    os.makedirs(keys)
    for src, dst in (("hostkey", "HOSTKEY"), ("hostkey.pub", "HOSTKEY.pub"), ("AUTHKEYS", "AUTHKEYS")):
        shutil.copyfile(os.path.join(ROOT, "tests/keys", src), os.path.join(keys, dst))
    iso, disk = os.path.join(d, "glos.iso"), os.path.join(d, "c.img")
    mk = subprocess.run([sys.executable, os.path.join(ROOT, "tools/ndos/cdimage.py"), iso, "--keys", keys],
                        cwd=ROOT, capture_output=True)
    open(disk, "wb").truncate(260 * 16 * 63 * 512)     # (a blank disk of 128 MB)
    if free and mk.returncode == 0:             # (a FAT16 volume on the first 32 MB, the rest free)
        mk = subprocess.run(["sh", "-c", "\n".join([
            "set -e", "t=$(mktemp -d)", "trap 'rm -rf $t' EXIT",
            "gcc -m32 -O1 -Ikernel/include -Iinclude -o $t/mkvol tools/ndos/mkvol.c kernel/disk/fatfmt.c "
            "kernel/disk/mbr.c kernel/disk/mbrboot.S kernel/disk/fdboot.S sdk/config/cp.c sdk/config/cp_tables.c",
            "gcc -m32 -O1 -o $t/mkmbr tools/ndos/mkmbr.c kernel/disk/mbr.c kernel/disk/mbrboot.S",
            "$t/mkmbr %d 0 16 > $t/mbr 2> $t/part" % (64 * 16 * 63), "read start sectors < $t/part",
            "dd if=$t/mbr of=%s conv=notrunc status=none" % disk, "$t/mkvol %s $start $sectors OTHER 16" % disk])],
            cwd=ROOT, capture_output=True)
    sector0 = open(disk, "rb").read(512)
    checks, info = {"image": mk.returncode == 0}, ""
    if not checks["image"]:
        return "  %-22s FAIL image=%r" % (tag, (mk.stdout + mk.stderr).decode("latin-1")[-300:]), False
    cd = "D" if free else "C"
    nvr = os.path.join(ROOT, "tests/loopa/nvr/cdboot", "bf6.nvr" if profile == "bf6" else "hot433a_v451pg.nvr")
    agent = Agent(tag + "a-" + card, profile, card, ["--hdd", disk, "--cdrom", iso, "--nvr", nvr], timeout=1500,
                  files=False)

    def screen():
        return agent.ssh("glos shot --text")[1].replace("\r", "")

    def until(text, limit=120):
        t0 = time.time()
        while time.time() - t0 < limit:
            if text in screen():
                return True
            time.sleep(1)
        return False

    try:
        checks["listen"] = agent.listening()
        if checks["listen"]:
            checks["prompt"] = until("A:\\>", 180)
            text = agent.log()                  # (the drives are said after the network's lines: read at the prompt)
            checks["from-cd"] = "GLOS-BOOT step=start" in text and " disk=00 " in text \
                and "GLOS-NATIVE step=drive %s: cdrom 0" % cd in text
            steps = [("SETUP\\n", "from the CD in %s:\\GLOS" % cd), ("", "Which disk?"), ("1", "How?")] \
                + ([("1", "name on the network")] if free else [("2", "Erase it"), ("y", "name on the network")]) \
                + [("cdpc\\n", "Keyboard?"), ("1", "Put GLOS there now")]
            ok = True
            for keys_, want in steps:
                if keys_:
                    agent.ssh("glos type " + keys_)
                if not until(want):
                    ok = False
                    info += " stuck-before=%r screen=%r" % (want, screen()[-300:])
                    break
            checks["questions"] = ok
            if ok:
                agent.ssh("glos type y")
                t0 = time.time()
                while time.time() - t0 < 900 and not re.search(r"GLOS-DISK install disk=80 .* ok=1", agent.log()):
                    time.sleep(1)
                checks["installed"] = re.search(r"GLOS-DISK install disk=80 .* ok=1", agent.log()) is not None \
                    and until("Take the CD out", 60)
            agent.ssh("glos exit")
            t0 = time.time()
            while time.time() - t0 < 60 and "GLOS-EXIT code=" not in agent.log():
                time.sleep(0.5)
    except subprocess.TimeoutExpired:
        checks["timeout-1"] = False
    agent.proc.kill()
    agent.proc.wait()
    text = agent.log()
    checks["clean-1"] = "GLOS-PANIC" not in text and "GLOS-REFUSE" not in text
    if not checks.get("installed"):
        bad = [k for k, v in checks.items() if not v]
        return "  %-22s FAIL%s failed: %s" % (tag, info, " ".join(bad)), False
    agent = Agent(tag + "b-" + card, profile, card, ["--hdd", disk], timeout=600, files=False)
    try:
        checks["from-disk"] = agent.listening()
        if checks["from-disk"]:
            own = "D" if free else "C"
            cfg = agent.ssh("type %s:\\GLOS\\GLOS.CFG" % own)[1]
            checks["settings"] = "hostname = cdpc" in cfg and "tour = on" in cfg
            if not checks["settings"]:
                info += " cfg=%r" % cfg[-300:]
            listing = agent.ssh("dir %s:\\GLOS" % own)[1].replace(",", "")
            want = {"GLOSK.BIN": "build/kernel/GLOSK.BIN", "NOTEPAD.EXE": "build/apps/NOTEPAD.EXE",
                    "HELP.DAT": "build/apps/HELP.DAT"}
            if free:
                kept = os.path.join(d, "DISK1.MBR")
                want["DISK1.MBR"] = kept
                open(kept, "wb").write(sector0)  # (the size DIR must show; the bytes are compared below)
                got = subprocess.run(["scp", "-q", "-P", str(agent.port)] + agent.opts[agent.opts.index("-o"):]
                                     + ["glos@127.0.0.1:/D/GLOS/DISK1.MBR", kept + ".got"], capture_output=True,
                                     timeout=300)
                checks["mbr-kept"] = got.returncode == 0 and os.path.exists(kept + ".got") \
                    and open(kept + ".got", "rb").read() == sector0
                if not checks["mbr-kept"] and os.path.exists(kept + ".got"):
                    back = open(kept + ".got", "rb").read()
                    info += " mbr-differs-at=%s" % ",".join("%x" % i for i in range(min(len(back), 512))
                                                            if back[i] != sector0[i])[:80]
            def listed(name, size):             # (DIR's line: name, extension, size with its commas taken out)
                base, ext = name.split(".")
                return re.search(r"(?m)^%s\s+%s\s+%d\s" % (base, ext, size), listing) is not None
            missing = [n for n, src in want.items() if not listed(n, os.path.getsize(os.path.join(ROOT, src)))]
            checks["files"] = not missing
            if missing:
                info += " missing=%s dir=%r" % (",".join(missing), listing[-400:])
            agent.ssh("glos exit")
            t0 = time.time()
            while time.time() - t0 < 60 and "GLOS-EXIT code=" not in agent.log():
                time.sleep(0.5)
    except subprocess.TimeoutExpired:
        checks["timeout-2"] = False
    agent.proc.kill()
    agent.proc.wait()
    checks["clean-2"] = "GLOS-PANIC" not in agent.log() and "GLOS-REFUSE" not in agent.log()
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % (tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad) + info), \
        not bad


def cdrom_audio_case(profile, card):
    """N4's CD audio (C6): a mixed-mode disc (mkiso.py --cue: the data track and two tone tracks) in 86Box's
    drive, an SB16 beside it; CDTEST audio: the TOC's tracks through IOCTL input 10 and 11, PLAY AUDIO busy, the
    Q channel's time moving, STOP pausing (the time held), RESUME, STOP twice. The drive reads CD-DA and the mixer
    has the card, so the play is the digital way (cdrom.c's reader, cdda.c, the mixer): the log says so, and the
    card's output (--wav) has track 2's 440 Hz. Skipped as cdrom_case is."""
    tag = "cdaudio-" + profile
    if not cdrom_runpy():
        return "  %-22s SKIP RetroGPU's run.py has no --cdrom (LOOPA_RUNPY)" % tag, True
    d = os.path.join(ROOT, "out", tag + "-img")
    src = os.path.join(d, "src")
    subprocess.run(["rm", "-rf", d])
    os.makedirs(src)
    open(os.path.join(src, "README.TXT"), "wb").write(b"hello, a mixed-mode disc\r\n")
    iso, cue = os.path.join(d, "disc.iso"), os.path.join(d, "disc.cue")
    mk = subprocess.run([sys.executable, os.path.join(ROOT, "tools/ndos/mkiso.py"), iso, src, "--label", "AUDIOCD",
                         "--cue", cue, "--tone", "8", "--tone", "4"], capture_output=True)
    checks, info = {"image": mk.returncode == 0}, ""
    if not checks["image"]:
        return "  %-22s FAIL image=%r" % (tag, mk.stderr.decode("latin-1")[-300:]), False
    agent = Agent(tag + "-" + card, profile, card, ["--cdrom", cue, "--sound", "sb16", "--wav",
                                                    "--file", "build/ow/dos/CDTEST.EXE=/TEST/CDTEST.EXE",
                                                    "--cmd", "C:\\TEST\\GLOS.EXE"], timeout=900)
    try:
        checks["listen"] = agent.listening()
        if checks["listen"]:
            rc, o, e = agent.ssh("C:\\TEST\\CDTEST.EXE audio")
            o = (o + e).replace("\r", "")
            checks["audio"] = rc == 0 and "CDTEST done failures=0" in o
            info += " " + " ".join(l.split(" ", 1)[1] for l in o.split("\n") if l.startswith("CDTEST ") and "PASS" not in l)
            # [sound] cdaudio = analog (at once): the same checks with the drive's own output, no play of GLOS's
            set_line = 'GLOS-SSH exec="glos config set sound cdaudio analog"'
            checks["set-analog"] = agent.ssh("glos config set sound cdaudio analog")[0] == 0
            rc, o, e = agent.ssh("C:\\TEST\\CDTEST.EXE audio")
            o = (o + e).replace("\r", "")
            after = agent.log()
            after = after[after.index(set_line):] if set_line in after else ""
            checks["analog"] = rc == 0 and "CDTEST done failures=0" in o and bool(after) \
                and "GLOS-CDAUDIO play digital" not in after
            if not checks["analog"]:
                info += " analog=%r" % [l for l in o.split("\n") if "FAIL" in l or "done" in l][:4]
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    log = agent.wait()
    checks["clean"] = "GLOS-PANIC" not in log and "GLOS-WARN" not in log
    # (C6: the drive reads CD-DA, the mixer has the SB16, so the play is GLOS's own, read digitally; the drive's
    # own output stays silent, so track 2's 440 Hz in the card's output is the mixer's)
    checks["digital"] = "GLOS-CDAUDIO drive=0 cdda=1" in log and "GLOS-CDAUDIO play digital drive=0" in log
    wav = os.path.join(ROOT, "out", agent.proc.run_name, "audio.wav")
    res = wavcheck_run([sys.executable, os.path.join(MGA, "tools/loopa/wavcheck.py"), wav_for_check(wav), "--tone", "440"],
                       capture_output=True, text=True) if os.path.exists(wav) else None
    checks["tone"] = res is not None and res.returncode == 0
    if not checks["tone"]:
        info += " wav=%r" % ((res.stdout + res.stderr)[-200:] if res else "none")
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % (tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad) + info), \
        not bad


def nboot_upgrade_case(profile, card, fat=16, msdos=False):
    """Phase G's upgrade (docs/v1/native-dos.md): a GLOS that DOS starts made to start by itself on the same volume.
    A hard disk of one partition (FAT16, or a FAT32 one just under 2 GiB, sparse) that starts FreeDOS (GLOS's formatter
    and boot code naming KERNEL.SYS, FreeDOS's kernel and COMMAND.COM from Loop A's boot floppy), its AUTOEXEC.BAT
    starting GLOS from C:\\GLOS while C:\\GLOS\\HOSTED.ON is there. 1: FreeDOS and GLOS on it; DISK 1 INSTALL 1 says
    what it would do, then does it (/Y): GLOSLDR.SYS in C:\\, the boot sector kept as C:\\GLOS\\BOOTSECT.DOS, GLOS's
    boot code in its place with the volume's figures as they were, the disk's first sector untouched. 2: the disk
    alone, no key: the start-up menu offers FreeDOS on GLOS's volume, and GLOS starts natively. 3: 2 pressed at the
    menu: FreeDOS starts from the kept sector (HOSTED.ON was deleted in 1: its AUTOEXEC.BAT ends the run).

    msdos: a copy of the private MS-DOS 7.1 disk (tools/ndos/msdos-image.sh's FAT32 volume, outside the repository:
    MS-DOS's files are private) with GLOS in C:\\GLOS and an AUTOEXEC.BAT of the test's; MS-DOS 7.1's boot code
    goes on in the volume's third sector, which must be as it was. Skipped where that disk isn't."""
    import time
    tag = "nupg%s-%s" % ("m" if msdos else fat, profile)
    d = os.path.join(ROOT, "out", tag + "-img")
    os.makedirs(d, exist_ok=True)
    disk = os.path.join(d, "c.img")
    private = os.path.join(os.environ.get("MGA_CACHE", os.path.expanduser("~/.cache/mga-glide")), "msdos71-img")
    if msdos:
        if not os.path.exists(os.path.join(private, "c.img")):
            return "  %-22s SKIP no MS-DOS 7.1 disk (tools/ndos/msdos-image.sh)" % tag, True
        disk, fat = os.path.join(private, "upg-%s.img" % profile), 32
    sysname = "Windows 95/98" if msdos else "FreeDOS"
    cfg = batfile(tag + "/GLOS.CFG", ["; jobs.py nboot: hosted, then upgraded"])
    auto = batfile(tag + "/AUTOEXEC.BAT", ["@ECHO OFF", "C:\\SERSAY.COM HX-FREEDOS started",
                                           "IF EXIST C:\\GLOS\\HOSTED.ON C:\\GLOS\\GLOS.EXE", "C:\\SERSAY.COM HX-DONE 0"])
    flag = batfile(tag + "/HOSTED.ON", ["on"])
    gold = subprocess.run([os.path.join(MGA, "tools/loopa/mkgolden.sh")], capture_output=True,
                          cwd=MGA).stdout.decode().strip().splitlines()[-1]
    cyls = 64 if fat == 16 else 4161            # (32 MB; or past FAT16's most, FAT32, yet under 2 GiB: the 32-bit
                                                # image tools open no larger file)
    script = "\n".join([
        "set -e", "t=$(mktemp -d)", "trap 'rm -rf $t' EXIT", "export MTOOLS_SKIP_CHECK=1"] + ([
        # (the private disk copied, its own AUTOEXEC.BAT replaced in the copy: it starts GLOS)
        "cp %s %s" % (os.path.join(private, "c.img"), disk),
        "start=$(python3 -c \"import sys; print(int.from_bytes(open(sys.argv[1], 'rb').read(512)[454:458], 'little'))\" %s)"
        % disk, "i=%s@@$((start * 512))" % disk,
        "mcopy -o -i $i %s ::AUTOEXEC.BAT" % auto] if msdos else [
        "gcc -m32 -O1 -Ikernel/include -Iinclude -o $t/mkvol tools/ndos/mkvol.c kernel/disk/fatfmt.c kernel/disk/mbr.c "
        "kernel/disk/mbrboot.S kernel/disk/fdboot.S sdk/config/cp.c sdk/config/cp_tables.c",
        "gcc -m32 -O1 -o $t/mkmbr tools/ndos/mkmbr.c kernel/disk/mbr.c kernel/disk/mbrboot.S",
        "rm -f %s" % disk, "$t/mkmbr %d 0 16 > $t/mbr 2> $t/part" % (cyls * 16 * 63), "read start sectors < $t/part",
        "truncate -s %d %s" % (cyls * 16 * 63 * 512, disk), "dd if=$t/mbr of=%s conv=notrunc status=none" % disk,
        "MKVOL_BOOT='KERNEL  SYS' $t/mkvol %s $start $sectors FREEDOS 16" % disk,
        "i=%s@@$((start * 512))" % disk,
        "mcopy -i %s/boot.img ::KERNEL.SYS $t/" % gold,
        "mcopy -i %s/boot.img ::COMMAND.COM $t/ 2> /dev/null || mcopy -i %s/boot.img ::FREEDOS/BIN/COMMAND.COM $t/" % (gold, gold),
        "mcopy -i $i $t/KERNEL.SYS $t/COMMAND.COM %s %s ::" % (os.path.join(MGA, "build/ow/dos/SERSAY.COM"), auto)]) + [
        "mmd -i $i ::GLOS ::GLOS/KEYS",
        "mcopy -i $i build/ow/GLOS.EXE build/kernel/GLOSK.BIN build/glos/COMMAND.COM build/ow/GLOSLDR.SYS %s %s ::GLOS/"
        % (cfg, flag),
        "mcopy -i $i tests/keys/hostkey ::GLOS/KEYS/HOSTKEY", "mcopy -i $i tests/keys/AUTHKEYS ::GLOS/KEYS/AUTHKEYS"])
    mk = subprocess.run(["sh", "-c", script], cwd=ROOT, capture_output=True)
    checks, info = {"image": mk.returncode == 0}, ""
    if not checks["image"]:
        return "  %-22s FAIL image=%r" % (tag, mk.stderr.decode("latin-1")[-400:]), False
    mbr0 = open(disk, "rb").read(512)
    start = int.from_bytes(mbr0[446 + 8:446 + 12], "little")

    def vbr(k=0):
        with open(disk, "rb") as f:
            f.seek((start + k) * 512)
            return f.read(512)

    vbr0, third0 = vbr(), vbr(2)
    bpb = (11, 90) if fat == 32 else (11, 62)   # (the volume's figures: what GLOS's boot code must keep)

    def stopped(agent):
        t0 = time.time()
        while time.time() - t0 < 60 and "GLOS-EXIT code=" not in agent.log():
            time.sleep(0.5)
        agent.proc.kill()
        agent.proc.wait()
        return agent.log()

    # 1: FreeDOS, GLOS started by its AUTOEXEC.BAT; the upgrade.
    agent = Agent(tag + "a-" + card, profile, card, ["--hdd", disk], timeout=1200, files=False)
    try:
        checks["listen"] = agent.listening()
        if checks["listen"]:
            disk_cmd = lambda a, t=180: (lambda r: (r[0], (r[1] + r[2]).replace("\r", "")))(agent.ssh("disk " + a, timeout=t))
            rc, out = disk_cmd("1 install 1")
            checks["asks"] = rc == 2 and "Nothing was done. To do it: DISK 1 INSTALL 1 /Y" in out \
                and "BOOTSECT.DOS" in out and ("Windows 95/98's or MS-DOS 7's" if msdos else "FreeDOS's") in out
            if not checks["asks"]:
                info += " asks=%r" % out[-400:]
            rc, out = disk_cmd("1 install 1 /y", 300)
            checks["upgrade"] = rc == 0 and "Done. Restarted, the PC starts GLOS by itself" in out
            if not checks["upgrade"]:
                info += " upgrade=%r" % out[-400:]
            rc, out = disk_cmd("1 install 1", 120)
            checks["again"] = rc == 0 and "starts GLOS by itself already" in out
            ls = agent.ssh("dir /a C:\\")
            checks["loader"] = ls[0] == 0 and "GLOSLDR" in ls[1]
            agent.ssh("del C:\\GLOS\\HOSTED.ON")
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = stopped(agent)
    checks["clean-1"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["logged"] = re.search(r"GLOS-DISK upgrade disk=80 part=1 fat=%d loader=\d+ kept=C:\\GLOS\\BOOTSECT.DOS" % fat,
                                 text) is not None
    vbr1 = vbr()
    kept = subprocess.run(["mtype", "-i", "%s@@%d" % (disk, start * 512), "::GLOS/BOOTSECT.DOS"], capture_output=True,
                          env=dict(os.environ, MTOOLS_SKIP_CHECK="1")).stdout
    checks["mbr-kept"] = open(disk, "rb").read(512) == mbr0
    checks["sector-kept"] = kept == vbr0
    checks["glos-code"] = b"GLOSLDR SYS" in vbr1 and vbr1[bpb[0]:bpb[1]] == vbr0[bpb[0]:bpb[1]] and vbr1[510:] == b"\x55\xaa"
    checks["third-kept"] = vbr(2) == third0     # (MS-DOS 7.1's FAT32 code goes on there)
    if not checks.get("upgrade"):
        bad = [k for k, v in checks.items() if not v]
        return "  %-22s FAIL%s failed: %s" % (tag, info, " ".join(bad)), False
    # 2: the disk alone, no key: the menu, then GLOS by itself.
    agent = Agent(tag + "b-" + card, profile, card, ["--hdd", disk], timeout=600, files=False)
    try:
        checks["native"] = agent.listening()
        if checks["native"]:
            ls = agent.ssh("dir C:\\GLOS")
            checks["runs"] = ls[0] == 0 and "BOOTSECT" in ls[1]
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout-2"] = False
    text = stopped(agent)
    checks["menu"] = ("GLOS-BOOT dos-here partition=1 %s" % sysname) in text and ("  2  %s (on GLOS's volume)" % sysname) in text \
        and "GLOS-BOOT menu chosen=1 glos" in text and "GLOS-BOOT step=start" in text
    checks["clean-2"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-REFUSE" not in text
    if not checks["menu"]:
        info += " log=%r" % [l for l in text.split("\n") if "GLOS-BOOT" in l or "  2  " in l][:8]
    # 3: 2 pressed at the menu: FreeDOS from the kept sector.
    st, serial = run(tag + "c", ["--hdd", disk, "--machine", profile, "--timeout", "120", "--idle", "100",
                                 "--keys", "@GLOS-BOOT menu choices,1:0x03"])
    checks["dos-again"] = ("GLOS-BOOT menu chosen=2 partition=1 %s" % sysname) in serial and "HX-FREEDOS started" in serial
    if not checks["dos-again"]:
        info += " dos=%r" % serial[-300:]
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % (tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad) + info), \
        not bad


def nboot_dual_case(profile, card, msdos=False):
    """GLOS installed beside another system, and the start-up menu (docs/v1/native-dos.md, the boot manager). A hard
    disk with FreeDOS on its first partition (GLOS's formatter and boot code naming KERNEL.SYS, FreeDOS's kernel and
    COMMAND.COM from Loop A's boot floppy, an AUTOEXEC.BAT that says so on COM1) and free space after it; GLOS
    started from a floppy beside it. DISK 1 INSTALL /FREE makes a second partition there and puts GLOS in it, the
    first entry and its volume untouched. The PC then started from the disk alone: GLOS's loader shows its menu
    and, no key pressed, starts GLOS from the second partition (the first is still the active one); started
    again with 2 pressed at the menu, FreeDOS starts from the first.

    msdos: the disk is the private MS-DOS 7.1 one (tools/ndos/msdos-image.sh's: a FAT32 partition, as Windows 98's
    is; its AUTOEXEC.BAT runs DOSDIFF and NDOSTEST and says HX-DONE) with free space added after it, a copy kept
    beside it outside the repository (MS-DOS's files are private). Its partition's every sector is as it was after
    GLOS is installed and has run; MS-DOS then starts from the menu. Skipped where that disk isn't."""
    import hashlib
    import time
    tag = "ndual%s-%s" % ("m" if msdos else "", profile)
    d = os.path.join(ROOT, "out", tag + "-img")
    os.makedirs(d, exist_ok=True)
    fimg, disk = os.path.join(d, "a.img"), os.path.join(d, "c.img")
    private = os.path.join(os.environ.get("MGA_CACHE", os.path.expanduser("~/.cache/mga-glide")), "msdos71-img")
    if msdos:
        if not os.path.exists(os.path.join(private, "c.img")):
            return "  %-22s SKIP no MS-DOS 7.1 disk (tools/ndos/msdos-image.sh)" % tag, True
        disk = os.path.join(private, "dual-%s.img" % profile)
    cfg = batfile(tag + "/GLOS.CFG", ["; jobs.py nboot: GLOS beside another system"])
    auto = batfile(tag + "/AUTOEXEC.BAT", ["@ECHO OFF", "SERSAY HX-FREEDOS started", "SERSAY HX-DONE 0"])
    gold = subprocess.run([os.path.join(MGA, "tools/loopa/mkgolden.sh")], capture_output=True,
                          cwd=MGA).stdout.decode().strip().splitlines()[-1]
    first = 64 * 16 * 63                        # (the first partition's disk: 32 MB; then 100 MB free)
    script = "\n".join([
        "set -e", "t=$(mktemp -d)", "trap 'rm -rf $t' EXIT", "export MTOOLS_SKIP_CHECK=1",
        "gcc -m32 -O1 -Ikernel/include -Iinclude -o $t/mkvol tools/ndos/mkvol.c kernel/disk/fatfmt.c kernel/disk/mbr.c "
        "kernel/disk/mbrboot.S kernel/disk/fdboot.S sdk/config/cp.c sdk/config/cp_tables.c",
        "gcc -m32 -O1 -o $t/mkmbr tools/ndos/mkmbr.c kernel/disk/mbr.c kernel/disk/mbrboot.S",
        # the floppy GLOS starts from
        "rm -f %s %s" % (fimg, disk), "truncate -s 1474560 %s" % fimg, "$t/mkvol %s 0 2880 GLOSFLOPPY 2 0" % fimg,
        "mcopy -i %s build/ow/GLOSLDR.SYS ::GLOSLDR.SYS" % fimg, "mmd -i %s ::GLOS ::GLOS/KEYS" % fimg,
        # (the packed kernel, as nfloppy.py's and every install's: the plain one and GLOSLDR.SYS outgrew 1.44 MB with
        # C1's shell tools, gate 71, 2026-11-27)
        "mcopy -i %s build/kernel/GLOSK.PAK ::GLOS/GLOSK.BIN" % fimg,
        "mcopy -i %s build/glos/COMMAND.COM %s ::GLOS/" % (fimg, cfg),
        "mcopy -i %s tests/keys/hostkey ::GLOS/KEYS/HOSTKEY" % fimg,
        "mcopy -i %s tests/keys/AUTHKEYS ::GLOS/KEYS/AUTHKEYS" % fimg,
        # the disk: FreeDOS on its first 32 MB; or MS-DOS 7.1's own, longer
        ] + ([
        "cp %s %s" % (os.path.join(private, "c.img"), disk),
        # (4,600 cylinders more, 2.2 GB, sparse: GLOS's partition is then FAT32 by the LBA calls and ends past
        # cylinder 1023, as on the owner's PCChips M925G beside Windows 98)
        "truncate -s %d %s" % (os.path.getsize(os.path.join(private, "c.img")) + 4600 * 16 * 63 * 512, disk)] if msdos else [
        "$t/mkmbr %d 0 16 > $t/mbr 2> $t/part" % first, "read start sectors < $t/part",
        "truncate -s %d %s" % ((64 + 200) * 16 * 63 * 512, disk), "dd if=$t/mbr of=%s conv=notrunc status=none" % disk,
        "MKVOL_BOOT='KERNEL  SYS' $t/mkvol %s $start $sectors FREEDOS 16" % disk,
        "i=%s@@$((start * 512))" % disk,
        "mcopy -i %s/boot.img ::KERNEL.SYS $t/" % gold,
        "mcopy -i %s/boot.img ::COMMAND.COM $t/ 2> /dev/null || mcopy -i %s/boot.img ::FREEDOS/BIN/COMMAND.COM $t/" % (gold, gold),
        "mcopy -i $i $t/KERNEL.SYS $t/COMMAND.COM %s %s ::" % (os.path.join(MGA, "build/ow/dos/SERSAY.COM"), auto)]))
    mk = subprocess.run(["sh", "-c", script], cwd=ROOT, capture_output=True)
    checks, info = {"image": mk.returncode == 0}, ""
    if not checks["image"]:
        return "  %-22s FAIL image=%r" % (tag, mk.stderr.decode("latin-1")[-400:]), False
    sector0 = open(disk, "rb").read(512)
    table0 = sector0[446:462]
    one = r"  1  FAT32 \[0[cC]\] +\d+ MB  active" if msdos else r"  1  FAT16 \[04\] +\d+ MB  active +volume FREEDOS"

    def first_partition():                      # (every sector of it, summed)
        e = open(disk, "rb").read(512)[446:462]
        with open(disk, "rb") as f:
            f.seek(int.from_bytes(e[8:12], "little") * 512)
            return hashlib.sha256(f.read(int.from_bytes(e[12:16], "little") * 512)).hexdigest()

    sum0 = first_partition()

    def stopped(agent):
        t0 = time.time()
        while time.time() - t0 < 60 and "GLOS-EXIT code=" not in agent.log():
            time.sleep(0.5)
        agent.proc.kill()
        agent.proc.wait()
        return agent.log()

    # 1: from the floppy, GLOS put beside FreeDOS.
    agent = Agent(tag + "a-" + card, profile, card, ["--hdd", disk, "--floppy", fimg], timeout=1500, files=False)
    try:
        checks["listen"] = agent.listening()
        if checks["listen"]:
            disk_cmd = lambda a, t=180: (lambda r: (r[0], (r[1] + r[2]).replace("\r", "")))(agent.ssh("disk " + a, timeout=t))
            rc, out = disk_cmd("1")
            checks["before"] = rc == 0 and re.search(one, out) is not None and "runs from" not in out
            rc, out = disk_cmd("1 install /free")
            checks["asks"] = rc == 2 and "Nothing was done" in out and "stay as they are" in out
            # /SET: settings for GLOS.CFG's copy, checked first (the setup floppy's installer gives the PC's name and
            # its keyboard so); a setting that doesn't exist, and a value the schema refuses, refused before anything
            rc1, out1 = disk_cmd("1 install /free /set:net.bogus=1 /y")
            rc2, out2 = disk_cmd("1 install /free /set:region.layout=xx /y")
            checks["set-refused"] = rc1 == 2 and "no such setting: [net] bogus" in out1 and rc2 == 2 \
                and "[region] layout = xx" in out2 and "Done" not in out1 + out2
            if not checks["set-refused"]:
                info += " set-refused=%r" % (out1[-150:] + out2[-150:])
            rc, out = disk_cmd("1 install /free /set:net.hostname=dualpc /set:region.layout=uk /y", 900)
            m = re.search(r"Done: (\d+) files, (\d+) KB, in (\d+) seconds", out)
            checks["install"] = rc == 0 and m is not None and "after a menu" in out and "is kept in A:\\GLOS\\DISK1.MBR" in out
            kept = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos dd if=a:\\glos\\disk1.mbr of=-"], capture_output=True,
                                  timeout=120).stdout
            # (and the other system's volume is C: here already, as it is when that system runs)
            other = agent.ssh("dir /a C:\\")
            checks["c-other"] = other[0] == 0 and ("IO" in other[1] if msdos else "KERNEL" in other[1])
            if not checks["c-other"]:
                info += " c-other=%r" % (other[1] + other[2])[-200:]
            checks["first-saved"] = kept[:512] == sector0
            info += " install=%s" % (m.group(0) if m else repr(out[-300:]))
            rc, out = disk_cmd("1")
            checks["after"] = rc == 0 and re.search(one, out) is not None \
                and re.search(r"  2  FAT32 \[0[cC]\] +\d+ MB +volume GLOS" if msdos
                              else r"  2  FAT16 \[0?6\] +\d+ MB +volume GLOS", out) is not None
            if not checks["after"]:
                info += " after=%r" % out[-300:]
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = stopped(agent)
    checks["clean-1"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    used_floppy = os.path.join(ROOT, "out", agent.proc.run_name, "vm", "boot.img")     # (run.py's copy: the one GLOS ran from)
    sector = open(disk, "rb").read(512)
    checks["first-kept"] = sector[446:462] == table0 and sector[462 + 4] != 0 and sector[462] == 0
    start2 = int.from_bytes(sector[462 + 8:462 + 12], "little")
    if not checks.get("install"):
        bad = [k for k, v in checks.items() if not v]
        return "  %-22s FAIL%s failed: %s" % (tag, info, " ".join(bad)), False
    # 2: the disk alone, no key: the menu, then GLOS from its own partition.
    agent = Agent(tag + "b-" + card, profile, card, ["--hdd", disk], timeout=600, files=False)
    try:
        checks["glos"] = agent.listening()
        if checks["glos"]:
            # (the letters are MS-DOS's: the other system's volume stays C:, GLOS's own is D:; a file written to C:
            # by GLOS and read back, then removed: the other's volume is as it was, byte for byte, below)
            ls = agent.ssh("dir D:\\GLOS")
            job = agent.ssh("D:\\GLOS\\COMMAND.COM /C VER")
            checks["runs"] = ls[0] == 0 and "GLOSK" in ls[1] and job[0] == 0 and "GLOS" in job[1]
            # (/SET's settings in GLOS.CFG's copy, the floppy's own as it was: the image's, read below)
            cfgt = agent.ssh("type D:\\GLOS\\GLOS.CFG")
            checks["set-copied"] = cfgt[0] == 0 and "hostname = dualpc" in cfgt[1] and "layout = uk" in cfgt[1] \
                and "; jobs.py nboot: GLOS beside another system" in cfgt[1]
            if not checks["set-copied"]:
                info += " cfg=%r" % cfgt[1][-200:]
            other = agent.ssh("dir /a C:\\")
            cd = agent.ssh("cd")
            checks["letters"] = other[0] == 0 and ("IO" in other[1] if msdos else "KERNEL" in other[1]) \
                and "GLOSK" not in other[1] and cd[1].strip().upper().startswith("D:")
            if not checks["letters"]:
                info += " letters=%r cd=%r" % ((other[1] + other[2])[-200:], cd[1])
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout-2"] = False
    text = stopped(agent)
    checks["menu"] = "This disk can start:" in text and re.search(r"  2  .* \(partition 1, \d+ MB\)", text) is not None \
        and "GLOS-BOOT menu chosen=1 glos" in text
    checks["volume"] = re.search(r"GLOS-NATIVE step=c dl=80 disk=\S+ .* base=%d mount=0 drive=D" % start2, text) is not None \
        and re.search(r"GLOS-NATIVE step=drive C: dl=80 disk=\S+ base=\d+ type=\w+ mount=0", text) is not None
    checks["clean-2"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-REFUSE" not in text
    if not (checks["menu"] and checks["volume"]):
        info += " log=%r" % [l for l in text.split("\n") if "menu" in l or "step=c" in l or "step=disk" in l][:6]
    checks["untouched"] = first_partition() == sum0    # (GLOS installed, and run: not a byte of the other's)
    floppy_cfg = [subprocess.run(["mtype", "-i", f, "::GLOS/GLOS.CFG"], capture_output=True,
                                 env=dict(os.environ, MTOOLS_SKIP_CHECK="1")).stdout for f in (fimg, used_floppy)]
    checks["floppy-cfg-kept"] = floppy_cfg[0] == floppy_cfg[1] and b"jobs.py nboot" in floppy_cfg[1]
    # 3: 2 pressed at the menu: FreeDOS (or MS-DOS 7.1, which runs its AUTOEXEC.BAT's programs), from the first partition.
    st, serial = run(tag + "c", ["--hdd", disk, "--machine", profile, "--timeout", "400" if msdos else "120",
                                 "--idle", "200", "--keys", "@GLOS-BOOT menu choices,1:0x03"])
    checks["other"] = ("GLOS-BOOT menu chosen=2 partition=1 %s" % ("Windows 95/98" if msdos else "FreeDOS")) in serial \
        and ("HX-DONE 0" if msdos else "HX-FREEDOS started") in serial and "GLOS-BOOT step=enter" not in serial
    if not checks["other"]:
        info += " other=%r" % serial[-300:]
    checks["table-kept"] = open(disk, "rb").read(512)[446:510] == sector[446:510]     # (it was the active one: no write)
    if not msdos:
        # 4 and 5: GLOS.CFG's [boot] (the schema's, sdk/config/cfg.c; read by the loader before its menu), written
        # into GLOS's own volume. 4: default = dos at once, both entries' names given: the other system starts with
        # no key. 5: default = partition 1, timeout off: the menu waits; 2 pressed: the other system.
        def boot_cfg(lines):
            c = batfile(tag + "/BOOTCFG.CFG", ["; jobs.py nboot: [boot]", "[boot]"] + lines)
            r = subprocess.run(["mcopy", "-o", "-i", "%s@@%d" % (disk, start2 * 512), c, "::GLOS/GLOS.CFG"],
                               env=dict(os.environ, MTOOLS_SKIP_CHECK="1"), capture_output=True)
            return r.returncode == 0
        checks["cfg-written"] = boot_cfg(["default = dos", "timeout = 0", "glos_name = My GLOS", "dos_name = Old DOS"])
        st, serial = run(tag + "d", ["--hdd", disk, "--machine", profile, "--timeout", "120", "--idle", "100"])
        checks["cfg-dos"] = "GLOS-BOOT cfg default=d0 timeout=0 glos_name=My GLOS dos_name=Old DOS" in serial \
            and "  1  My GLOS" in serial and "  2  Old DOS (partition 1" in serial \
            and "GLOS-BOOT menu chosen=2 partition=1 Old DOS" in serial and "HX-FREEDOS started" in serial \
            and "GLOS-BOOT step=enter" not in serial
        if not checks["cfg-dos"]:
            info += " cfg-dos=%r" % [l for l in serial.split("\n") if "GLOS-BOOT" in l or "  1  " in l or "  2  " in l][:8]
        boot_cfg(["default = partition 1", "timeout = off"])
        st, serial = run(tag + "e", ["--hdd", disk, "--machine", profile, "--timeout", "120", "--idle", "100",
                                     "--keys", "@Press 1 to,1:0x03"])
        checks["cfg-off"] = "GLOS-BOOT cfg default=p1 timeout=-1" in serial and "default=2 timeout=-1" in serial \
            and "Press 1 to 2 (Enter: FreeDOS)" in serial and "GLOS-BOOT menu chosen=2 partition=1 FreeDOS" in serial \
            and "HX-FREEDOS started" in serial
        if not checks["cfg-off"]:
            info += " cfg-off=%r" % [l for l in serial.split("\n") if "GLOS-BOOT" in l or "Press" in l][:8]
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % (tag, "PASS" if not bad else "FAIL", info, "" if not bad else " failed: " + " ".join(bad)), \
        not bad


def ndos_case(profile, card):
    """A native machine (docs/v1/native-dos.md, native-DOS sessions, NS1: kernel/vm/ndm.c): GLOS's second V86 machine,
    no DOS under it, its INT 21h GLOS's own. Through the agent, twice (the first machine's memory and thread
    gone before the next): NDOS's test program HELLO writes by 09h and 02h, asks 30h (7.10), ends by 4Ch with
    42; what it wrote comes back as the command's output, 42 as its exit code; nothing unanswered; the system VM
    goes on as before (VER), and GLOS's free memory is what it was. NS1c: the scratch disk made a native volume, a
    .COM copied there from C: and run with its tail. NS2: NDOSTEST (Open Watcom's C library over GLOS's own DOS:
    files, folders, searches, memory, EXEC of itself as a child, date and time) under the DOS beside GLOS first (the
    reference), then copied to the native volume and run in a native machine: 0 failures both times, the children's
    words and codes, no fault; what its C library asked that isn't answered yet is shown. DOSDIFF in a native
    machine: every line MS-DOS 7.1's (tests/dos/dosdiff.msdos71.txt) but DOSDIFF_KNOWN's. NS3: CONTEST with
    what's typed on the command's standard input (a line by 0Ah, a key by INT 16h, 08h, Ctrl-C into its own INT
    23h, the timer by INT 1Ch and the tick count), and Ctrl-C ending it when it has no handler."""
    tag = "%s-%s" % (profile, card)
    prog = os.path.join(ROOT, "out", "bat", "ndos", "NHELLO.COM")
    os.makedirs(os.path.dirname(prog), exist_ok=True)
    open(prog, "wb").write(ndos_nhello())
    extra = ["--file", os.path.join(LFN, "DOSLFN.COM") + "=/TEST/DOSLFN.COM"] if NATIVE else []
    agent = Agent("ndos-" + tag, profile, card, extra + ["--scratch-hdd", "64", "--file", prog + "=/TEST/NHELLO.COM",
                                                 "--file", "build/ow/dos/NDOSTEST.EXE=/TEST/NDOSTEST.EXE",
                                                 "--file", "build/ow/dos/DOSDIFF.EXE=/TEST/DOSDIFF.EXE",
                                                 "--file", "build/ow/dos/CONTEST.EXE=/TEST/CONTEST.EXE",
                                                 "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"],
                  timeout=1200)
    want = "Hello from GLOS's own DOS\r\n!7.10\r\n"
    checks, info = {"listen": agent.listening()}, ""

    seen = []

    def mem():                                  # free and the disk cache's (which gives its frames back at need)
        t = agent.ssh("glos mem")[1]
        f, c, h = re.search(r"free_kb=(\d+)", t), re.search(r"cache kb=(\d+)", t), re.search(r"heap_kb=(\d+)", t)
        v = int(f.group(1)) + (int(c.group(1)) if c else 0) if f else -1
        seen.append("%d/h%s" % (v, h.group(1) if h else "?"))
        return v
    try:
        if checks["listen"]:
            runs = [agent.ssh("glos ndos run hello")]       # (a first run: the heap grows to its size once)
            vals = [mem()]
            for _ in range(5):                  # (a leak grows with every run; the heap settling doesn't)
                runs.append(agent.ssh("glos ndos run hello"))
                vals.append(mem())
            before, after = vals[1], vals[-1]   # (the heap grows to its high-water mark in a run or two: seen
                                                # 2026-11-22 on the bf6, 829 KB to 1021 KB once, then flat)
            ver = agent.ssh("ver")
            if NATIVE:                          # (DOSLFN, as an AUTOEXEC.BAT has it: GLOS's DOS says why it doesn't run it)
                dl = agent.ssh("C:\\TEST\\DOSLFN.COM")
                checks["doslfn"] = dl[0] == 0 and "long names are built into GLOS" in dl[1]
                if not checks["doslfn"]:
                    info += " doslfn=%r/%d" % (dl[1][-120:], dl[0])
            # NS1c: a native volume on the scratch disk, a program copied onto it from C:, run from it.
            disks = agent.ssh("glos ndos disks")[1]
            blank = re.search(r"^(\d+) ata \d+ MB .* blank\r?$", disks, re.M)
            n = blank.group(1) if blank else "9"
            fmt = agent.ssh("glos ndos format " + n)
            disks2 = agent.ssh("glos ndos disks")[1]
            cp = agent.ssh("glos ndos copy C:\\TEST\\NHELLO.COM N:\\NHELLO.COM")
            ls = agent.ssh("glos ndos dir N:\\")
            nrun = agent.ssh("glos ndos run N:\\NHELLO.COM abc")
            checks["format"] = bool(blank) and fmt[0] == 0 and "a native volume" in fmt[1] \
                and re.search(r"^%s ata .* native\r?$" % n, disks2, re.M) is not None
            checks["copy"] = cp[0] == 0 and "NDOS COPY: %d bytes" % len(ndos_nhello()) in cp[1] and "NHELLO.COM" in ls[1]
            checks["native-run"] = nrun[0] == 4 and nrun[1] == "Loaded from the native volume: abc\r\n"
            # NS2: NDOSTEST under the DOS beside GLOS (the reference), then in a native machine. Its date check needs
            # GLOS's clock set (the emulator's starts at 1980): SNTP's answer waited for first. A lost first answer
            # is asked again 20 s later (lwipopts.h), which NDOSTEST used to beat (gate 67 on devserver, 11-26).
            t0 = time.time()
            while "GLOS-TIME set by=sntp" not in agent.log() and time.time() - t0 < 60:
                time.sleep(2)
            checks["clock-set"] = "GLOS-TIME set by=sntp" in agent.log()
            agent.ssh("cd \\TEST")
            ref = agent.ssh("C:\\TEST\\NDOSTEST.EXE ref two")
            agent.ssh("cd \\")
            cp2 = agent.ssh("glos ndos copy C:\\TEST\\NDOSTEST.EXE N:\\NDOSTEST.EXE")
            nt = agent.ssh("glos ndos run N:\\NDOSTEST.EXE NATIVE two")
            checks["ndostest-ref"] = ref[0] == 0 and "NDOSTEST: 0 failures" in ref[1]
            checks["ndostest"] = cp2[0] == 0 and nt[0] == 0 and "NDOSTEST: 0 failures" in nt[1] \
                and "child: 7 word" in nt[1] and "child: 0 again" in nt[1]
            # ... and DOSDIFF in a native machine, its lines MS-DOS 7.1's.
            cp3 = agent.ssh("glos ndos copy C:\\TEST\\DOSDIFF.EXE N:\\DOSDIFF.EXE")
            dd = agent.ssh("glos ndos run N:\\DOSDIFF.EXE")
            diffs = dosdiff_compare(dd[1])
            checks["dosdiff"] = cp3[0] == 0 and dd[0] == 0 and "DOSDIFF end" in dd[1] and not diffs
            if not checks["dosdiff"]:
                info += " dosdiff(%d)=%r" % (len(diffs), diffs[:10] if diffs else dd[1][-300:])
            # NS3: the console, typed on the command's standard input: a line, a key, Ctrl-C into the program's
            # own INT 23h, the timer; and Ctrl-C with no handler of its own, which ends it.
            cp4 = agent.ssh("glos ndos copy C:\\TEST\\CONTEST.EXE N:\\CONTEST.EXE")
            ct = agent.ssh("glos ndos run N:\\CONTEST.EXE", input=b"Ada\rkm\x03x")
            ctc = agent.ssh("glos ndos run N:\\CONTEST.EXE CTRLC", input=b"\x03")
            checks["console"] = cp4[0] == 0 and ct[0] == 0 and \
                "CONTEST line=Ada key=256B ch=m c23=1 after=x ticks=ok bios=ok" in ct[1]
            checks["ctrl-c"] = ctc[0] == 0 and "^C" in ctc[1] and "not ended" not in ctc[1]   # (typed ahead: DOS
                                                                # may end it at its first output, as here)
            if not checks["console"]:
                info += " console=%r/%d" % (ct[1][-200:], ct[0])
            if not checks["ctrl-c"]:
                info += " ctrl-c=%r/%d" % (ctc[1][-120:], ctc[0])
            if not checks["ndostest-ref"]:
                info += " ref=%r/%d" % (ref[1][-300:], ref[0])
            if not checks["ndostest"]:
                info += " ndostest=%r/%d" % (nt[1][-400:], nt[0])
            info += " disks=%r run=%r/%d" % (disks.replace("\r", "")[:120], nrun[1][:60], nrun[0])
            if not checks["copy"]:
                info += " copy=%r/%d dir=%r" % (cp[1][:80], cp[0], ls[1][:160])
            checks["runs"] = all(r[0] == 42 and r[1] == want for r in runs)
            checks["memory"] = before > 0 and max(vals[1:]) - min(vals[1:]) <= 16 and after >= before - 16
            checks["vm"] = ver[0] == 0 and "GLOS shell" in ver[1]
            info = " free_kb=%d->%d out=%r" % (before, after, runs[0][1][:60]) + info
            info += " mem=%s" % ",".join(seen)
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["log"] = text.count("GLOS-NDOS start prog=HELLO") == 6 \
        and text.count("GLOS-NDOS end prog=HELLO code=42 why=int21-4c unanswered=0") == 6
    checks["clean"] = "GLOS-EXIT code=0" in text and "GLOS-PANIC" not in text and "GLOS-NDOS fault" not in text
    checks["ctrl-c-log"] = "GLOS-NDOS end prog=CONTEST.EXE code=0 why=ctrl-c" in text
    asked = sorted(set(re.findall(r"GLOS-NDOS unanswered int=(\w+) ax=(\w+) prog=NDOSTEST", text)))
    if asked:
        info += " unanswered=%s" % ",".join("%s:%s" % a for a in asked[:12])
    for line in re.findall(r"GLOS-NDOS (?:fault|refused) .*", text)[:2]:
        info += " [%s]" % line.strip()
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("ndos-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


def ndos_side_case(profile, card):
    """N6a (docs/v1/native-dos.md, N6): native machines side by side on GLOS's own drives, on a native boot (NDOS
    RUN d:\\path: a machine on the system VM's fixed disks, each volume's lock between them). Through the agent,
    commands at once on their own connections: NDOSTEST in two machines, each from a folder of its own on C: (0
    failures both, their children's words); SHARETST HOLD in one while SHARETST TRY in another sees its open and
    its region as SHARE has them (an open for writing refused with 05h, RBIL's table; one for reading allowed; the
    locked byte refused, 21h; the next one read), and TRY again after HOLD ends (writing allowed); SHARETST SPIN in a third, shown by NDOS
    LIST and ended by NDOS KILL while NDOSTEST runs in another; the system VM's DOS meanwhile (DIR of the folders).
    No machine faults, nothing panics, GLOS ends cleanly."""
    import threading
    tag = "%s-%s" % (profile, card)
    name = "ndside-" + tag
    if not NATIVE:
        return "  %-22s PASS skipped: GLOS's own drives are a native boot's (LOOPA_NATIVE=1)" % name, True
    nt, sh = "build/ow/dos/NDOSTEST.EXE", "build/ow/dos/SHARETST.EXE"
    agent = Agent(name, profile, card, ["--file", nt + "=/TEST/A/NDOSTEST.EXE", "--file", nt + "=/TEST/B/NDOSTEST.EXE",
                                        "--file", sh + "=/TEST/SHARETST.EXE",
                                        "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1200)
    checks, info = {"listen": agent.listening()}, ""

    def at_once(cmds, gap=0.0):
        out = [None] * len(cmds)

        def one(k):
            out[k] = agent.ssh(cmds[k], timeout=300)
        ts = []
        for k in range(len(cmds)):
            ts.append(threading.Thread(target=one, args=(k,)))
            ts[-1].start()
            time.sleep(gap)
        for t in ts:
            t.join()
        return [o or (255, "", "no answer") for o in out]
    try:
        if checks["listen"]:
            t0 = time.time()                    # (NDOSTEST checks the date: GLOS's clock set first, by SNTP: ndos_case)
            while "GLOS-TIME set by=sntp" not in agent.log() and time.time() - t0 < 60:
                time.sleep(2)
            two = at_once(["glos ndos run C:\\TEST\\A\\NDOSTEST.EXE x two", "glos ndos run C:\\TEST\\B\\NDOSTEST.EXE x two"])
            checks["two-ndostest"] = all(r[0] == 0 and "NDOSTEST: 0 failures" in r[1] and "child: 7 word" in r[1]
                                         for r in two)
            if not checks["two-ndostest"]:
                info += " two=%r" % [(r[0], r[1][-200:]) for r in two]
            ls = agent.ssh("dir C:\\TEST\\A")
            checks["vm-dos"] = ls[0] == 0 and "NDOSTEST" in ls[1].upper()
            # SHARE between machines: HOLD for 20 s; TRY 8 s into it (HOLD says ready first), then again after.
            hold = [None]

            def holder():
                hold[0] = agent.ssh("glos ndos run C:\\TEST\\SHARETST.EXE HOLD C:\\TEST\\SH.DAT 20", timeout=300)
            th = threading.Thread(target=holder)
            th.start()
            time.sleep(8)
            during = agent.ssh("glos ndos run C:\\TEST\\SHARETST.EXE TRY C:\\TEST\\SH.DAT")
            th.join()
            after = agent.ssh("glos ndos run C:\\TEST\\SHARETST.EXE TRY C:\\TEST\\SH.DAT")
            h = hold[0] or (255, "", "")
            m1 = re.search(r"TRY write=(\w+) read=(\w+) locked=(\w+) free=(\w+)", during[1])
            m2 = re.search(r"TRY write=(\w+) read=(\w+) locked=(\w+) free=(\w+)", after[1])
            checks["hold"] = h[0] == 0 and "HOLD ready" in h[1] and "HOLD done" in h[1]
            checks["share-during"] = bool(m1) and m1.group(1) == "05" and m1.group(2) == "00" \
                and m1.group(3) == "21" and m1.group(4) == "00"
            checks["share-after"] = bool(m2) and m2.groups() == ("00", "00", "00", "00")
            info += " during=%s after=%s" % (m1.groups() if m1 else during[1][-80:], m2.groups() if m2 else after[1][-80:])
            if not checks["hold"]:
                info += " hold=%r/%d" % (h[1][-120:], h[0])
            # A kill: SPIN in one machine, NDOSTEST in another; LIST shows SPIN; KILL ends it; NDOSTEST unharmed.
            spin = [None]

            def spinner():
                spin[0] = agent.ssh("glos ndos run C:\\TEST\\SHARETST.EXE SPIN", timeout=300)
            ts = threading.Thread(target=spinner)
            ts.start()
            time.sleep(5)
            other = [None]

            def runner():
                other[0] = agent.ssh("glos ndos run C:\\TEST\\A\\NDOSTEST.EXE x two", timeout=300)
            tr = threading.Thread(target=runner)
            tr.start()
            lst = agent.ssh("glos ndos list")
            sid = re.search(r"^(\d+) SHARETST\.EXE running", lst[1], re.M)
            kill = agent.ssh("glos ndos kill %s" % (sid.group(1) if sid else "0"))
            ts.join(60)
            tr.join()
            sp, ot = spin[0] or (255, "", ""), other[0] or (255, "", "")
            checks["list"] = bool(sid)
            checks["kill"] = kill[0] == 0 and not ts.is_alive() and "SHARETST SPIN" in sp[1]
            checks["other-unharmed"] = ot[0] == 0 and "NDOSTEST: 0 failures" in ot[1]
            if not checks["list"]:
                info += " list=%r" % lst[1][-160:]
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["log"] = "GLOS-NDOS kill id=" in text and re.search(r"GLOS-NDOS end prog=SHARETST\.EXE code=255 why=stopped", text)
    checks["clean"] = "GLOS-EXIT code=0" in text and "GLOS-PANIC" not in text and "GLOS-NDOS fault" not in text
    starts = len(re.findall(r"GLOS-NDOS start prog=\S+ .* drives=system", text))
    info += " machines=%d" % starts
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % (name, "PASS" if not bad else "FAIL", info, "" if not bad else " failed: " + " ".join(bad)), \
        not bad


def ndos_dpmi_case(profile, card):
    """N6d (docs/v1/native-dos.md, N6): a DPMI client in a native machine, on a native boot. DPMICONF machine (DJGPP,
    its lines on its standard output: a machine has no serial port, nor a device for 0800h) in a machine, through the
    agent: every
    check passes (CWSDPMI's and HDPMI32i's: the glos-* ones are the system VM's, where the GLOS API is), its context
    in the machine's space (GLOS-DPMI start), its child DPMICONF a second level; then two at once, each its own
    context, every check passing but nest-memory-back (0500h's free memory is the PC's: the other machine's moves
    it); twice, GLOS's free memory after the second pair as after the first (glos mem: 64 KB apart at most; a
    machine's 640 KB or its child's blocks lost would be more; the first pair grows the kernel's heap, which stays). No machine faults, no crash report, nothing panics, GLOS ends
    cleanly."""
    import threading
    tag = "%s-%s" % (profile, card)
    name = "nddpmi-" + tag
    if not NATIVE:
        return "  %-22s PASS skipped: a native boot's machines (LOOPA_NATIVE=1)" % name, True
    agent = Agent(name, profile, card, ["--file", "build/dj/DPMICONF.EXE=/TEST/DPMICONF.EXE",
                                        "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1500)
    checks, info = {"listen": agent.listening()}, ""

    def judged(key, r, beside=False):
        fails = [f for f in re.findall(r"HX-TEST dpmi-(\S+) FAIL ?([^\r\n]*)", r[1])
                 if not (beside and f[0] == "nest-memory-back")]
        ok = (r[0] == 0 or beside) and "HX-TEST dpmi-end fails=" in r[1] and not fails
        checks[key] = ok
        if not ok:
            nonlocal info
            info += " %s(rc=%d %s %r)" % (key, r[0], "; ".join("%s %s" % f for f in fails[:8]),
                                          r[1][-160:] if not fails else "")
    try:
        if checks["listen"]:
            judged("alone", agent.ssh("glos ndos run C:\\TEST\\DPMICONF.EXE machine", timeout=600))

            def free_kb():
                m = re.search(r"free_kb=(\d+)", agent.ssh("glos mem")[1])
                return int(m.group(1)) if m else -1
            out = {}

            def one(k):
                out[k] = agent.ssh("glos ndos run C:\\TEST\\DPMICONF.EXE machine", timeout=600)
            frees = []
            for pair in ("two", "again"):
                ts = [threading.Thread(target=one, args=(k,)) for k in ("a", "b")]
                for t in ts:
                    t.start()
                for t in ts:
                    t.join()
                for k in ("a", "b"):
                    judged(pair + "-" + k, out.get(k) or (255, "", ""), beside=True)
                frees.append(free_kb())
            before, after = frees
            checks["memory-back"] = before > 0 and after >= before - 64
            info += " free_kb=%d,%d" % (before, after)
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    starts = len(re.findall(r"GLOS-DPMI start bits=32", text))
    checks["contexts"] = starts >= 5
    checks["clean"] = "GLOS-EXIT code=0" in text and "GLOS-PANIC" not in text and "GLOS-NDOS fault" not in text \
        and "GLOS-CRASH" not in text
    info += " starts=%d" % starts
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % (name, "PASS" if not bad else "FAIL", info, "" if not bad else " failed: " + " ".join(bad)), \
        not bad


def ndos_ext_case(profile, card):
    """N6d (docs/v1/native-dos.md, N6): XMS and EMS in native machines, on a native boot. XMSTEST (its lines on
    stdout) in a machine: its lines the system VM's XMSTEST's (GLOS's own XMS there; free= and largest= aside, and
    the HMA's and A20's: the system VM's DOS may hold its HMA, a machine's is its own); EMSTEST in a machine: every
    check passes (the frame at D000h, EMMXXXX0 at its INT 67h segment and as a device, pages through the frame by
    its page tables, 57h's moves). Then XMSTEST and EMSTEST in two machines each at once, all passing (but XMSTEST's
    query-after: 08h's free memory is the PC's, with no cap in a profile, and the others move it); twice, GLOS's
    free memory and its heap together after the second round as after the first (64 KB apart at most: the heap
    grows to the most machines alive at once and stays). No machine faults, nothing panics, GLOS ends cleanly."""
    import threading
    tag = "%s-%s" % (profile, card)
    name = "ndext-" + tag
    if not NATIVE:
        return "  %-22s PASS skipped: a native boot's machines (LOOPA_NATIVE=1)" % name, True
    agent = Agent(name, profile, card, ["--file", "build/ow/dos/XMSTEST.EXE=/TEST/XMSTEST.EXE",
                                        "--file", "build/ow/dos/EMSTEST.EXE=/TEST/EMSTEST.EXE",
                                        "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1500)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]    # (four at once: one connection's sessions, as apps_case's; the
    checks, info = {"listen": agent.listening()}, ""     # sshd's four slots, one still closing, refused a fifth)

    def xlines(t):
        return sorted(re.sub(r" (free|largest)=\d+", "", l.strip()) for l in t.replace("\r", "").splitlines()
                      if l.startswith("HX-XMSTEST ") and not re.search(r"(?i)hma|a20", l))

    def free_kb():
        t = agent.ssh("glos mem")[1]
        m, h = re.search(r"free_kb=(\d+)", t), re.search(r"heap_kb=(\d+)", t)
        return int(m.group(1)) + int(h.group(1)) if m and h else -1
    try:
        if checks["listen"]:
            vm = agent.ssh("C:\\TEST\\XMSTEST.EXE stdout", timeout=300)
            mx = agent.ssh("glos ndos run C:\\TEST\\XMSTEST.EXE stdout", timeout=300)
            a, b = xlines(vm[1]), xlines(mx[1])
            checks["xms-lines"] = bool(a) and a == b and "HX-XMSTEST none" not in mx[1]
            if not checks["xms-lines"]:
                info += " xms-diff=%s" % " | ".join(["-" + l for l in a if l not in b] + ["+" + l for l in b if l not in a])[:400]
            info += " xms=%d" % len(b)
            me = agent.ssh("glos ndos run C:\\TEST\\EMSTEST.EXE", timeout=300)
            checks["ems"] = me[0] == 0 and "EMSTEST done failures=0" in me[1]
            if not checks["ems"]:
                info += " ems=%r" % "; ".join(l for l in me[1].splitlines() if " FAIL " in l)[:300]
            out, frees = {}, []

            def one(k, prog):
                out[k] = agent.ssh("glos ndos run C:\\TEST\\" + prog, timeout=300)
            for rnd in ("one", "two"):
                ts = [threading.Thread(target=one, args=(k, p)) for k, p in
                      (("x1", "XMSTEST.EXE stdout"), ("x2", "XMSTEST.EXE stdout"), ("e1", "EMSTEST.EXE"),
                       ("e2", "EMSTEST.EXE"))]
                for t in ts:
                    t.start()
                for t in ts:
                    t.join()
                bb = [l for l in b if not l.startswith("HX-XMSTEST query-after ")]
                for k in ("x1", "x2"):
                    r = out.get(k) or (255, "", "")
                    x = [l for l in xlines(r[1]) if not l.startswith("HX-XMSTEST query-after ")]
                    checks["%s-%s" % (rnd, k)] = x == bb
                    if x != bb:
                        info += " %s-%s(rc=%d %s%s)" % (rnd, k, r[0], " | ".join(["-" + l for l in bb if l not in x] +
                                                                                ["+" + l for l in x if l not in bb])[:300],
                                                       "" if x else " " + repr((r[1] + r[2])[-200:]))
                for k in ("e1", "e2"):
                    r = out.get(k) or (255, "", "")
                    checks["%s-%s" % (rnd, k)] = r[0] == 0 and "EMSTEST done failures=0" in r[1]
                    if not checks["%s-%s" % (rnd, k)]:
                        info += " %s-%s(rc=%d %r)" % (rnd, k, r[0], ("; ".join(l for l in r[1].splitlines() if " FAIL " in l)
                                                                     or (r[1] + r[2])[-200:])[:300])
                frees.append(free_kb())
            checks["memory-back"] = frees[0] > 0 and frees[1] >= frees[0] - 64
            info += " free_kb=%d,%d" % tuple(frees)
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["clean"] = "GLOS-EXIT code=0" in text and "GLOS-PANIC" not in text and "GLOS-NDOS fault" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % (name, "PASS" if not bad else "FAIL", info, "" if not bad else " failed: " + " ".join(bad)), \
        not bad


def ndos_dev_case(profile, card):
    """N6b (docs/v1/native-dos.md, N6): each native machine's own devices, on a native boot. Through the agent,
    commands at once on their own connections: TIMERTST in two machines, one setting its PIT to 1000 Hz and the
    other to 70 Hz, each counting its own INT 08h over two seconds (each its own rate, within 5%), and reading its
    count from port 40h; KBDTEST in two machines at once, each typed its own line on its command's input, each
    handler seeing its own set 1 scan codes from port 60h (the shift round capitals) and INT 16h its own line;
    MOUSTST in two machines at once, each given its own moves and buttons (NDOS MOUSE), each its own position,
    presses and events through INT 33h and its event routine; SBTEST in two machines at once, each its own Sound
    Blaster 16 (BLASTER=A220 I5 D1 H5 T6 in its environment), both played through GLOS's mixer together, every
    case passing in both, the 16-bit one by DMA 5 too; CLOCKCHK's RTC (INT 1Ah 02h, 04h: the PC's clock) a real
    date, within two minutes of DOS's clock but for whole hours (the emulator's zone may not be GLOS's). No machine faults, nothing panics, GLOS ends cleanly."""
    import threading
    tag = "%s-%s" % (profile, card)
    name = "nddev-" + tag
    if not NATIVE:
        return "  %-22s PASS skipped: a native boot's machines (LOOPA_NATIVE=1)" % name, True
    agent = Agent(name, profile, card, ["--sound", "sb16", "--file", "build/ow/dos/SBTEST.EXE=/TEST/SBTEST.EXE",
                                        "--file", "build/ow/dos/CLOCKCHK.EXE=/TEST/CLOCKCHK.EXE",
                                        "--file", "build/ow/dos/TIMERTST.EXE=/TEST/TIMERTST.EXE",
                                        "--file", "build/ow/dos/KBDTEST.EXE=/TEST/KBDTEST.EXE",
                                        "--file", "build/ow/dos/MOUSTST.EXE=/TEST/MOUSTST.EXE",
                                        "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1200)
    checks, info = {"listen": agent.listening()}, ""
    try:
        if checks["listen"]:
            out = {}

            def one(hz):
                out[hz] = agent.ssh("glos ndos run C:\\TEST\\TIMERTST.EXE %d" % hz, timeout=300)
            ts = [threading.Thread(target=one, args=(hz,)) for hz in (1000, 70)]
            for t in ts:
                t.start()
            for t in ts:
                t.join()
            for hz in (1000, 70):
                r = out.get(hz) or (255, "", "")
                m = re.search(r"TIMERTST hz=%d per-second=(\d+) count=(\w+)" % hz, r[1])
                rate = int(m.group(1)) if m else -1
                checks["rate-%d" % hz] = r[0] == 0 and bool(m) and abs(rate - hz) <= hz * 0.05
                checks["count-%d" % hz] = bool(m) and m.group(2) == "ok"
                info += " %d=%s" % (hz, rate if m else repr(r[1][-80:]))
            # Keys: two machines, each its own line typed on its own command's input.
            want = {b"ab1\r": "KBDTEST line=ab1 scans=1E 9E 30 B0 02 82 1C 9C",
                    b"XY\r": "KBDTEST line=XY scans=2A 2D AD AA 2A 15 95 AA 1C 9C"}
            kout = {}

            def typed(keys):                    # (typed once its handler is in: keys typed ahead go to the BIOS's,
                p = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "glos ndos run C:\\TEST\\KBDTEST.EXE"],
                                     stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
                time.sleep(4)                   # as on a PC)
                try:
                    p.stdin.write(keys)
                    p.stdin.flush()
                    o, e = p.communicate(timeout=120)
                    kout[keys] = (p.returncode, o.decode("latin-1"), e.decode("latin-1"))
                except (subprocess.TimeoutExpired, OSError) as x:
                    p.kill()
                    kout[keys] = (255, "", repr(x))
            ts = [threading.Thread(target=typed, args=(k,)) for k in want]
            for t in ts:
                t.start()
            for t in ts:
                t.join()
            for k, w in want.items():
                r = kout.get(k) or (255, "", "")
                ok = r[0] == 0 and w in r[1]
                checks["keys-" + k.decode().strip()] = ok
                if not ok:
                    info += " keys(%s)=%r/%d" % (k.decode().strip(), r[1][-120:], r[0])
            # The mouse: two machines, each its own moves (mickeys: 8 a pixel across, 16 down) and buttons.
            mout = {}

            def moused(tag):
                mout[tag] = agent.ssh("glos ndos run C:\\TEST\\MOUSTST.EXE", timeout=300)
            ta = threading.Thread(target=moused, args=("a",))
            ta.start()
            time.sleep(2)
            tb = threading.Thread(target=moused, args=("b",))
            tb.start()
            t0, ids = time.time(), []           # (both running: a loaded host's 486 starts them slowly, gate 11-30)
            while time.time() - t0 < 90 and len(ids) < 2:
                time.sleep(1)
                ids = sorted(int(i) for i in re.findall(r"^(\d+) MOUSTST\.EXE running", agent.ssh("glos ndos list")[1],
                                                        re.M))
            time.sleep(2)                       # (and its event routine set: MOUSTST's first calls)
            moves = {"a": ["40 0 0", "0 20 1", "0 0 0", "0 0 2", "0 0 0"], "b": ["-100 0 0", "0 -40 1", "0 0 0", "0 0 2", "0 0 0"]}
            if len(ids) == 2:
                for k in range(5):
                    for tag, mid in (("a", ids[0]), ("b", ids[1])):
                        agent.ssh("glos ndos mouse %d %s" % (mid, moves[tag][k]))
            ta.join()
            tb.join()
            for tag, w in (("a", "pos=360,110"), ("b", "pos=220,80")):
                r = mout.get(tag) or (255, "", "")
                m = re.search(r"MOUSTST reset=FFFF (pos=\d+,\d+) events=(\d+) last=(\w+) presses=(\d+)", r[1])
                ok = r[0] == 0 and bool(m) and m.group(1) == w and int(m.group(2)) >= 3 \
                    and int(m.group(3), 16) & 0x10 and m.group(4) == "1"
                checks["mouse-" + tag] = ok
                info += " mouse-%s=%s" % (tag, " ".join(m.groups()) if m else repr(r[1][-100:]))
            checks["mouse-ids"] = len(ids) == 2
            # Sound: two SBTESTs at once, each its own card, mixed.
            sout = {}

            def played(tag):
                sout[tag] = agent.ssh("glos ndos run C:\\TEST\\SBTEST.EXE", timeout=300)
            ts = [threading.Thread(target=played, args=(t,)) for t in ("a", "b")]
            for t in ts:
                t.start()
            for t in ts:
                t.join()
            for tag in ("a", "b"):
                r = sout.get(tag) or (255, "", "")
                cases = re.findall(r"SBTEST case=(\S+) ok=(\d) ?([^\r\n]*)", r[1])
                ok = {"found", "ident", "irq", "single", "auto", "chain", "sb16"} <= {c for c, k, w in cases} \
                    and all(k == "1" for c, k, w in cases) and "fail=0" in r[1]
                checks["sb-" + tag] = ok
                if not ok:
                    info += " sb-%s=%s" % (tag, " | ".join("%s(%s)" % (c, w) for c, k, w in cases if k != "1")
                                           or repr(r[1][-120:]))
            # The RTC, as the BIOS gives it.
            ck = agent.ssh("glos ndos run C:\\TEST\\CLOCKCHK.EXE")
            mc = re.search(r"CLOCK dos=(\d+)-(\d+)-(\d+)T(\d+):(\d+):(\d+) rtc=(\d+)-(\d+)-(\d+)T(\d+):(\d+):(\d+)", ck[1])
            if mc:
                g = [int(x) for x in mc.groups()]
                apart = abs(((g[4] * 60 + g[5]) - (g[10] * 60 + g[11]) + 1800) % 3600 - 1800)
                checks["rtc"] = g[6] >= 2020 and 1 <= g[7] <= 12 and 1 <= g[8] <= 31 and apart <= 120
                info += " rtc-apart=%ds" % apart
            else:
                checks["rtc"] = False
                info += " clock=%r" % ck[1][-100:]
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["clean"] = "GLOS-EXIT code=0" in text and "GLOS-PANIC" not in text and "GLOS-NDOS fault" not in text
    sb_ids = set(re.findall(r"GLOS-NDOS sb play prog=SBTEST\.EXE id=(\d+)", text))
    checks["sb-played"] = len(sb_ids) == 2      # (both machines' cards played, through GLOS's mixer)
    info += " sb_irqs=%s" % ",".join(re.findall(r"GLOS-NDOS end prog=SBTEST\.EXE .* sb_irqs=(\d+)", text))
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % (name, "PASS" if not bad else "FAIL", info, "" if not bad else " failed: " + " ".join(bad)), \
        not bad


CP437_LOW = [0x0020, 0x263A, 0x263B, 0x2665, 0x2666, 0x2663, 0x2660, 0x2022, 0x25D8, 0x25CB, 0x25D9, 0x2642, 0x2640,
             0x266A, 0x266B, 0x263C, 0x25BA, 0x25C4, 0x2195, 0x203C, 0x00B6, 0x00A7, 0x25AC, 0x21A8, 0x2191, 0x2193,
             0x2192, 0x2190, 0x221F, 0x2194, 0x25B2, 0x25BC]


def xterm_screen(stream, rows=25, cols=80):
    """A DOS text screen from what kernel/vm/vtext.c sent (N6c): CSI H, m, J, t and ?25 played into a grid of
    (CP437 byte, VGA attribute); with the cursor and the size. The VGA's colours from ANSI's; SGR 5 as bit 7."""
    vga = [0, 4, 2, 6, 1, 5, 3, 7]
    grid = [[(0x20, 0x07)] * cols for _ in range(rows)]
    x = y = 0
    attr, shown = 0x07, False
    text = stream.decode("utf-8", "replace") if isinstance(stream, bytes) else stream
    i = 0
    while i < len(text):
        c = text[i]
        if c == "\x1b" and text[i + 1:i + 2] == "[":
            m = re.match(r"\x1b\[(\??)([0-9;]*)([A-Za-z])", text[i:])
            if not m:
                i += 1
                continue
            i += len(m.group(0))
            ps = [int(v) if v else 0 for v in m.group(2).split(";")] if m.group(2) else []
            f = m.group(3)
            if f == "H":
                y, x = (ps[0] - 1 if ps else 0), (ps[1] - 1 if len(ps) > 1 else 0)
            elif f == "J":
                grid = [[(0x20, 0x07)] * cols for _ in range(rows)]
            elif f == "t" and len(ps) == 3 and ps[0] == 8:
                rows, cols = ps[1], ps[2]
                grid = [[(0x20, 0x07)] * cols for _ in range(rows)]
            elif f in "hl" and m.group(1) and ps == [25]:
                shown = f == "h"
            elif f == "m":
                fg, bg, blink = 7, 0, 0
                for v in ps:
                    if v == 5:
                        blink = 8
                    elif 30 <= v <= 37:
                        fg = vga[v - 30]
                    elif 90 <= v <= 97:
                        fg = vga[v - 90] | 8
                    elif 40 <= v <= 47:
                        bg = vga[v - 40]
                    elif 100 <= v <= 107:
                        bg = vga[v - 100] | 8
                attr = fg | (bg | blink) << 4
            continue
        u = ord(c)
        if u in CP437_LOW[1:]:
            b = CP437_LOW.index(u)
        elif u == 0x2302:
            b = 0x7F
        else:
            try:
                b = c.encode("cp437")[0]
            except UnicodeEncodeError:
                b = ord("?")
        if 0 <= y < rows and 0 <= x < cols:
            grid[y][x] = (b, attr)
        x += 1
        i += 1
    return grid, (y, x), shown, (rows, cols)


def ndos_text_case(profile, card):
    """N6c (docs/v1/native-dos.md, N6): a native machine's text screen through xterm, on a native boot. SCRDRAW in
    a machine whose screen is its reader's (NDOS RUN /T): INT 10h 13h's string in its colours, CP437's box and a
    blinking smiley written into B8000h, DOS's 09h, INT 10h 06h's scroll, the cursor; what came back, played into a
    terminal (xterm_screen), is that screen. And as a stream (no /T), what it writes by DOS and INT 10h 0Eh comes
    as before. Seamless (NDOS RUN /S, the shell's way: the owner's "as seamless as possible"): SCRDRAW's mode set
    takes the screen at once (the alternate screen, CSI ?1049h, its screen, ?1049l at its end); SCRDRAW late's
    "plain line" comes as plain text, and its write to B8000h takes the screen after it; TIMERTST, which only
    prints, stays plain text. No machine faults, nothing panics, GLOS ends cleanly."""
    tag = "%s-%s" % (profile, card)
    name = "ndtext-" + tag
    if not NATIVE:
        return "  %-22s PASS skipped: a native boot's machines (LOOPA_NATIVE=1)" % name, True
    agent = Agent(name, profile, card, ["--file", "build/ow/dos/SCRDRAW.EXE=/TEST/SCRDRAW.EXE",
                                        "--file", "build/ow/dos/TIMERTST.EXE=/TEST/TIMERTST.EXE",
                                        "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks, info = {"listen": agent.listening()}, ""
    try:
        if checks["listen"]:
            p = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos ndos run /T C:\\TEST\\SCRDRAW.EXE"],
                               capture_output=True, timeout=300)
            grid, cur, shown, size = xterm_screen(p.stdout)

            def row(y, x0, n):
                return bytes(grid[y][x][0] for x in range(x0, x0 + n))
            checks["ran"] = p.returncode == 0
            checks["size"] = size == (25, 80)
            checks["string"] = row(2, 5, 13) == b"Hello, screen" and grid[2][5][1] == 0x1E
            checks["direct"] = row(4, 0, 4) == bytes([0xC9, 0xCD, 0xCD, 0xBB]) and grid[4][0][1] == 0x0A \
                and grid[5][10] == (0x01, 0x8C)
            checks["dos"] = row(7, 0, 11) == b"DOS says hi"
            checks["scroll"] = row(10, 0, 3) == b"two" and row(11, 0, 5) == b"three" and row(12, 0, 5) == b"     "
            checks["cursor"] = cur == (20, 30) and shown
            info += " bytes=%d cursor=%s" % (len(p.stdout), cur)
            if not all(checks[k] for k in ("string", "direct", "dos", "scroll")):
                info += " rows=%r" % [row(y, 0, 20) for y in (2, 4, 5, 7, 10, 11, 12)]
            st = agent.ssh("glos ndos run C:\\TEST\\SCRDRAW.EXE")
            checks["stream"] = st[0] == 0 and "DOS says hi" in st[1] and "one" in st[1] and "\x1b[" not in st[1]
            # Seamless (/S, the shell's way): a stream until the screen is taken, then the alternate screen.
            sm = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos ndos run /S C:\\TEST\\SCRDRAW.EXE"],
                                capture_output=True, timeout=300).stdout
            g2, c2, _, _ = xterm_screen(sm)
            checks["seamless-mode"] = sm.startswith(b"\x1b[?1049h") and sm.rstrip().endswith(b"\x1b[?1049l") \
                and bytes(g2[2][x][0] for x in range(5, 18)) == b"Hello, screen" and c2 == (20, 30)
            lt = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos ndos run /S C:\\TEST\\SCRDRAW.EXE late"],
                                capture_output=True, timeout=300).stdout
            k = lt.find(b"\x1b[?1049h")
            g3, _, _, _ = xterm_screen(lt[k:] if k >= 0 else b"")
            checks["seamless-late"] = lt.startswith(b"plain line\r\n") and k > 0 and lt.rstrip().endswith(b"\x1b[?1049l") \
                and bytes(g3[4][x][0] for x in range(4)) == bytes([0xC9, 0xCD, 0xCD, 0xBB]) and g3[5][10] == (0x01, 0x8C)
            tt = agent.ssh("glos ndos run /S C:\\TEST\\TIMERTST.EXE 100")
            checks["seamless-plain"] = tt[0] == 0 and "TIMERTST hz=100" in tt[1] and "\x1b[" not in tt[1]
            if not checks["seamless-late"]:
                info += " late=%r" % lt[:60]
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["clean"] = "GLOS-EXIT code=0" in text and "GLOS-PANIC" not in text and "GLOS-NDOS fault" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % (name, "PASS" if not bad else "FAIL", info, "" if not bad else " failed: " + " ".join(bad)), \
        not bad


def ndos_shell_case(profile, card):
    """N6c (docs/v1/native-dos.md, N6): the shell's DOS programs in machines of their own, at a terminal, on a native
    boot, seamless (the owner's "Terminal and DOS should be as seamless as possible"). An interactive SSH session
    (a terminal: ssh -tt) where GLOS.CFG's profiles say machine = 1 for TIMERTST and SCRDRAW: in C:\\TEST, TIMERTST
    100's line comes as plain text; SCRDRAW comes on the alternate screen (CSI ?1049h, its screen, ?1049l) and the
    shell's prompt after it; both ran in machines on the system VM's drives, in the shell's folder. GLOS ends
    cleanly."""
    tag = "%s-%s" % (profile, card)
    name = "ndshell-" + tag
    if not NATIVE:
        return "  %-22s PASS skipped: a native boot's machines (LOOPA_NATIVE=1)" % name, True
    cfg = batfile("ndshell-%s/GLOS.CFG" % tag, ["; jobs.py ndos, N6c's shell", "[program SCRDRAW.EXE]", "machine = 1",
                                                "[program TIMERTST.EXE]", "machine = 1"])
    agent = Agent(name, profile, card, ["--file", "build/ow/dos/SCRDRAW.EXE=/TEST/SCRDRAW.EXE",
                                        "--file", "build/ow/dos/TIMERTST.EXE=/TEST/TIMERTST.EXE",
                                        "--file", cfg + "=/TEST/GLOS.CFG",
                                        "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks, info = {"listen": agent.listening()}, ""
    out = b""
    try:
        if checks["listen"]:
            p = subprocess.Popen(agent.opts + ["-tt", "glos@127.0.0.1"], stdin=subprocess.PIPE,
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            for line, wait in ((b"cd \\TEST\r", 3), (b"TIMERTST 100\r", 8), (b"SCRDRAW\r", 10), (b"exit\r", 3)):
                p.stdin.write(line)
                p.stdin.flush()
                time.sleep(wait)
            try:
                out, _ = p.communicate(timeout=60)
            except subprocess.TimeoutExpired:
                p.kill()
                out, _ = p.communicate()
            t = out.find(b"TIMERTST hz=100")
            a, z = out.find(b"\x1b[?1049h"), out.rfind(b"\x1b[?1049l")
            checks["plain"] = t >= 0 and (a < 0 or t < a)
            g, cur, _, _ = xterm_screen(out[a:z] if a >= 0 and z > a else b"")
            checks["seamless"] = a > t and z > a and bytes(g[2][x][0] for x in range(5, 18)) == b"Hello, screen"
            checks["prompt-after"] = z >= 0 and b"TEST>" in out[z:]
            info += " bytes=%d" % len(out)
            agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["machines"] = len(re.findall(r"GLOS-NDOS start prog=(?:TIMERTST|SCRDRAW)\.EXE .* drives=system", text)) == 2
    checks["clean"] = "GLOS-EXIT code=0" in text and "GLOS-PANIC" not in text and "GLOS-NDOS fault" not in text
    if not checks.get("plain", True) or not checks.get("seamless", True):
        info += " out=%r" % out[:200]
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % (name, "PASS" if not bad else "FAIL", info, "" if not bad else " failed: " + " ".join(bad)), \
        not bad


def thr_case(profile, card):
    """An app's own threads (API 2.0's THREAD, phase B step 4; tests/api/thrtest.c, docs/supervisor.md 12.7),
    THRTEST through the agent: every case of its own (threads computing, allocating and doing file I/O at once; a
    lock contended; a signal passed round; JOIN and WAIT; events posted by one thread while another is in DOS;
    the first thread's signals from its timer meanwhile; the background class; what is refused). Then the ends:
    a second thread's exit(); a second thread's fault (the app ended, a crash report naming the thread); the
    first thread's return with others running; kills, of one whose threads spin and of one with a thread waiting
    for a key in DOS; beside a session; ten runs after which the kernel has the memory it had; glos exit with
    threads running."""
    import time
    tag = "%s-%s" % (profile, card)
    agent = Agent("thr-" + tag, profile, card, [
        "--file", "build/dj/THRTEST.EXE=/TEST/THRTEST.EXE", "--file", "build/ow/dos/ECHOARGS.EXE=/TEST/ECHOARGS.EXE",
        "--cmd", "SERSAY HX-START thr", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"], timeout=2400)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    app = "C:\\TEST\\THRTEST.EXE"
    checks, info = {"listen": agent.listening()}, ""

    def start(cmd):
        return subprocess.Popen(agent.opts + ["glos@127.0.0.1", cmd], stdout=subprocess.PIPE, stderr=subprocess.PIPE)

    def started(n, limit=240):                  # n apps have started since GLOS did
        t0 = time.time()
        while time.time() - t0 < limit and agent.log().count("GLOS-APP start ") < n:
            time.sleep(0.3)
        return agent.log().count("GLOS-APP start ") >= n

    def said(p, word, limit=240):               # the app's first line on stdout
        import select
        t0, got = time.time(), b""
        while time.time() - t0 < limit and word.encode() not in got and p.poll() is None:
            if select.select([p.stdout], [], [], 0.5)[0]:
                got += os.read(p.stdout.fileno(), 256)
        return word.encode() in got

    def kill(pattern, p):                       # the job whose command ends so, by its number
        m = re.search(r"^job (\d+) running app \S+ %s$" % pattern, agent.ssh("glos ps")[1].replace("\r", ""), re.M)
        return bool(m) and agent.ssh("glos kill " + m.group(1))[0] == 0 and p.wait(timeout=300) == 255

    def mem():
        m = re.search(r"free_kb=(\d+)\n.*heap_kb=(\d+)", agent.ssh("glos mem")[1])
        return (int(m.group(1)), int(m.group(2))) if m else None

    def threads():                              # the kernel's threads that are an app's own
        return len(re.findall(r"^thread app\d+\.\d+ ", agent.ssh("glos ps")[1].replace("\r", ""), re.M))

    try:
        checks["ver"] = agent.ssh("glos ver")[0] == 0
        rc, out, _ = agent.ssh(app, timeout=1500)
        cases = re.findall(r"^THR case=(\S+) ok=(\d)(.*)$", out.replace("\r", ""), re.M)
        done = re.search(r"^THR done pass=(\d+) fail=(\d+)", out, re.M)
        failed = [c + w for c, k, w in cases if k != "1"]
        checks["cases"] = rc == 0 and bool(done) and done.group(2) == "0" and len(cases) >= 35
        info += " cases=%d" % len(cases) + (" failed-cases=" + ";".join(failed) if failed else "")
        if not checks["cases"]:
            print("    %s all: rc=%d out=%r" % (tag, rc, out[-1500:]))
        checks["no-threads-left"] = threads() == 0

        checks["thread-exit"] = agent.ssh(app + " exit 23", timeout=600)[0] == 23      # exit() in a second thread
        rc, out, _ = agent.ssh(app + " crash", timeout=600)                              # a fault in a second thread
        checks["thread-crash"] = rc == 255 and "THR crashing" in out
        checks["leave"] = agent.ssh(app + " leave", timeout=600)[0] == 3                # main() returns, others spin
        rc, out, _ = agent.ssh(app + " quick", timeout=600)
        checks["quick"] = rc == 0 and "THR quick ok=1" in out

        n0 = agent.log().count("GLOS-APP start ")
        spin = start(app + " spin")             # threads that never end, beside a session and the agent
        checks["spin-started"] = started(n0 + 1) and said(spin, "THR spinning")
        time.sleep(2)
        checks["spin-threads"] = threads() == 3
        t = time.time()
        rc, out, err = agent.ssh("C:\\TEST\\ECHOARGS.EXE x y")
        checks["session"] = rc == 7 and out == "x y\r\nnine two six int29\r\n"
        rc, out, _ = agent.ssh(app + " quick", timeout=600)                              # another app with threads beside it
        checks["beside"] = rc == 0 and "THR quick ok=1" in out
        checks["kill-spin"] = kill("spin", spin)
        key = start(app + " dos")               # a second thread in DOS for good: the system VM's kill
        checks["dos-started"] = started(n0 + 3) and said(key, "THR waiting")
        time.sleep(2)
        checks["kill-in-dos"] = kill("dos", key)
        checks["none-left"] = not re.search(r"^app ", agent.ssh("glos ps")[1], re.M) and threads() == 0
        rc, out, err = agent.ssh("C:\\TEST\\ECHOARGS.EXE after kills")     # (DOS as it was)
        checks["dos-after-kill"] = rc == 7 and out == "after kills\r\nnine two six int29\r\n"
        m0 = mem()
        for i in range(10):
            checks["again-%d" % i] = agent.ssh(app + (" quick" if i % 2 else " leave"), timeout=600)[0] == (0 if i % 2 else 3)
        m1 = mem()
        checks["memory-back"] = bool(m0) and m0 == m1
        if not checks["memory-back"]:
            info += " mem=%r->%r" % (m0, m1)
        last = start(app + " spin")             # glos exit ends it first
        checks["last-started"] = said(last, "THR spinning")
        checks["exit"] = agent.ssh("glos exit")[0] == 0 and last.wait(timeout=300) == 255
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["balanced"] = text.count("GLOS-APP start ") == text.count("GLOS-APP end ") == 19
    checks["crash-report"] = bool(re.search(r"GLOS-CRASH why=thread-exception vec=0e .*prog=C:\\TEST\\THRTEST.EXE", text)) \
        and bool(re.search(r"GLOS-CRASH thread=\d+ name=app\d+\.\d+", text)) \
        and bool(re.search(r"GLOS-CRASH file=C:\\TEST\\CRASH\\CRASH\d+\.TXT", text))    # (beside GLOS.EXE: not C:\GLOS by name)
    checks["one-crash"] = len(re.findall(r"GLOS-CRASH why=", text)) == 1
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-APP error" not in text and "GLOS-APP warn" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text) and hx_vecchk(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("thr-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


def apps_case(profile, card):
    """GLOS apps (M6 step A): APPTEST becomes an app (its own thread) and runs for some seconds in its own
    directory, checking between sleeps that its directory, its directory search (its DTA), its file's bytes,
    its FPU sum and its clock are its own. Alone; then two at once beside a third that loops for ever,
    while glos tick is asked again and again (the gate's rule: an answer within 2 s), each getting through
    at least a third of the turns a second it does alone; beside a session (a DOS command, which pauses
    them); beside one that crashes; one that runs a real-mode child; kills, by the job's number: of the
    spinner, of one asleep, of one waiting for the keyboard in DOS; ten that start and end, after which
    the kernel has the memory it had; glos exit with an app running. Refusals: glos run --exclusive, a
    second init, a program COMMAND.COM started.
    Step B, an app's own timer: uclock() never goes back and keeps time; a timer set to 100 Hz with a handler of
    the app's own counts 100 a second through sleeps, halts and busy loops, the BIOS's tick still the system's;
    four of those at once; and DJGPP 2.05's own TIMER, UCLOCK and SIGNALS tests (the last with FPU errors as
    signals), made apps without asking (glos run --app), keys typed with glos key."""
    import json
    import time
    tag = "%s-%s" % (profile, card)
    agent = Agent("apps-" + tag, profile, card, [
        "--file", "build/dj/APPTEST.EXE=/TEST/APPTEST.EXE", "--file", "build/ow/dos/ECHOARGS.EXE=/TEST/ECHOARGS.EXE",
        "--file", "build/dj/djtst/TIMER.EXE=/TEST/TIMER.EXE", "--file", "build/dj/djtst/UCLOCK.EXE=/TEST/UCLOCK.EXE",
        "--file", "build/dj/djtst/SIGNALS.EXE=/TEST/SIGNALS.EXE",
        "--cmd", "SERSAY HX-START apps", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "SERSAY HX-AGAIN", "--cmd", "C:\\TEST\\GLOS.EXE",       # (a second start: its service at once)
        "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"], timeout=2700)
    plain = list(agent.opts)                    # (for the second start: the first's connection is gone with it)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    app = "C:\\TEST\\APPTEST.EXE "
    checks, info = {"listen": agent.listening()}, ""

    def start(cmd):
        return subprocess.Popen(agent.opts + ["glos@127.0.0.1", cmd], stdout=subprocess.PIPE, stderr=subprocess.PIPE)

    def finish(p, limit=600):
        out, err = p.communicate(timeout=limit)
        return p.returncode, out.decode("latin-1").replace("\r", ""), err.decode("latin-1")

    def started(n, limit=240):                  # n apps have started since GLOS did
        t0 = time.time()
        while time.time() - t0 < limit and agent.log().count("GLOS-APP start ") < n:
            time.sleep(0.3)
        return agent.log().count("GLOS-APP start ") >= n

    rate = {}                                   # turns a second, by name

    def ran(res, name, seconds):
        rc, out, _ = res
        m = re.search(r"^APP-OK name=%s loops=(\d+) slept=\d+ found=12 " % name, out, re.M)
        if rc != 40 + ord(name) - 65 or not m:
            print("    %s run %s: rc=%d out=%r" % (tag, name, rc, out[-400:]))
            return False
        rate[name] = int(m.group(1)) / seconds
        return True

    def kill(pattern, p):                       # the job whose command ends so, by its number
        m = re.search(r"^job (\d+) running app \S+ %s$" % pattern, agent.ssh("glos ps")[1].replace("\r", ""), re.M)
        return bool(m) and agent.ssh("glos kill " + m.group(1))[0] == 0 and p.wait(timeout=300) == 255

    def mem():
        m = re.search(r"free_kb=(\d+)\n.*heap_kb=(\d+)", agent.ssh("glos mem")[1])
        return (int(m.group(1)), int(m.group(2))) if m else None

    try:
        checks["ver"] = agent.ssh("glos ver")[0] == 0
        checks["alone"] = ran(agent.ssh(app + "run A 3", timeout=600), "A", 3)
        rc, out, _ = agent.ssh(app + "plain")
        checks["plain"] = rc == 7 and "APP-PLAIN version=%x" % api_version() in out
        rc, out, _ = agent.ssh("glos run --exclusive " + app + "exit 5")
        checks["exclusive"] = rc == 3 and "APP-REFUSED error=5 reason=5" in out
        # (--app makes an app of a program that never asks. APPTEST is marked as one and asks by itself: it is
        # left to, since phase D's D7. Made one before it asked, its own asking was refused as a second.)
        rc, out, _ = agent.ssh("glos run --app " + app + "exit 6")
        checks["run-app"] = rc == 6 and "APP-REFUSED" not in out
        rc, out, _ = agent.ssh(app + "twice")
        checks["twice"] = rc == 0 and "APP-TWICE r=5 reason=1" in out
        checks["exit-code"] = agent.ssh(app + "exit 23")[0] == 23
        agent.ssh("C:\\TEST\\COMMAND.COM /C " + app + "exit 9")   # (through COMMAND.COM: not GLOS's own child;
                                                # refused, in the log. A line with > NUL was COMMAND.COM's whole
                                                # until S4b; now the shell does that itself)
        n0 = agent.log().count("GLOS-APP start ")

        spin = start(app + "spin")
        checks["spin-started"] = started(n0 + 1)
        b, c = start(app + "run B 8"), start(app + "run C 8")
        checks["both-started"] = started(n0 + 3)
        worst, probes, ps, stat = 0.0, 0, "", None
        while b.poll() is None or c.poll() is None:
            t = time.time()
            rc, out, _ = agent.ssh("glos tick")
            worst = max(worst, time.time() - t)
            probes += rc == 0 and out.startswith("ticks=")
            # (a job is "running app" a moment after its app has started: asked again until all three are)
            if len(re.findall(r"^job \d+ running app ", ps, re.M)) < 3 and b.poll() is None and c.poll() is None:
                ps = agent.ssh("glos ps")[1]
                stat = json.loads(agent.ssh("glos stat")[1])
            time.sleep(0.2)
        checks["two-at-once"] = ran(finish(b), "B", 8) and ran(finish(c), "C", 8)
        checks["agent-answers"] = probes >= 5 and worst < 2.0
        checks["not-stalled"] = min(rate.get("B", 0), rate.get("C", 0)) >= rate.get("A", 1e9) / 3
        info += " probes=%d worst=%.2fs turns/s alone=%.1f beside=%.1f,%.1f" % (
            probes, worst, rate.get("A", 0), rate.get("B", 0), rate.get("C", 0))
        checks["ps"] = len(re.findall(r"^app \d+ APPTEST.EXE \S+ psp=\w+ thread=app\d+ ", ps, re.M)) == 3 \
            and len(re.findall(r"^job \d+ running app ", ps, re.M)) == 3
        checks["stat"] = bool(stat) and len(stat.get("apps", [])) == 3 \
            and all(x["program"] == "APPTEST.EXE" and x["held_kb"] > 0 for x in stat["apps"])
        if not checks["ps"] or not checks["stat"]:
            print("    %s ps=%r stat=%r" % (tag, ps, stat and stat.get("apps")))

        d = start(app + "run D 10")             # a session beside an app: the app waits, then runs on
        checks["d-started"] = started(n0 + 4)
        rc, out, err = agent.ssh("C:\\TEST\\ECHOARGS.EXE x y")
        checks["session"] = rc == 7 and out == "x y\r\nnine two six int29\r\n" and err == "echoargs: 2 arguments\r\n"
        checks["beside-session"] = ran(finish(d), "D", 10)

        e = start(app + "run E 10")             # a crash beside an app
        checks["e-started"] = started(n0 + 5)
        rc, out, _ = agent.ssh(app + "crash", timeout=600)
        checks["crash"] = rc == 255 and "APP-CRASH id=" in out
        checks["beside-crash"] = ran(finish(e), "E", 10)

        rc, out, err = agent.ssh(app + "child C:\\TEST\\ECHOARGS.EXE", timeout=600)
        checks["child"] = rc == 7 and "from an app\r\nnine two six int29\r\n" in out and "APP-CHILD-BACK r=7 ticks=1" in out \
            and err == "echoargs: 3 arguments\r\n"
        if not checks["child"]:
            print("    %s child: rc=%d out=%r err=%r" % (tag, rc, out, err))

        # (step B) an app's own timer
        rc, out, _ = agent.ssh(app + "uclock 3", timeout=600)
        checks["uclock"] = rc == 0 and "APP-UCLOCK-OK" in out
        rc, out2, _ = agent.ssh(app + "timer 100 3", timeout=600)
        checks["timer"] = rc == 0 and "APP-TIMER-OK" in out2
        if not checks["uclock"] or not checks["timer"]:
            print("    %s uclock=%r timer=%r" % (tag, out, out2))
        rc, out, _ = agent.ssh(app + "alarm 3", timeout=600)    # DJGPP's own signals through GLOS's sleep (2026-11-10)
        checks["alarm"] = rc == 0 and "APP-ALARM-OK" in out
        if not checks["alarm"]:
            print("    %s alarm: rc=%d out=%r" % (tag, rc, out))
            for l in [l for l in agent.log().split("\n") if "timer-starved" in l][-6:]:     # (the kernel's note of it)
                print("    %s %s" % (tag, l[:300]))
        kill_spin = kill("spin", spin)          # (four jobs at once at most: the spinner makes room)
        # (other programs start meanwhile: the kernel writes its log a line at a time, 9 ms for a hundred
        # characters, and only urgent threads run until a line is out, which costs a 250 Hz timer an interrupt)
        four = [start(app + c) for c in ("uclock 4", "uclock 4", "timer 100 4", "timer 250 4 7")]
        res = [finish(p) for p in four]
        checks["timers-at-once"] = all(r[0] == 0 and "-OK " in r[1] for r in res)
        if not checks["timers-at-once"]:
            print("    %s at once: %r" % (tag, [r[1] for r in res]))
        agent.ssh(app + "drain")                # (a key from the boot waits in the BIOS's buffer)
        for name, keys in (("TIMER", "4:0x39"), ("UCLOCK", "3:0x39"), ("SIGNALS", "2:0x39,10:0x10")):
            n2 = agent.log().count("GLOS-APP start ")
            p = start("glos run --app C:\\TEST\\%s.EXE" % name)
            forced = started(n2 + 1)
            agent.ssh("glos key " + keys, timeout=120)
            rc, out, err = finish(p)
            lines = [l.replace("\t", ".") for l in (out + err).splitlines()]     # (as RUNOUT shows a tab: dj_own)
            want = DJ_EXPECT.get(name)
            why = dj_own(name, lines) if forced else "never an app"
            if not why and want and (rc != want[0] or not all(any(w in l for l in lines) for w in want[1])):
                why = "rc=%d" % rc
            if not why and not want and rc != 0:
                why = "rc=%d" % rc
            checks["dj-" + name.lower()] = not why
            if why:
                print("    %s %s as an app: %s; last lines %r" % (tag, name, why, lines[-4:]))
        checks["kill"] = kill_spin
        n1 = agent.log().count("GLOS-APP start ")
        nap = start(app + "sleep 600")
        checks["kill-asleep"] = started(n1 + 1) and kill("sleep 600", nap)
        key = start(app + "key")                # (in DOS for good: the system VM's kill, after its two seconds)
        checks["kill-in-dos"] = started(n1 + 2) and kill("key", key)
        # In DOS for good with the BIOS's tick hooked by a handler that never returns: the kill comes while the
        # timer's interrupt is in service in the system VM. After it the VM has its interrupts all the same: the
        # tick goes on (WAITSEC counts a second of it and ends), where the timer's line stayed "in service" for
        # ever, nothing below it came again, and the next write to the disc found the drive "not ready" (the
        # twenty-third gate's fault, 2026-11-20).
        hang = start(app + "tickhang")
        checks["kill-in-tick"] = started(n1 + 3) and kill("tickhang", hang)
        try:
            checks["tick-after-kill"] = agent.ssh("C:\\HX\\WAITSEC.COM 1", timeout=90)[0] == 0
        except subprocess.TimeoutExpired:
            checks["tick-after-kill"] = False
        checks["none-left"] = not re.search(r"^app ", agent.ssh("glos ps")[1], re.M)
        rc, out, err = agent.ssh("C:\\TEST\\ECHOARGS.EXE after kills")     # (DOS as it was: INT 29h counts outside DOS)
        checks["dos-after-kill"] = rc == 7 and out == "after kills\r\nnine two six int29\r\n"
        m0 = mem()
        for i in range(10):
            checks["again-%d" % i] = agent.ssh(app + "exit %d" % (30 + i))[0] == 30 + i
        m1 = mem()
        checks["memory-back"] = bool(m0) and m0 == m1
        if not checks["memory-back"]:
            info += " mem=%r->%r" % (m0, m1)

        # Background apps (phase D, D7; kernel/core/services.c): [services] run's program started, started again
        # when it ends (after two seconds, then four), ended and started by hand, ended when the setting lists it
        # no more; a program that is no app refused, DOS and the apps as they were after it.
        def svc_said(word, n, limit=180):
            t0 = time.time()
            while time.time() - t0 < limit and agent.log().count("GLOS-SERVICE " + word) < n:
                time.sleep(0.3)
            return agent.log().count("GLOS-SERVICE " + word) >= n

        def svc(want, limit=60):                # glos services' line for APPTEST.EXE says so
            t0 = time.time()
            out = ""
            while time.time() - t0 < limit:
                out = agent.ssh("glos services")[1].replace("\r", "")
                if re.search(want, out, re.M):
                    return True
                time.sleep(0.5)
            print("    %s services: wanted %r, have %r" % (tag, want, out))
            return False

        def svc_job(limit=15):                  # its job's number, as glos ps has it, once its program is an app
            t0 = time.time()                    # (the service is "running" from the moment its job is asked for: the
            while True:                         # program's own start comes a moment later; one look, at once, missed
                m = re.search(r"^job (\d+) running app \S+ sleep 600$",      # it in a gate, 2026-11-18)
                              agent.ssh("glos ps")[1].replace("\r", ""), re.M)
                if m or time.time() - t0 >= limit:
                    return m.group(1) if m else None
                time.sleep(0.5)

        checks["svc-none"] = agent.ssh("glos services")[1].startswith("no services")
        checks["svc-set"] = agent.ssh("glos config set services run " + app + "sleep 600")[0] == 0
        checks["svc-start"] = svc_said("start name=APPTEST.EXE", 1) and svc(r"^service APPTEST\.EXE running seq=\d+ restarts=0 ")
        job = svc_job()
        checks["svc-is-app"] = bool(job)
        checks["svc-again"] = bool(job) and agent.ssh("glos kill " + job)[0] == 0 \
            and svc_said("start name=APPTEST.EXE", 2) and svc(r"^service APPTEST\.EXE running seq=\d+ restarts=1 ") \
            and bool(re.search(r"GLOS-SERVICE ended name=APPTEST\.EXE code=\d+ again=2s", agent.log()))
        job2 = svc_job()
        checks["svc-again-4s"] = bool(job2) and job2 != job and agent.ssh("glos kill " + job2)[0] == 0 \
            and svc_said("start name=APPTEST.EXE", 3) \
            and bool(re.search(r"GLOS-SERVICE ended name=APPTEST\.EXE code=\d+ again=4s", agent.log()))
        checks["svc-stop"] = agent.ssh("glos services stop apptest.exe")[0] == 0 \
            and svc(r"^service APPTEST\.EXE stopped seq=0 restarts=2 ") and not svc_job(0)
        time.sleep(4)                           # (left ended: not started again)
        checks["svc-stays"] = agent.log().count("GLOS-SERVICE start name=APPTEST.EXE") == 3 and not svc_job(0)
        checks["svc-start-again"] = agent.ssh("glos services START APPTEST.EXE")[0] == 0 \
            and svc_said("start name=APPTEST.EXE", 4) and svc(r"^service APPTEST\.EXE running ") and bool(svc_job())
        checks["svc-no-such"] = agent.ssh("glos services stop NOSUCH.EXE")[0] == 1
        checks["svc-unset"] = agent.ssh("glos config unset services run")[0] == 0 and svc_said("gone name=APPTEST.EXE", 1) \
            and svc(r"^no services")
        t0 = time.time()
        while time.time() - t0 < 60 and re.search(r"^app ", agent.ssh("glos ps")[1], re.M):
            time.sleep(0.5)
        checks["svc-gone"] = not re.search(r"^app ", agent.ssh("glos ps")[1], re.M)
        # (WAITSEC is a real-mode program that stays: one that ended at once would be started again, not refused)
        checks["svc-refused"] = agent.ssh("glos config set services run C:\\HX\\WAITSEC.COM 300")[0] == 0 \
            and svc_said("refused name=WAITSEC.COM why=not-an-app", 1, 240) and svc(r"^service WAITSEC\.COM refused ")
        checks["svc-refused-unset"] = agent.ssh("glos config unset services run")[0] == 0 and svc(r"^no services")
        rc, out, err = agent.ssh("C:\\TEST\\ECHOARGS.EXE after services")
        checks["dos-after-services"] = rc == 7 and out == "after services\r\nnine two six int29\r\n"
        if not checks["dos-after-services"]:
            info += " after-services=%d %r" % (rc, out[-200:])
        checks["app-after-services"] = agent.ssh(app + "exit 33")[0] == 33
        # (Named with no folder: beside GLOS.EXE. Left set: glos exit ends it and is not held up by it, and
        # GLOS's next start starts it with nobody asking.)
        checks["svc-beside"] = agent.ssh("glos config set services run APPTEST.EXE sleep 600")[0] == 0 \
            and svc_said("start name=APPTEST.EXE", 5) and svc(r"^service APPTEST\.EXE running ") and bool(svc_job())

        last = start(app + "spin")              # glos exit ends it first
        t0 = time.time()
        while time.time() - t0 < 240 and not re.search(r"^job \d+ running app \S+ spin$", agent.ssh("glos ps")[1].replace("\r", ""), re.M):
            time.sleep(0.5)
        checks["exit"] = agent.ssh("glos exit")[0] == 0 and last.wait(timeout=300) == 255
        t0 = time.time()
        while time.time() - t0 < 300 and "HX-AGAIN" not in agent.log():
            time.sleep(1)
        before = agent.log().split("HX-AGAIN")[0]
        if NATIVE:                              # (N7: the second start is a boot's, before RUN.BAT's HX-AGAIN, and
            before = before[:before.rfind("GLOS-BOOT step=start")]  # starts the service again: the first's alone)
        checks["exit-with-service"] = "HX-AGAIN" in agent.log() \
            and before.count("GLOS-SERVICE start name=APPTEST.EXE") == 5   # (not again as it left)
        agent.opts = plain
        checks["listen-again"] = agent.listening(after="HX-AGAIN")
        checks["svc-at-start"] = svc_said("start name=APPTEST.EXE", 6) and svc(r"^service APPTEST\.EXE running seq=\d+ restarts=0 ") \
            and bool(svc_job())
        checks["svc-unset-again"] = agent.ssh("glos config unset services run")[0] == 0 and svc(r"^no services")
        checks["exit-again"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired as e:
        checks["timeout"] = False
        info += " timeout: %s" % " ".join(str(x) for x in (e.cmd if isinstance(e.cmd, list) else [e.cmd])[-1:])[:60]
    text = agent.wait()
    checks["balanced"] = text.count("GLOS-APP start ") == text.count("GLOS-APP end ") == 42      # (7 are D7's; one
                                                                                                 # is tickhang's)
    checks["killed-in-dos"] = bool(re.search(r"GLOS-KILL psp=\w+ at=\S+ ticks=\d+ reason=agent", text))
    checks["refused"] = len(re.findall(r"GLOS-APP refuse psp=\w+ why=(exclusive|already|parent)", text)) == 3
    checks["crash-report"] = bool(re.search(r"GLOS-CRASH why=exception vec=0e .*prog=C:\\TEST\\APPTEST.EXE", text)) \
        and bool(re.search(r"GLOS-CRASH file=C:\\TEST\\CRASH\\CRASH\d+\.TXT", text))    # (beside GLOS.EXE: not C:\GLOS by name)
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-APP error" not in text and "GLOS-APP warn" not in text
    checks["done"] = glos_exits(text, 2) and hx_done(text) and hx_vecchk(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("apps-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


HOVER_AT = {                            # the line HVCRAFT -demo says at step 450, by the kind of game: made on the
    # host by the same code (build/host/hv_test demo KIND 450), and so again whenever the game's rules change
    0: "HVCRAFT at 450 score=1:0 craft0=987,395,256 craft1=515,865 lamp=-1 own=0",
    1: "HVCRAFT at 450 score=2:2 craft0=1105,1885,1008 craft1=4426,1413 lamp=-1 own=0",
    2: "HVCRAFT at 450 score=0:0 craft0=638,336,160 craft1=353,498 lamp=2 own=2",
    3: "HVCRAFT at 450 score=0:0 craft0=4814,791,496 craft1=4708,2195 lamp=-1 own=0",
}


HOVER_PAD = "HVCRAFT at 90 score=0:0 craft0=2736,361,256 craft1=3563,637 lamp=-1 own=0"     # (hv_test hold 3 65 90)


def hover_case(profile, vcard, card):
    """The hovercraft game (phase F; apps/hover, apps/shared/hvgame.c) on a desktop: HVCRAFT -demo, every craft
    the computer's, for each of the four kinds of game to step 450: the game's state it says there is the one
    written here (a game is its arena and its controls: the same on every PC, whatever draws the picture: the
    card's engine in a window on the Matrox card, DOS-GL's software renderer on the S3). An arena of the
    user's own read and one refused; a game over the network between two copies on this PC (hover_pair_case
    has two PCs). And a picture of it while it plays: the sky above, the arena under it, more than a few
    colours."""
    import time
    tag = "%s-%s" % (profile, vcard)
    mine = batfile("hover-%s/MINE.TXT" % tag, ["name: A Yard of My Own", "", "#########", "#A.a.b.B#", "#A.*.*.B#", "#..d.c..#", "#########"])
    wrong = batfile("hover-%s/WRONG.TXT" % tag, ["name: Walled In", "", "#######", "#A.#.B#", "#######"])
    agent = Agent("hover-" + tag, profile, card, ["--card", vcard, "--file", "build/apps/HVCRAFT.EXE=/TEST/HVCRAFT.EXE",
        "--file", "sdk/gui/fonts/SMOOTH.DAT=/TEST/SMOOTH.DAT", "--file", "sdk/gui/fonts/FONTS.DAT=/TEST/FONTS.DAT",
        "--file", "sdk/gui/fonts/ICONS.DAT=/TEST/ICONS.DAT",
        "--file", mine + "=/TEST/ARENAS/MINE.TXT", "--file", wrong + "=/TEST/ARENAS/WRONG.TXT",
        "--cmd", "SERSAY HX-START hover", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1200)
    out = os.path.join(ROOT, "out", "hover-" + tag)
    checks, info = {"listen": agent.listening()}, ""
    try:
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0
        t0 = time.time()
        while time.time() - t0 < 60 and not agent.ssh("glos display")[1].startswith("display on mode="):
            time.sleep(0.5)
        said = {}
        for kind in range(4):
            rc, o, e = agent.ssh("C:\\TEST\\HVCRAFT.EXE -demo -kind %d -until 450" % kind, timeout=400)
            at = [l.strip() for l in o.replace("\r", "").split("\n") if l.startswith("HVCRAFT at ")]
            said[kind] = at[0] if at else "(nothing: rc=%d)" % rc
            checks["kind%d" % kind] = rc == 0 and "HVCRAFT end" in o and bool(at) and at[0] == HOVER_AT.get(kind, at[0])
            if not checks["kind%d" % kind] or kind not in HOVER_AT:
                print("    %s kind %d: %s" % (tag, kind, said[kind]))
        # an arena of the user's own, from a file in ARENAS beside the program (the seventh, after the game's six);
        # one the reader refuses is left out, and why is said
        rc, o, e = agent.ssh("C:\\TEST\\HVCRAFT.EXE -demo -kind 3 -arena 6 -until 60", timeout=400)
        o = o.replace("\r", "")
        checks["own-arena"] = rc == 0 and "HVCRAFT arena MINE.TXT: A Yard of My Own" in o and "arena=A Yard of My Own" in o \
            and "HVCRAFT arena WRONG.TXT refused: line 4: nobody can reach the square at column 5" in o
        if not checks["own-arena"]:
            print("    %s own arena: %s" % (tag, o.strip()[-300:]))
        # Over the network (apps/hover/hvlink.c), both copies of the game on this PC, where a broadcast reaches
        # the PC's own ports as it would another PC's: one opens a game, the other finds it and is given the
        # second craft; both say the game at every 150th step as they have it, and for the same step the two
        # say the same line; the joiner leaves 1200 steps after the first it was told, the opener says its craft
        # the computer's again and plays on to its own end. Both know the players' names (2026-11-23: the
        # opener's craft its game's name, the joiner's its own; NAMES every second), shown over their craft. And
        # where nobody has a game open, one that looks says so and ends.
        ho = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\HVCRAFT.EXE -demo -open -name Quay -until 3000"],
                              stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        started = lambda: agent.log().split("HX-START hover")[-1].count("GLOS-APP start")
        n0, t0 = started(), time.time()
        while time.time() - t0 < 120 and started() == n0:
            time.sleep(0.5)
        time.sleep(3)
        rc, oj, _ = agent.ssh("C:\\TEST\\HVCRAFT.EXE -demo -join -name Skiff -until 1200", timeout=600)
        try:
            oo = ho.communicate(timeout=600)[0].decode("latin-1").replace("\r", "")
        except subprocess.TimeoutExpired:
            ho.kill()
            oo = "(the opener never ended)"
        oj = oj.replace("\r", "")
        mo, mj = dict(re.findall(r"HVCRAFT net at (\d+) (.*)", oo)), dict(re.findall(r"HVCRAFT net at (\d+) (.*)", oj))
        both = [k for k in mj if k in mo]
        checks["net"] = rc == 0 and ho.returncode == 0 and "HVCRAFT net open kind=0 arena=0 name=Quay" in oo \
            and "HVCRAFT net joined craft=1 of=4 kind=0 arena=0 game=Quay" in oj and len(both) >= 3 \
            and all(mo[k] == mj[k] for k in both) and "HVCRAFT net end step=" in oj \
            and re.findall(r"HVCRAFT net seats=(\d)", oo) == ["1", "0"] and "HVCRAFT net end step=3000 seats=0" in oo \
            and "HVCRAFT net names Quay|Skiff||" in oo and "HVCRAFT net names Quay|Skiff||" in oj
        info += " net=%d" % len(both)
        if not checks["net"]:
            rest = lambda o: [l for l in o.split("\n") if l and not l.startswith("HVCRAFT net at ")]
            print("    %s net: opener rc=%r %r joiner rc=%r %r marks %r %r" % (tag, ho.returncode, rest(oo), rc, rest(oj),
                                                                           sorted(mo.items())[:3], sorted(mj.items())[:3]))
        rc, o, _ = agent.ssh("C:\\TEST\\HVCRAFT.EXE -demo -join -until 300", timeout=400)
        checks["net-nobody"] = rc == 5 and "HVCRAFT net nobody" in o
        # A pad (USB's, as if plugged in: glos joy pad=): the first pad's stick held forwards and its first button
        # (the boost) from the start, the player's craft driven by it, the computer's the rest: the game at step 90
        # is the one the core gives for those controls held (hv_test hold 3 65 90)
        agent.ssh("glos joy pad=0,128,0,128,128,1")
        rc, o, _ = agent.ssh("C:\\TEST\\HVCRAFT.EXE -kind 3 -until 90", timeout=400)
        agent.ssh("glos joy pad=0,off")
        at = [l.strip() for l in o.replace("\r", "").split("\n") if l.startswith("HVCRAFT at ")]
        checks["pad"] = rc == 0 and bool(at) and at[0] == HOVER_PAD
        if not checks["pad"]:
            print("    %s pad: %s" % (tag, at[0] if at else o.strip()[-200:]))
        # a picture while a game plays
        h = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\HVCRAFT.EXE -demo -kind 0 -until 1500"],
                             stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
        t0 = time.time()
        while time.time() - t0 < 120 and "prog=HVCRAFT.EXE" not in agent.log().split("HX-START hover")[-1].split("GLOS-APP start")[-1]:
            time.sleep(0.5)
        time.sleep(8)
        # the mouse over the arena: the pointer moved into the game's window, which then drives by it (said)
        text = agent.ssh("glos desk")[1].replace("\r", "")
        ptr = re.search(r"pointer=(-?\d+),(-?\d+)", text)
        win = re.search(r'^window \d+ shown(?: \w+)? at (-?\d+),(-?\d+) (\d+)x(\d+) "Cushion', text, re.M)
        if ptr and win:
            tx, ty = int(win.group(1)) + int(win.group(3)) // 4, int(win.group(2)) + 20 + int(win.group(4)) // 2
            agent.ssh("glos mouse %d %d" % (tx - int(ptr.group(1)), ty - int(ptr.group(2))))
            agent.ssh("glos mouse 12 6")
        else:
            info += " desk=%r" % text[:300]
        p = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=300)
        os.makedirs(out, exist_ok=True)
        open(os.path.join(out, "playing.png"), "wb").write(p.stdout)
        pic = png_rgb(p.stdout) if p.returncode == 0 else None
        if pic:
            colours = set(pic[2][i:i + 3] for i in range(0, len(pic[2]), 3 * 7))
            checks["picture"] = len(colours) >= 12
            info += " colours=%d" % len(colours)
        else:
            checks["picture"] = False
        try:
            said_h = h.communicate(timeout=400)[0].decode("latin-1")
            checks["played"] = h.returncode == 0
            checks["mouse"] = "HVCRAFT mouse drives" in said_h
        except subprocess.TimeoutExpired:
            h.kill()
            checks["played"] = False
        # the lobby (a toolkit window before the game and after it): played as a script, last (it leaves an
        # HVCRAFT.CFG beside the program, which the runs above must not read)
        g = GuiDriver(agent, out, 16, False, "C:\\TEST\\")
        g.play("tests/loopa/hover-lobby.txt")
        g.finish()
        checks["lobby"] = not g.bad
        if g.bad:
            print("    %s lobby: %s %s" % (tag, " ".join(g.bad), " ".join(g.notes)[:400]))
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["apps"] = text.count("prog=HVCRAFT.EXE") >= 10
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("hover-" + tag, "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


def hover_pair_case(profile, card):
    """The hovercraft game between two emulated PCs (apps/hover/hvlink.c). The near PC has a network card; the
    far one has none, is joined to it by a cable (COM2 to COM2, carried here) and is a member of its network
    (kernel/net/member.c). The far PC's desktop, switched on at its own prompt, starts the game ([desktop]
    start), which opens to the network as its HVCRAFT.CFG says (network = open; a game of beacons, as it says
    too); its name there is the PC's own, "far". The near PC's copy, started over SSH, looks for a game: its
    broadcast is copied down the cable, the far PC's answer comes back, and it is given the second craft. It
    says the game as it is told it at every 150th step for 900 steps: the steps go up, its craft moves; then it
    leaves. Both PCs end clean."""
    import socket
    import threading
    import time
    tag = "hoverpair-%s" % profile
    stop = []
    cfg_a = batfile(tag + "/near/GLOS.CFG", ["; jobs.py desk, the hovercraft game: the PC with the card", "[time]", "sntp = off",
                                             "[net]", "hostname = near", "cable = server com2"])
    cfg_b = batfile(tag + "/far/GLOS.CFG", ["; jobs.py desk, the hovercraft game: the PC at the cable's far end", "[time]",
                                            "sntp = off", "[net]", "hostname = far", "cable = client com2",
                                            "[desktop]", "start = C:\\TEST\\HVCRAFT.EXE"])
    own = batfile(tag + "/far/HVCRAFT.CFG", ["game = beacons", "arena = 0", "network = open"])
    game = ["--card", "vbe", "--com2", "--file", "build/apps/HVCRAFT.EXE=/TEST/HVCRAFT.EXE"]
    near = Agent(tag, profile, card, game + ["--file", cfg_a + "=/TEST/GLOS.CFG", "--cmd", "SERSAY HX-START hoverpair",
                                             "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    far = run(tag + "-far", ["--machine", profile, "--timeout", "900", "--idle", "600"] + game
              + ["--file", cfg_b + "=/TEST/GLOS.CFG", "--file", own + "=/TEST/HVCRAFT.CFG",
                 "--keys", "@GLOS-NET cable member ip=," + typed_keys("display on 640x480x16\n", 3.0)] + GLOS_FILES + KEYS
              + ["--cmd", "SERSAY HX-START far", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"],
              background=True)
    fserial = os.path.join(ROOT, "out", tag + "-far", "serial.log")
    flog = lambda: open(fserial, "rb").read().decode("latin-1").replace("\r", "") if os.path.exists(fserial) else ""

    def join(pa, pb):                           # the cable: bytes from each COM2 bridge to the other
        try:
            sa = socket.create_connection(("127.0.0.1", pa), timeout=10)
            sb = socket.create_connection(("127.0.0.1", pb), timeout=10)
        except OSError:
            return
        for s_ in (sa, sb):
            s_.settimeout(0.05)
        while not stop:
            for src, dst in ((sa, sb), (sb, sa)):
                try:
                    d = src.recv(4096)
                    if d:
                        dst.sendall(d)
                except socket.timeout:
                    pass
                except OSError:
                    return

    def until(test, limit):
        t0 = time.time()
        while time.time() - t0 < limit:
            r = test()
            if r:
                return r
            time.sleep(1)
        return test()

    checks, info = {"listen": near.listening()}, ""
    try:
        pa, pb = cable_port(tag), cable_port(tag + "-far")
        checks["ports"] = bool(pa and pb)
        threading.Thread(target=join, args=(pa, pb), daemon=True).start()
        checks["member"] = bool(until(lambda: "GLOS-NET member ip=" in near.log(), 300))
        checks["far-open"] = bool(until(lambda: re.search(r"GLOS-APP start id=\d+ prog=HVCRAFT\.EXE", flog()), 240))
        checks["on"] = near.ssh("glos display on 640x480x16")[0] == 0
        t0 = time.time()
        while time.time() - t0 < 60 and not near.ssh("glos display")[1].startswith("display on mode="):
            time.sleep(0.5)
        time.sleep(5)                           # (the far PC's game: its window made, its ports open)
        rc, o, _ = near.ssh("C:\\TEST\\HVCRAFT.EXE -demo -join -name Near -until 900", timeout=600)
        o = o.replace("\r", "")
        marks = re.findall(r"HVCRAFT net at (\d+) score=\d+:\d+ c0=(\S+) c1=(\S+) ", o)
        steps = [int(m[0]) for m in marks]
        checks["joined"] = "HVCRAFT net joined craft=1 of=4 kind=1 arena=0 game=far" in o
        checks["played"] = rc == 0 and len(marks) >= 4 and steps == sorted(set(steps)) \
            and len(set(m[2] for m in marks)) >= 3 and "HVCRAFT net end step=" in o
        info += " marks=%d" % len(marks)
        if not (checks["joined"] and checks["played"]):
            info += " near=%r far-tail=%r" % ([l for l in o.split("\n") if l][-8:], flog().split("\n")[-5:])
        checks["exit"] = near.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    stop.append(1)
    text = near.wait()
    far.kill()
    far.wait()
    checks["clean"] = not re.search(r"GLOS-PANIC|GLOS-WARN|GLOS-CRASH", text + flog())
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % (tag, "PASS" if not bad else "FAIL", info if bad else info.split(" near=")[0],
                               "" if not bad else " failed: " + " ".join(bad)), not bad


def tour_case(profile, vcard, card):
    """The first start after an installation (tools/floppy/install.py writes [desktop] tour = on and tips = on):
    when the desktop comes on, GLOS starts Help's tour (HELP /TOUR, beside GLOS.EXE) and turns the setting off,
    so the tour is shown once: Help's window and the tour's bubble are on the desktop. The desktop on again:
    no tour, the tip of the day instead (HELP /TIP)."""
    import time
    tag = "%s-%s" % (profile, vcard)
    cfg = batfile("tour-%s/GLOS.CFG" % tag, ["; jobs.py desk, the first start after an installation", "[desktop]",
                                              "tour = on", "tips = on"])
    agent = Agent("tour-" + tag, profile, card, ["--card", vcard, "--file", cfg + "=/TEST/GLOS.CFG",
        "--file", "build/apps/HELP.EXE=/TEST/HELP.EXE", "--file", "build/apps/HELP.DAT=/TEST/HELP.DAT",
        "--cmd", "SERSAY HX-START tour", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks, info = {"listen": agent.listening()}, ""

    def until(test, limit):
        t0 = time.time()
        while time.time() - t0 < limit:
            if test():
                return True
            time.sleep(1)
        return test()
    try:
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0
        checks["tour"] = until(lambda: "GLOS-CFG desktop-tour cmd=C:\\TEST\\HELP.EXE /TOUR" in agent.log(), 120) \
            and until(lambda: "prog=HELP.EXE" in agent.log(), 120)
        checks["windows"] = until(lambda: (lambda m: bool(m) and int(m.group(1)) >= 2)(
            re.search(r"windows=(\d+)", agent.ssh("glos desk")[1])), 120)
        if not checks["windows"]:
            info += " desk=%r" % agent.ssh("glos desk")[1][:300]
        rc, o, _ = agent.ssh("glos config get desktop tour")
        checks["once"] = rc == 0 and o.strip() == "off"
        checks["off"] = agent.ssh("glos display off")[0] == 0 and until(lambda: agent.ssh("glos display")[1].startswith("display off"), 60)
        checks["again"] = agent.ssh("glos display on 640x480x16")[0] == 0 \
            and until(lambda: "GLOS-CFG desktop-tip cmd=C:\\TEST\\HELP.EXE /TIP" in agent.log(), 120) \
            and agent.log().count("GLOS-CFG desktop-tour") == 1
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-CRASH" not in text
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("tour-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad) + info), \
        not bad


def saver_case(profile, vcard, card):
    """A saver that is a program (phase D, D6; kernel/wm/saver.c, apps/savers): [saver] saver = stars, the saver
    asked for (glos idle saver). STARS.SCR's full-screen window comes, drawn by the card's engine on a Matrox card
    and by DOS-GL's software renderer on the S3 (DOS-GL 1.7): stars on black, another picture a moment later, no
    pointer; a key ends it, the program is ended and the desktop is as it was. The other savers the same. The
    Control Panel's Saver page: the saver that is set runs small in the page (its window bare, 192 by 144, inside
    the Control Panel's), and is ended when another page is shown. With the program gone from the disk the blank
    saver is what shows (the kernel's fallback), and a key ends that too."""
    import time
    tag = "%s-%s" % (profile, vcard)
    agent = Agent("saver-" + tag, profile, card, ["--card", vcard, "--file", "build/apps/STARS.SCR=/TEST/STARS.SCR",
        "--file", "build/apps/PIPES.SCR=/TEST/PIPES.SCR", "--file", "build/apps/TEXT.SCR=/TEST/TEXT.SCR",
        "--file", "build/apps/OBJECTS.SCR=/TEST/OBJECTS.SCR", "--file", "build/apps/MAZE.SCR=/TEST/MAZE.SCR",
        "--file", "build/apps/CONTROL.EXE=/TEST/CONTROL.EXE", "--file", "build/apps/PCIIDS.DAT=/TEST/PCIIDS.DAT", "--file", "build/apps/USBIDS.DAT=/TEST/USBIDS.DAT", "--cmd", "SERSAY HX-START saver", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    out = os.path.join(ROOT, "out", "saver-" + tag)
    checks, info = {"listen": agent.listening()}, ""

    def shot(name):
        p = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=300)
        open(os.path.join(out, name + ".png"), "wb").write(p.stdout)
        return png_rgb(p.stdout) if p.returncode == 0 else None

    def said(text, n=1, limit=90):
        t0 = time.time()
        while time.time() - t0 < limit and agent.log().count(text) < n:
            time.sleep(0.5)
        return agent.log().count(text) >= n

    def lit(pic):                               # the pixels that aren't black
        return sum(1 for i in range(0, len(pic[2]), 3) if pic[2][i:i + 3] != b"\0\0\0") if pic else -1

    def above_bar(pic):                         # the desktop less its bar (whose clock moves on)
        return pic[2][:pic[0] * (pic[1] - 24) * 3] if pic else None

    def apps():
        return len(re.findall(r"^app ", agent.ssh("glos ps")[1], re.M))

    try:
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0
        t0 = time.time()
        while time.time() - t0 < 60 and " 640x480x16 " not in agent.ssh("glos display")[1]:
            time.sleep(0.5)
        checks["set"] = agent.ssh("glos config set saver saver stars")[0] == 0
        time.sleep(2)
        before = shot("before")
        checks["before"] = bool(before) and lit(before) > 100000
        checks["ask"] = agent.ssh("glos idle saver")[0] == 0 and said("GLOS-IDLE saver on")
        checks["started"] = said("GLOS-IDLE saver program=stars seq=")
        checks["shown"] = said("GLOS-IDLE saver program=stars shown", 1, 120)
        time.sleep(2)
        a = shot("stars-1")
        time.sleep(1.5)
        b = shot("stars-2")
        n = lit(a)
        checks["stars"] = bool(a) and a[:2] == (640, 480) and 40 < n < 40000
        checks["moves"] = bool(a) and bool(b) and a[2] != b[2]
        if not (checks["stars"] and checks["moves"]):
            info += " lit=%d,%d" % (n, lit(b))
        checks["one-app"] = apps() == 1
        agent.ssh("glos key 0x39")              # a key ends it (and types nothing)
        checks["off"] = said("GLOS-IDLE saver off")
        checks["ended"] = said("GLOS-IDLE saver program=stars ended by the saver's end")
        t0 = time.time()
        while time.time() - t0 < 60 and apps():
            time.sleep(0.5)
        checks["none-left"] = apps() == 0
        time.sleep(2)
        after = shot("after")
        checks["as-it-was"] = bool(after) and above_bar(after) == above_bar(before)
        for other in ("pipes", "text", "objects", "maze"):      # the other savers: solid things, with depth
            n0 = agent.log().count("GLOS-IDLE saver off")
            if other == "maze":                 # ([saver] detail = more: the maze of fourteen cells by fourteen)
                checks["detail"] = agent.ssh("glos config set saver detail more")[0] == 0
            checks[other] = agent.ssh("glos config set saver saver " + other)[0] == 0 and agent.ssh("glos idle saver")[0] == 0 \
                and said("GLOS-IDLE saver program=%s shown" % other, 1, 120)
            time.sleep(6)
            n = lit(shot(other))
            checks[other + "-drawn"] = 300 < n < (310000 if other == "maze" else 150000)    # (the maze fills the screen)
            if not checks[other + "-drawn"]:
                info += " %s-lit=%d" % (other, n)
            agent.ssh("glos key 0x39")
            checks[other + "-off"] = said("GLOS-IDLE saver off", n0 + 1) \
                and said("GLOS-IDLE saver program=%s ended by the saver's end" % other)
            t0 = time.time()
            while time.time() - t0 < 60 and apps():
                time.sleep(0.5)
        agent.ssh("glos config set saver saver stars")
        time.sleep(2)
        # The Control Panel's Saver page: the saver chosen runs small in the page.
        cp = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\CONTROL.EXE saver"], stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE)
        t0 = time.time()
        while time.time() - t0 < 120 and '"Control Panel"' not in agent.ssh("glos desk")[1]:
            time.sleep(0.5)
        time.sleep(2)
        t0 = time.time()                        # (the saver that is set, stars, is the one shown)
        small = None
        while time.time() - t0 < 40 and not small:
            small = re.search(r'^window \d+ shown bare at (\d+),(\d+) 192x144 "', agent.ssh("glos desk")[1].replace("\r", ""), re.M)
            time.sleep(0.5)
        checks["preview"] = bool(small) and apps() == 2
        if small:                               # (stars in it: lit pixels on black where its window is)
            time.sleep(2)
            pic = shot("preview")
            x0, y0 = int(small.group(1)), int(small.group(2))
            n = sum(1 for y in range(y0, y0 + 144) for x in range(x0, x0 + 192)
                    if pic and pic[2][(y * pic[0] + x) * 3:(y * pic[0] + x) * 3 + 3] != b"\0\0\0")
            checks["preview-stars"] = 5 < n < 6000
            if not checks["preview-stars"]:
                info += " preview-lit=%d" % n
        agent.ssh("glos key 0x1D:down,0x0F,0x1D:up")        # Ctrl+Tab: another page, and the preview is over
        t0 = time.time()
        while time.time() - t0 < 40 and apps() > 1:
            time.sleep(0.5)
        checks["preview-over"] = apps() == 1
        agent.ssh("glos key 0x01")                           # Esc: Cancel, nothing set
        checks["cp-ended"] = cp.wait(timeout=120) == 0
        time.sleep(1)
        # The program gone: the blank saver, whatever the card.
        checks["gone"] = agent.ssh("DEL C:\\TEST\\STARS.SCR")[0] == 0
        n0 = agent.log().count("GLOS-IDLE saver off")
        checks["ask-2"] = agent.ssh("glos idle saver")[0] == 0 and said("GLOS-IDLE saver program=stars ended code=126: blank")
        time.sleep(2)
        c = shot("blank-2")
        checks["black-2"] = bool(c) and lit(c) == 0
        agent.ssh("glos key 0x39")
        checks["off-2"] = said("GLOS-IDLE saver off", n0 + 1)
        time.sleep(2)
        again = shot("after-2")
        checks["as-it-was-2"] = bool(again) and above_bar(again) == above_bar(before)
        agent.ssh("glos config unset saver saver")
        agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("saver-" + tag, "PASS" if not bad else "FAIL", info + (" failed: " + " ".join(bad) if bad else "")), not bad


def exit_case(profile, vcard):
    """PRD §19's exit for M5. SHOTDJ v112k shows three pictures (640x480 in 32 bits), each until a key.
    The twin: plain DOS (CWSDPMI), Loop A's --keys anchored on the program's lines, 86Box's own screenshots
    (--shots). Then the same under GLOS's agent with nothing but ssh: glos log --follow tells when each
    picture is up, glos shot takes it, glos key sends the key. The program's lines must be the same from both,
    and each picture the same as 86Box's and as the one the host computes."""
    import threading
    import time
    sys.path.insert(0, os.path.join(MGA, "tools", "loopa"))
    import png as mga_png
    tag = "%s-%s" % (profile, vcard)
    files = ["--file", "build/dj/SHOTDJ.EXE=/TEST/SHOTDJ.EXE"]
    keys = ",".join("@step=%d w=,45:0x%x" % (k, c) for k, c in enumerate(EXIT_KEYS))
    host = run("m5exit-host-" + tag, ["--machine", profile, "--card", vcard, "--timeout", "500", "--idle", "150"] + files + [
        "--cmd", "SERSAY HX-START exit", "--cmd", "C:\\TEST\\SHOTDJ.EXE v112k", "--cmd", "SERSAY HX-DONE 0",
        "--keys", keys, "--shots", "30,80,130"], background=True)
    agent = Agent("m5exit-ssh-" + tag, profile, "ne2kpci", ["--card", vcard] + files + [
        "--cmd", "SERSAY HX-START exit", "--cmd", "VECCHK save", "--cmd", "C:\\TEST\\GLOS.EXE",
        "--cmd", "VECCHK check", "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    out = os.path.join(ROOT, "out", "m5exit-ssh-" + tag)
    checks, info, shots, seen = {"listen": agent.listening()}, "", [], []
    try:
        follow = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "glos log --follow"], stdout=subprocess.PIPE,
                                  stderr=subprocess.DEVNULL)

        def reader():
            for line in iter(follow.stdout.readline, b""):
                seen.append(line.decode("latin-1"))
        threading.Thread(target=reader, daemon=True).start()
        job = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\SHOTDJ.EXE v112k"], stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL)
        for k, code in enumerate(EXIT_KEYS):
            t0 = time.time()
            while time.time() - t0 < 180 and not any("step=%d w=" % k in l for l in seen):
                time.sleep(0.3)
            p = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=180)
            open(os.path.join(out, "step-%d.png" % k), "wb").write(p.stdout)
            shots.append(png_rgb(p.stdout))
            checks["key-%d" % k] = agent.ssh("glos key 0x%x" % code)[0] == 0
        checks["end"] = job.wait(timeout=180) == 0
        time.sleep(2)                           # (the last key's line, into the followed log)
        follow.terminate()
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    agent.wait()
    host.wait()
    hdir = os.path.join(ROOT, "out", "m5exit-host-" + tag)
    serial = open(os.path.join(hdir, "serial.log"), "rb").read().decode("latin-1").replace("\r", "") \
        if os.path.exists(os.path.join(hdir, "serial.log")) else ""
    lines_host = re.findall(r"^HX-SHOT .*$", serial, re.M)
    lines_ssh = [l.strip() for l in seen if l.startswith("HX-SHOT ")]
    checks["lines"] = len(lines_host) == 6 and lines_host == lines_ssh
    if not checks["lines"]:
        info += " host=%r ssh=%r" % (lines_host, lines_ssh)
    steps = [l for l in lines_host if " step=" in l]
    for k in range(3):
        f = dict(kv.split("=", 1) for kv in steps[k].split() if "=" in kv) if k < len(steps) else None
        want = shot_want(f) if f else None
        ours = shots[k] if k < len(shots) else None
        try:
            box = mga_png.read_png(os.path.join(hdir, "screen-%d.png" % k))
        except (OSError, ValueError, AssertionError):
            box = None
        checks["shot-%d" % k] = bool(f and ours and ours[:2] == (int(f["w"]), int(f["h"])) and ours[2] == want)
        checks["86box-%d" % k] = bool(ours and box and tuple(box[:2]) == ours[:2] and bytes(box[2]) == ours[2])
        if not checks["86box-%d" % k]:
            info += " 86box-%d=%s" % (k, tuple(box[:2]) if box else None)
    bad = [k for k, v in checks.items() if not v]
    return "  %-26s %s%s%s" % ("m5exit-" + tag, "PASS" if not bad else "FAIL",
                               "" if not bad else " failed: " + " ".join(bad), info), not bad


# ---- the toolkit and the native apps (M9): test scripts played over ssh against the host's goldens

GUI_KEYS = {"esc": 0x01, "backspace": 0x0E, "tab": 0x0F, "enter": 0x1C, "space": 0x39, "f1": 0x3B, "f2": 0x3C,
            "f3": 0x3D, "f4": 0x3E, "f5": 0x3F, "f6": 0x40, "f7": 0x41, "f8": 0x42, "f9": 0x43, "f10": 0x44,
            "f11": 0x57, "f12": 0x58, "home": 0x147, "up": 0x148, "pgup": 0x149, "left": 0x14B, "right": 0x14D,
            "end": 0x14F, "down": 0x150, "pgdn": 0x151, "ins": 0x152, "del": 0x153, "win": 0x15B}
GUI_ROW = "\0\0" "1234567890-=" "\0\0" "qwertyuiop[]" "\0\0" "asdfghjkl;'`" "\0\\" "zxcvbnm,./"
GUI_MODS = {"ctrl": 0x1D, "alt": 0x38, "shift": 0x2A}


def gui_key_list(specs):
    """glos key's list for the scripts' key specs (ctrl+s, alt+f, shift+tab, down...), as the host's shim types them."""
    items, t = [], 0.0
    for spec in specs:
        parts = spec.split("+")
        name, mods = parts[-1], parts[:-1]
        code = GUI_KEYS.get(name) or (GUI_ROW.index(name) if len(name) == 1 and name in GUI_ROW else 0)
        if not code or any(m not in GUI_MODS for m in mods):
            raise ValueError("key " + spec)
        for m in mods:
            items.append("%.2f:0x%x:down" % (t, GUI_MODS[m]))
            t += 0.03
        items.append("%.2f:0x%x" % (t, code))
        t += 0.09
        for m in reversed(mods):
            items.append("%.2f:0x%x:up" % (t, GUI_MODS[m]))
            t += 0.03
        t += 0.03
    return ",".join(items)


def gui_words(line):
    """A script line's words, a title in quotes one word."""
    out, i = [], 0
    while i < len(line):
        if line[i] in " \t":
            i += 1
        elif line[i] == '"':
            j = line.index('"', i + 1)
            out.append(line[i + 1:j])
            i = j + 1
        else:
            j = i
            while j < len(line) and line[j] not in " \t":
                j += 1
            out.append(line[i:j])
            i = j
    return out


class GuiDriver:
    """A test script (tests/gui/NAME.txt; tests/host/glosshim.c has the commands) played on a GLOS desktop over
    ssh: the app started, keys and the mouse put in, each shot's window cut from glos shot and compared with the
    host's golden (build/host/gui/NAME-BITS.png). Failures as words in .bad, what went wrong in .notes."""

    def __init__(self, agent, out, bits, dac6, appdir="C:\\TEST\\"):
        self.agent, self.out, self.bits, self.dac6, self.appdir = agent, out, bits, dac6, appdir
        self.bad, self.notes, self.procs, self.expects, self.unset = [], [], [], [], []
        self.heard = {}                         # said: how many of each line have been waited for already

    @staticmethod
    def _listen(p):
        """An app's output kept as it comes (p.said), for `said` and for the end."""
        while True:
            chunk = os.read(p.stdout.fileno(), 4096)
            if not chunk:
                break
            p.said += chunk

    def desk(self):
        text = self.agent.ssh("glos desk")[1].replace("\r", "")
        m = re.search(r"focus=(\d+) pointer=(-?\d+),(-?\d+)", text)
        d = {"focus": int(m.group(1)) if m else -1, "ptr": (int(m.group(2)), int(m.group(3))) if m else (0, 0),
             "win": []}
        for w in re.finditer(r'^window (\d+) (\w+)(?: (\w+))? at (-?\d+),(-?\d+) (\d+)x(\d+) "(.*)"$', text, re.M):
            kind = w.group(3) or ""
            fx, fy = int(w.group(4)), int(w.group(5))
            framed = kind not in ("popup", "bare", "bar", "desktop", "full")   # (full: full screen, no frame drawn)
            d["win"].append({"id": int(w.group(1)), "shown": w.group(2) == "shown", "kind": kind, "title": w.group(8),
                             "x": fx + (1 if framed else 0), "y": fy + (20 if framed else 0),
                             "w": int(w.group(6)), "h": int(w.group(7))})
        return d

    def window(self, title, d=None):            # the topmost shown window by that title (glos desk lists the top first)
        for w in (d or self.desk())["win"]:
            if w["shown"] and w["title"] == title and w["kind"] != "bar":
                return w
        return None

    def until(self, test, limit=30):
        t0 = time.time()
        while time.time() - t0 < limit:
            d = self.desk()
            if test(d):
                return d
            time.sleep(0.3)
        return None

    def golden(self, name):
        path = os.path.join(ROOT, "build", "host", "gui", self.script, "%s-%d.png" % (name, self.bits))
        if not os.path.exists(path):
            return None
        w, h, rgb = png_rgb(open(path, "rb").read())
        if self.bits == 8 and self.dac6:
            rgb = bytes((((v >> 2) << 2) | (v >> 6)) for v in rgb)
        return w, h, rgb

    def shot(self, name, title, mask=None, tries=10):
        want = self.golden(name)
        if not want:
            self.bad.append("golden-" + name)
            return
        got = None
        self.park()
        for i in range(tries):
            w = self.window(title)
            p = subprocess.run(self.agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=300)
            pic = png_rgb(p.stdout) if p.returncode == 0 else None
            if w and pic:
                sw = pic[0]
                rows = [bytearray(pic[2][((w["y"] + y) * sw + w["x"]) * 3:((w["y"] + y) * sw + w["x"] + w["w"]) * 3])
                        for y in range(w["h"])]
                for mx, my, mw, mh in mask or []:  # (what differs from run to run: black, as the host's golden has it)
                    for y in range(max(0, my), min(w["h"], my + mh)):
                        x0, x1 = max(0, mx), min(w["w"], mx + mw)
                        if x1 > x0:
                            rows[y][x0 * 3:x1 * 3] = bytes(3 * (x1 - x0))
                got = (w["w"], w["h"], b"".join(bytes(r) for r in rows))
                if got == want:
                    return
                if i == tries - 1:
                    open(os.path.join(self.out, "%s-%d.png" % (name, self.bits)), "wb").write(p.stdout)
            time.sleep(0.6)
        if not got:
            self.notes.append("%s: no window \"%s\"" % (name, title))
        elif got[:2] != want[:2]:
            self.notes.append("%s: %dx%d, the golden %dx%d" % (name, got[0], got[1], want[0], want[1]))
        else:
            bad = [i // 3 for i in range(0, len(want[2]), 3) if got[2][i:i + 3] != want[2][i:i + 3]]
            self.notes.append("%s: %d pixels differ, the first at %d,%d: %s for %s" % (
                name, len(bad), bad[0] % want[0], bad[0] // want[0], got[2][bad[0] * 3:bad[0] * 3 + 3].hex(),
                want[2][bad[0] * 3:bad[0] * 3 + 3].hex()))
        self.bad.append("shot-" + name)

    def park(self):                             # the pointer in the screen's corner, on the task bar: out of the shots
        # (the bottom left one, on GLOS's mark: the bottom right one is the clock, whose tooltip, since phase D,
        # would come up over the windows being shot)
        text = self.agent.ssh("glos desk")[1]
        m = re.search(r"^desk (\d+)x(\d+)x\d+ .*pointer=(-?\d+),(-?\d+)", text, re.M)
        if m and (int(m.group(3)), int(m.group(4))) != (0, int(m.group(2)) - 1):
            self.agent.ssh("glos mouse %d %d" % (-int(m.group(3)), int(m.group(2)) - 1 - int(m.group(4))))

    def point(self, x, y):
        px, py = self.desk()["ptr"]
        if (x, y) != (px, py):
            self.agent.ssh("glos mouse %d %d" % (x - px, y - py))

    def play(self, script):
        self.script = os.path.splitext(os.path.basename(script))[0]     # (its goldens: build/host/gui/SCRIPT/)
        for n, line in enumerate(open(os.path.join(ROOT, script)), 1):
            if line.lstrip().startswith("#"):   # (a comment: not split into words, whatever quotes it has)
                continue
            words = gui_words(line.rstrip("\n"))
            if not words:
                continue
            cmd, args = words[0], words[1:]
            if cmd == "config":                 # (before run) a setting for this script, unset when it is done
                self.agent.ssh("glos config set %s %s %s" % (args[0], args[1], " ".join(args[2:])))
                self.unset.append((args[0], args[1]))
            elif cmd == "run":
                prog = self.appdir + args[0] + "".join(" " + a for a in args[1:])
                p = subprocess.Popen(self.agent.opts + ["glos@127.0.0.1", prog], stdout=subprocess.PIPE,
                                     stderr=subprocess.PIPE)
                p.said = bytearray()
                p.listener = threading.Thread(target=self._listen, args=(p,), daemon=True)
                p.listener.start()
                self.procs.append(p)
            elif cmd == "said":                 # until an app has said this line: the end of work that shows in no
                want = line.split(None, 1)[1].rstrip("\n")     # window's title (a job's). Said twice, it is waited
                t0, ok = time.time(), False                    # for twice: each `said` is another of that line.
                asked = t0
                limit, self.within = getattr(self, "within", 0) or 120, 0      # (`within N` before it: N seconds)
                while not ok and time.time() - t0 < limit:
                    n_said = sum(bytes(q.said).decode("latin-1").replace("\r", "").split("\n").count(want)
                                 for q in self.procs)
                    ok = n_said > self.heard.get(want, 0)
                    if not ok:
                        time.sleep(0.3)
                    if not ok and time.time() - asked > 20:     # (a word to GLOS now and then: a line that never
                        self.desk()                             # comes is this script's failure; a log silent for
                        asked = time.time()                     # five minutes would be taken for the whole PC's hang)
                self.heard[want] = self.heard.get(want, 0) + 1
                if not ok:
                    self.bad.append("said-%d" % n)
                    self.notes.append("never said %r" % want)
            elif cmd == "wait":                 # wait "TITLE": a window of that title shown. wait "TITLE" N: just
                # N of them (an app's message box has the app's own title: `wait "Fall Line" 2` is the window and
                # its box, `wait "Fall Line" 1` the box gone again; the host's player, whose boxes come and go at
                # once, takes no notice of N)
                count = int(args[1]) if len(args) > 1 and args[1].isdigit() else 0
                shown = lambda d: sum(1 for w in d["win"] if w["shown"] and w["title"] == args[0] and w["kind"] != "bar")
                if not self.until(lambda d: shown(d) == count if count else shown(d) >= 1, 120):
                    self.bad.append("wait-%d" % n)
            elif cmd == "gone":
                if not self.until(lambda d: self.window(args[0], d) is None, 60):
                    self.bad.append("gone-%d" % n)
            elif cmd == "quick":                # keys that open no menu, in one go
                self.agent.ssh("glos key " + gui_key_list(args))
            elif cmd == "key":                  # a spec at a time; after Alt and a letter, the menu it opens
                for spec in args:
                    self.agent.ssh("glos key " + gui_key_list([spec]))
                    if re.match(r"^alt\+[a-z0-9]$", spec):
                        self.until(lambda d: any(w["shown"] and w["kind"] == "popup" for w in d["win"]), 5)
            elif cmd == "chord":                # keys down one after another, held, then all up (a chord)
                codes = [GUI_KEYS.get(k) or (GUI_ROW.index(k) if len(k) == 1 and k in GUI_ROW else 0) for k in args]
                if not all(codes):
                    raise ValueError("chord " + " ".join(args))
                spec = ["%.2f:0x%x:down" % (0.06 * i, c) for i, c in enumerate(codes)]
                spec += ["%.2f:0x%x:up" % (0.06 * len(codes) + 0.3 + 0.03 * i, c) for i, c in enumerate(codes)]
                self.agent.ssh("glos key " + ",".join(spec))
            elif cmd == "type":
                text = line.split(None, 1)[1].rstrip("\n") if len(line.split(None, 1)) > 1 else ""
                self.agent.ssh("glos type " + text)
            elif cmd in ("click", "drag"):
                w = self.until(lambda d: self.window(args[0], d) is not None, 30)
                w = w and self.window(args[0], w)
                if not w:
                    self.bad.append("%s-%d" % (cmd, n))
                    continue
                button = 2 if "right" in args else 4 if "middle" in args else 1
                self.point(w["x"] + int(args[1]), w["y"] + int(args[2]))
                if cmd == "drag":
                    dx, dy = int(args[3]) - int(args[1]), int(args[4]) - int(args[2])
                    self.agent.ssh("glos key 0:mouse:0:0:%d,0.1:mouse:%d:%d:%d,0.2:mouse:0:0:0" % (button, dx, dy, button))
                elif "triple" in args:          # (three presses: the second a double click, the third soon after)
                    self.agent.ssh("glos key 0:mouse:0:0:%d,0.05:mouse:0:0:0,0.15:mouse:0:0:%d,0.2:mouse:0:0:0,"
                                   "0.3:mouse:0:0:%d,0.35:mouse:0:0:0" % (button, button, button))
                elif "double" in args:
                    self.agent.ssh("glos key 0:mouse:0:0:%d,0.05:mouse:0:0:0,0.15:mouse:0:0:%d,0.2:mouse:0:0:0"
                                   % (button, button))
                else:
                    self.agent.ssh("glos key 0:mouse:0:0:%d,0.05:mouse:0:0:0" % button)
            elif cmd == "move":                 # the pointer there, no button (a tooltip's rest)
                w = self.until(lambda d: self.window(args[0], d) is not None, 30)
                w = w and self.window(args[0], w)
                if not w:
                    self.bad.append("move-%d" % n)
                    continue
                self.point(w["x"] + int(args[1]), w["y"] + int(args[2]))
            elif cmd == "pause":
                time.sleep(int(args[0]) / 1000.0)
            elif cmd == "pad":                  # pad LX LY BUTTONS | pad off: the first pad, as if a USB pad were
                if args[0] == "off":            # plugged in and held so (glos joy pad=0,...)
                    self.agent.ssh("glos joy pad=0,off")
                else:
                    self.agent.ssh("glos joy pad=0,%d,%d,128,128,%x" % (int(args[0]) + 128, int(args[1]) + 128,
                                                                         int(args[2], 0)))     # (0-255, 128 the centre)
            elif cmd == "within":               # within SECONDS: the next `said` waits so long, not two minutes
                self.within = int(args[0])      # (a job on a real drive: a floppy written and read back)
            elif cmd == "settle":               # until no DOS program runs: one that had the PC's own screen has given
                t0, ok = time.time(), False     # it back, and what is typed next is the shell's (a session's length
                while not ok and time.time() - t0 < 120:    # is the card's and the load's: 8.6 s on the G400's
                    out = self.agent.ssh("glos ps")[1].replace("\r", "")       # machine where a pause had 6)
                    ok = not re.search(r"^job \d+ (queued|running) (?!app )", out, re.M)
                    if not ok:
                        time.sleep(0.5)
                if not ok:
                    self.bad.append("settle-%d" % n)
            elif cmd == "same":                 # (the host's check of two of its goldens: both are compared here)
                pass
            elif cmd in ("theme", "text"):      # the desktop's theme, or its text size, changed under the app
                self.agent.ssh("glos config set desktop %s %s" % (cmd, args[0]))        # (toolkit 2, C1a, C1b)
                if ("desktop", cmd) not in self.unset:
                    self.unset.append(("desktop", cmd))
                time.sleep(1)
            elif cmd == "launch":               # Ctrl+Esc: the launcher, the shell's; its menu then
                self.agent.ssh("glos key 0x1D:down,0.05:0x01,0.2:0x1D:up")
                self.until(lambda d: any(w["shown"] and w["kind"] == "popup" for w in d["win"]), 5)
            elif cmd == "syskey":
                self.agent.ssh("glos key 0x1D:down,0.05:0x38:down,0.1:0x153,0.25:0x38:up,0.3:0x1D:up")
            elif cmd == "clip":
                self.agent.ssh("glos clip " + line.split(None, 1)[1].rstrip("\n"))
            elif cmd == "shot":
                v = [int(x) for x in args[2:]]
                self.shot(args[0], args[1], [tuple(v[i:i + 4]) for i in range(0, len(v) - 3, 4)])
            elif cmd == "expect":
                self.expects.append(line.split(None, 1)[1].rstrip("\n"))
            elif cmd == "file":                 # a file's bytes, fetched over SFTP once the app has written it
                rest = line.split(None, 2)[2].rstrip("\n") if len(line.split(None, 2)) > 2 else ""
                want = re.sub(r"\\(x[0-9a-fA-F]{2}|.)", lambda m: chr(int(m.group(1)[1:], 16)) if m.group(1)[0] == "x"
                              else {"r": "\r", "n": "\n", "t": "\t"}.get(m.group(1), m.group(1)), rest).encode("latin-1")
                path = args[0]
                if path.upper().startswith("%GLOS%"):   # (GLOS's own folder, GLOS.EXE's: C:\TEST here, where the
                    path = "C:\\TEST" + path[6:]       # suite puts it; C:\GLOS on the host's player)
                dst = os.path.join(self.out, "file-%d" % n)
                got = None
                for _ in range(10):             # (the app writes it when it gets to it)
                    f = subprocess.run(["scp", "-P", str(self.agent.port), "-i", self.agent.key, "-o", "IdentitiesOnly=yes",
                                        "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=no", "-o",
                                        "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR",
                                        "glos@127.0.0.1:/" + path[0] + path[2:].replace("\\", "/"), dst],
                                       capture_output=True, timeout=120)
                    got = open(dst, "rb").read() if f.returncode == 0 else None
                    if got == want:
                        break
                    time.sleep(1)
                if got != want:
                    self.bad.append("file-%d" % n)
                    self.notes.append("%s: %r, not %r" % (path, got[:80] if got else got, want[:80]))
            else:
                self.bad.append("script-%d" % n)

    def finish(self, limit=120):
        """The apps' ends and their output: each expected line there; the script's settings unset."""
        text, ends = "", []
        for p in self.procs:
            try:
                p.wait(timeout=limit)
            except subprocess.TimeoutExpired:
                p.kill()
                p.wait()
                self.bad.append("app-end")
            p.listener.join(10)                 # (its output is read as it comes: _listen)
            o, e = bytes(p.said), p.stderr.read()
            text += o.decode("latin-1").replace("\r", "")
            ends.append((p.returncode, (e or b"").decode("latin-1").replace("\r", "")))
        for sec, key in self.unset:
            self.agent.ssh("glos config unset %s %s" % (sec, key))
        self.unset = []
        lines = text.split("\n")
        for e in self.expects:
            if e not in lines:
                self.bad.append("expect")
                self.notes.append("no line %r" % e)
        if self.bad:                            # what each app ended with and wrote to stderr: an app that died says
            for code, err in ends:              # where there (DJGPP's "Exiting due to signal", its EIPs: an app gone
                if code or err.strip():         # with code 255 and no last line, in three gates, left nothing to go by)
                    self.notes.append("app ended %s, stderr: %s" % (code, " | ".join(err.strip().split("\n"))[-900:]))
        return text


# ---- the settings (M9 step B): GLOS.CFG kept and written by the kernel, glos config

CONFIG_FILE = """; GLOS.CFG for the config suite: comments, blank lines and an unknown section must all stay.
[display]
; no desktop at first
accel = on

[unknown]
colour = blue

[program COMMAND.COM]
env = GLOSCFG=one
"""

# (section, key, a value other than the default, how to see it in effect now: None, or a test of (agent, log))
CONFIG_SETS = [
    ("display", "mode", "640x480x16", "display"), ("display", "accel", "off", None),
    ("display", "gpu_watchdog", "750", "GLOS-GPU watchdog-limit ms=750"), ("display", "font_smoothing", "on", None),
    ("input", "repeat_delay", "750", "GLOS-KBC typematic=4"), ("input", "repeat_rate", "20", "GLOS-KBC typematic=44"),
    ("input", "pointer_speed", "2", "pointer"), ("input", "double_click", "400", None),
    ("sound", "rate", "44100", "GLOS-AUDIO rate=44100"), ("sound", "mixer", "off", "GLOS-AUDIO mixer off"),
    ("sound", "blaster", "A220 I5 D1 H5 T6", None), ("net", "hostname", "cfgtest", None),
    ("time", "sntp", "off", None), ("time", "server", "10.0.2.2:1123", None),
    ("time", "zone", "GMT0BST,M3.5.0/1,M10.5.0", None), ("time", "interval", "12", None), ("vnc", "enable", "on", None),
    ("desktop", "start", "NOTEPAD.EXE", None), ("desktop", "snap", "off", None),
    ("desktop", "theme", "dark", "GLOS-DESK theme=dark"),
    ("region", "date", "dd/mm/yyyy", None), ("region", "clock", "12", None), ("region", "decimal", "comma", None),
    ("region", "thousands", "point", None), ("region", "first_day", "sunday", None), ("region", "codepage", "850", None),
    ("saver", "wait", "240", None), ("saver", "power", "240", None),
    ("shell", "comspec", "C:\\COMMAND.COM", None),
    ("shell", "autoexec", "C:\\AUTOEXEC.BAT", None), ("shell", "console", "C:\\KIOSK.BAT", None),
    ("shell", "envsize", "2048", None), ("shell", "options", "/NOVME", None),
    ("open", ".TXT", "NOTEPAD.EXE", None),
    ("program:FWHEEL.EXE", "title", "Fifth Wheel", None), ("program:FWHEEL.EXE", "args", "-fixed", None),
    ("program:FWHEEL.EXE", "dir", "C:\\FW", None), ("program:FWHEEL.EXE", "icon", "game", None),
    ("program:FWHEEL.EXE", "menu", "1", None), ("program:FWHEEL.EXE", "desktop", "1", None),
    ("program:FWHEEL.EXE", "screen", "full", None), ("program:FWHEEL.EXE", "direct", "1", None),
    ("program:FWHEEL.EXE", "memory", "16384", None), ("program:FWHEEL.EXE", "env", "A=1;B=2", None),
    ("program:FWHEEL.EXE", "joymap", "rx ry lx ly 2 1 3 4", None),
]
CONFIG_CASES = [("bf6", "g200", "ne2kpci")]


# ---- the clock (M10 step A): SNTP, the zone, the RTC and DOS

class NtpServer:
    """An SNTP server on the host, for the time suite: UDP on 127.0.0.1, which the guest reaches as 10.0.2.2
    through SLiRP, answering with the host's time plus `offset` seconds, the request's transmit time as the
    originate time (lwIP checks it). `deaf`: that many of the next questions are left unanswered."""

    def __init__(self):
        import socket
        import threading
        self.offset, self.asked, self.stop, self.deaf = 0.0, 0, False, 0
        self.s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.s.bind(("127.0.0.1", 0))
        self.s.settimeout(0.3)
        self.port = self.s.getsockname()[1]
        self.t = threading.Thread(target=self.serve, daemon=True)
        self.t.start()

    def now(self):
        return time.time() + self.offset

    def serve(self):
        import struct
        while not self.stop:
            try:
                data, addr = self.s.recvfrom(512)
            except OSError:
                continue
            if len(data) < 48:
                continue
            self.asked += 1
            if self.deaf > 0:
                self.deaf -= 1
                continue
            t = self.now() + 2208988800             # (NTP counts from 1900)
            ts = struct.pack("!II", int(t), int((t - int(t)) * 2 ** 32))
            pkt = bytes([0x24, 1, 6, 0xEC]) + bytes(8) + b"GPS\0" + ts + data[40:48] + ts + ts
            self.s.sendto(pkt, addr)

    def close(self):
        self.stop = True
        self.t.join(1)
        self.s.close()


TIME_CASES = [("bf6", "ne2kpci"), ("486dx2", "ne2k")]


def time_case(profile, card):
    """The clock (M10 step A; kernel/core/clock.c, PRD §11.3): SNTP sets it from an NTP server on the host, in
    GLOS.CFG's zone (the United Kingdom's): glos time, the RTC and DOS (CLOCKCHK) agree, in summer time; a step
    of ten days followed; an answer lost and asked for again within glos time sync's wait; the end of summer time
    seen by itself, the RTC and DOS set back an hour; another zone; the time set by hand; a zone refused; TZ in a
    program's environment; names looked up; and, when the host has the internet, pool.ntp.org through SLiRP
    agreeing with the host's clock."""
    import calendar
    tag = "%s-%s" % (profile, card)
    ntp = NtpServer()
    ntp.offset = calendar.timegm((2026, 7, 1, 11, 59, 0, 0, 0, 0)) - time.time()   # (summer: local 12:59 BST)
    cfg = os.path.join(ROOT, "out", "time-%s.cfg" % tag)
    open(cfg, "w").write("; GLOS.CFG for the time suite\r\n[time]\r\nserver = 10.0.2.2:%d\r\n"
                         "zone = GMT0BST,M3.5.0/1,M10.5.0\r\ninterval = 1\r\n" % ntp.port)
    agent = Agent("time-" + tag, profile, card, ["--file", "%s=/TEST/GLOS.CFG" % os.path.relpath(cfg, ROOT),
        "--file", "build/ow/dos/CLOCKCHK.EXE=/TEST/CLOCKCHK.EXE",
        "--cmd", "SERSAY HX-START time", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=2400)
    checks, notes = {"listen": agent.listening()}, []

    def at(s):
        return calendar.timegm(time.strptime(s, "%Y-%m-%dT%H:%M:%S"))

    def clock():
        o = agent.ssh("glos time")[1]
        m = re.search(r"utc=(\S+)Z local=(\S+) (\S+) zone=(\S+)", o)
        r = re.search(r"rtc=(\S+)", o)
        c = re.search(r"CLOCK dos=(\S+) rtc=(\S+)", agent.ssh("C:\\TEST\\CLOCKCHK.EXE")[1])
        if not (m and r and c):
            notes.append("glos time: %r" % o)
            return None
        return {"utc": at(m.group(1)), "local": at(m.group(2)), "name": m.group(3), "rtc": at(r.group(1)),
                "dos": at(c.group(1)), "bios": at(c.group(2)), "text": o}

    def agree(name, want_utc, off, zone_name, slack=4):
        c = clock()
        ok = bool(c) and abs(c["utc"] - want_utc) <= slack and c["local"] - c["utc"] == off and c["name"] == zone_name \
            and abs(c["rtc"] - c["local"]) <= slack and abs(c["dos"] - c["local"]) <= slack \
            and abs(c["bios"] - c["local"]) <= slack
        checks[name] = ok
        if not ok:
            notes.append("%s: want utc %d offset %d %s; %r" % (name, want_utc, off, zone_name, c))
        return ok

    def until_log(text, limit, mark=0):
        t0 = time.time()
        while time.time() - t0 < limit:
            if text in agent.log()[mark:]:
                return True
            time.sleep(1)
        return False

    try:
        checks["synced"] = until_log("GLOS-TIME set by=sntp", 120)
        agree("summer", ntp.now(), 3600, "BST")
        checks["tz"] = "GMT0BST,M3.5.0/1,M10.5.0" in agent.ssh("ECHO %TZ%")[1]
        ntp.offset += 10 * 86400                    # (ten days on)
        rc, o, _ = agent.ssh("glos time sync", timeout=90)
        m = re.search(r"step=(\d+)ms", o)        # (ten days, give or take: 2 s short at most, 100 s long)
        checks["step"] = rc == 0 and m is not None and 863998000 <= int(m.group(1)) <= 864100000
        if not checks["step"]:
            notes.append("step: rc=%d %r" % (rc, o[-200:]))
        agree("stepped", ntp.now(), 3600, "BST")
        asked, t0, ntp.deaf = ntp.asked, time.time(), 1     # (an answer lost: asked again within the sync's 30 s)
        rc, o, _ = agent.ssh("glos time sync", timeout=90)
        checks["asked-again"] = rc == 0 and "utc=" in o and ntp.asked >= asked + 2 and time.time() - t0 >= 15
        if not checks["asked-again"]:
            notes.append("asked-again: rc=%d %r, %d questions in %d s" % (rc, o[-200:], ntp.asked - asked,
                                                                         time.time() - t0))
        ntp.offset = calendar.timegm((2026, 10, 25, 0, 59, 30, 0, 0, 0)) - time.time()   # (BST ends at 01:00 UTC)
        mark = len(agent.log())
        agent.ssh("glos time sync", timeout=90)
        checks["autumn"] = until_log("GLOS-TIME offset=0", 150, mark)
        agree("winter", ntp.now(), 0, "GMT")
        mark = len(agent.log())
        rc, o, _ = agent.ssh("glos config set time zone CET-1CEST,M3.5.0,M10.5.0/3")
        checks["zone-set"] = rc == 0 and until_log("GLOS-TIME zone=CET-1CEST", 30, mark)
        agree("paris", ntp.now(), 3600, "CET")
        rc, o, e = agent.ssh("glos config set time zone NOPE")
        checks["zone-refused"] = rc == 1 and "POSIX" in e
        agent.ssh("glos config set time sntp off")
        rc, o, _ = agent.ssh("glos time set 2030-01-02T03:04:05Z")
        checks["by-hand"] = rc == 0 and "by=hand" in o
        agree("hand", at("2030-01-02T03:04:05"), 3600, "CET", slack=8)
        rc, o, _ = agent.ssh("glos net resolve 10.0.2.2")
        checks["resolve-dotted"] = rc == 0 and o.strip() == "10.0.2.2"
        rc, o, _ = agent.ssh("glos net resolve pool.ntp.org", timeout=30)   # (the internet: the name used below)
        internet = rc == 0 and re.match(r"\d+\.\d+\.\d+\.\d+$", o.strip()) is not None
        checks["resolve-unknown"] = agent.ssh("glos net resolve no-such-name.invalid", timeout=30)[0] == 1
        if internet:                                 # (pool.ntp.org through SLiRP: the host's own time)
            # (One question to the pool, the one turning SNTP on asks: a second a second later, as glos time sync
            # here once was, is one a pool's server may leave unanswered, and gate 28's did.)
            agent.ssh("glos config set time server pool.ntp.org")
            mark = len(agent.log())
            agent.ssh("glos config set time sntp on")
            got = until_log("GLOS-TIME set by=sntp", 75, mark)
            c = clock() if got else None
            checks["pool"] = bool(c) and abs(c["utc"] - time.time()) <= 5
            if not checks["pool"]:
                notes.append("pool.ntp.org: answered %s, %r" % (got, c))
        else:
            notes.append("no internet from the guest: pool.ntp.org not asked")
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    ntp.close()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    for n in notes:
        print("    time-%s %s" % (tag, n))
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("time-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


class UdpEcho:
    """UDP echo on 127.0.0.1, which the guest reaches as 10.0.2.2 through SLiRP: each datagram goes back to
    whoever sent it; one that says "burst N SIZE" is answered with N datagrams of SIZE bytes, numbered in their
    first four characters, two milliseconds apart. `seen` the datagrams that came, `ports` where from."""

    def __init__(self):
        import socket
        import threading
        self.seen, self.ports = 0, set()
        self.s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.s.bind(("127.0.0.1", 0))
        self.port = self.s.getsockname()[1]
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        while True:
            try:
                d, who = self.s.recvfrom(4096)
            except OSError:
                return
            self.seen += 1
            self.ports.add(who[1])
            if d.startswith(b"burst "):
                n, size = (int(x) for x in d.split()[1:3])
                for i in range(n):
                    self.s.sendto((b"%04d" % i).ljust(size, b"."), who)
                    time.sleep(0.002)
            else:
                self.s.sendto(d, who)


class EchoServer:
    """TCP echo on 127.0.0.1, which the guest reaches as 10.0.2.2 through SLiRP: a thread a connection, each
    giving back what it is sent; one whose first bytes are "bye\n" is closed after they are echoed. `open` the
    connections open now, `total` all there have been."""

    def __init__(self):
        import socket
        import threading
        self.open = self.total = 0
        self.lock = threading.Lock()
        self.s = socket.socket()
        self.s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.s.bind(("127.0.0.1", 0))
        self.s.listen(32)
        self.port = self.s.getsockname()[1]
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        import threading
        while True:
            try:
                c, _ = self.s.accept()
            except OSError:
                return
            threading.Thread(target=self.serve, args=(c,), daemon=True).start()

    def serve(self, c):
        with self.lock:
            self.open += 1
            self.total += 1
        first = b""
        try:
            while True:
                d = c.recv(65536)
                if not d:
                    break
                c.sendall(d)
                if len(first) < 4:
                    first += d[:4 - len(first)]
                    if first == b"bye\n":
                        break
        except OSError:
            pass
        c.close()
        with self.lock:
            self.open -= 1

    def close(self):
        self.s.close()


def free_port():
    """A port on 127.0.0.1 with nothing listening (for a refusal)."""
    import socket
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


NETAPP_CASES = [("bf6", "ne2kpci"), ("486dx2", "ne2k")]
# (The packed kernel's case went with the 720 KB disk, which phase G dropped as a target on 2026-11-25: the kernel
# outgrew its 607,232 bytes of room. A 1.2 MB disk wants a 5.25" drive, which Loop A's PCs haven't got: the Makefile
# makes one as the size check and says its room. The packed kernel starts on the native floppy: loopa-nboot.)
FLOPPY_CASES = [("486dx4", "ne2k", 1440), ("486dx4", "plip", 1440)]


def mbr_case(profile):
    """GLOS's boot code for a hard disk's first sector (kernel/disk/mbrboot.S; the shell's step S0): the disk
    the Makefile made with build/host/mbrdisk (one active partition, GLOS's code before the table, and a first
    sector in the partition that reports on COM1) is started on the emulated PC. The BIOS runs GLOS's code,
    which finds the partition, reads its first sector and enters it as a DOS boot sector is entered: DL the
    disk, SI the partition's entry (active, starting at sector 63)."""
    import shutil
    tag = "mbr-" + profile
    disk = os.path.join(ROOT, "out", "floppy-%s-disk.img" % tag)
    shutil.copyfile(os.path.join(ROOT, "out", "floppy-mbr.img"), disk)
    status, serial = run("floppy-" + tag, ["--machine", profile, "--hdd", disk, "--timeout", "180"])
    m = re.search(r"HX-MBR-OK dl=(\w+) active=(\w+) start=(\w+)", serial)
    ok = status == "PASS" and m is not None and m.groups() == ("80", "80", "003F")
    return "  %-22s %s%s" % ("floppy-" + tag, "PASS" if ok else "FAIL",
                             "" if ok else " status=%s said=%s" % (status, m.group(0) if m else "nothing")), ok


def bdisk_case(profile, card):
    """The BIOS's disks by their sectors (kernel/disk/bdisk.c; the shell's step S0), through `glos disktest`:
    the disks listed with their sizes and C:'s partition; 3,000 sectors of C: summed, copied to a blank second
    disk (Loop A's --scratch-hdd) and summed there, the three sums one, and the same as the host's own of
    what the second disk's image then holds. A copy to the first disk is refused, and one to the second once
    it has a partition table (C:'s first sector copied to its first). On the Pentium II by the BIOS's LBA
    calls; on the 486 by cylinder, head and sector (`glos disktest lba off`: its BIOS has the LBA calls too)."""
    import zlib
    tag = "bdisk-%s-%s" % (profile, card)
    agent = Agent("floppy-" + tag, profile, card, ["--scratch-hdd", "8", "--keep-vm", "--cmd", "SERSAY HX-START bdisk",
                                                   "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks = {"listen": agent.listening()}
    info = ""

    def lines(pattern, n=1, limit=180):
        t0 = time.time()
        while time.time() - t0 < limit:
            found = re.findall(pattern, agent.log())
            if len(found) >= n:
                return found
            time.sleep(0.5)
        return []

    try:
        if profile != "bf6":                    # (both BIOSes have the LBA calls: one machine does without)
            agent.ssh("glos disktest lba off")
        agent.ssh("glos disktest list")
        done = lines(r"GLOS-DISKTEST list done disks=(\d+)")
        log = agent.log()
        c = re.search(r"GLOS-DISKTEST disk=80 sectors=(\d+) chs=\d+/\d+/\d+ edd=(\d) parts=1\n"
                      r"GLOS-DISKTEST part disk=80 n=1 type=\w+ active=1 start=63 sectors=\d+\n", log)
        second = re.search(r"GLOS-DISKTEST disk=81 sectors=(\d+) chs=\d+/\d+/63 edd=\d parts=(-1|0)\n", log)
        checks["list"] = done == ["2"] and bool(c) and bool(second) and c.group(2) == ("1" if profile == "bf6" else "0")
        info = " edd=%s" % (c.group(2) if c else "?")
        agent.ssh("glos disktest sum 80 0 3000")
        a = lines(r"GLOS-DISKTEST sum disk=80 lba=0 sectors=3000 runs=\d+ adler=(\w+)")
        agent.ssh("glos disktest copy 80 0 3000 81 100")
        b = lines(r"GLOS-DISKTEST copy from=80 lba=0 to=81 lba=100 sectors=3000 runs=\d+ adler=(\w+)")
        agent.ssh("glos disktest sum 81 100 3000")
        d = lines(r"GLOS-DISKTEST sum disk=81 lba=100 sectors=3000 runs=\d+ adler=(\w+)")
        checks["copied"] = bool(a) and a == b == d
        agent.ssh("glos disktest copy 81 0 10 80 0")
        checks["first-refused"] = bool(lines(r"GLOS-DISKTEST refused to=80 why=not-a-second-disk"))
        agent.ssh("glos disktest copy 80 0 1 81 0")     # (now the second disk has a partition table: C:'s)
        lines(r"GLOS-DISKTEST copy from=80 lba=0 to=81 lba=0 sectors=1 ")
        agent.ssh("glos disktest copy 80 0 10 81 200")
        checks["table-refused"] = bool(lines(r"GLOS-DISKTEST refused to=81 why=has-partitions"))
        checks["usage"] = agent.ssh("glos disktest bogus")[0] == 2
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    image = os.path.join(ROOT, "out", "floppy-" + tag, "vm", "scratch.img")
    try:
        with open(image, "rb") as f:
            size = f.seek(0, 2)
            f.seek(100 * 512)
            host = "%08x" % (zlib.adler32(f.read(3000 * 512)) & 0xFFFFFFFF)
            f.seek(200 * 512)
            untouched = not any(f.read(10 * 512))
    except OSError:
        size, host, untouched = 0, "", False
    import shutil
    shutil.rmtree(os.path.join(ROOT, "out", "floppy-" + tag, "vm"), ignore_errors=True)    # (--keep-vm, for the image)
    checks["host-sum"] = bool(a) and a[-1] == host
    checks["untouched"] = untouched
    checks["size"] = bool(second) and 0 <= size // 512 - int(second.group(1)) <= 2 * 16 * 63
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-DISKTEST error" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("floppy-" + tag, "PASS" if not bad else "FAIL",
                             info + ("" if not bad else " failed: " + " ".join(bad))), not bad


def disk_case(profile, card, mb):
    """The shell's DISK command (kernel/disk/diskcmd.c; the shell's step S3) on a PC whose GLOS runs from its
    first disk, with a blank second one (Loop A's --scratch-hdd): the disks listed, the first marked as the one
    GLOS runs from; nothing of the first written (NEW, FORMAT and BOOT refused, with /Y too); on the second,
    each write asked without /Y says what it would do and does nothing (exit code 2), and with /Y is done: a
    table with one partition, of the FAT kind the size asks for (8 MB FAT12, 40 MB FAT16); the volume
    formatted with a label; boot records. What the image then holds is read here: the table, the volume's
    first sector, GLOS's boot code in both, and fsck.fat's word on the volume. By its DOS name through the
    shell too (DISK 2)."""
    import shutil
    tag = "disk-%s-%s" % (profile, card)
    agent = Agent("floppy-" + tag, profile, card, ["--scratch-hdd", str(mb), "--keep-vm", "--cmd", "SERSAY HX-START disk",
                                                   "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=900)
    checks = {"listen": agent.listening()}
    kind = "FAT12 [01]" if mb < 16 else "FAT16 [06]"
    notes = []
    dd_start = None

    def disk(args, timeout=300):
        rc, out, err = agent.ssh("glos disk" + (" " + args if args else ""), timeout=timeout)
        return rc, (out + err).replace("\r", "")

    try:
        rc, out = disk("")
        first = re.search(r"Disk 1: \d+ MB, \d+ cylinders, \d+ heads, 63 sectors.*\n  1  FAT\d\d \[\w\w\] +\d+ MB  active .*"
                          r"GLOS or DOS runs from it\n", out)
        checks["list"] = rc == 0 and bool(first) and bool(re.search(r"Disk 2: \d+ MB, .*\n  no partition table\n", out))
        if not checks["list"]:
            notes.append("list: rc=%d %r" % (rc, out[-500:]))
        for name, args in (("new", "1 new /y"), ("format", "1 format /y"), ("boot", "1 boot /y")):
            rc, out = disk(args)
            checks["own-" + name] = rc == 1 and "runs from" in out and "not written" in out
        rc, again = disk("1")
        checks["own-untouched"] = rc == 0 and bool(first) and first.group(0) in again
        rc, out = disk("2 new")
        checks["new-asks"] = rc == 2 and "Nothing was done" in out and "DISK 2 NEW /Y" in out
        rc, out = disk("2")
        checks["new-not-done"] = rc == 0 and "no partition table" in out
        rc, out = disk("2 format /y")
        checks["format-none"] = rc == 1 and "no partitions" in out
        rc, out = disk("2 new /y")
        checks["new"] = rc == 0 and "Done." in out and "Restart the PC" in out
        rc, out = disk("2")
        checks["new-listed"] = rc == 0 and bool(re.search(r"  1  %s +\d+ MB  active  not formatted\n" % re.escape(kind), out))
        if not checks["new-listed"]:
            notes.append("new: %r" % out[-300:])
        rc, out = disk("2 boot /y")
        checks["boot-unformatted"] = rc == 1 and "isn't formatted" in out
        rc, out = disk("2 format /v:scratch")
        checks["format-asks"] = rc == 2 and "Nothing was done" in out
        rc, out = disk("2 format 3 /y")
        checks["format-no-such"] = rc == 1 and "no partition 3" in out
        rc, out = disk("2 format /v:too.long.a.name /y")
        checks["label-refused"] = rc == 1 and "11 characters" in out
        rc, out = disk("2 format /v:scratch /y", timeout=600)
        checks["format"] = rc == 0 and bool(re.search(r"Done: FAT%s, \d+ clusters of \d+ bytes, \d+ MB for files" % kind[3:5], out))
        if not checks["format"]:
            notes.append("format: rc=%d %r" % (rc, out[-300:]))
        rc, out = agent.ssh("DISK 2")[:2]           # (the shell's own name for it)
        checks["formatted-listed"] = rc == 0 and bool(re.search(r"  1  %s +\d+ MB  active  volume SCRATCH\n" % re.escape(kind),
                                                                out.replace("\r", "")))
        rc, out = disk("2 boot")
        checks["boot-asks"] = rc == 2 and "Nothing was done" in out
        rc, out = disk("2 boot /y")
        checks["boot"] = rc == 0 and "Done." in out
        # DD: a raw copy between the disks, files and the connection. The second disk's start to a file and to
        # the connection (the same bytes, and the image's own, read after the run); the file back onto the disk
        # further on, asked first and then done; a partition's first sector; a file whose length is no whole
        # number of sectors, to the byte; refusals (the first disk, an overlap, from the connection).
        def raw(cmd):
            p = subprocess.run(agent.opts + ["glos@127.0.0.1", cmd], capture_output=True, timeout=300)
            return p.returncode, p.stdout, p.stderr.decode("latin-1")
        rc, out = agent.ssh("glos dd if=disk2 of=c:\\test\\d2.img count=2000", timeout=300)[:2]
        checks["dd-to-file"] = rc == 0 and "2000 sectors" in out and "copied" in out
        if not checks["dd-to-file"]:
            notes.append("dd to a file: rc=%d %r" % (rc, out[-300:]))
        rc, start, err = raw("glos dd if=disk2 of=- count=3000")
        checks["dd-to-conn"] = rc == 0 and len(start) == 3000 * 512 and "3000 sectors" in err
        rc, back, _ = raw("glos dd if=c:\\test\\d2.img of=-")
        checks["dd-file-same"] = rc == 0 and back == start[:2000 * 512]
        rc, named, _ = raw("DD IF=DISK2 OF=- COUNT=64 SKIP=63")        # (the shell's name for it, through a session)
        checks["dd-shell"] = rc == 0 and named == start[63 * 512:127 * 512]
        rc, first, _ = raw("glos dd if=disk2:1 of=- count=1")
        checks["dd-partition"] = rc == 0 and first == start[63 * 512:64 * 512]
        # (a file's bytes: natively C:\\TEST has no GLOS.EXE, the loader is GLOSLDR.SYS; the kernel is on both)
        name, built = ("glosk.bin", "build/kernel/GLOSK.BIN") if NATIVE else ("glos.exe", "build/ow/GLOS.EXE")
        rc, exe, _ = raw("glos dd if=c:\\test\\%s of=-" % name)
        checks["dd-file-bytes"] = rc == 0 and exe == open(os.path.join(ROOT, built), "rb").read()
        rc, out, err = agent.ssh("glos dd if=c:\\test\\d2.img of=disk2 seek=8000")
        checks["dd-asks"] = rc == 2 and "Nothing was done" in out and "WOULD BE LOST" in out
        rc, out, err = agent.ssh("glos dd if=c:\\test\\d2.img of=disk2 seek=8000 /y", timeout=300)
        checks["dd-to-disk"] = rc == 0 and "2000 sectors" in out and "IS LOST" in out
        checks["dd-refused"] = agent.ssh("glos dd if=c:\\test\\d2.img of=disk1 /y")[0] == 1 \
            and agent.ssh("glos dd if=c:\\test\\d2.img of=disk1:1 /y")[0] == 1 \
            and agent.ssh("glos dd if=disk2 of=disk2 seek=100 count=500 /y")[0] == 1 \
            and agent.ssh("glos dd if=- of=disk2 /y")[0] == 1 \
            and agent.ssh("glos dd if=disk2 of=disk2 seek=99999999 count=1 /y")[0] == 1
        checks["dd-usage"] = agent.ssh("glos dd if=disk2")[0] == 2
        dd_start = start
        checks["no-disk"] = disk("3")[0] == 1
        rc, out = disk("bogus")
        checks["usage"] = rc == 2 and "DISK n NEW /Y" in out
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    image = os.path.join(ROOT, "out", "floppy-" + tag, "vm", "scratch.img")
    try:
        with open(image, "rb") as f:
            mbr = f.read(512)
            start = int.from_bytes(mbr[454:458], "little")
            count = int.from_bytes(mbr[458:462], "little")
            f.seek(start * 512)
            volume = f.read(count * 512)
            f.seek(0)
            head = f.read(3000 * 512)
            f.seek(8000 * 512)
            copied = f.read(2000 * 512)
    except OSError:
        mbr, start, count, volume, head, copied = bytes(512), 0, 0, b"", b"", b"x"
    checks["image-table"] = mbr[510:] == b"\x55\xaa" and mbr[446] == 0x80 and mbr[450] == int(kind[7:9], 16) and start == 63 \
        and count > mb * 2048 * 9 // 10 and not any(mbr[462:510])
    checks["image-volume"] = volume[510:512] == b"\x55\xaa" and volume[43:54] == b"SCRATCH    " \
        and volume[54:62] == kind[:5].encode() + b"   " and int.from_bytes(volume[28:32], "little") == 63 \
        and volume[:3] == b"\xeb\x3c\x90" and b"KERNEL  SYS" in volume[:512]
    if shutil.which("fsck.fat") and volume:
        tmp = os.path.join(ROOT, "out", "floppy-" + tag, "volume.img")
        open(tmp, "wb").write(volume)
        p = subprocess.run(["fsck.fat", "-n", tmp], capture_output=True)
        checks["fsck"] = p.returncode == 0
        if p.returncode:
            notes.append("fsck.fat: " + (p.stdout + p.stderr).decode("latin-1")[-300:])
        os.unlink(tmp)
    shutil.rmtree(os.path.join(ROOT, "out", "floppy-" + tag, "vm"), ignore_errors=True)    # (--keep-vm, for the image)
    checks["dd-image"] = dd_start is not None and head == dd_start and copied == head[:2000 * 512]
    checks["logged"] = all(w in text for w in ("GLOS-DISK new disk=81", "GLOS-DISK format disk=81", "GLOS-DISK boot disk=81"))
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    for n in notes:
        print("DISK %s: %s" % (tag, n), flush=True)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("floppy-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad)), \
        not bad


def fdboot_case(profile, kind):
    """GLOS's boot code for a FAT volume (kernel/disk/fdboot.S; the shell's step S0): a floppy (FAT12) and
    hard disks' partitions (FAT16 and FAT32, behind GLOS's own first-sector code), each formatted by GLOS's code and
    given GLOS's boot sector, with FreeDOS's kernel and COMMAND.COM copied on (tests/loopa/fdboot-volumes.sh;
    KERNEL.SYS in two pieces). The emulated PC starts from it: FreeDOS comes up and its AUTOEXEC.BAT's
    program reports on COM1."""
    import shutil
    tag = "fdboot-%s-%s" % (kind, profile)
    disk = os.path.join(ROOT, "out", "floppy-%s-disk.img" % tag)
    if kind != "floppy":
        shutil.copyfile(os.path.join(ROOT, "out", "fdboot", kind + ".img"), disk)
        extra = []
    else:
        with open(disk, "wb") as f:             # (a blank disk beside the floppy: the BIOS starts from A:)
            f.truncate(63 * 16 * 512 * 20)
        extra = ["--floppy", os.path.join(ROOT, "out", "fdboot", "floppy.img")]
    status, serial = run("floppy-" + tag, ["--machine", profile, "--hdd", disk, "--timeout", "240"] + extra)
    ok = status == "PASS" and "HX-FDBOOT-OK" in serial
    return "  %-22s %s%s" % ("floppy-" + tag, "PASS" if ok else "FAIL", "" if ok else " status=%s" % status), ok


def floppy_case(profile, card, size):
    """GLOS's setup floppy (docs/floppy.md; tools/floppy): a PC with a blank hard disk boots the floppy (made by
    the Makefile with the tests' keys: out/floppy-test-SIZE.img; a disk other than 1.44 MB has the kernel packed), GLOS
    answers on the network from it, and
    tools/floppy/install.py --new-disk partitions and formats the disk, puts FreeDOS on it from the floppy and
    GLOS's files by SFTP. Then the PC is started from the disk alone: GLOS comes up as the installed system (its
    name, the same host key), with its programs there and one of them run as an app.
    Card "plip" (N3): the PC has no network card and a parallel cable on LPT1 (86Box's PLIP device); the floppy
    is the one made with FLOPPY_CABLE="client LPT1", and install.py --cable "client LPT1" gives the installed
    system the same link: all of the above over the cable."""
    import shutil
    import socket
    import tempfile
    tag = "%s-%s-%d" % (profile, card, size)
    lpt = card == "plip"
    image = os.path.join(ROOT, "out", "floppy-test-%d%s.img" % (size, "-lpt" if lpt else ""))
    disk = os.path.join(ROOT, "out", "floppy-%s-disk.img" % tag)
    with open(disk, "wb") as f:                 # blank: 200 cylinders of 63 sectors by 16 heads, about 98 MB
        f.truncate(63 * 16 * 512 * 200)
    tmp = tempfile.mkdtemp()
    key, known = os.path.join(tmp, "client"), os.path.join(tmp, "known")
    shutil.copyfile(os.path.join(ROOT, "tests/keys/client"), key)
    os.chmod(key, 0o600)
    done = os.path.join(tmp, "HXDONE.COM")      # "HX-DONE 0" on COM1, by the port: the run's end for the harness
    open(done, "wb").write(bytes.fromhex("BE1F01AC08C0741288C4BAFD03ECA82074F8BAF80388E0EEEBE9B8004CCD21")
                           + b"HX-DONE 0\r\n\0")
    checks, notes = {}, []

    def start(name, extra):
        s = socket.socket()
        s.bind(("0.0.0.0", 0))
        port = s.getsockname()[1]
        s.close()
        proc = run(name, ["--machine", profile, "--net", card, "--net-fwd", "%d:22" % port, "--hdd", disk,
                          "--timeout", "3600", "--idle", "1500"] + extra, background=True)
        open(known, "w").write("[127.0.0.1]:%d %s" % (port, open(os.path.join(ROOT, "tests/keys/hostkey.pub")).read()))
        opts = ["-o", "IdentitiesOnly=yes", "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=yes",
                "-o", "UserKnownHostsFile=" + known, "-o", "ConnectTimeout=60", "-o", "LogLevel=ERROR", "-i", key]
        return proc, port, opts, os.path.join(ROOT, "out", name, "serial.log")

    def log(serial):
        return open(serial, "rb").read().decode("latin-1").replace("\r", "") if os.path.exists(serial) else ""

    def listening(serial, limit=600):
        t0 = time.time()
        while time.time() - t0 < limit:
            if ("GLOS-NET cable member" if lpt else "GLOS-NET dhcp") in log(serial) and "GLOS-SSH listen" in log(serial):
                return True
            time.sleep(1)
        return False

    def ssh(port, opts, cmd, timeout=300):
        p = subprocess.run(["ssh", "-p", str(port)] + opts + ["glos@127.0.0.1", cmd], capture_output=True, timeout=timeout)
        return p.returncode, (p.stdout + p.stderr).decode("latin-1").replace("\r", "")

    def end(proc, port, opts):                  # HX-DONE from the guest ends the run; the disk stays as it is
        batch = os.path.join(tmp, "batch")
        open(batch, "w").write("put %s /C/HXDONE.COM\n" % done)
        subprocess.run(["sftp", "-P", str(port), "-b", batch] + opts + ["glos@127.0.0.1"], capture_output=True, timeout=300)
        ssh(port, opts, "C:\\HXDONE.COM")
        try:
            proc.wait(timeout=300)
        except subprocess.TimeoutExpired:
            proc.kill()
            return False
        return True

    try:
        # 1. From the floppy, onto the blank disk.
        proc, port, opts, serial = start("floppy-" + tag, ["--floppy", image])
        checks["floppy-up"] = listening(serial)
        rc, o = ssh(port, opts, "glos ver")
        checks["floppy-ssh"] = rc == 0 and "GLOS" in o
        ssh(port, opts, "glos disktest list")       # (the kernel's own reading of the table: none on a blank disk)
        t0 = time.time()
        while time.time() - t0 < 60 and "GLOS-DISKTEST list done" not in log(serial):
            time.sleep(1)
        checks["blank"] = bool(re.search(r"GLOS-DISKTEST disk=80 sectors=\d+ chs=\S+ edd=\d parts=-1\n", log(serial)))
        got = os.path.join(tmp, "GLOSK.BIN")    # a file read from the floppy through GLOS (SFTP): whole
        batch = os.path.join(tmp, "batch")
        open(batch, "w").write("get /A/GLOS/GLOSK.BIN %s\n" % got)
        subprocess.run(["sftp", "-P", str(port), "-b", batch] + opts + ["glos@127.0.0.1"], capture_output=True, timeout=900)
        checks["floppy-read"] = os.path.exists(got) and open(got, "rb").read() == \
            open(os.path.join(ROOT, "build/kernel/GLOSK.PAK"), "rb").read()     # (both sizes: the packed kernel)
        checks["packed"] = "packed=" in log(serial)    # (unpacked by GLOS.EXE on both sizes, since 2026-11-26)
        p = subprocess.run([sys.executable, os.path.join(ROOT, "tools/floppy/install.py"), "127.0.0.1", "--port", str(port),
                            "--key", key, "--keys", os.path.join(ROOT, "out", "floppy-keys")], capture_output=True, timeout=600)
        checks["refuses-blank"] = p.returncode == 1 and b"--new-disk" in p.stderr       # (nothing done unasked)
        p = subprocess.run([sys.executable, os.path.join(ROOT, "tools/floppy/install.py"), "127.0.0.1", "--port", str(port),
                            "--key", key, "--keys", os.path.join(ROOT, "out", "floppy-keys"), "--new-disk", "--name",
                            "glos486"] + (["--cable", "client LPT1"] if lpt else []), capture_output=True, timeout=3000)
        out = (p.stdout + p.stderr).decode("latin-1")
        open(os.path.join(ROOT, "out", "floppy-%s-install.txt" % tag), "w").write(out)
        checks["install"] = p.returncode == 0 and "Done." in out
        if not checks["install"]:
            notes.append("install.py: rc=%d %s" % (p.returncode, out[-600:]))
        rc, o = ssh(port, opts, "DIR C:\\GLOS")
        checks["files"] = all(n in o.upper() for n in ("GLOS     EXE", "GLOSK    BIN", "FILES    EXE", "CERTS    DAT"))
        checks["floppy-end"] = end(proc, port, opts)
        t1 = log(serial)
        checks["floppy-clean"] = "GLOS-PANIC" not in t1 and "GLOS-CRASH" not in t1
        # 2. From the disk alone.
        proc, port, opts, serial = start("floppy-%s-disk" % tag, [])
        checks["disk-up"] = listening(serial)
        rc, o = ssh(port, opts, "glos ver")
        checks["disk-ssh"] = rc == 0 and "GLOS" in o            # (the same host key: ssh checks it)
        checks["name"] = "GLOS-NET mdns name=glos486.local" in log(serial)
        if lpt:
            checks["cable-kept"] = "GLOS-NET cable role=client lpt=1 " in log(serial)
        rc, o = ssh(port, opts, "C:\\GLOS\\PKG.EXE SOURCES")    # (one of its programs, an app)
        checks["app"] = rc == 0 and "GLOS-APP start" in log(serial)
        if not checks["app"]:
            notes.append("PKG SOURCES: rc=%d %s" % (rc, o[-300:]))
        # (S4d: GLOS is DOS's shell on the new disk, with no COMMAND.COM of FreeDOS's there or on the floppy; it
        # ran AUTOEXEC.BAT itself, and a program started over SSH has the PATH that file set)
        rc, o = ssh(port, opts, "TYPE C:\\FDCONFIG.SYS")
        rc2, o2 = ssh(port, opts, "DIR C:\\")
        rc3, o3 = ssh(port, opts, "SET")
        checks["autoexec"] = "SHELL=C:\\GLOS\\GLOS.EXE /SHELL" in o and "COMMAND" not in o2.upper() \
            and "GLOS-VM shell own autoexec=C:\\AUTOEXEC.BAT" in log(serial) \
            and "GLOS-SHELL autoexec done code=0" in log(serial) and "PATH=C:\\GLOS;C:\\FREEDOS\\BIN" in o3.upper() \
            and "GLOS-VM shell own autoexec=A:\\AUTOEXEC.BAT" in t1
        if not checks["autoexec"]:
            notes.append("autoexec: %r %r %r" % (o[-200:], o2[-300:], o3[-200:]))
        checks["disk-end"] = end(proc, port, opts)
        t2 = log(serial)
        checks["disk-clean"] = "GLOS-PANIC" not in t2 and "GLOS-CRASH" not in t2 and "GLOS-WARN" not in t2
        # 3. A disk DOS can't read (a partition made and not formatted): GLOS answers DOS's Abort, Retry, Fail
        # itself where nobody is at the PC, in its own work (SFTP) and in a command run over SSH. Before
        # 2026-11-12 each of these stopped DOS until a key was pressed at the PC.
        if size == 1440 and not lpt:
            with open(disk, "wb") as f:
                f.truncate(63 * 16 * 512 * 200)
            proc, port, opts, serial = start("floppy-%s-raw" % tag, ["--floppy", os.path.join(ROOT, "out", "floppy-test-%d.img" % size)])
            checks["raw-up"] = listening(serial)
            checks["raw-made"] = ssh(port, opts, "glos disk 1 new /y")[0] == 0     # (the floppy has no FDISK now)
            n0 = log(serial).count("GLOS-SSH listen")
            ssh(port, opts, "glos reboot --force", timeout=30)
            t0 = time.time()
            while time.time() - t0 < 600 and (log(serial).count("GLOS-SSH listen") <= n0 or log(serial).count("GLOS-NET dhcp") <= n0):
                time.sleep(1)
            batch = os.path.join(tmp, "batch")
            open(batch, "w").write("ls /C\n")
            t0 = time.time()
            subprocess.run(["sftp", "-P", str(port), "-b", batch] + opts + ["glos@127.0.0.1"], capture_output=True, timeout=300)
            checks["sftp-answers"] = time.time() - t0 < 60
            t0 = time.time()
            rc, o = ssh(port, opts, "VOL C:", timeout=120)
            checks["job-answers"] = rc != 255 and time.time() - t0 < 60
            checks["failed"] = len(re.findall(r"GLOS-DOS critical ah=\w+ drive=C code=\w+ psp=\w+ answer=fail", log(serial))) >= 2
            rc, o = ssh(port, opts, "A:\\GLOS\\COMMAND.COM /C VER")     # (a DOS program run, and DOS calls made by
            checks["dos-alive"] = rc == 0 and "GLOS shell" in o     # it: GLOS's own COMMAND.COM, the floppy's only one)
            rc, o = ssh(port, opts, "MEM")                  # (and one of FreeDOS's, along AUTOEXEC.BAT's PATH)
            checks["dos-alive"] = checks["dos-alive"] and rc == 0 and "emory" in o
            p = subprocess.run([sys.executable, os.path.join(ROOT, "tools/floppy/install.py"), "127.0.0.1", "--port", str(port),
                                "--key", key, "--keys", os.path.join(ROOT, "out", "floppy-keys")], capture_output=True, timeout=600)
            checks["unformatted-refused"] = p.returncode == 1 and b"no C: that DOS can read" in p.stderr
            batch2 = os.path.join(tmp, "batch2")        # (C: can't hold HXDONE: from the floppy)
            open(batch2, "w").write("put %s /A/HXDONE.COM\n" % done)
            subprocess.run(["sftp", "-P", str(port), "-b", batch2] + opts + ["glos@127.0.0.1"], capture_output=True, timeout=300)
            ssh(port, opts, "A:\\HXDONE.COM")
            try:
                proc.wait(timeout=300)
            except subprocess.TimeoutExpired:
                proc.kill()
                checks["raw-end"] = False
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    for n in notes:
        print("    floppy-%s %s" % (tag, n))
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("floppy-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad)), not bad




def netapp_case(profile, card):
    """An app's TCP connections (M10 step B; GLOS_FN_NET, glos/net.h): NETTEST against an echo server on the
    host: names looked up and refused, a connection refused and one timed out, 1 MB echoed byte for byte, eight at
    once and a ninth refused, the far end's close, events, random bytes, and the BSD sockets on it; datagram
    ports (API 2.2: UDP) against a UDP echo server there: datagrams of 1 to 1472 bytes echoed, one cut short with
    its length told, the wait for none, 64 of 80 kept in order, broadcasts refused until allowed, a port taken
    twice, events, and SOCK_DGRAM sockets (bind, getsockname, sendto, recvfrom, MSG_TRUNC, connect, select);
    then an app holding four connections killed: the host sees them close and the kernel's table is empty."""
    tag = "%s-%s" % (profile, card)
    echo = EchoServer()
    closed = free_port()
    agent = Agent("netapp-" + tag, profile, card, ["--file", "build/dj/NETTEST.EXE=/TEST/NETTEST.EXE",
        "--cmd", "SERSAY HX-START netapp", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=2400)
    checks, notes = {"listen": agent.listening()}, []
    try:
        internet = agent.ssh("glos net resolve pool.ntp.org", timeout=30)[0] == 0
        t0 = time.time()
        while internet and time.time() - t0 < 60 and "GLOS-TIME set by=sntp" not in agent.log():
            time.sleep(1)                       # (the clock set before GLOS_FN_TIME is asked)
        rc, o, e = agent.ssh("C:\\TEST\\NETTEST.EXE all 10.0.2.2 %d %d%s" % (echo.port, closed,
                             " pool.ntp.org" if internet else ""), timeout=900)
        open(os.path.join(ROOT, "out", "netapp-%s.out" % tag), "w").write(o + e)
        for line in o.replace("\r", "").split("\n"):
            m = re.match(r"NETTEST (\S+) (ok|FAIL) ?(.*)", line)
            if m:
                checks["nt-" + m.group(1)] = m.group(2) == "ok"
                if m.group(2) != "ok" or m.group(1) == "echo-1m":
                    notes.append("%s: %s" % (m.group(1), m.group(3)))
        checks["nt-done"] = rc == 0 and "NETTEST-DONE failures=0" in o
        m = re.search(r"NETTEST-TIME how=(\d+) utc=(\d+) offset=(-?\d+)", o)
        # (GLOS_FN_TIME: with the internet, SNTP from pool.ntp.org has set it to the host's time; GLOS.CFG is the
        # default one: UTC0)
        checks["fn-time"] = bool(m) and m.group(3) == "0" and (not internet or (m.group(1) == "1"
                                                                                 and abs(int(m.group(2)) - time.time()) < 60))
        if not internet:
            notes.append("no internet from the guest: no name looked up there")
        # datagram ports (API 2.2) and SOCK_DGRAM sockets, against a UDP echo server on the host
        udp = UdpEcho()
        rc, o, e = agent.ssh("C:\\TEST\\NETTEST.EXE udp 10.0.2.2 %d" % udp.port, timeout=300)
        open(os.path.join(ROOT, "out", "netapp-%s-udp.out" % tag), "w").write(o + e)
        for line in o.replace("\r", "").split("\n"):
            m = re.match(r"NETTEST (\S+) (ok|FAIL) ?(.*)", line)
            if m:
                checks["nt-" + m.group(1)] = m.group(2) == "ok"
                if m.group(2) != "ok":
                    notes.append("%s: %s" % (m.group(1), m.group(3)))
        checks["nt-udp-done"] = rc == 0 and "NETTEST-UDP-DONE failures=0" in o and "nt-dgbsd-connect" in checks
        checks["udp-heard"] = udp.seen >= 12 and len(udp.ports) >= 4       # (several ports of the app's, one after another)
        # ... and in a program that a library's own INIT call made an app (DOS-GL's and SDL's GLOS back ends make
        # it themselves: the SDK's sockets ask GLOS whether the program is one, 2026-11-15)
        rc, o, e = agent.ssh("C:\\TEST\\NETTEST.EXE udpraw 10.0.2.2 %d" % udp.port, timeout=300)
        for line in o.replace("\r", "").split("\n"):
            m = re.match(r"NETTEST (raw-\S+|dgbsd-\S+) (ok|FAIL) ?(.*)", line)
            if m:
                checks["raw:" + m.group(1)] = m.group(2) == "ok"
                if m.group(2) != "ok":
                    notes.append("udpraw %s: %s" % (m.group(1), m.group(3)))
        checks["nt-raw-done"] = rc == 0 and "NETTEST-RAW-DONE failures=0" in o and "raw:dgbsd-connect" in checks
        # ... and in a program that is not an app at all (API 2.3: a full-screen program's case): the same
        # datagram cases and a TCP connection; it leaves three ports and the connection open when it ends, and
        # GLOS closes them; one killed in a wait for a datagram goes, and nothing is left
        before = echo.open
        rc, o, e = agent.ssh("C:\\TEST\\NETTEST.EXE udpsess 10.0.2.2 %d %d hold" % (udp.port, echo.port), timeout=300)
        open(os.path.join(ROOT, "out", "netapp-%s-sess.out" % tag), "w").write(o + e)
        for line in o.replace("\r", "").split("\n"):
            m = re.match(r"NETTEST (sess-\S+|dg-\S+|dgbsd-\S+) (ok|FAIL) ?(.*)", line)
            if m:
                checks["sess:" + m.group(1)] = m.group(2) == "ok"
                if m.group(2) != "ok":
                    notes.append("udpsess %s: %s" % (m.group(1), m.group(3)))
        checks["nt-sess-done"] = rc == 0 and "NETTEST-SESS-DONE failures=0" in o and "NETTEST holding 1" in o \
            and "sess:sess-tcp" in checks and "sess:dg-queue" in checks and "sess:dgbsd-connect" in checks
        checks["sess-logged"] = "GLOS-NET session psp=" in agent.log() and "GLOS-APP start" not in agent.log().split("udpsess")[-1].split("GLOS-AGENT done")[0]
        t0 = time.time()
        while time.time() - t0 < 30 and (echo.open > before or "sockets=0" not in agent.ssh("glos net")[1]):
            time.sleep(0.5)
        checks["sess-closed"] = echo.open == before and "sockets=0" in agent.ssh("glos net")[1]
        blocked = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\NETTEST.EXE udpsess 10.0.2.2 %d %d block"
                                                 % (udp.port, echo.port)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        t0 = time.time()
        while time.time() - t0 < 60 and "sockets=1" not in agent.ssh("glos net")[1]:
            time.sleep(0.5)
        checks["sess-blocked"] = "sockets=1" in agent.ssh("glos net")[1]
        checks["sess-kill"] = agent.ssh("glos kill")[0] == 0
        try:
            blocked.wait(timeout=60)
        except subprocess.TimeoutExpired:
            blocked.kill()
            checks["sess-kill"] = False
        bout = blocked.stdout.read().decode("latin-1")
        checks["sess-killed"] = "NETTEST blocking 1" in bout and "unblocked" not in bout
        t0 = time.time()
        while time.time() - t0 < 30 and "sockets=0" not in agent.ssh("glos net")[1]:
            time.sleep(0.5)
        checks["sess-kill-clean"] = "sockets=0" in agent.ssh("glos net")[1]
        if not all(checks[k] for k in ("sess-closed", "sess-blocked", "sess-kill", "sess-killed", "sess-kill-clean")):
            notes.append("session sockets: net=%r blocked=%r" % (agent.ssh("glos net")[1][-200:], bout[-200:]))
        checks["table-empty"] = "sockets=0" in agent.ssh("glos net")[1]
        # an app killed with connections open
        before = echo.open
        hold = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\NETTEST.EXE hold 10.0.2.2 %d 4"
                                              % echo.port], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        t0 = time.time()
        while time.time() - t0 < 60 and echo.open < before + 4:
            time.sleep(0.5)
        checks["held"] = echo.open == before + 4 and "sockets=4" in agent.ssh("glos net")[1]
        seq = re.findall(r'GLOS-AGENT run seq=(\d+) cmd="C:\\TEST\\NETTEST.EXE hold', agent.log())
        rc, o, e = agent.ssh("glos kill %s" % (seq[-1] if seq else "?"))   # (an app: by its job's number)
        checks["kill"] = rc == 0
        try:
            hold.wait(timeout=60)
        except subprocess.TimeoutExpired:
            hold.kill()
            checks["kill"] = False
        if not checks["kill"]:
            notes.append("glos kill: rc=%d %r %r; the held job's ssh: rc=%r %r" % (rc, o, e, hold.returncode,
                                                                                hold.stdout.read()[-200:]))
        t0 = time.time()
        while time.time() - t0 < 30 and echo.open > before:
            time.sleep(0.5)
        checks["closed-on-kill"] = echo.open == before
        t0 = time.time()
        while time.time() - t0 < 30 and "sockets=0" not in agent.ssh("glos net")[1]:
            time.sleep(0.5)
        checks["table-clean"] = "sockets=0" in agent.ssh("glos net")[1]
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    echo.close()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    for n in notes:
        print("    netapp-%s %s" % (tag, n))
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("netapp-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


def test_pki(out):
    """A test CA (RSA 2048) and another nobody trusts, and EC P-256 certificates for HTTPS servers on the host:
    test.glos (good), other.glos (the wrong name), test.glos expired, test.glos from the untrusted CA. Files in
    out: ca.pem, and NAME.pem with NAME.key for each server."""
    import datetime
    from cryptography import x509
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import ec, rsa
    from cryptography.x509.oid import ExtendedKeyUsageOID, NameOID
    os.makedirs(out, exist_ok=True)
    now = datetime.datetime.now(datetime.timezone.utc)
    day = datetime.timedelta(days=1)

    def name(cn):
        return x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn)])

    def ca(cn):
        k = rsa.generate_private_key(public_exponent=65537, key_size=2048)
        c = (x509.CertificateBuilder().subject_name(name(cn)).issuer_name(name(cn)).public_key(k.public_key())
             .serial_number(x509.random_serial_number()).not_valid_before(now - day).not_valid_after(now + 3650 * day)
             .add_extension(x509.BasicConstraints(ca=True, path_length=None), critical=True)
             .add_extension(x509.KeyUsage(digital_signature=True, content_commitment=False, key_encipherment=False,
                                          data_encipherment=False, key_agreement=False, key_cert_sign=True,
                                          crl_sign=True, encipher_only=False, decipher_only=False), critical=True)
             .sign(k, hashes.SHA256()))
        return k, c

    def leaf(file, cak, cac, dns, before, after):
        k = ec.generate_private_key(ec.SECP256R1())
        c = (x509.CertificateBuilder().subject_name(name(dns)).issuer_name(cac.subject).public_key(k.public_key())
             .serial_number(x509.random_serial_number()).not_valid_before(before).not_valid_after(after)
             .add_extension(x509.SubjectAlternativeName([x509.DNSName(dns)]), critical=False)
             .add_extension(x509.BasicConstraints(ca=False, path_length=None), critical=True)
             .add_extension(x509.ExtendedKeyUsage([ExtendedKeyUsageOID.SERVER_AUTH]), critical=False)
             .sign(cak, hashes.SHA256()))
        open(os.path.join(out, file + ".pem"), "wb").write(c.public_bytes(serialization.Encoding.PEM)
                                                          + cac.public_bytes(serialization.Encoding.PEM))
        open(os.path.join(out, file + ".key"), "wb").write(k.private_bytes(
            serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))

    cak, cac = ca("GLOS Loop A test CA")
    otherk, otherc = ca("Nobody's CA")
    open(os.path.join(out, "ca.pem"), "wb").write(cac.public_bytes(serialization.Encoding.PEM))
    leaf("good", cak, cac, "test.glos", now - day, now + 30 * day)
    leaf("name", cak, cac, "other.glos", now - day, now + 30 * day)
    leaf("expired", cak, cac, "test.glos", now - 20 * day, now - 10 * day)
    leaf("untrusted", otherk, otherc, "test.glos", now - day, now + 30 * day)


HTTPS_BODY = bytes((i * 7919 + (i >> 8) * 31) & 255 for i in range(262144))     # (/file's 256 KB)


class HttpsServer:
    """An HTTPS server on 127.0.0.1 (the guest's 10.0.2.2) with one certificate: /file (HTTPS_BODY, with its
    length), /redirect (302 to /file), /relative (302 to "file"), /chunked (the same bytes in chunks), anything
    else 404. TLS 1.2 (BearSSL's only version)."""

    def __init__(self, pki, cert):
        import http.server
        import ssl
        import threading

        class Handler(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, *a):
                pass

            def do_GET(self):
                if self.path == "/file":
                    self.send_response(200)
                    self.send_header("Content-Length", str(len(HTTPS_BODY)))
                    self.send_header("Connection", "close")
                    self.end_headers()
                    self.wfile.write(HTTPS_BODY)
                elif self.path in ("/page.html", "/latin.html"):   # (the Web Reader's: a page, and one in Latin letters)
                    latin = self.path == "/latin.html"
                    body = HTTPS_PAGE.encode("latin-1" if latin else "utf-8")
                    self.send_response(200)
                    self.send_header("Content-Type", "text/html; charset=" + ("ISO-8859-1" if latin else "utf-8"))
                    self.send_header("Content-Length", str(len(body)))
                    self.send_header("Connection", "close")
                    self.end_headers()
                    self.wfile.write(body)
                elif self.path in ("/redirect", "/relative"):
                    self.send_response(302)
                    self.send_header("Location", "/file" if self.path == "/redirect" else "file")
                    self.send_header("Content-Length", "0")
                    self.end_headers()
                elif self.path == "/chunked":
                    self.send_response(200)
                    self.send_header("Transfer-Encoding", "chunked")
                    self.send_header("Connection", "close")
                    self.end_headers()
                    at, n = 0, 1
                    while at < len(HTTPS_BODY):
                        part = HTTPS_BODY[at:at + n]
                        self.wfile.write(b"%x\r\n" % len(part) + part + b"\r\n")
                        at, n = at + len(part), n * 3 + 1
                    self.wfile.write(b"0\r\n\r\n")
                else:
                    self.send_response(404)
                    self.send_header("Content-Length", "0")
                    self.end_headers()
                self.close_connection = True

            def do_POST(self):                  # (phase F: the Web Reader's forms) the body echoed; or a 303 to the page
                n = int(self.headers.get("Content-Length", "0") or 0)
                got = self.rfile.read(n).decode("latin-1") if n else ""
                if self.path == "/echo" and self.headers.get("Content-Type", "") == "application/x-www-form-urlencoded":
                    body = ("<title>Posted</title><p>%s</p>" % got.replace("&", "&amp;").replace("<", "&lt;")).encode()
                    self.send_response(200)
                    self.send_header("Content-Type", "text/html; charset=utf-8")
                    self.send_header("Content-Length", str(len(body)))
                    self.send_header("Connection", "close")
                    self.end_headers()
                    self.wfile.write(body)
                elif self.path == "/post-redirect":
                    self.send_response(303)
                    self.send_header("Location", "/page.html")
                    self.send_header("Content-Length", "0")
                    self.end_headers()
                else:
                    self.send_response(404)
                    self.send_header("Content-Length", "0")
                    self.end_headers()
                self.close_connection = True

        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.minimum_version = ssl.TLSVersion.TLSv1_2
        ctx.load_cert_chain(os.path.join(pki, cert + ".pem"), os.path.join(pki, cert + ".key"))
        self.httpd = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.httpd.socket = ctx.wrap_socket(self.httpd.socket, server_side=True)
        self.port = self.httpd.server_address[1]
        threading.Thread(target=self.httpd.serve_forever, daemon=True).start()

    def close(self):
        self.httpd.shutdown()


class IrcServer:
    """A small IRC server on 127.0.0.1 (the guest's 10.0.2.2) for IRCTEST (phase F: Chat's connection and IRC):
    plain, or TLS with one of the test certificates. It offers capabilities in two lines (server-time,
    multi-prefix, sasl), takes SASL PLAIN for the account acct with the password secret, welcomes the user once
    the capabilities are settled, answers PING, lets anyone join any channel (its topic, three names), has a bot
    answer what is said there with "pong to NICK: TEXT" (stamped with a fixed time where server-time was asked
    for), and closes the link at QUIT. `seen`: the lines it was sent; `sasl`: an account was taken."""

    def __init__(self, pki=None, cert=None):
        import socket
        import ssl
        import threading
        self.ctx = None
        if cert:
            self.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
            self.ctx.minimum_version = ssl.TLSVersion.TLSv1_2
            self.ctx.load_cert_chain(os.path.join(pki, cert + ".pem"), os.path.join(pki, cert + ".key"))
        self.sock = socket.socket()
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", 0))
        self.sock.listen(4)
        self.port = self.sock.getsockname()[1]
        self.seen, self.sasl = [], False
        threading.Thread(target=self.serve, daemon=True).start()

    def serve(self):
        import threading
        while True:
            try:
                conn, _ = self.sock.accept()
            except OSError:
                return
            threading.Thread(target=self.client, args=(conn,), daemon=True).start()

    def client(self, conn):
        import base64
        try:
            if self.ctx:
                conn = self.ctx.wrap_socket(conn, server_side=True)

            def send(line):
                conn.sendall(line.encode() + b"\r\n")

            nick, user, caps, negotiating, welcomed, buf = "*", False, "", False, False, b""
            while True:
                data = conn.recv(4096)
                if not data:
                    return
                buf += data
                while b"\n" in buf:
                    line, buf = buf.split(b"\n", 1)
                    line = line.rstrip(b"\r").decode("utf-8", "replace")
                    self.seen.append(line)
                    cmd, _, rest = line.partition(" ")
                    cmd = cmd.upper()
                    if cmd == "CAP" and rest.startswith("LS"):
                        negotiating = True
                        send(":loop CAP * LS * :server-time")
                        send(":loop CAP * LS :multi-prefix sasl=PLAIN")
                    elif cmd == "CAP" and rest.startswith("REQ"):
                        caps = rest.split(":", 1)[-1]
                        send(":loop CAP * ACK :" + caps)
                    elif cmd == "CAP" and rest.startswith("END"):
                        negotiating = False
                    elif cmd == "AUTHENTICATE":
                        if rest == "PLAIN":
                            send("AUTHENTICATE +")
                        else:
                            self.sasl = base64.b64decode(rest) == b"acct\0acct\0secret"
                            send(":loop 903 * :SASL authentication successful" if self.sasl
                                 else ":loop 904 * :SASL authentication failed")
                    elif cmd == "NICK":
                        nick = rest.strip()
                    elif cmd == "USER":
                        user = True
                    elif cmd == "PING":
                        send("PONG " + rest)
                    elif cmd == "JOIN":
                        chan = rest.split()[0]
                        send(":%s!glos@guest JOIN %s" % (nick, chan))
                        send(":loop 332 %s %s :Loop A's channel" % (nick, chan))
                        send(":loop 353 %s = %s :%s @bot +listener" % (nick, chan, nick))
                        send(":loop 366 %s %s :End of names" % (nick, chan))
                    elif cmd == "PRIVMSG":
                        target, _, text = rest.partition(" :")
                        stamp = "@time=2026-11-21T01:02:03.000Z " if "server-time" in caps else ""
                        send("%s:bot!b@loop PRIVMSG %s :pong to %s: %s" % (stamp, target, nick, text))
                    elif cmd == "QUIT":
                        send("ERROR :Closing link")
                        conn.close()
                        return
                    if user and nick != "*" and not negotiating and not welcomed:
                        welcomed = True
                        send(":loop 001 %s :Welcome to LoopNet, %s" % (nick, nick))
                        send(":loop 005 %s PREFIX=(ov)@+ CHANTYPES=# NETWORK=LoopNet :are supported by this server" % nick)
                        send(":loop 376 %s :End of the message of the day" % nick)
        except (OSError, ValueError):
            pass

    def close(self):
        self.sock.close()


# The Web Reader's page on the https suite's server (WEB -dump reads it over TLS and says what it read).
HTTPS_PAGE = ("<!DOCTYPE html><html><head><title>Loop A's page</title><script>no()</script></head><body>"
              "<h1>Served over TLS</h1><p>A <b>bold</b> word and a <a href=\"/file\">link</a>: caf\u00e9.</p>"
              "<ul><li>One<li>Two</ul><table><tr><td>a<td>b</table><img src=\"pic.png\" alt=\"A picture\"></body></html>")
HTTPS_CASES = [("bf6", "ne2kpci"), ("486dx2", "ne2k")]
HTTPS_INTERNET = [("github", "https://raw.githubusercontent.com/curl/curl/curl-8_10_1/COPYING"),
                  ("freedos", "https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/1.4/base/mem.zip")]


def https_case(profile, card):
    """HTTPS (M10 step C; sdk/tls, sdk/http, FETCH): with the clock not set, refused; set by hand, FETCH from HTTPS
    servers on the host with a test CA (added to Mozilla's roots in the guest's CERTS.DAT): a file with its length,
    redirects (absolute and relative), a chunked body, each the host's bytes (SHA-256); refusals for a name that
    isn't the certificate's, an expired certificate, one from a CA nobody trusts, a 404. With the internet: a file
    from GitHub and one from a FreeDOS mirror, Mozilla's roots alone, their SHA-256 the host's.
    The Web Reader (phase F; WEB -dump: a page fetched and read with no window): a page over TLS, its title, heading,
    text with a link made whole, list, table and picture's place as they were read; the same page sent in Latin
    letters; a page that is not there.
    Chat's connection and IRC (phase F; IRCTEST, a connection kept open by a thread): over TLS with an account
    (SASL), and plain: announced, a channel joined (its topic and names), a line said and the bot's answer heard
    with the server's time on it, the link closed; a certificate of another name and a port nobody listens on
    refused."""
    import hashlib
    import urllib.request
    tag = "%s-%s" % (profile, card)
    out = os.path.join(ROOT, "out", "https-%s-files" % tag)  # (beside the run's own out/https-TAG)
    pki = os.path.join(out, "pki")
    test_pki(pki)
    certs = os.path.join(out, "CERTS.DAT")
    subprocess.run([os.path.join(ROOT, "build", "host", "mkcerts"), certs,
                    os.path.join(os.environ.get("MGA_CACHE", os.path.expanduser("~/.cache/mga-glide")), "dl",
                                 "cacert-2026-09-25.pem"), os.path.join(pki, "ca.pem")], check=True,
                   stdout=subprocess.DEVNULL)
    servers = {n: HttpsServer(pki, n) for n in ("good", "name", "expired", "untrusted")}
    cfg = os.path.join(out, "GLOS.CFG")
    open(cfg, "w").write("; GLOS.CFG for the https suite: the clock set by hand\r\n[time]\r\nsntp = off\r\n")
    agent = Agent("https-" + tag, profile, card, ["--file", "%s=/TEST/GLOS.CFG" % os.path.relpath(cfg, ROOT),
        "--file", "build/apps/FETCH.EXE=/TEST/FETCH.EXE", "--file", "%s=/TEST/CERTS.DAT" % os.path.relpath(certs, ROOT),
        "--file", "build/dj/IRCTEST.EXE=/TEST/IRCTEST.EXE", "--file", "build/apps/WEB.EXE=/TEST/WEB.EXE",
        "--cmd", "SERSAY HX-START https", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=3600)
    checks, notes = {"listen": agent.listening()}, []
    want = hashlib.sha256(HTTPS_BODY).hexdigest()

    def fetch(name, url, ok_sha=None, why=None, resolve=True, timeout=600):
        t0 = time.time()
        # (no --certs: CERTS.DAT is looked for in the folder GLOS runs from, C:\TEST here, not in C:\GLOS by name)
        rc, o, e = agent.ssh("C:\\TEST\\FETCH.EXE --quiet %s%s C:\\TEST\\GOT.BIN"
                             % ("--resolve test.glos:10.0.2.2 " if resolve else "", url), timeout=timeout)
        o = (o + e).replace("\r", "").strip()
        if ok_sha:
            good = rc == 0 and ("sha256=%s " % ok_sha) in o + " "
        else:
            good = rc == 1 and ("FETCH failed: " in o) and why in o
        checks[name] = good
        if not good or name in ("file", "github"):
            notes.append("%s (%.1fs): %s" % (name, time.time() - t0, o[-200:]))

    try:
        # GLOS_FN_TIME says RTC: certificates can't be checked
        fetch("clock-not-set", "https://test.glos:%d/file" % servers["good"].port, why="clock not set")
        checks["set"] = agent.ssh("glos time set " + time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()))[0] == 0
        good = servers["good"].port
        fetch("file", "https://test.glos:%d/file" % good, ok_sha=want)
        fetch("redirect", "https://test.glos:%d/redirect" % good, ok_sha=want)
        fetch("relative", "https://test.glos:%d/relative" % good, ok_sha=want)
        fetch("chunked", "https://test.glos:%d/chunked" % good, ok_sha=want)
        fetch("not-found", "https://test.glos:%d/nothing" % good, why="HTTP 404")
        fetch("wrong-name", "https://test.glos:%d/file" % servers["name"].port, why="wrong name")
        fetch("expired", "https://test.glos:%d/file" % servers["expired"].port, why="expired")
        fetch("untrusted", "https://test.glos:%d/file" % servers["untrusted"].port, why="not trusted")
        fetch("no-such-name", "https://no-such-name.invalid/file", why="no such name", resolve=False)
        internet = agent.ssh("glos net resolve raw.githubusercontent.com", timeout=30)[0] == 0
        for name, url in HTTPS_INTERNET if internet else []:
            try:
                host_sha = hashlib.sha256(urllib.request.urlopen(url, timeout=60).read()).hexdigest()
            except OSError as ex:
                notes.append("%s: the host couldn't fetch it (%s)" % (name, ex))
                continue
            fetch(name, url, ok_sha=host_sha, resolve=False, timeout=900)
        if not internet:
            notes.append("no internet from the guest: GitHub and the FreeDOS mirror not asked")
        # The Web Reader: a page read over TLS, as text a line a block
        for name, path in (("web-page", "page.html"), ("web-latin", "latin.html")):
            base = "https://test.glos:%d" % good
            rc, o, e = agent.ssh("C:\\TEST\\WEB.EXE -dump %s/%s -resolve test.glos:10.0.2.2" % (base, path), timeout=600)
            o = (o + e).replace("\r", "")
            lines = ["WEB dump got ", " type=text/html; charset=%s from %s/%s" % ("utf-8" if path == "page.html" else "ISO-8859-1", base, path),
                     "WEB dump TITLE: Loop A's page", "WEB dump H1: Served over TLS",
                     # (the page's UTF-8, as the agent's output is read here: a byte a character)
                     "WEB dump P0: A bold word and a <%s/file|link>: %s." % (base, "caf\u00e9".encode("utf-8").decode("latin-1")),
                     "WEB dump B0: One", "WEB dump B0: Two",
                     "WEB dump T0: a | b", "WEB dump IMG: %s/pic.png (A picture)" % base, "WEB dump end"]
            checks[name] = rc == 0 and all(l in o for l in lines) and "no()" not in o
            if not checks[name]:
                notes.append("%s: %s" % (name, " | ".join(o.strip().split("\n"))[-400:]))
        rc, o, e = agent.ssh("C:\\TEST\\WEB.EXE -dump https://test.glos:%d/nothing -resolve test.glos:10.0.2.2" % good, timeout=600)
        checks["web-not-found"] = rc == 1 and "WEB dump failed: HTTP 404" in (o + e)
        # (phase F) a form sent by POST: its body echoed; and one whose answer is a 303, the page then asked by GET
        rc, o, e = agent.ssh("C:\\TEST\\WEB.EXE -dump https://test.glos:%d/echo -post q=hello+there "
                             "-resolve test.glos:10.0.2.2" % good, timeout=600)
        o = (o + e).replace("\r", "")
        checks["web-post"] = rc == 0 and "WEB dump TITLE: Posted" in o and "WEB dump P0: q=hello+there" in o
        if not checks["web-post"]:
            notes.append("web-post: %s" % " | ".join(o.strip().split("\n"))[-300:])
        rc, o, e = agent.ssh("C:\\TEST\\WEB.EXE -dump https://test.glos:%d/post-redirect -post a=1 "
                             "-resolve test.glos:10.0.2.2" % good, timeout=600)
        checks["web-post-303"] = rc == 0 and "WEB dump H1: Served over TLS" in (o + e)
        # Chat's connection and IRC, against IRC servers on the host
        import socket
        irc = {"tls": IrcServer(pki, "good"), "plain": IrcServer(), "name": IrcServer(pki, "name")}
        shut = socket.socket()
        shut.bind(("127.0.0.1", 0))
        nobody = shut.getsockname()[1]
        shut.close()

        def chat(name, how, port, more="", why=None):
            t0 = time.time()
            rc, o, e = agent.ssh("C:\\TEST\\IRCTEST.EXE test.glos=10.0.2.2 %d %s glos #loop%s" % (port, how, more), timeout=600)
            o = (o + e).replace("\r", "")
            if why:
                good = rc == 1 and ("IRCTEST failed: " + why) in o
            else:
                good = rc == 0 and all(l in o for l in (
                    "IRCTEST on nick=glos network=LoopNet", "IRCTEST joined #loop users=3 topic=Loop A's channel",
                    "IRCTEST heard bot at 1795222923: pong to glos: ping from GLOS", "IRCTEST ended: closed by the server"))
            checks[name] = good
            if not good or name == "irc-tls":
                notes.append("%s (%.1fs): %s" % (name, time.time() - t0, " | ".join(o.strip().split("\n"))[-300:]))

        chat("irc-tls", "tls", irc["tls"].port, more=" acct secret")
        checks["irc-sasl"] = irc["tls"].sasl and "CAP REQ :server-time multi-prefix sasl" in irc["tls"].seen
        chat("irc-plain", "plain", irc["plain"].port)
        checks["irc-no-account"] = not irc["plain"].sasl and "CAP REQ :server-time multi-prefix" in irc["plain"].seen \
            and "QUIT :done" in irc["plain"].seen
        chat("irc-wrong-name", "tls", irc["name"].port, why="wrong name")
        chat("irc-refused", "plain", nobody, why="no answer, or refused")
        for srv in irc.values():
            srv.close()
        checks["sockets"] = "sockets=0" in agent.ssh("glos net")[1]
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    for srv in servers.values():
        srv.close()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    for n in notes:
        print("    https-%s %s" % (tag, n))
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("https-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


class SshdContainer:
    """OpenSSH's sshd in a container of the suite's own (tests/sshd/Dockerfile: Debian's openssh-server, vi, top),
    published on two ports of 127.0.0.1 (the guest's 10.0.2.2) with a host key and a client key made for the run:
    logins by that key or by the user glos's password."""

    PASSWORD = "glos-test-pw"

    def __init__(self, name, out):
        import socket
        self.name = "glos-sshd-" + name
        self.keys = os.path.join(out, "sshd")
        os.makedirs(self.keys, exist_ok=True)
        for f in ("hostkey", "hostkey.pub", "client", "client.pub", "other", "other.pub"):
            if os.path.exists(os.path.join(self.keys, f)):
                os.remove(os.path.join(self.keys, f))
        for k, c in (("hostkey", "host"), ("client", "glos@loopa"), ("other", "other")):
            subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-C", c, "-f", os.path.join(self.keys, k)],
                           check=True)
        open(os.path.join(self.keys, "authorized_keys"), "w").write(open(os.path.join(self.keys, "client.pub")).read())
        open(os.path.join(self.keys, "sshd_config"), "w").write(
            "HostKey /keys/hostkey\nAuthorizedKeysFile /keys/authorized_keys\nStrictModes no\n"
            "PasswordAuthentication yes\nKbdInteractiveAuthentication no\nUsePAM yes\nPermitRootLogin no\n"
            "Subsystem sftp /usr/lib/openssh/sftp-server\nLogLevel INFO\n")
        self.ports = []
        for _ in range(2):
            t = socket.socket()
            t.bind(("127.0.0.1", 0))
            self.ports.append(t.getsockname()[1])
            t.close()
        subprocess.run(["docker", "build", "-q", "-t", "glos-sshd:m10", os.path.join(ROOT, "tests", "sshd")],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        subprocess.run(["docker", "rm", "-f", self.name], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        subprocess.run(["docker", "run", "-d", "--rm", "--name", self.name, "-p", "127.0.0.1:%d:22" % self.ports[0],
                        "-p", "127.0.0.1:%d:22" % self.ports[1], "-v", "%s:/keys:ro" % self.keys, "glos-sshd:m10"],
                       check=True, stdout=subprocess.DEVNULL)
        t0 = time.time()
        while time.time() - t0 < 30:
            try:
                with socket.create_connection(("127.0.0.1", self.ports[0]), timeout=2) as c:
                    if c.recv(64).startswith(b"SSH-"):
                        break
            except OSError:
                time.sleep(0.5)

    def pub(self, which):
        return open(os.path.join(self.keys, which + ".pub")).read().split()[1]

    def run(self, cmd):
        return subprocess.run(["docker", "exec", "-u", "glos", "-w", "/home/glos", self.name, "sh", "-c", cmd],
                              capture_output=True, text=True).stdout       # (in the user's home, as the session was)

    def close(self):
        subprocess.run(["docker", "rm", "-f", self.name], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def filesnet_case(profile, vcard, card, bits):
    """Files' folders on another computer (phase F; apps/files/site.c, apps/shared/remote.c), against OpenSSH in
    a container: the browser started on an address of it; a host met for the first time asked about and kept;
    the login by the key; its folder listed, a folder there gone into and left again; a file copied to this PC
    (its bytes), a larger one (SHA-256), a long name as DOS can have it; a file of this PC pasted there (SHA-256
    in the container); a folder made, renamed and deleted there. Then with no key: the password asked for, a
    wrong one refused and asked again, the right one in; and a saved session (SESSIONS.CFG beside the known
    hosts, as the Terminal keeps it) asked for by its name in Go's Connect to a Computer: its computer and port,
    logged in to with the session's own key, no password asked."""
    import hashlib
    import threading
    tag = "%s-%s" % (profile, vcard)
    out = os.path.join(ROOT, "out", "filesnet-%s-files" % tag)
    os.makedirs(out, exist_ok=True)
    srv = SshdContainer("fn-" + tag, out)
    p1, p2 = srv.ports
    up = bytes((i * 40503 >> 7) & 255 for i in range(150000))
    open(os.path.join(out, "UP.BIN"), "wb").write(up)
    open(os.path.join(out, "SESSIONS.CFG"), "w").write(
        "[Box]\nhost = 10.0.2.2\nport = %d\nuser = glos\nkey = C:\\TEST\\KEYS\\BOXKEY\n" % p2)
    rel = lambda f: os.path.relpath(os.path.join(out, f), ROOT)
    srv.run("mkdir -p docs/deep && printf 'hello from the other side\\n' > docs/hello.txt && "
            "head -c 300000 /dev/urandom > big.bin && printf 'long\\n' > 'A long name for a file.text'")
    big_sum = srv.run("sha256sum big.bin").split()[0]
    agent = Agent("filesnet-" + tag, profile, card, ["--card", vcard, "--file", "build/apps/FILES.EXE=/TEST/FILES.EXE",
        "--file", "sdk/gui/fonts/SMOOTH.DAT=/TEST/SMOOTH.DAT", "--file", "sdk/gui/fonts/FONTS.DAT=/TEST/FONTS.DAT",
        "--file", "sdk/gui/fonts/ICONS.DAT=/TEST/ICONS.DAT",
        "--file", "%s=/TEST/SSH/ID_ED25" % rel("sshd/client"), "--file", "%s=/TEST/UP.BIN" % rel("UP.BIN"),
        "--file", "%s=/TEST/NOKEY/README.TXT" % rel("UP.BIN"),
        "--file", "%s=/TEST/NOKEY/SESSIONS.CFG" % rel("SESSIONS.CFG"), "--file", "%s=/TEST/KEYS/BOXKEY" % rel("sshd/client"),
        "--cmd", "SERSAY HX-START filesnet", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "VMODE", "--cmd", "SERSAY HX-DONE 0"],
        timeout=3600)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    checks, notes = {"listen": agent.listening()}, []
    base = "sftp://glos@10.0.2.2:%d/home/glos" % p1

    def run_files(args):
        p = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\FILES.EXE " + args], stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT)
        p.said = bytearray()
        threading.Thread(target=GuiDriver._listen, args=(p,), daemon=True).start()
        return p

    def said(p, text, limit=120, count=1):
        t0 = time.time()
        limit = min(limit, int(os.environ.get("FILESNET_WAIT", "9999")))       # (a short wait, to look at a failure)
        while time.time() - t0 < limit:
            if bytes(p.said).decode("latin-1").replace("\r", "").split("\n").count(text) >= count:
                return True
            time.sleep(0.4)
        notes.append("waited %ds for %r; it said %r" % (limit, text, bytes(p.said).decode("latin-1")[-300:]))
        return False

    def keys(*specs):
        agent.ssh("glos key " + gui_key_list(list(specs)))
        time.sleep(1.0)

    def typed(text):
        agent.ssh("glos type " + text)
        time.sleep(0.5)

    def fetch(path, dst):
        f = subprocess.run(["scp", "-q", "-P", str(agent.port)] + agent.opts[agent.opts.index("-o"):]
                           + ["glos@127.0.0.1:/" + path[0] + path[2:].replace("\\", "/"), dst], capture_output=True, timeout=120)
        return open(dst, "rb").read() if f.returncode == 0 and os.path.exists(dst) else None

    fl = None
    try:
        checks["on"] = agent.ssh("glos display on 640x480x%d" % bits)[0] == 0
        t0 = time.time()
        while time.time() - t0 < 60 and (" 640x480x%d " % bits) not in agent.ssh("glos display")[1]:
            time.sleep(0.5)
        agent.ssh("mkdir C:\\GOT")
        fl = run_files("-browse " + base)
        checks["new-host"] = said(fl, "FILES site new-host 10.0.2.2")
        time.sleep(2)
        if os.environ.get("FILESNET_WAIT"):     # (looking at a failure: the screen as the question stands)
            pic = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=120)
            open(os.path.join(out, "newhost.png"), "wb").write(pic.stdout)
            notes.append("desk: " + agent.ssh("glos desk")[1].replace("\r", "")[:700])
        keys("alt+y")                           # "Is that the right computer?" Yes
        checks["connected"] = said(fl, "FILES site connected 10.0.2.2")
        checks["listed"] = said(fl, "FILES site listed 6 " + base)       # docs; three dot files, the big one, the long name
        known = agent.ssh("type C:\\TEST\\SSH\\KNOWNHST.TXT")[1]
        checks["host-kept"] = ("[10.0.2.2]:%d ssh-ed25519 %s" % (p1, srv.pub("hostkey"))) in known
        keys("home", "enter")                   # docs (folders first)
        checks["into-docs"] = said(fl, "FILES site listed 2 " + base + "/docs")
        keys("end", "ctrl+c")                   # hello.txt, copied
        keys("ctrl+l")
        typed("C:\\\\GOT\\n")
        time.sleep(2)
        keys("ctrl+v")
        checks["fetched"] = said(fl, "FILES pasted 1 copied")
        checks["fetched-bytes"] = agent.ssh("type C:\\GOT\\HELLO.TXT")[1].replace("\r", "") == "hello from the other side\n"
        keys("alt+left")                        # back to docs, then up to the login's folder
        checks["back"] = said(fl, "FILES site listed 2 " + base + "/docs", count=2)
        keys("backspace")
        checks["up"] = said(fl, "FILES site listed 6 " + base, count=2)
        keys("ctrl+a", "ctrl+c")                # all of it: the folder with what is in it, the big file, the long name
        keys("ctrl+l")
        typed("C:\\\\GOT\\n")
        time.sleep(2)
        keys("ctrl+v")
        checks["fetched-all"] = said(fl, "FILES pasted 6 copied", 300)
        got = fetch("C:\\GOT\\BIG.BIN", os.path.join(out, "big.got"))
        checks["big-sum"] = got is not None and hashlib.sha256(got).hexdigest() == big_sum
        listing = agent.ssh("dir /b C:\\GOT")[1].upper()
        checks["long-name"] = "ALONGNAM.TEX" in listing and agent.ssh("type C:\\GOT\\DOCS\\HELLO.TXT")[0] == 0
        # this PC's file pasted there
        keys("ctrl+l")
        typed("C:\\\\TEST\\\\NOKEY\\n")
        time.sleep(2)
        keys("home", "ctrl+c")                  # README.TXT (150 KB)
        keys("ctrl+l")
        typed(base.replace("\\", "\\\\") + "/docs\\n")
        checks["there-again"] = said(fl, "FILES site listed 2 " + base + "/docs", count=3)
        keys("ctrl+v")
        checks["sent"] = said(fl, "FILES pasted 1 copied", 300, count=2)
        checks["sent-sum"] = srv.run("sha256sum docs/README.TXT").split()[:1] == [hashlib.sha256(up).hexdigest()]
        checks["sent-listed"] = said(fl, "FILES site listed 3 " + base + "/docs")
        # a folder made, renamed, deleted there
        keys("ctrl+shift+n")
        time.sleep(1.5)
        typed("made\\n")
        checks["made"] = said(fl, "FILES site made newfoldermade") or said(fl, "FILES site made made", 5)
        made = "newfoldermade" if "FILES site made newfoldermade" in bytes(fl.said).decode("latin-1") else "made"
        checks["made-there"] = made in srv.run("ls docs")
        keys("home")                            # folders first: deep, then the new one (by name): find it
        if made < "deep":
            pass
        else:
            keys("down")
        keys("f2")
        time.sleep(1.5)
        keys("ctrl+a")
        typed("renamed\\n")
        checks["renamed"] = said(fl, "FILES site renamed renamed") and "renamed" in srv.run("ls docs")
        said(fl, "FILES site listed 4 " + base + "/docs", 60, count=2)
        keys("home", "down", "del")             # deep, renamed: the second
        time.sleep(1.5)
        keys("alt+y")
        checks["deleted"] = said(fl, "FILES deleted " + base + "/docs/renamed") and "renamed" not in srv.run("ls docs")
        keys("alt+f4")
        try:
            checks["closed"] = fl.wait(60) == 0
        except subprocess.TimeoutExpired:
            checks["closed"] = False
        fl = None
        # with no key: the password, a wrong one first
        fl = run_files("-browse " + base + " -sshdir C:\\TEST\\NOKEY")
        checks["pw-new-host"] = said(fl, "FILES site new-host 10.0.2.2")
        time.sleep(2)
        keys("alt+y")
        checks["pw-asked"] = said(fl, "FILES site password asked")
        time.sleep(2)
        typed("not-the-password\\n")
        checks["pw-again"] = said(fl, "FILES site password again")
        time.sleep(2)
        typed(SshdContainer.PASSWORD + "\\n")
        checks["pw-in"] = said(fl, "FILES site connected 10.0.2.2") and said(fl, "FILES site listed 6 " + base)
        # A saved session by its name: the container's other port, the session's own key (no password this time).
        box = "sftp://glos@10.0.2.2:%d" % p2
        keys("alt+g", "c")                      # Go, Connect to a Computer...
        time.sleep(2)
        typed("box\\n")
        checks["session-asked"] = said(fl, "FILES connect " + box)
        checks["session-new-host"] = said(fl, "FILES site new-host 10.0.2.2", count=2)
        time.sleep(2)
        keys("alt+y")
        checks["session-in"] = said(fl, "FILES site connected 10.0.2.2", count=2) \
            and said(fl, "FILES site listed 6 " + box + "/home/glos") \
            and bytes(fl.said).decode("latin-1").count("FILES site password asked") == 1
        keys("alt+f4")
        try:
            checks["pw-closed"] = fl.wait(60) == 0
        except subprocess.TimeoutExpired:
            checks["pw-closed"] = False
        fl = None
        agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    finally:
        if fl:
            fl.kill()
    text = agent.wait()
    srv.close()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text
    checks["done"] = hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    if bad:
        for n in notes:
            print("    %s %s" % (tag, n[:400]))
    return "  %-22s %s%s" % ("filesnet-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad)), not bad


def sshprog_case(profile, card):
    """SSH.EXE, SFTP.EXE and SSHKEY.EXE (apps/ssh; docs/v1/shell.md, S2c): the SSH client as programs run at a
    terminal, here an SSH login to GLOS itself (a hop from one computer to the next), against OpenSSH in a
    container. A new host key asked about and kept; a command's output and its exit status as %ERRORLEVEL%; a
    login by password after a wrong one, neither echoed; a session with a pty (the far shell told xterm and this
    terminal's size) and its end; SFTP's put and get of 200 KB (SHA-256 there, the bytes back here) and its end;
    a key made and its public half read; tunnels (-L with -N): by one open to every computer (*:) the host comes
    in, through a port of the guest that SLiRP forwards, and logs in to the container's own sshd through the
    session (a command, 200 KB each way by SHA-256, two logins at once); one to a port nothing listens on closes
    what comes to it; one of this PC's own (the default: listened on at 127.0.0.1) is nobody's for the host,
    and a second SSH.EXE on the PC logs in through it; Ctrl+C ends them, and a -L that is no tunnel is refused
    with the usage; saved sessions (SESSIONS.CFG beside the key: apps/shared/sessions.c): `ssh NAME` logs in to
    the session's computer, port and user and runs its command, the command line's own command in its place,
    `sftp NAME`, and a session's tunnel and its keep-alive packets; a session's log (its `log`: each run of it
    added to the file under a line that says so) and -sessionlog for a login with a pty, the file text with
    none of the terminal's sequences in it; and with no terminal, a command through the hop."""
    import hashlib
    import socket
    tag = "prog-%s-%s" % (profile, card)
    tun, tun2, tun3, tun4 = free_port(), free_port(), free_port(), free_port()
    out = os.path.join(ROOT, "out", "sshc-%s-files" % tag)
    os.makedirs(out, exist_ok=True)
    srv = SshdContainer(tag, out)
    p1 = srv.ports[0]
    data = bytes((i * 2654435761 >> 11) & 255 for i in range(200000))
    open(os.path.join(out, "DATA.BIN"), "wb").write(data)
    open(os.path.join(out, "SESSIONS.CFG"), "w").write(
        "; the suite's sessions\n[box]\nhost = 10.0.2.2\nport = %d\nuser = glos\ncommand = echo by-its-name\n"
        "log = C:\\TEST\\BOX.LOG\n"
        "[Tunnel]\nhost = 10.0.2.2\nport = %d\nuser = nobody\ntunnels = *:2225:127.0.0.1:22\nkeepalive = 2\n" % (p1, p1))
    rel = lambda f: os.path.relpath(os.path.join(out, f), ROOT)
    agent = Agent("sshc-" + tag, profile, card, ["--net-fwd", "%d:2222" % tun, "--net-fwd", "%d:2223" % tun2,
        "--net-fwd", "%d:2224" % tun3, "--net-fwd", "%d:2225" % tun4,
        "--file", "%s=/TEST/SSH/SESSIONS.CFG" % rel("SESSIONS.CFG"),
        "--file", "build/apps/SSH.EXE=/TEST/SSH.EXE",
        "--file", "build/apps/SFTP.EXE=/TEST/SFTP.EXE", "--file", "build/apps/SSHKEY.EXE=/TEST/SSHKEY.EXE",
        "--file", "%s=/TEST/SSH/ID_ED25" % rel("sshd/client"), "--file", "%s=/TEST/DATA.BIN" % rel("DATA.BIN"),
        "--cmd", "SERSAY HX-START sshprog", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1800)
    checks = {"listen": agent.listening()}

    def raw(cmd):
        p = subprocess.run(agent.opts + ["glos@127.0.0.1", cmd], capture_output=True, timeout=300)
        return p.returncode, p.stdout

    try:
        t = Login(agent)
        checks["login"] = t.expect("C:\\TEST>")
        t.send("ssh -p %d glos@10.0.2.2 echo hello-over-ssh\r" % p1)
        checks["ask-host"] = t.expect("ED25519 key fingerprint is SHA256:", 180) and t.expect("(yes/no)? ")
        t.send("maybe\r")
        checks["asked-again"] = t.expect("Please type 'yes' or 'no': ")
        t.send("yes\r")
        checks["command"] = t.expect("hello-over-ssh\n", 120) and t.expect("C:\\TEST>")
        t.send("ssh -p %d glos@10.0.2.2 echo ran-it; exit 7\r" % p1)
        t.expect("ran-it\n", 120)                 # (the prompt alone would be found in the line's own echo)
        t.expect("C:\\TEST>", 60)
        t.send("echo status %errorlevel%\r")
        checks["status"] = t.expect("status 7\n")
        t.send("ssh -p %d -i C:\\TEST\\NOKEY glos@10.0.2.2 echo by-password\r" % p1)
        ok = t.expect("password: ", 180)
        t.send("wrong-password\r")
        ok = ok and t.expect("password: ", 120)
        t.send(SshdContainer.PASSWORD + "\r")
        checks["password"] = ok and t.expect("by-password\n", 120) and t.expect("C:\\TEST>")
        checks["not-echoed"] = "wrong-password" not in t.text() and SshdContainer.PASSWORD not in t.text()
        t.send("ssh -p %d glos@10.0.2.2\r" % p1)
        checks["session"] = t.expect("$ ", 180)
        t.send("echo term=$TERM; stty size\r")
        checks["pty"] = t.expect("term=xterm\n") and t.expect("24 80\n")
        # (What is typed to a terminal program is its as the terminal sent it: UTF-8. The shell's session turned
        # it into the PC's code page first, as for its own line: an e acute went out as 82h.)
        t.send("printf caf\u00e9 | od -An -tx1\r")
        checks["typed-utf8"] = t.expect("63 61 66 c3 a9\n", 60)
        t.send("exit\r")
        checks["closed"] = t.expect("Connection to 10.0.2.2 closed.") and t.expect("C:\\TEST>")
        t.send("sftp -P %d glos@10.0.2.2\r" % p1)
        checks["sftp"] = t.expect("sftp> ", 180)
        t.send("put C:\\TEST\\DATA.BIN data.bin\r")
        t.expect("sftp> ", 600)
        checks["sftp-up"] = srv.run("sha256sum data.bin").split()[:1] == [hashlib.sha256(data).hexdigest()]
        t.send("get data.bin C:\\TEST\\BACK.BIN\r")
        t.expect("sftp> ", 600)
        t.send("bye\r")
        checks["sftp-end"] = t.expect("C:\\TEST>")
        checks["sftp-down"] = raw("glos dd if=c:\\test\\back.bin of=-")[1] == data
        t.send("sshkey -f C:\\TEST\\NEWKEY -C made-here\r")
        checks["keygen"] = t.expect("Your public key has been saved in") and t.expect("C:\\TEST>")
        pub = raw("glos dd if=c:\\test\\newkey.pub of=-")[1]
        checks["key"] = pub.startswith(b"ssh-ed25519 AAAA") and b"made-here" in pub
        t.send("ssh -L 2222 glos@10.0.2.2\r")
        checks["tunnel-usage"] = t.expect("-L wants [ADDRESS:]PORT:HOST:HOSTPORT") and t.expect("C:\\TEST>")
        t.send("ssh -p %d -N -L *:2222:127.0.0.1:22 -L *:2223:127.0.0.1:1 -L 2224:127.0.0.1:22 glos@10.0.2.2\r" % p1)
        checks["tunnel-up"] = t.expect("The tunnels are open.", 180)
        thru = ["ssh", "-p", str(tun), "-i", os.path.join(out, "sshd", "client"), "-o", "IdentitiesOnly=yes",
                "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                "-o", "LogLevel=ERROR", "-o", "ConnectTimeout=120", "glos@127.0.0.1"]
        p = subprocess.run(thru + ["echo through-the-tunnel; sha256sum data.bin"], capture_output=True, timeout=300)
        checks["tunnel"] = p.returncode == 0 and b"through-the-tunnel" in p.stdout \
            and hashlib.sha256(data).hexdigest().encode() in p.stdout
        if not checks["tunnel"]:
            print("  %s tunnel: rc %d %r %r" % (tag, p.returncode, p.stdout[-200:], p.stderr[-300:]))
        p = subprocess.run(thru + ["sha256sum"], input=data, capture_output=True, timeout=600)
        checks["tunnel-there"] = p.stdout.split()[:1] == [hashlib.sha256(data).hexdigest().encode()]
        p = subprocess.run(thru + ["cat data.bin"], capture_output=True, timeout=600)
        checks["tunnel-back"] = p.stdout == data
        two = [subprocess.Popen(thru + ["sleep 3; echo login-%d" % i], stdout=subprocess.PIPE,
                                stderr=subprocess.DEVNULL) for i in (1, 2)]
        got = [q.communicate(timeout=300)[0] for q in two]
        checks["tunnel-two"] = got == [b"login-1\n", b"login-2\n"]
        try:                                        # (the far side refuses the connection: this one is closed)
            with socket.create_connection(("127.0.0.1", tun2), timeout=30) as c:
                c.settimeout(60)
                checks["tunnel-refused"] = c.recv(16) == b""
        except ConnectionResetError:
            checks["tunnel-refused"] = True
        except OSError as e:
            checks["tunnel-refused"] = False
            print("  %s tunnel-refused: %s" % (tag, e))
        try:                                        # (this PC's own: nobody there for another computer)
            with socket.create_connection(("127.0.0.1", tun3), timeout=30) as c:
                c.settimeout(60)
                checks["tunnel-own-shut"] = c.recv(16) == b""
        except ConnectionResetError:
            checks["tunnel-own-shut"] = True
        except OSError as e:
            checks["tunnel-own-shut"] = False
            print("  %s tunnel-own-shut: %s" % (tag, e))
        t2 = Login(agent)                           # (... and a program of this PC goes through it)
        ok = t2.expect("C:\\TEST>")
        t2.send("ssh -p 2224 glos@127.0.0.1 echo through-my-own-tunnel\r")
        ok = ok and t2.expect("(yes/no)? ", 180)
        t2.send("yes\r")
        checks["tunnel-own"] = ok and t2.expect("through-my-own-tunnel\n", 180) and t2.expect("C:\\TEST>")
        t2.send("exit\r")
        checks["tunnel-own-exit"] = t2.end() == 0
        t.send("\x03")
        checks["tunnel-end"] = t.expect("Connection to 10.0.2.2 closed.") and t.expect("C:\\TEST>")
        # Saved sessions: a name in the host's place.
        t.send("ssh box\r")
        checks["by-name"] = t.expect("by-its-name\n", 180) and t.expect("C:\\TEST>")
        mark = len(t.text())
        t.send("ssh BOX echo my-own-words\r")
        checks["by-name-command"] = t.expect("my-own-words\n", 180) and t.expect("C:\\TEST>") \
            and "by-its-name" not in t.text()[mark:]
        t.send("sftp box\r")
        ok = t.expect("sftp> ", 180)
        t.send("bye\r")
        checks["by-name-sftp"] = ok and t.expect("C:\\TEST>")
        t.send("set SSHLOG=1\r")                    # (its milestones on the terminal: the keep-alive's)
        t.expect("C:\\TEST>")
        t.send("ssh -l glos -N tunnel\r")           # (the session's user is nobody: the command line's is taken)
        ok = t.expect("SSH| session Tunnel", 180) and t.expect("The tunnels are open.", 180)
        try:
            with socket.create_connection(("127.0.0.1", tun4), timeout=30) as c:
                c.settimeout(60)
                ok = ok and c.recv(64).startswith(b"SSH-2.0-OpenSSH")
        except OSError as e:
            ok = False
            print("  %s by-name-tunnel: %s" % (tag, e))
        checks["by-name-tunnel"] = ok
        checks["keepalive"] = t.expect("SSH| keepalive", 30) and t.expect("SSH| keepalive", 30)
        t.send("\x03")
        checks["by-name-end"] = t.expect("Connection to 10.0.2.2 closed.") and t.expect("C:\\TEST>")
        t.send("set SSHLOG=\r")
        t.expect("C:\\TEST>")
        # The sessions' logs: box's two runs in its file; a login with a pty logged by -sessionlog, as text.
        log = raw("glos dd if=c:\\test\\box.log of=-")[1]
        checks["log"] = log.count(b"=== ssh box, 20") == 2 and b" ===\r\nby-its-name\r\n" in log \
            and b" ===\r\nmy-own-words\r\n" in log
        if not checks["log"]:
            print("  %s log: %r" % (tag, log[-300:]))
        t.send("ssh -sessionlog C:\\TEST\\PTY.LOG -p %d glos@10.0.2.2\r" % p1)
        ok = t.expect("$ ", 180)
        t.send("echo logged-$((6*7))\r")
        ok = ok and t.expect("logged-42\n")
        t.send("exit\r")
        ok = ok and t.expect("Connection to 10.0.2.2 closed.") and t.expect("C:\\TEST>")
        log = raw("glos dd if=c:\\test\\pty.log of=-")[1]
        checks["log-pty"] = ok and log.startswith(b"=== ssh glos@10.0.2.2, 20") and b"\r\nlogged-42\r\n" in log \
            and b"\x1b" not in log and b"\x07" not in log
        if not checks["log-pty"]:
            print("  %s log-pty: %r" % (tag, log[-400:]))
        t.send("exit\r")
        checks["exit"] = t.end() == 0
        rc, out, err = agent.ssh("C:\\TEST\\SSH.EXE -p %d glos@10.0.2.2 echo through-the-hop" % p1, timeout=300)
        checks["hop"] = rc == 0 and "through-the-hop" in out
        checks["glos-exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    srv.close()
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("sshc-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad)), \
        not bad


class TelnetServer:
    """A Telnet server on 127.0.0.1 (the guest's 10.0.2.2), for the suite's Telnet case. `board`: a bulletin
    board's manners: it will echo and suppress go-aheads, asks for the terminal's type and its size, greets in
    code page 437 with ANSI colours, echoes what is typed and answers a line with "welcome LINE" ("quit": it says
    bye and closes). Not `board`: no Telnet at all and no echo: it asks "name? " and answers a line with
    "hello LINE" (a far side that leaves the echo to the terminal, and a raw session's). What each connection
    told is kept: `ttype`, `naws`, `lines` (as bytes), `raw` (all that came)."""

    def __init__(self, board):
        import socket
        import threading
        self.board, self.ttype, self.naws, self.lines, self.raw, self.total = board, None, None, [], b"", 0
        self.s = socket.socket()
        self.s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.s.bind(("127.0.0.1", 0))
        self.s.listen(8)
        self.port = self.s.getsockname()[1]
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        import threading
        while True:
            try:
                c, _ = self.s.accept()
            except OSError:
                return
            self.total += 1
            threading.Thread(target=self.serve, args=(c,), daemon=True).start()

    def serve(self, c):
        line, pend = b"", b""
        try:
            if self.board:
                c.sendall(b"\xff\xfb\x01\xff\xfb\x03\xff\xfd\x18\xff\xfd\x1f")     # WILL ECHO, WILL SGA, DO TTYPE, DO NAWS
                time.sleep(1.5)
                c.sendall(b"\xff\xfa\x18\x01\xff\xf0")                             # TTYPE SEND
                time.sleep(1.0)
                c.sendall(b"\x1b[2J\x1b[H\x1b[1;33m\xc9\xcd\xcd\xbb BBS \xb0\xb1\xb2\x1b[0m\r\nlogin: ")
            else:
                c.sendall(b"name? ")
            while True:
                d = c.recv(4096)
                if not d:
                    break
                self.raw += d
                pend += d
                text = b""
                while pend:                     # Telnet's words out of it (a cut one waits for its rest)
                    if pend[0] != 0xFF or not self.board:
                        text, pend = text + pend[:1], pend[1:]
                    elif len(pend) < 2:
                        break
                    elif pend[1] == 0xFF:
                        text, pend = text + b"\xff", pend[2:]
                    elif pend[1] == 0xFA:
                        end = pend.find(b"\xff\xf0")
                        if end < 0:
                            break
                        sub = pend[2:end].replace(b"\xff\xff", b"\xff")
                        if sub[:2] == b"\x18\x00":
                            self.ttype = sub[2:]
                        elif sub[:1] == b"\x1f" and len(sub) == 5:
                            self.naws = (sub[1] << 8 | sub[2], sub[3] << 8 | sub[4])
                        pend = pend[end + 2:]
                    elif pend[1] in (0xFB, 0xFC, 0xFD, 0xFE):
                        if len(pend) < 3:
                            break
                        pend = pend[3:]
                    else:
                        pend = pend[2:]
                for b in text:
                    ch = bytes([b])
                    if ch == b"\x00" or ch == b"\n":
                        continue
                    if ch != b"\r":
                        line += ch
                        if self.board:
                            c.sendall(ch)       # (its echo)
                        continue
                    self.lines.append(line)
                    if line == b"quit":
                        c.sendall(b"\r\nbye\r\n")
                        return
                    c.sendall((b"\r\nwelcome " + line + b"\r\n> ") if self.board else (b"hello " + line + b"\r\nname? "))
                    line = b""
        except OSError:
            pass
        finally:
            c.close()

    def close(self):
        self.s.close()


def backup_case(profile, vcard, card, bits):
    """Disk Tools' backups on another computer (phase F; apps/shared/backup.c, apps/disks/bknet.c), against OpenSSH
    in a container: DISKS -backup by a saved session's name (everything: three files and an empty folder, the
    bytes there by SHA-256); the folder changed (a file grown, one new, one gone) and backed up again (what
    changed: two copied, one held by the set before), and once more by an address (nothing to copy); the newest
    set and the first restored, each the folder as it was then (bytes, the file gone or not); a computer not met
    before refused with no window to ask in. Then the same in Disk Tools' window: Back Up a Folder (and again
    every day at 03:00), Restore a Backup, the set chosen, its files back; the clock moved a day on, and GLOS
    backs the folder up by itself (the schedule's DISKS -backup)."""
    import hashlib
    import threading
    tag = "%s-%s" % (profile, vcard)
    out = os.path.join(ROOT, "out", "backup-%s-files" % tag)
    os.makedirs(out, exist_ok=True)
    srv = SshdContainer("bk-" + tag, out)
    p1, p2 = srv.ports
    big = bytes((i * 2654435761 >> 11) & 255 for i in range(120000))
    files = {"A.TXT": b"first words\r\n", "SUB/B.TXT": b"the second file\r\n", "SUB/DEEP/C.BIN": big}
    for name, data in files.items():
        open(os.path.join(out, name.replace("/", "_")), "wb").write(data)
    open(os.path.join(out, "SESSIONS.CFG"), "w").write("[Box]\nhost = 10.0.2.2\nport = %d\nuser = glos\n" % p1)
    open(os.path.join(out, "KNOWNHST.TXT"), "w").write("[10.0.2.2]:%d ssh-ed25519 %s\n" % (p1, srv.pub("hostkey")))
    rel = lambda f: os.path.relpath(os.path.join(out, f), ROOT)
    agent = Agent("backup-" + tag, profile, card, ["--card", vcard, "--file", "build/apps/DISKS.EXE=/TEST/DISKS.EXE",
        "--file", "sdk/gui/fonts/SMOOTH.DAT=/TEST/SMOOTH.DAT", "--file", "sdk/gui/fonts/FONTS.DAT=/TEST/FONTS.DAT",
        "--file", "sdk/gui/fonts/ICONS.DAT=/TEST/ICONS.DAT",
        "--file", "%s=/TEST/SSH/ID_ED25" % rel("sshd/client"), "--file", "%s=/TEST/SSH/KNOWNHST.TXT" % rel("KNOWNHST.TXT"),
        "--file", "%s=/TEST/SSH/SESSIONS.CFG" % rel("SESSIONS.CFG")]
        + sum((["--file", "%s=/DATA/%s" % (rel(n.replace("/", "_")), n)] for n in files), []) + [
        "--cmd", "SERSAY HX-START backup", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "VMODE", "--cmd", "SERSAY HX-DONE 0"],
        timeout=3600)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    checks, notes = {"listen": agent.listening()}, []
    disks = "C:\\TEST\\DISKS.EXE "

    def line(out_text, start):
        for l in out_text.replace("\r", "").split("\n"):
            if l.startswith(start):
                return l
        notes.append("no %r in %r" % (start, out_text[-300:]))
        return ""

    def fetch(path, dst):
        f = subprocess.run(["scp", "-q", "-P", str(agent.port)] + agent.opts[agent.opts.index("-o"):]
                           + ["glos@127.0.0.1:/" + path[0] + path[2:].replace("\\", "/"), dst], capture_output=True, timeout=120)
        return open(dst, "rb").read() if f.returncode == 0 and os.path.exists(dst) else None

    def run_disks():
        p = subprocess.Popen(agent.opts + ["glos@127.0.0.1", disks.strip()], stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT)
        p.said = bytearray()
        threading.Thread(target=GuiDriver._listen, args=(p,), daemon=True).start()
        return p

    def said(p, start, limit=180):
        t0 = time.time()
        while time.time() - t0 < limit:
            for l in bytes(p.said).decode("latin-1").replace("\r", "").split("\n"):
                if l.startswith(start):
                    return l
            time.sleep(0.4)
        notes.append("waited %ds for %r; it said %r" % (limit, start, bytes(p.said).decode("latin-1")[-300:]))
        return ""

    def keys(*specs):
        agent.ssh("glos key " + gui_key_list(list(specs)))
        time.sleep(1.0)

    def typed(text):
        agent.ssh("glos type " + text)
        time.sleep(0.5)

    dk = None
    try:
        agent.ssh("mkdir C:\\DATA\\EMPTY")
        rc, o, _ = agent.ssh(disks + "-backup C:\\DATA Box glos-backups/DATA")
        l1 = line(o, "DISKS backup set=")
        first = l1.split()[2][4:] if l1 else ""
        checks["full"] = rc == 0 and l1.endswith(" files=3 copied=3 kept=0 failed=0 folders=1 bytes=%d"
                                                 % sum(len(v) for v in files.values()))
        checks["full-there"] = srv.run("sha256sum glos-backups/DATA/%s/SUB/DEEP/C.BIN" % first).split()[:1] \
            == [hashlib.sha256(big).hexdigest()] and "MANIFEST.TXT" in srv.run("ls glos-backups/DATA/%s" % first)
        agent.ssh("echo more words>>C:\\DATA\\A.TXT")
        agent.ssh("echo new>C:\\DATA\\NEW.TXT")
        agent.ssh("del C:\\DATA\\SUB\\B.TXT")
        rc, o, _ = agent.ssh(disks + "-backup C:\\DATA Box glos-backups/DATA -changes")
        l2 = line(o, "DISKS backup set=")
        checks["changes"] = rc == 0 and " files=3 copied=2 kept=1 failed=0 folders=1 " in l2 + " "
        rc, o, _ = agent.ssh(disks + "-backup C:\\DATA glos@10.0.2.2:%d glos-backups/DATA -changes" % p1)
        checks["address"] = rc == 0 and " files=3 copied=0 kept=3 failed=0 " in line(o, "DISKS backup set=") + " "
        rc, o, _ = agent.ssh(disks + "-restore Box glos-backups/DATA newest C:\\BACK1")
        checks["sets"] = line(o, "DISKS sets ").startswith("DISKS sets 3 newest=")
        checks["newest"] = rc == 0 and " files=3 copied=3 failed=0 folders=1 to C:\\BACK1" in line(o, "DISKS restored set=")
        a_now = agent.ssh("type C:\\DATA\\A.TXT")[1]
        checks["newest-a"] = agent.ssh("type C:\\BACK1\\A.TXT")[1] == a_now and "more words" in a_now
        checks["newest-new"] = agent.ssh("type C:\\BACK1\\NEW.TXT")[0] == 0
        checks["newest-b-gone"] = agent.ssh("type C:\\BACK1\\SUB\\B.TXT")[0] != 0
        checks["newest-c"] = fetch("C:\\BACK1\\SUB\\DEEP\\C.BIN", os.path.join(out, "c1.got")) == big
        e = agent.ssh("dir C:\\BACK1\\EMPTY")      # (DIR's code is 1 for an empty folder, as DOS's: its words)
        checks["newest-empty"] = "Directory of C:\\BACK1\\EMPTY" in e[1]
        if not checks["newest-empty"] or not checks["newest-a"]:
            notes.append("A now %r back %r; dir EMPTY %r" % (a_now, agent.ssh("type C:\\BACK1\\A.TXT")[1], e))
        rc, o, _ = agent.ssh(disks + "-restore Box glos-backups/DATA %s C:\\BACK2" % first)
        checks["first"] = rc == 0 and "copied=3 failed=0" in line(o, "DISKS restored set=%s " % first)
        checks["first-files"] = agent.ssh("type C:\\BACK2\\A.TXT")[1].replace("\r", "") == "first words\n" \
            and agent.ssh("type C:\\BACK2\\SUB\\B.TXT")[0] == 0 and agent.ssh("type C:\\BACK2\\NEW.TXT")[0] != 0
        rc, o, _ = agent.ssh(disks + "-backup C:\\DATA glos@10.0.2.2:%d glos-backups/OTHER" % p2)
        checks["unknown-host"] = rc == 1 and line(o, "DISKS backup failed").startswith("DISKS backup failed -2 ")
        # Thinned to the newest two (-keep 2, after a fourth set with nothing changed): the first set's A.TXT and
        # B.TXT go, its C.BIN stays (the later sets hold it by the first), the second's files stay (held by it);
        # two sets listed, the newest restored whole
        rc, o, _ = agent.ssh(disks + "-backup C:\\DATA Box glos-backups/DATA -changes -keep 2")
        checks["thin"] = rc == 0 and line(o, "DISKS thinned ") == "DISKS thinned keep=2 sets=2 removed=2 held=3"
        left = srv.run("cd glos-backups/DATA && find . -type f | sort")
        checks["thin-there"] = ("./%s/SUB/DEEP/C.BIN" % first) in left and ("./%s/A.TXT" % first) not in left \
            and ("./%s/MANIFEST.TXT" % first) not in left and left.count("MANIFEST.TXT") == 2
        if not checks["thin"] or not checks["thin-there"]:
            notes.append("thin: %r; left there: %r" % (line(o, "DISKS thinned"), left))
        rc, o, _ = agent.ssh(disks + "-restore Box glos-backups/DATA newest C:\\BACK4")
        checks["thin-sets"] = line(o, "DISKS sets ").startswith("DISKS sets 2 newest=")
        checks["thin-restore"] = rc == 0 and " files=3 copied=3 failed=0 " in line(o, "DISKS restored set=") + " " \
            and fetch("C:\\BACK4\\SUB\\DEEP\\C.BIN", os.path.join(out, "c4.got")) == big
        # The window: Back Up a Folder, then Restore a Backup
        checks["on"] = agent.ssh("glos display on 640x480x%d" % bits)[0] == 0
        t0 = time.time()
        while time.time() - t0 < 60 and (" 640x480x%d " % bits) not in agent.ssh("glos display")[1]:
            time.sleep(0.5)
        dk = run_disks()
        checks["shown"] = bool(said(dk, "DISKS disks"))
        time.sleep(2)
        keys("ctrl+b")
        time.sleep(2)
        keys("ctrl+a")
        typed("C:\\\\DATA")
        keys("alt+t", "ctrl+a")
        typed("glos-backups/GUI")
        keys("alt+a", "home", "down", "down")   # Again: every day, at 03:00
        keys("alt+m", "ctrl+a")
        typed("03:00")
        keys("enter")
        checks["gui-scheduled"] = said(dk, "DISKS scheduled ") == "DISKS scheduled backup-DATA daily 03:00"
        checks["gui-backup"] = " files=3 copied=3 kept=0 failed=0 folders=1 " in said(dk, "DISKS backup set=") + " "
        time.sleep(2)
        keys("enter")                           # (the message: Backed Up)
        keys("ctrl+r")
        time.sleep(2)
        keys("enter")                           # (the computer and the folder there as before)
        checks["gui-sets"] = said(dk, "DISKS sets ").startswith("DISKS sets 1 newest=") and bool(said(dk, "DISKS sets shown 1"))
        time.sleep(2)
        keys("alt+i", "ctrl+a")
        typed("C:\\\\BACK3")
        keys("enter")
        checks["gui-restore"] = "copied=3 failed=0 folders=1 to C:\\BACK3" in said(dk, "DISKS restored set=")
        time.sleep(2)
        keys("enter")                           # (the message: Restored)
        checks["gui-files"] = fetch("C:\\BACK3\\SUB\\DEEP\\C.BIN", os.path.join(out, "c3.got")) == big
        keys("alt+f4")
        checks["gui-end"] = bool(said(dk, "DISKS end", 60))
        dk = None
        # The schedule: the clock a day on, so that 03:00 has passed; GLOS backs the folder up by itself (DISKS
        # -backup, no window), a set of 2030 there
        agent.ssh("glos time set 2030-01-01T12:00:00")
        # (Waited for until the set's manifest is there, which the backup writes last: the set's folder alone was
        # waited for until 2026-11-24, and on the 486, on a busy machine, the manifest was looked for before it
        # had been written: one case of the native-dos session's gate.)
        t0, sets, new, done = time.time(), "", [], False
        while time.time() - t0 < 180 and not done:
            sets = srv.run("ls glos-backups/GUI")
            new = [x for x in sets.split() if x.startswith("20300101-")]
            done = bool(new) and "MANIFEST.TXT" in srv.run("ls glos-backups/GUI/%s" % new[0])
            if not done:
                time.sleep(5)
        checks["scheduled-run"] = done
        if not checks["scheduled-run"]:
            notes.append("sets there: %r" % sets)
        agent.ssh("glos exit")
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    finally:
        if dk:
            dk.kill()
    text = agent.wait()
    srv.close()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-CRASH" not in text
    checks["done"] = hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    if bad:
        for n in notes:
            print("    %s %s" % (tag, n[:400]))
    return "  %-22s %s%s" % ("backup-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad)), not bad


def telnet_case(profile, card):
    """TELNET.EXE (apps/ssh/telnetc.c, apps/shared/telnet.c; phase F: Telnet and raw sessions, as PuTTY has them)
    at an SSH login to GLOS's shell, against the suite's own servers on the host. A bulletin board's manners
    (-c 437): its picture in code page 437 shown as it should be, the terminal's type (ANSI) and size told,
    every key sent at once and echoed by the far side, a letter outside ASCII sent in the board's code page,
    Ctrl+] to end it. A saved session of that kind by its name, with its log (the picture as text, no escape in
    it); `ssh` given that name says whose it is. A raw session (-r) and a Telnet one to a far side with no
    echo: a line at a time, shown here, Ctrl+C to end it. A port nothing listens on."""
    tag = "telnet-%s-%s" % (profile, card)
    out = os.path.join(ROOT, "out", "sshc-%s-files" % tag)
    os.makedirs(out, exist_ok=True)
    board, plain, closed = TelnetServer(True), TelnetServer(False), free_port()
    open(os.path.join(out, "SESSIONS.CFG"), "w").write(
        "[Board]\nkind = telnet\ncharset = 437\nhost = 10.0.2.2\nport = %d\nlog = C:\\TEST\\BOARD.LOG\n" % board.port)
    rel = lambda f: os.path.relpath(os.path.join(out, f), ROOT)
    agent = Agent("sshc-" + tag, profile, card, ["--file", "build/apps/TELNET.EXE=/TEST/TELNET.EXE",
        "--file", "build/apps/SSH.EXE=/TEST/SSH.EXE", "--file", "%s=/TEST/SSH/SESSIONS.CFG" % rel("SESSIONS.CFG"),
        "--cmd", "SERSAY HX-START telnet", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1500)
    checks = {"listen": agent.listening()}

    def raw(cmd):
        p = subprocess.run(agent.opts + ["glos@127.0.0.1", cmd], capture_output=True, timeout=300)
        return p.returncode, p.stdout

    try:
        t = Login(agent)
        checks["login"] = t.expect("C:\\TEST>")
        # A bulletin board.
        t.send("telnet -c 437 10.0.2.2 %d\r" % board.port)
        ok = t.expect("Connected to 10.0.2.2.", 120) and t.expect("login: ", 60)
        checks["board"] = ok and "\u2554\u2550\u2550\u2557 BBS \u2591\u2592\u2593" in t.text()
        checks["board-options"] = board.ttype == b"ANSI" and board.naws == (80, 24)
        t.send("gue")
        ok = t.expect("gue")
        t.send("st\r")
        checks["board-keys"] = ok and t.expect("welcome guest", 60) and board.lines[-1:] == [b"guest"]
        t.send("caf\u00e9\r")                    # (e acute: 82h in code page 437)
        checks["board-page"] = t.expect("welcome caf\u00e9", 60) and board.lines[-1:] == [b"caf\x82"]
        if not checks["board-page"]:
            print("  %s board-page: the board had %r, the terminal %r" % (tag, board.lines[-2:], t.text()[-80:]))
        t.send("\x1d")
        checks["board-end"] = t.expect("Connection to 10.0.2.2 closed.") and t.expect("C:\\TEST>")
        # The saved session, by its name; its log.
        t.send("telnet board\r")
        ok = t.expect("login: ", 120)
        t.send("quit\r")
        checks["by-name"] = ok and t.expect("bye", 60) and t.expect("Connection to 10.0.2.2 closed.") and t.expect("C:\\TEST>")
        log = raw("glos dd if=c:\\test\\board.log of=-")[1]
        checks["log"] = log.startswith(b"=== telnet Board, 20") and "\u2554\u2550\u2550\u2557 BBS".encode() in log \
            and b"\r\nlogin: quit\r\nbye\r\n" in log and b"\x1b" not in log
        if not checks["log"]:
            print("  %s log: %r" % (tag, log[-300:]))
        t.send("ssh board\r")
        checks["not-ssh"] = t.expect("Board is a Telnet session: telnet Board") and t.expect("C:\\TEST>")
        # Raw: a line at a time, shown here.
        t.send("telnet -r 10.0.2.2 %d\r" % plain.port)
        ok = t.expect("name? ", 120)
        t.send("glos\r")
        ok = ok and t.expect("hello glos", 60) and t.expect("name? ")
        t.send("\x03")
        checks["raw"] = ok and t.expect("Connection to 10.0.2.2 closed.") and t.expect("C:\\TEST>") \
            and plain.lines[-1:] == [b"glos"] and plain.raw == b"glos\r\n"
        # Telnet, to a far side that does not echo: a line at a time too, and Telnet's line end.
        n = len(plain.raw)
        t.send("telnet 10.0.2.2 %d\r" % plain.port)
        ok = t.expect("name? ", 120)
        t.send("again\r")
        ok = ok and t.expect("hello again", 60)
        t.send("\x03")
        checks["no-echo"] = ok and t.expect("Connection to 10.0.2.2 closed.") and t.expect("C:\\TEST>") \
            and plain.raw[n:] == b"again\r\n"
        # Nobody there.
        t.send("telnet 10.0.2.2 %d\r" % closed)
        ok = t.expect("Connection refused", 120) and t.expect("C:\\TEST>")
        t.send("echo status %errorlevel%\r")
        checks["refused"] = ok and t.expect("status 255\n")
        t.send("exit\r")
        checks["exit"] = t.end() == 0
        checks["glos-exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    board.close()
    plain.close()
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("sshc-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad)), \
        not bad


def serial_case(profile, card):
    """SERIAL.EXE (apps/ssh/telnetc.c built again; kernel/drv/uart.c's line for an app; API 2.10: NET's SERIAL) at
    an SSH login to GLOS's shell, with the PC's COM2 in the host's hands through Loop A's bridge: the port opened
    by its name (the kernel's line says how); what the far side sends is on the terminal, every key goes down the
    line at once; 4,000 bytes each way arrive whole (typed in one go: the session holds what the program has
    not yet read); the port is one program's at a time (a second serial is told so), COM4 is not there, a frame
    and a speed that are none are refused; a frame of 7E2 set; Ctrl+] ends it and the
    port is DOS's again. A saved session of that kind by its name, with XON and XOFF: an XOFF from the far side
    holds what is typed until its XON, and neither is text; its log. `ssh` and `telnet` given that name say
    whose it is."""
    import socket
    tag = "serial-%s-%s" % (profile, card)
    out = os.path.join(ROOT, "out", "sshc-%s-files" % tag)
    os.makedirs(out, exist_ok=True)
    open(os.path.join(out, "SESSIONS.CFG"), "w").write(
        "[Console]\nkind = serial\nhost = COM2\nspeed = 9600\nframe = 8N1\nflow = xon\nlog = C:\\TEST\\CONSOLE.LOG\n")
    rel = lambda f: os.path.relpath(os.path.join(out, f), ROOT)
    agent = Agent("sshc-" + tag, profile, card, ["--com2", "--file", "build/apps/SERIAL.EXE=/TEST/SERIAL.EXE",
        "--file", "build/apps/TELNET.EXE=/TEST/TELNET.EXE", "--file", "build/apps/SSH.EXE=/TEST/SSH.EXE",
        "--file", "%s=/TEST/SSH/SESSIONS.CFG" % rel("SESSIONS.CFG"),
        "--cmd", "SERSAY HX-START serial", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=1500)
    checks = {"listen": agent.listening()}
    line = None

    def came(n, limit=30):                      # n bytes from the PC's port, or what there was in the time
        got, t0 = b"", time.time()
        line.settimeout(0.5)
        while len(got) < n and time.time() - t0 < limit:
            try:
                d = line.recv(n - len(got))
            except socket.timeout:
                continue
            if not d:
                break
            got += d
        return got

    def raw(cmd):
        p = subprocess.run(agent.opts + ["glos@127.0.0.1", cmd], capture_output=True, timeout=300)
        return p.returncode, p.stdout

    try:
        line = socket.create_connection(("127.0.0.1", cable_port("sshc-" + tag)), timeout=30)
        t = Login(agent)
        checks["login"] = t.expect("C:\\TEST>")
        # The port by its name: both ways, a key at a time.
        t.send("serial COM2 115200\r")
        checks["open"] = t.expect("Connected to COM2 at 115200 8N1. Ctrl+] ends the session.", 120) \
            and "GLOS-UART app com=2 base=2f8 irq=3 baud=115200 bits=8 parity=0 stop=1 flow=0" in agent.log()
        line.sendall(b"router> ")
        ok = t.expect("router> ", 60)
        t.send("sh")
        ok = ok and came(2) == b"sh"            # (nothing waits for a line's end)
        t.send("ow version\r")
        ok = ok and came(11) == b"ow version\r"
        line.sendall(b"show version\r\nIOS 12.0\r\nrouter> ")
        checks["both-ways"] = ok and t.expect("IOS 12.0\n", 60) and t.expect("router> ")
        # 4,000 bytes each way.
        lines = b"".join(b"line %04d of the far side's\r\n" % i for i in range(140))
        line.sendall(lines)
        checks["bulk-in"] = t.expect("line 0139 of the far side's\n", 120) \
            and all(("line %04d of the far side's" % i) in t.text() for i in range(140))
        typed = "".join("typed %03d " % i for i in range(400))
        t.send(typed)
        got = came(len(typed), 120)
        checks["bulk-out"] = got == typed.encode()
        if not checks["bulk-out"]:
            k = next((i for i in range(min(len(got), len(typed))) if got[i] != typed.encode()[i]), min(len(got), len(typed)))
            print("  %s bulk-out: %d of %d bytes, the first other at %d: %r for %r" % (tag, len(got), len(typed), k,
                                                                                    got[k:k + 24], typed[k:k + 24]))
        # One program's at a time; a port that is not there; a frame that is none.
        t2 = Login(agent)
        ok = t2.expect("C:\\TEST>")
        t2.send("serial COM2\r")
        ok = ok and t2.expect("COM2: a serial session is open already", 120) and t2.expect("C:\\TEST>")
        t2.send("echo status %errorlevel%\r")
        ok = ok and t2.expect("status 255\n")
        t2.send("exit\r")
        ok = ok and t2.end() == 0
        t.send("\x1d")
        checks["end"] = t.expect("Connection to COM2 closed.") and t.expect("C:\\TEST>") \
            and bool(re.search(r"GLOS-UART app closed rx=(\d+) tx=(\d+) overruns=0 errors=0 dropped=0", agent.log()))
        t.send("serial COM4\r")
        ok = ok and t.expect("COM4: this PC has no such port", 120) and t.expect("C:\\TEST>")
        t.send("serial COM2 9600 9X1\r")
        ok = ok and t.expect("a frame its bits") and t.expect("C:\\TEST>")
        t.send("serial COM2 20\r")
        checks["refusals"] = ok and t.expect("a speed is 50 to 115200") and t.expect("C:\\TEST>")
        if not checks["refusals"]:
            print("  %s refusals: %r" % (tag, t.text()[-400:]))
        # Another frame.
        t.send("serial COM2 9600 7E2\r")
        checks["frame"] = t.expect("Connected to COM2 at 9600 7E2.", 120) \
            and "GLOS-UART app com=2 base=2f8 irq=3 baud=9600 bits=7 parity=2 stop=2 flow=0" in agent.log()
        t.send("\x1d")
        t.expect("C:\\TEST>")
        # The saved session: XON and XOFF, its log.
        t.send("serial console\r")
        ok = t.expect("Connected to COM2 at 9600 8N1, XON/XOFF.", 120)
        line.sendall(b"login: ")
        ok = ok and t.expect("login: ", 60)
        line.sendall(b"\x13")                   # XOFF: wait
        time.sleep(1.5)
        t.send("held")
        held = came(4, 3)
        line.sendall(b"\x11 and \x11let go\r\n")  # XON (twice: neither is text)
        checks["xon-xoff"] = ok and held == b"" and came(4, 30) == b"held" and t.expect(" and let go\n", 60) \
            and "\x11" not in t.text() and "\x13" not in t.text()
        t.send("\x1d")
        ok = t.expect("Connection to COM2 closed.") and t.expect("C:\\TEST>")
        log = raw("glos dd if=c:\\test\\console.log of=-")[1]
        checks["by-name"] = ok and log.startswith(b"=== serial Console, 20") and b"login:  and let go\r\n" in log
        if not checks["by-name"]:
            print("  %s log: %r" % (tag, log[-200:]))
        t.send("ssh console\r")
        ok = t.expect("Console is a serial session: serial Console") and t.expect("C:\\TEST>")
        t.send("telnet console\r")
        checks["whose"] = ok and t.expect("Console is a serial session: serial Console") and t.expect("C:\\TEST>")
        t.send("exit\r")
        checks["exit"] = t.end() == 0
        checks["sockets"] = "sockets=0" in agent.ssh("glos net")[1]
        checks["glos-exit"] = agent.ssh("glos exit")[0] == 0
    except (subprocess.TimeoutExpired, OSError) as e:
        checks["timeout"] = False
        print("  %s %s" % (tag, type(e).__name__))
    text = agent.wait()
    if line:
        line.close()
    checks["clean"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text and "GLOS-CRASH" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("sshc-" + tag, "PASS" if not bad else "FAIL", "" if not bad else " failed: " + " ".join(bad)), \
        not bad


SSHC_CASES = [("bf6", "g200", "ne2kpci", 16), ("486dx2", "vbe", "ne2k", 8)]


def sshc_case(profile, vcard, card, bits):
    """The SSH and SFTP client (M10 step D, PRD D61; sdk/sshc, apps/ssh: programs since S2c) run in the Terminal app,
    which draws what they and the far side write (apps/term, its xterm screen), against OpenSSH in a container: a new host key asked about and kept; a command's output and its exit status as %ERRORLEVEL%; a login
    by password after a wrong one; a session with a pty: vi editing a file (read back in the container) and top's
    screen; a changed host key refused; SFTP put and get of 1 MB (SHA-256 on both sides) and ls; ssh-keygen's key
    read by OpenSSH's ssh-keygen. Then the Terminal started on a saved session (TERM -session NAME; SESSIONS.CFG
    beside the key): its first tab has the session's look (the large text: fewer columns and rows) and logs in
    by the session's name: the command typed into its shell is SSH.EXE by its whole path (the tab's shell is at
    A:\\, and the programs' folder is not on the suite's PATH) and the name."""
    import hashlib
    import threading
    tag = "%s-%s" % (profile, vcard)
    out = os.path.join(ROOT, "out", "sshc-%s-files" % tag)
    os.makedirs(out, exist_ok=True)
    srv = SshdContainer(tag, out)
    p1, p2 = srv.ports
    open(os.path.join(out, "KNOWNHST.TXT"), "w").write("[10.0.2.2]:%d ssh-ed25519 %s\n" % (p2, srv.pub("other")))
    mb = bytes((i * 2654435761 >> 13) & 255 for i in range(1 << 20))
    open(os.path.join(out, "MB.BIN"), "wb").write(mb)
    open(os.path.join(out, "SESSIONS.CFG"), "w").write(
        "[Box]\nhost = 10.0.2.2\nport = %d\nuser = glos\ncolours = 3\nfont = 3\nlines = 200\n" % p1)
    rel = lambda f: os.path.relpath(os.path.join(out, f), ROOT)
    agent = Agent("sshc-" + tag, profile, card, ["--card", vcard, "--file", "build/apps/TERM.EXE=/TEST/TERM.EXE",
        "--file", "%s=/TEST/SSH/SESSIONS.CFG" % rel("SESSIONS.CFG"),
        "--file", "sdk/gui/fonts/FONTS.DAT=/TEST/FONTS.DAT",        # (the session's large text)
        "--file", "build/apps/SSH.EXE=/TEST/SSH.EXE", "--file", "build/apps/SFTP.EXE=/TEST/SFTP.EXE",
        "--file", "build/apps/SSHKEY.EXE=/TEST/SSHKEY.EXE",
        "--file", "%s=/TEST/SSH/ID_ED25" % rel("sshd/client"), "--file", "%s=/TEST/SSH/KNOWNHST.TXT" % rel("KNOWNHST.TXT"),
        "--file", "%s=/TEST/MB.BIN" % rel("MB.BIN"),
        "--cmd", "SERSAY HX-START sshc", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "VMODE", "--cmd", "SERSAY HX-DONE 0"],
        timeout=3600)
    checks, notes, lines = {"listen": agent.listening()}, [], []

    def reader(p):
        for raw in iter(p.stdout.readline, b""):
            lines.append(raw.decode("latin-1").rstrip("\r\n"))

    def until(text, limit=120, start=0):
        t0 = time.time()
        while time.time() - t0 < limit:
            for i in range(start, len(lines)):
                if lines[i].startswith(text):
                    return i + 1
            time.sleep(0.3)
        notes.append("waited %ds for %r" % (limit, text))
        return 0

    def typed(text):
        agent.ssh("glos type " + text)

    def fetch(path, dst):
        f = subprocess.run(["scp", "-P", str(agent.port), "-i", agent.key, "-o", "IdentitiesOnly=yes", "-o",
                            "BatchMode=yes", "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                            "-o", "LogLevel=ERROR", "glos@127.0.0.1:/" + path[0] + path[2:].replace("\\", "/"), dst],
                           capture_output=True, timeout=120)
        return open(dst, "rb").read() if f.returncode == 0 else None

    term = None
    try:
        checks["on"] = agent.ssh("glos display on 640x480x%d" % bits)[0] == 0
        t0 = time.time()
        while time.time() - t0 < 60 and (" 640x480x%d " % bits) not in agent.ssh("glos display")[1]:
            time.sleep(0.5)
        term = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\TERM.EXE -log"], stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT)
        threading.Thread(target=reader, args=(term,), daemon=True).start()
        time.sleep(8)
        # (The Terminal is a terminal alone since S2c: SSH.EXE and SFTP.EXE are programs the shell runs at it,
        # and what they do is seen on its screen, which -log writes out whenever it has been still a moment.)
        prompt = "C:\\TEST>"
        has = lambda t: (lambda rows: any(t in r for r in rows))
        line = lambda t: (lambda rows: any(r == t for r in rows))
        last = lambda t: (lambda rows: [r for r in rows if r.strip()][-1:] == [t])
        both = lambda a, b: (lambda rows: a(rows) and b(rows))

        def screen(pred, limit=120, start=0):
            """A dump of the Terminal's screen after line `start` that pred accepts (its rows): the line after it."""
            t0 = time.time()
            while time.time() - t0 < limit:
                at = start
                while True:
                    a = next((i for i in range(at, len(lines)) if lines[i].startswith("VT-SCREEN")), -1)
                    b = next((i for i in range(a + 1, len(lines)) if lines[i] == "VT-END"), -1) if a >= 0 else -1
                    if b < 0:
                        break
                    if pred([l[4:] for l in lines[a + 1:b] if l.startswith("VT| ")]):
                        return b + 1
                    at = b + 1
                time.sleep(0.3)
            notes.append("waited %ds for a screen (after line %d): %r" % (limit, start, lines[-6:]))
            return 0

        typed("c:\\n")                           # (the Terminal starts at the boot drive's root: A: in Loop A)
        typed("cd \\\\test\\n")
        k = screen(last(prompt))
        # a new host key: asked about, kept; a command's output
        typed("ssh -p %d glos@10.0.2.2 echo hello-over-ssh\\n" % p1)
        k = screen(has("(yes/no)?"), start=k)
        checks["ask-host"] = bool(k) and any("SHA256:" in l for l in lines)
        typed("yes\\n")
        k = screen(both(line("hello-over-ssh"), last(prompt)), start=k)
        checks["command"] = bool(k)
        # its exit status
        typed("ssh -p %d glos@10.0.2.2 exit 7 || echo status %%errorlevel%%\\n" % p1)
        k = screen(both(line("status 7"), last(prompt)), start=k)
        checks["status"] = bool(k)
        # by password: a wrong one, then the right one (no key: -i a file that isn't there)
        typed("ssh -p %d -i C:\\\\TEST\\\\NOKEY glos@10.0.2.2 echo by-password\\n" % p1)
        k = screen(lambda rows: sum("password:" in r for r in rows) == 1, start=k)
        typed("wrong-password\\n")
        k2 = screen(lambda rows: sum("password:" in r for r in rows) == 2, start=k)
        checks["wrong-password"] = bool(k2)
        typed(SshdContainer.PASSWORD + "\\n")
        k = screen(both(line("by-password"), last(prompt)), start=k2 or k)
        checks["password"] = bool(k) and not any("wrong-password" in l or SshdContainer.PASSWORD in l for l in lines)
        # a session with a pty: vi, then top, drawn by the Terminal's screen
        typed("ssh -p %d glos@10.0.2.2\\n" % p1)
        k = screen(lambda rows: [r for r in rows if r.strip()][-1:] and [r for r in rows if r.strip()][-1].endswith("$"),
                   start=k)
        checks["logged-in"] = bool(k)
        typed("vi notes.txt\\n")
        time.sleep(4)
        typed("ihello from GLOS vi")
        agent.ssh("glos key " + gui_key_list(["esc"]))
        time.sleep(1)
        typed(":wq\\n")
        time.sleep(3)
        typed("top -d 3\\n")
        k3 = screen(lambda rows: any(r.startswith("top - ") for r in rows) and any(r.startswith("Tasks:") for r in rows),
                    60, start=k)
        checks["top"] = bool(k3)
        typed("q")
        time.sleep(2)
        typed("exit\\n")
        k = screen(both(has("Connection to 10.0.2.2 closed."), last(prompt)), start=k3 or k)
        checks["session"] = bool(k)
        got = srv.run("cat notes.txt")
        checks["vi"] = got == "hello from GLOS vi\n"
        if not checks["vi"]:
            notes.append("notes.txt: %r" % got)
        # a changed host key: refused
        typed("ssh -p %d glos@10.0.2.2 echo nope || echo refused %%errorlevel%%\\n" % p2)
        k = screen(both(line("refused 255"), last(prompt)), start=k)
        checks["changed-key"] = bool(k)
        # SFTP: 1 MB up and down, ls
        typed("sftp -P %d glos@10.0.2.2\\n" % p1)
        k = screen(last("sftp>"), start=k)
        checks["sftp"] = bool(k)
        t0 = time.time()
        typed("put C:\\\\TEST\\\\MB.BIN mb.bin\\n")
        k = screen(last("sftp>"), 300, start=k)
        up = time.time() - t0
        t0 = time.time()
        typed("get mb.bin C:\\\\TEST\\\\MB2.BIN\\n")
        k = screen(last("sftp>"), 300, start=k)
        down = time.time() - t0
        notes.append("sftp: 1 MB up %.1fs, down %.1fs" % (up, down))
        typed("ls -l\\n")
        k = screen(both(has("mb.bin"), last("sftp>")), start=k)
        typed("exit\\n")
        k = screen(last(prompt), start=k)
        checks["sftp-up"] = srv.run("sha256sum mb.bin").split()[:1] == [hashlib.sha256(mb).hexdigest()]
        got = fetch("C:\\TEST\\MB2.BIN", os.path.join(out, "MB2.BIN"))
        checks["sftp-down"] = got == mb
        # SSHKEY: a key OpenSSH reads
        typed("sshkey -f C:\\\\TEST\\\\NEWKEY -C made-in-glos\\n")
        k = screen(both(has("Your public key has been saved"), last(prompt)), start=k)
        sk = fetch("C:\\TEST\\NEWKEY", os.path.join(out, "NEWKEY"))
        pk = fetch("C:\\TEST\\NEWKEY.PUB", os.path.join(out, "NEWKEY.PUB"))
        if sk and pk:
            os.chmod(os.path.join(out, "NEWKEY"), 0o600)
            y = subprocess.run(["ssh-keygen", "-y", "-f", os.path.join(out, "NEWKEY")], capture_output=True,
                               text=True).stdout.split()[:2]
            checks["keygen"] = y == pk.decode("latin-1").split()[:2] and y[0] == "ssh-ed25519"
        else:
            checks["keygen"] = False
        typed("exit\\n")
        term.wait(timeout=120)
        time.sleep(1)
        # The Terminal started on a saved session: the tab's look, and the login by the session's name.
        mark = len(lines)
        term = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\TERM.EXE -log -session box"],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        threading.Thread(target=reader, args=(term,), daemon=True).start()
        k = screen(lambda rows: [r for r in rows if r.strip()][-1:] and [r for r in rows if r.strip()][-1].endswith("$"),
                   180, start=mark)
        size = [re.match(r"TERM size (\d+)x(\d+)$", l) for l in lines[mark:]]
        size = [(int(m.group(1)), int(m.group(2))) for m in size if m]
        checks["by-session"] = bool(k) and "TERM connect Box" in lines[mark:] \
            and any(l.startswith("VT| ") and "\\TEST\\SSH.EXE Box" in l for l in lines[mark:])
        checks["session-look"] = bool(size) and 20 <= size[0][0] < 80 and 3 <= size[0][1] < 25
        if not checks["session-look"]:
            notes.append("the session's tab: %r" % size)
        pic = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=120)
        open(os.path.join(out, "session.png"), "wb").write(pic.stdout)      # (its colours, for whoever looks)
        typed("exit\\n")
        k = screen(has("Connection to 10.0.2.2 closed."), start=k)
        typed("exit\\n")
        term.wait(timeout=120)
        time.sleep(1)
        checks["session-end"] = bool(k) and "TERM end" in lines[mark:]
        text = "\n".join(lines)
        open(os.path.join(out, "term.log"), "w").write(text + "\n")    # (what the Terminal said, for a failure's reader)
        for want in ("TERM| hello-over-ssh", "TERM| status 7", "TERM| by-password", "TERM| sftp> ls -l"):
            if want not in lines:
                checks["log"] = False
                notes.append("no line %r" % want)
        checks.setdefault("log", True)
        checks["refused-said"] = "REMOTE HOST IDENTIFICATION HAS CHANGED" in text
        checks["sockets"] = "sockets=0" in agent.ssh("glos net")[1]
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
        if term:
            term.kill()
    log = agent.wait()
    srv.close()
    open(os.path.join(out, "term.out"), "w").write("\n".join(lines) + "\n")
    checks["no-panic"] = "GLOS-PANIC" not in log and "GLOS-WARN" not in log
    for n in notes:
        print("    sshc-%s %s" % (tag, n))
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("sshc-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


class RepoServer:
    """HTTPS on 127.0.0.1 (the guest's 10.0.2.2) with one certificate, serving the files of `root` (which the
    suite changes between requests: one repository, then another)."""

    def __init__(self, pki, cert, root):
        import http.server
        import ssl
        import threading
        server = self
        self.root = root

        class Handler(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, *a):
                pass

            def do_GET(self):
                f = os.path.join(server.root, os.path.basename(self.path))
                if os.path.isfile(f):
                    data = open(f, "rb").read()
                    self.send_response(200)
                    self.send_header("Content-Length", str(len(data)))
                    self.end_headers()
                    self.wfile.write(data)
                else:
                    self.send_response(404)
                    self.send_header("Content-Length", "0")
                    self.end_headers()
                self.close_connection = True

        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.minimum_version = ssl.TLSVersion.TLSv1_2
        ctx.load_cert_chain(os.path.join(pki, cert + ".pem"), os.path.join(pki, cert + ".key"))
        self.httpd = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.httpd.socket = ctx.wrap_socket(self.httpd.socket, server_side=True)
        self.port = self.httpd.server_address[1]
        threading.Thread(target=self.httpd.serve_forever, daemon=True).start()

    def close(self):
        self.httpd.shutdown()


PKG_CASES = [("bf6", "g200", "ne2kpci"), ("486dx2", "vbe", "ne2k")]
PKG_CFG = ("; GLOS.CFG for the pkg suite: a package's profile goes in and comes out again\r\n[time]\r\nsntp = off\r\n\r\n"
           "[program PKG.EXE]\r\nenv = DOSDIR=C:\\FDTEST\r\n")


def pkg_repos(out):
    """Four repositories made with tools/pkg and the suite's test key: NOTES 1.0; NOTES 1.0 and 1.1; 1.0 with its
    zip changed after signing; 1.0 with its index changed after signing."""
    import shutil
    tool = [sys.executable, os.path.join(ROOT, "tools", "pkg", "pkg.py")]
    key = os.path.join(out, "TEST")
    if not os.path.exists(key):
        subprocess.run(tool + ["keygen", key, "glos-loopa-test"], check=True, stdout=subprocess.DEVNULL)
    def make(version, readme, extra=None, title="Notes"):
        src = os.path.join(out, "src-" + version)
        shutil.rmtree(src, ignore_errors=True)
        os.makedirs(os.path.join(src, "DOC"))
        open(os.path.join(src, "GLOSPKG.INI"), "w").write(
            "[package]\nname = NOTES\nversion = %s\nsummary = A test package\n\n[program NOTES.EXE]\ntitle = %s\n"
            "menu = 1\n" % (version, title))
        shutil.copy(os.path.join(ROOT, "build", "ow", "dos", "CLOCKCHK.EXE"), os.path.join(src, "NOTES.EXE"))
        open(os.path.join(src, "README.TXT"), "wb").write(readme)
        open(os.path.join(src, "DOC", "NOTES.TXT"), "wb").write(b"the notes' notes\r\n" * 50)
        if extra:
            open(os.path.join(src, extra), "wb").write(b"new in 1.1\r\n")
        zf = os.path.join(out, "NOTES-%s.ZIP" % version.replace(".", ""))
        subprocess.run(tool + ["make", src, zf], check=True, stdout=subprocess.DEVNULL)
        return zf
    z10 = make("1.0", b"version one\r\n")
    z11 = make("1.1", b"version one point one\r\n", "NEW.TXT", "Notes 1.1")
    repos = {}
    for name, zips in (("one", [z10]), ("two", [z10, z11]), ("tampered", [z10]), ("badsig", [z10])):
        d = os.path.join(out, "repo-" + name)
        shutil.rmtree(d, ignore_errors=True)
        os.makedirs(d)
        for z in zips:
            shutil.copy(z, d)
        subprocess.run(tool + ["index", d, key], check=True, stdout=subprocess.DEVNULL)
        repos[name] = d
    z = os.path.join(repos["tampered"], os.path.basename(z10))
    data = bytearray(open(z, "rb").read())
    data[len(data) // 2] ^= 0x55
    open(z, "wb").write(bytes(data))
    t = os.path.join(repos["badsig"], "INDEX.TXT")
    open(t, "ab").write(b"EVIL\t9.9\t1\t00\tEVIL.ZIP\tnot signed\n")
    return key + ".PUB", repos


def pkg_case(profile, vcard, card):
    """Packages (M10 step E, PRD D58; apps/pkg, tools/pkg). The gate: a signed package installs and uninstalls
    cleanly. A source on the host over HTTPS (the test CA), signed with the suite's test key: NOTES listed and
    installed (its files byte for byte, its profile in GLOS.CFG with a launcher entry, its list); upgraded to 1.1
    (files changed, added; the profile's title); removed (the files and folders gone, GLOS.CFG byte for byte as it
    was, the list gone). Refused: a zip changed after signing, an index changed after signing. With the internet,
    a FreeDOS source listed and one of its packages installed and removed (DOSDIR from PKG's profile), and PKG's
    default sources read: the owner's on GitHub signed by the key GLOS ships (tools/pkg/GLOS.PUB). Then PKG's
    window: NOTES chosen, installed with Alt+I, removed with Alt+R."""
    tag = "%s-%s" % (profile, card)
    out = os.path.join(ROOT, "out", "pkg-%s-files" % tag)
    os.makedirs(out, exist_ok=True)
    pki = os.path.join(out, "pki")
    test_pki(pki)
    certs = os.path.join(out, "CERTS.DAT")
    subprocess.run([os.path.join(ROOT, "build", "host", "mkcerts"), certs,
                    os.path.join(os.environ.get("MGA_CACHE", os.path.expanduser("~/.cache/mga-glide")), "dl",
                                 "cacert-2026-09-25.pem"), os.path.join(pki, "ca.pem")], check=True,
                   stdout=subprocess.DEVNULL)
    pub, repos = pkg_repos(out)
    srv = RepoServer(pki, "good", repos["one"])
    internet = subprocess.run(["getent", "hosts", "www.ibiblio.org"], capture_output=True).returncode == 0
    open(os.path.join(out, "SOURCES.TXT"), "w").write(
        "glos https://test.glos:%d/\r\n" % srv.port
        + ("freedos https://www.ibiblio.org/pub/micro/pc-stuff/freedos/files/repositories/1.4/base/\r\n"
           if internet else ""))
    open(os.path.join(out, "GLOS.CFG"), "w").write(PKG_CFG)
    rel = lambda f: os.path.relpath(f, ROOT)
    agent = Agent("pkg-" + tag, profile, card, ["--card", vcard,
        "--file", "%s=/TEST/GLOS.CFG" % rel(os.path.join(out, "GLOS.CFG")),
        "--file", "build/apps/PKG.EXE=/TEST/PKG.EXE", "--file", "%s=/TEST/CERTS.DAT" % rel(certs),
        "--file", "%s=/TEST/KEYS/PKG/TEST.PUB" % rel(pub), "--file", "build/glos/KEYS/PKG/GLOS.PUB=/TEST/KEYS/PKG/GLOS.PUB",
        "--file", "%s=/TEST/PKG/SOURCES.TXT" % rel(os.path.join(out, "SOURCES.TXT")),
        "--cmd", "SERSAY HX-START pkg", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-DONE 0"], timeout=3600)
    checks, notes = {"listen": agent.listening()}, []

    def pkg(args, timeout=600):
        rc, o, e = agent.ssh("C:\\TEST\\PKG.EXE --resolve test.glos:10.0.2.2 " + args, timeout=timeout)
        o = (o + e).replace("\r", "")
        open(os.path.join(out, "pkg.log"), "a").write("> PKG %s (rc %d)\n%s\n" % (args, rc, o))
        return rc, o

    def fetch(path):
        dst = os.path.join(out, "got")
        if os.path.exists(dst):
            os.remove(dst)
        f = subprocess.run(["scp", "-P", str(agent.port), "-i", agent.key, "-o", "IdentitiesOnly=yes", "-o",
                            "BatchMode=yes", "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                            "-o", "LogLevel=ERROR", "glos@127.0.0.1:/" + path[0] + path[2:].replace("\\", "/"), dst],
                           capture_output=True, timeout=120)
        return open(dst, "rb").read() if f.returncode == 0 else None

    def exists(path):
        return "THERE" in agent.ssh("IF EXIST %s ECHO THERE" % path)[1]

    def put(src_path, path):
        return subprocess.run(["scp", "-P", str(agent.port), "-i", agent.key, "-o", "IdentitiesOnly=yes", "-o",
                               "BatchMode=yes", "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                               "-o", "LogLevel=ERROR", src_path, "glos@127.0.0.1:/" + path[0] + path[2:].replace("\\", "/")],
                              capture_output=True, timeout=120).returncode == 0

    def src(version, f):
        return open(os.path.join(out, "src-" + version, f), "rb").read()

    try:
        t0 = time.time()                        # (GLOS.CFG read: its first copy, to compare at the end)
        while time.time() - t0 < 60 and not agent.ssh("glos config")[1].startswith("config loaded"):
            time.sleep(0.5)
        agent.ssh("glos time set " + time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()))
        before = fetch("C:\\TEST\\GLOS.CFG")
        rc, o = pkg("LIST")
        checks["list"] = rc == 0 and re.search(r"^PKG NOTES +1\.0 ", o, re.M) is not None
        rc, o = pkg("INSTALL NOTES")
        checks["install"] = rc == 0 and "PKG installed NOTES 1.0 in C:\\APPS\\NOTES: 3 files (signed)" in o
        checks["files"] = fetch("C:\\APPS\\NOTES\\README.TXT") == src("1.0", "README.TXT") and \
            fetch("C:\\APPS\\NOTES\\NOTES.EXE") == src("1.0", "NOTES.EXE") and \
            fetch("C:\\APPS\\NOTES\\DOC\\NOTES.TXT") == src("1.0", os.path.join("DOC", "NOTES.TXT"))
        checks["profile"] = agent.ssh("glos config get program:NOTES.EXE title")[1].strip() == "Notes" and \
            agent.ssh("glos config get program:NOTES.EXE menu")[1].strip() == "1"
        checks["runs"] = "CLOCK dos=" in agent.ssh("C:\\APPS\\NOTES\\NOTES.EXE")[1]
        rc, o = pkg("LIST -I")
        checks["installed"] = "PKG installed NOTES    1.0" in o
        rc, o = pkg("INSTALL NOTES")
        checks["again-refused"] = rc == 1 and "installed already" in o
        srv.root = repos["two"]
        rc, o = pkg("UPGRADE")
        checks["upgrade"] = rc == 0 and "upgrading NOTES 1.0 to 1.1" in o and "PKG installed NOTES 1.1" in o
        checks["upgraded"] = fetch("C:\\APPS\\NOTES\\README.TXT") == src("1.1", "README.TXT") and \
            fetch("C:\\APPS\\NOTES\\NEW.TXT") == src("1.1", "NEW.TXT") and \
            agent.ssh("glos config get program:NOTES.EXE title")[1].strip() == "Notes 1.1"
        rc, o = pkg("REMOVE NOTES")
        checks["remove"] = rc == 0 and "PKG removed NOTES" in o
        checks["gone"] = not exists("C:\\APPS\\NOTES\\NUL") and not exists("C:\\APPS\\NUL") and \
            not exists("C:\\TEST\\PKG\\NOTES.LST")
        t0 = time.time()                        # (the kernel writes GLOS.CFG soon after a change)
        after = None
        while time.time() - t0 < 30 and after != before:
            time.sleep(1)
            after = fetch("C:\\TEST\\GLOS.CFG")
        checks["cfg-as-before"] = before is not None and after == before
        if not checks["cfg-as-before"]:
            notes.append("GLOS.CFG after: %r" % after)
        # A local package (phase B step 13): a zip put on the PC and installed from the file: said to be local
        # in what PKG prints and in its list; not upgraded from a source that has a newer one; removed as any.
        readme = "C:\\APPS\\NOTES\\README.TXT"
        checks["local-put"] = put(os.path.join(out, "NOTES-10.ZIP"), "C:\\TEST\\MYNOTES.ZIP")
        rc, o = pkg("INSTALL C:\\TEST\\MYNOTES.ZIP")
        checks["local-install"] = rc == 0 and \
            "PKG installed NOTES 1.0 in C:\\APPS\\NOTES: 3 files (local: from a file on this PC, not signed)" in o
        checks["local-files"] = fetch(readme) == src("1.0", "README.TXT") and \
            agent.ssh("glos config get program:NOTES.EXE title")[1].strip() == "Notes"
        checks["local-listed"] = "PKG installed NOTES    1.0 (local)" in pkg("LIST -I")[1]
        lst = fetch("C:\\TEST\\PKG\\NOTES.LST")
        checks["local-list"] = lst is not None and b"source local C:\\TEST\\MYNOTES.ZIP" in lst
        rc, o = pkg("UPGRADE")
        checks["local-kept"] = "NOTES is a local package: not upgraded from a source" in o and \
            fetch(readme) == src("1.0", "README.TXT")
        rc, o = pkg("INSTALL C:\\TEST\\MYNOTES.ZIP")
        checks["local-again"] = rc == 1 and "installed already (PKG REMOVE it first)" in o
        rc, o = pkg("INSTALL C:\\TEST\\NOSUCH.ZIP")
        rc2, o2 = pkg("INSTALL C:\\TEST\\PKG.EXE")
        checks["local-refused"] = rc == 1 and "no such file" in o and rc2 == 1 and "PKG installed" not in o2
        rc, o = pkg("REMOVE NOTES")
        checks["local-remove"] = rc == 0 and "PKG removed NOTES" in o and not exists("C:\\APPS\\NUL") and \
            not exists("C:\\TEST\\PKG\\NOTES.LST")
        agent.ssh("DEL C:\\TEST\\MYNOTES.ZIP")
        t0, after = time.time(), None
        while time.time() - t0 < 30 and after != before:
            time.sleep(1)
            after = fetch("C:\\TEST\\GLOS.CFG")
        checks["local-cfg-as-before"] = before is not None and after == before
        srv.root = repos["tampered"]
        rc, o = pkg("INSTALL NOTES")
        checks["tampered"] = rc == 1 and "isn't the signed index's: refused" in o and not exists("C:\\APPS\\NUL")
        srv.root = repos["badsig"]
        rc, o = pkg("INSTALL NOTES")
        checks["bad-signature"] = rc == 1 and "isn't signed by a key" in o and "no source has NOTES" in o
        if internet:
            rc, o = pkg("LIST", timeout=900)
            checks["freedos-list"] = re.search(r"^PKG CHOICE .*\(FreeDOS\)$", o, re.M) is not None
            rc, o = pkg("INSTALL CHOICE", timeout=900)
            checks["freedos-install"] = rc == 0 and "in C:\\FDTEST" in o and "unsigned" in o and \
                exists("C:\\FDTEST\\BIN\\CHOICE.EXE") and not exists("C:\\FDTEST\\SOURCE\\NUL")
            rc, o = pkg("REMOVE CHOICE")
            checks["freedos-remove"] = rc == 0 and not exists("C:\\FDTEST\\NUL")
            # The owner's source on GitHub (D58): PKG's own default sources, its index signed by the key GLOS ships.
            agent.ssh("DEL C:\\TEST\\PKG\\SOURCES.TXT")
            rc, o = pkg("SOURCES", timeout=900)
            checks["github-signed"] = rc == 0 and re.search(
                r"^PKG source glos https://raw\.githubusercontent\.com/ranulphus/glos-packages/main/ signed by GLOS packages$",
                o, re.M) is not None
            checks["sources-back"] = put(os.path.join(out, "SOURCES.TXT"), "C:\\TEST\\PKG\\SOURCES.TXT")
        else:
            notes.append("no internet: the FreeDOS source not asked")
        # the window: NOTES chosen (the signed source's rows come first), installed, removed
        srv.root = repos["one"]
        agent.ssh("glos display on 640x480x16")
        t0 = time.time()
        while time.time() - t0 < 60 and " 640x480x16 " not in agent.ssh("glos display")[1]:
            time.sleep(0.5)
        g = GuiDriver(agent, out, 16, False, "C:\\TEST\\")
        win = subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\PKG.EXE --resolve test.glos:10.0.2.2"],
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        checks["window"] = bool(g.until(lambda d: g.window("Packages", d) is not None, 120))
        time.sleep(20 if internet else 8)       # (the sources read)
        agent.ssh("glos key " + gui_key_list(["down", "home"]))
        agent.ssh("glos key " + gui_key_list(["alt+i"]))
        t0 = time.time()
        while time.time() - t0 < 120 and not exists("C:\\APPS\\NOTES\\README.TXT"):
            time.sleep(2)
        checks["window-install"] = exists("C:\\APPS\\NOTES\\README.TXT")
        agent.ssh("glos key " + gui_key_list(["alt+r"]))
        t0 = time.time()
        while time.time() - t0 < 60 and exists("C:\\APPS\\NUL"):
            time.sleep(2)
        checks["window-remove"] = not exists("C:\\APPS\\NUL")
        agent.ssh("glos key " + gui_key_list(["alt+f4"]))
        try:
            o, _ = win.communicate(timeout=60)
            checks["window-end"] = b"PKG end" in o
            open(os.path.join(out, "window.out"), "wb").write(o)
        except subprocess.TimeoutExpired:
            win.kill()
            checks["window-end"] = False
        checks["sockets"] = "sockets=0" in agent.ssh("glos net")[1]
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    srv.close()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    for n in notes:
        print("    pkg-%s %s" % (tag, n))
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("pkg-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


VNC_CASES = [("bf6", "g200", "ne2kpci", 16), ("bf6", "g400", "ne2kpci", 32), ("bf6", "vbe", "ne2kpci", 8)]


def vnc_case(profile, vcard, card, bits):
    """VNC and capture (M10 step F; kernel/wm/vnc.c, glos rec, tools/rec.py). The gates: a stock VNC client
    (vncdotool, pinned: tests/vnc) views and drives the desktop through an SSH tunnel (ssh -L to 127.0.0.1:5900),
    and a capture's frames are identical to glos shot. Its screen equal to glos shot's (with a second viewer held
    on, so that the task bar's mark is the same in both); text typed into Notepad through it and saved, read back;
    Notepad's close box pressed through it, the window gone; the screen equal again. At 16 bits, glos rec runs
    meanwhile: each glos shot taken during it is one of its frames, byte for byte."""
    import socket
    import threading
    tag = "%s-%s-%d" % (profile, vcard, bits)
    out = os.path.join(ROOT, "out", "vnc-%s-files" % tag)
    os.makedirs(out, exist_ok=True)
    for f in os.listdir(out):
        if f.endswith(".png"):
            os.remove(os.path.join(out, f))
    open(os.path.join(out, "GLOS.CFG"), "w").write("; GLOS.CFG for the vnc suite\r\n[vnc]\r\nenable = on\r\n")
    agent = Agent("vnc-" + tag, profile, card, ["--card", vcard,
        "--file", "%s=/TEST/GLOS.CFG" % os.path.relpath(os.path.join(out, "GLOS.CFG"), ROOT),
        "--file", "build/apps/NOTEPAD.EXE=/TEST/NOTEPAD.EXE",
        "--cmd", "SERSAY HX-START vnc", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "VMODE", "--cmd", "SERSAY HX-DONE 0"],
        timeout=3600)
    checks, notes, procs = {"listen": agent.listening()}, [], []
    hold = "glos-vnc-hold-" + tag
    g = GuiDriver(agent, out, bits, False, "C:\\TEST\\")

    def vncdo(*args, timeout=180):
        r = subprocess.run(["docker", "run", "--rm", "--network", "host", "-v", out + ":/out", "glos-vnc:m10",
                            "timeout", str(timeout), "vncdo", "-s", "127.0.0.1::%d" % port] + list(args),
                           capture_output=True, text=True, timeout=timeout + 60)
        if r.returncode:
            notes.append("vncdo %s: %d %s" % (" ".join(args), r.returncode, (r.stdout + r.stderr)[-200:]))
        return r.returncode == 0

    def shot():
        for _ in range(20):                     # (glos rec's capture may have the screen a moment)
            data = subprocess.run(agent.opts + ["glos@127.0.0.1", "glos shot"], capture_output=True, timeout=180).stdout
            if data[:8] == b"\x89PNG\r\n\x1a\n":
                return data
            time.sleep(0.5)
        return b""

    def same(name):
        from PIL import Image
        for _ in range(3):                      # (a shot either side of the capture: the clock may turn between)
            before = shot()
            if not vncdo("capture", "/out/%s.png" % name):
                return False
            data = shot()
            if data == before:
                break
        open(os.path.join(out, "%s-shot.png" % name), "wb").write(data)
        a = png_rgb(data)
        try:
            v = Image.open(os.path.join(out, "%s.png" % name)).convert("RGB")
        except OSError:
            return False
        if not a or (a[0], a[1]) != v.size:
            notes.append("%s: sizes %s %s" % (name, a and (a[0], a[1]), v.size))
            return False
        vb = v.tobytes()
        diff = sum(1 for i in range(0, len(a[2]), 3) if a[2][i:i + 3] != vb[i:i + 3])
        if diff:
            notes.append("%s: %d pixels differ" % (name, diff))
        return diff == 0

    try:
        subprocess.run(["docker", "build", "-q", "-t", "glos-vnc:m10", os.path.join(ROOT, "tests", "vnc")], check=True,
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        checks["on"] = agent.ssh("glos display on 640x480x%d" % bits)[0] == 0
        t0 = time.time()
        while time.time() - t0 < 60 and (" 640x480x%d " % bits) not in agent.ssh("glos display")[1]:
            time.sleep(0.5)
        t = socket.socket()
        t.bind(("127.0.0.1", 0))
        port = t.getsockname()[1]
        t.close()
        tunnel = subprocess.Popen(agent.opts + ["-N", "-L", "%d:127.0.0.1:5900" % port, "glos@127.0.0.1"])
        procs.append(tunnel)
        t0 = time.time()
        while time.time() - t0 < 30:
            try:
                socket.create_connection(("127.0.0.1", port), timeout=2).close()
                break
            except OSError:
                time.sleep(0.5)
        subprocess.run(["docker", "rm", "-f", hold], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        subprocess.run(["docker", "run", "-d", "--rm", "--name", hold, "--network", "host", "glos-vnc:m10", "vncdo",
                        "-s", "127.0.0.1::%d" % port, "pause", "1200"], check=True, stdout=subprocess.DEVNULL)
        t0 = time.time()
        while time.time() - t0 < 60 and "GLOS-VNC init" not in agent.log():
            time.sleep(0.5)
        time.sleep(3)
        rec = None
        if bits == 16:                          # glos rec meanwhile, into rec/ (tools/rec.py)
            recout = os.path.join(out, "rec")
            rec = subprocess.Popen("%s | %s %s %s" % (" ".join(agent.opts + ["glos@127.0.0.1", "'glos rec --fps 5 --seconds 120'"]),
                                                    sys.executable, os.path.join(ROOT, "tools", "rec.py"), recout),
                                   shell=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            time.sleep(3)
        checks["desk-same"] = same("desk")
        procs.append(subprocess.Popen(agent.opts + ["glos@127.0.0.1", "C:\\TEST\\NOTEPAD.EXE C:\\TEST\\VNC.TXT"],
                                      stdout=subprocess.PIPE, stderr=subprocess.STDOUT))
        d = g.until(lambda d: any("Notepad" in w["title"] and w["shown"] for w in d["win"]), 90)
        time.sleep(3)
        checks["notepad-same"] = same("notepad")
        vncdo("type", "hello from vnc")
        vncdo("key", "ctrl-s")
        t0 = time.time()
        got = None
        while time.time() - t0 < 60 and got != b"hello from vnc":
            time.sleep(2)
            r = subprocess.run(["scp", "-P", str(agent.port), "-i", agent.key, "-o", "IdentitiesOnly=yes", "-o",
                                "BatchMode=yes", "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                                "-o", "LogLevel=ERROR", "glos@127.0.0.1:/C/TEST/VNC.TXT", os.path.join(out, "VNC.TXT")],
                               capture_output=True, timeout=120)
            got = open(os.path.join(out, "VNC.TXT"), "rb").read() if r.returncode == 0 else None
        checks["keys"] = got == b"hello from vnc"
        if not checks["keys"]:
            notes.append("VNC.TXT: %r" % got)
        time.sleep(2)
        checks["typed-same"] = same("typed")
        w, t0 = None, time.time()               # (looked for until it is there: this case holds two of the server's
        while not w and time.time() - t0 < 20:  # four connections, rec's and Notepad's, and a look made right after
            w = next((w for w in g.desk()["win"] if "Notepad" in w["title"] and w["shown"]), None)     # another
            if not w:                           # command is refused now and then: "button" failed so, 2026-11-18)
                time.sleep(1)
        if w:                                   # the close box: the title bar's right end
            vncdo("move", str(w["x"] + w["w"] - 9), str(w["y"] - 10), "click", "1")
        checks["button"] = bool(w) and bool(g.until(lambda d: not any("Notepad" in x["title"] and x["shown"]
                                                                       for x in d["win"]), 60))
        time.sleep(3)
        checks["after-same"] = same("after")
        if rec:
            o, _ = rec.communicate(timeout=300)
            frames = {}
            for f in sorted(os.listdir(recout)) if os.path.isdir(recout) else []:
                if f.endswith(".png"):
                    frames[open(os.path.join(recout, f), "rb").read()] = f
            shots = [open(os.path.join(out, n + "-shot.png"), "rb").read() for n in ("desk", "notepad", "typed", "after")]
            found = [frames.get(x) for x in shots]
            checks["rec-frames"] = len(frames) >= 3 and all(found)
            checks["rec-index"] = os.path.exists(os.path.join(recout, "index.txt"))
            notes.append("rec: %d frames; the shots were %s; %s" % (len(frames), found, o.decode("latin-1").strip()[-80:]))
            notes += [l for l in agent.log().splitlines() if l.startswith("GLOS-REC")]    # (captures it retried)
        checks["vnc-log"] = "GLOS-VNC open viewers=2" in agent.log()
        subprocess.run(["docker", "rm", "-f", hold], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        tunnel.terminate()
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    for p in procs:
        if p.poll() is None:
            p.kill()
    subprocess.run(["docker", "rm", "-f", hold], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    text = agent.wait()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    for n in notes:
        print("    vnc-%s %s" % (tag, n))
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("vnc-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


def config_case(profile, vcard, card):
    """GLOS.CFG's settings (M9 step B; include/glos/config.h, kernel/core/config.c): every setting the schema has
    set over ssh (glos config set) to a value other than its default, read back, in the file afterwards with the
    file's comments, blank lines and unknown section where they were, and in effect at once where it can be (the
    desktop's mode, the watchdog, the key repeat, the pointer's speed, the mixer's rate and the mixer); a wrong
    value refused with the rule it broke; a program's env in its next run; and after glos exit and a new start the
    loader and the kernel reading the changed file."""
    tag = "%s-%s" % (profile, vcard)
    out = os.path.join(ROOT, "out", "config-" + tag)
    os.makedirs(out, exist_ok=True)
    cfg = os.path.join(ROOT, "out", "config-%s.cfg" % tag)
    open(cfg, "w").write(CONFIG_FILE.replace("\n", "\r\n"))
    agent = Agent("config-" + tag, profile, card, ["--card", vcard, "--sound", "sb16",
        "--pre", "SET BLASTER=A220 I5 D1 H5 T6", "--file", "%s=/TEST/GLOS.CFG" % os.path.relpath(cfg, ROOT),
        "--cmd", "SERSAY HX-START config", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "SERSAY HX-AGAIN",
        "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "VMODE", "--cmd", "SERSAY HX-DONE 0"], timeout=2400)
    checks, notes = {"listen": agent.listening()}, []

    def loaded(limit=60):
        t0 = time.time()
        while time.time() - t0 < limit:
            if agent.ssh("glos config")[1].startswith("config loaded"):
                return True
            time.sleep(0.5)
        return False

    def get(sec, key):
        rc, o, _ = agent.ssh("glos config get %s %s" % (sec, key))
        return o.rstrip("\r\n") if rc == 0 else None

    try:
        checks["loaded"] = loaded()
        lst = agent.ssh("glos config")[1]
        checks["list"] = "[display] accel = on\n" in lst.replace("\r", "") and "[display] mode = none (default)" in lst \
            and "[program COMMAND.COM] env = GLOSCFG=one" in lst
        # A program's env, from the file the loader read and the kernel keeps.
        # (COMMAND.COM itself is the program: GLOS's shell would answer an ECHO of its own, and %% is its %)
        checks["env-file"] = "GLOSCFG=one" in agent.ssh("COMMAND /C ECHO GLOSCFG=%%GLOSCFG%%")[1]
        for sec, key, val, effect in CONFIG_SETS:
            mark = len(agent.log())
            if effect == "pointer":
                agent.ssh("glos mouse -2000 -2000")
            rc, o, e = agent.ssh("glos config set %s %s %s" % (sec, key, val))
            ok = rc == 0 and o.startswith("ok ") and get(sec, key) == val.replace(";", "\n")
            if ok and effect == "display":
                t0 = time.time()
                while time.time() - t0 < 60 and " 640x480x16 " not in agent.ssh("glos display")[1]:
                    time.sleep(0.5)
                ok = " 640x480x16 " in agent.ssh("glos display")[1]
            elif ok and effect == "pointer":
                agent.ssh("glos mouse 10 5")
                m = re.search(r"pointer=(-?\d+),(-?\d+)", agent.ssh("glos desk")[1])
                ok = bool(m) and (int(m.group(1)), int(m.group(2))) == (20, 10)
                agent.ssh("glos config set input pointer_speed 1")
            elif ok and effect:
                t0 = time.time()
                while time.time() - t0 < 10 and effect not in agent.log()[mark:]:
                    time.sleep(0.3)
                ok = effect in agent.log()[mark:]
            checks["%s.%s" % (sec.split(":")[0], key)] = ok
            if not ok:
                notes.append("set %s %s %s: rc=%d %r %r" % (sec, key, val, rc, o.strip(), e.strip()))
        rc, o, e = agent.ssh("glos config set display mode 800x600x24")
        checks["refused"] = rc == 1 and "WIDTHxHEIGHTxBITS" in e
        rc, o, e = agent.ssh("glos config set display colour red")
        checks["unknown"] = rc == 2
        agent.ssh("glos config set sound mixer on")
        agent.ssh("glos config set program:COMMAND.COM env GLOSCFG=two")
        checks["env-set"] = "GLOSCFG=two" in agent.ssh("COMMAND /C ECHO GLOSCFG=%%GLOSCFG%%")[1]
        # The file as the kernel wrote it: the suite's lines all there, the old ones where they were.
        t0 = time.time()
        while time.time() - t0 < 30 and " pending" in agent.ssh("glos config")[1].split("\n")[0]:
            time.sleep(0.5)
        p = subprocess.run(agent.opts + ["-o", "LogLevel=ERROR"] + ["glos@127.0.0.1", "glos config"],
                           capture_output=True, timeout=60)
        f = subprocess.run(["scp", "-P", str(agent.port), "-i", agent.key, "-o", "IdentitiesOnly=yes", "-o",
                            "BatchMode=yes", "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                            "-o", "LogLevel=ERROR", "glos@127.0.0.1:/C/TEST/GLOS.CFG", os.path.join(out, "GLOS.CFG")],
                           capture_output=True, timeout=120)
        text = open(os.path.join(out, "GLOS.CFG"), "rb").read().decode("latin-1") if f.returncode == 0 else ""
        lines = text.replace("\r\n", "\n").split("\n")
        first = CONFIG_FILE.split("\n")
        checks["file-kept"] = lines[:2] == first[:2] and "[unknown]" in lines and "colour = blue" in lines \
            and lines[lines.index("[unknown]") + 1] == "colour = blue" and "; no desktop at first" in lines
        checks["file-set"] = all(("%s = %s" % (k, v.split(";")[0])) in lines for _, k, v, _ in CONFIG_SETS
                                 if k not in ("mixer", "pointer_speed"))
        checks["file-crlf"] = text.count("\r\n") == text.count("\n") and text.endswith("\r\n")
        if not (checks["file-kept"] and checks["file-set"]):
            notes.append("the file: %r" % text[:600])
        # Put back what would get in the second start's way, then a new start reads the file.
        for sec, key in (("shell", "comspec"), ("shell", "autoexec"), ("shell", "console"), ("shell", "options"),
                         ("desktop", "start"), ("display", "accel")):
            agent.ssh("glos config unset %s %s" % (sec, key))
        agent.ssh("glos config set display mode 800x600x16")
        t0 = time.time()
        while time.time() - t0 < 30 and " pending" in agent.ssh("glos config")[1].split("\n")[0]:
            time.sleep(0.5)
        checks["exit-1"] = agent.ssh("glos exit")[0] == 0
        checks["listen-2"] = agent.listening(after="HX-AGAIN")
        checks["loaded-2"] = loaded()
        t0 = time.time()
        while time.time() - t0 < 60 and " 800x600x16 " not in agent.ssh("glos display")[1]:
            time.sleep(0.5)
        checks["mode-at-start"] = " 800x600x16 " in agent.ssh("glos display")[1]
        checks["kept-2"] = get("program:FWHEEL.EXE", "memory") == "16384" and get("net", "hostname") == "cfgtest"
        checks["exit-2"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = glos_exits(text, 2) and hx_done(text)
    for n in notes:
        print("    config-%s %s" % (tag, n))
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("config-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


# ---- programs started by apps, console jobs, the shell's events, stats, watches (M9 step C)

CONSOLE_CASES = [("bf6", "g200", "ne2kpci", 16), ("486dx2", "vbe", "ne2k", 8)]


def console_case(profile, vcard, card, bits):
    """Programs an app starts (GLOS_FN_RUN, GLOS_FN_JOB; tests/dos/runtest.c, conin.c, pmvga.c): a console job's
    output by every way DOS and the BIOS write it, its exit code, keys typed into it three ways (a DOS line, INT
    16h, DOS characters) and Ctrl-C, CLS kept in its window; a mode set, a write to B800h from real mode and from
    protected mode and a touch of the VGA's ports each taking it full-screen, the desktop back after; its folder;
    a batch file; an app running beside it; watched directories told of changes by a job, the agent and SFTP;
    GLOS_FN_STAT's figures; the shell sent the launcher (Ctrl-Esc, the Windows key, GLOS's mark) and Ctrl-Alt-Del,
    with its desktop window at the bottom; an app ended by another."""
    tag = "%s-%s-%d" % (profile, vcard, bits)
    out = os.path.join(ROOT, "out", "console-" + tag)
    os.makedirs(out, exist_ok=True)
    bat = os.path.join(ROOT, "out", "console-%s.bat" % tag)     # (not in the run's own directory: run.py empties it)
    open(bat, "w").write("@ECHO batch %1 %2\r\n@C:\\TEST\\CONIN.EXE code 4\r\n@IF ERRORLEVEL 4 ECHO level 4\r\n")
    agent = Agent("console-" + tag, profile, card, ["--card", vcard,
        "--file", "build/dj/RUNTEST.EXE=/TEST/RUNTEST.EXE", "--file", "build/dj/PMVGA.EXE=/TEST/PMVGA.EXE",
        "--file", "build/ow/dos/CONIN.EXE=/TEST/CONIN.EXE", "--file", "build/ow/dos/ECHOARGS.EXE=/TEST/ECHOARGS.EXE",
        "--file", "%s=/TEST/T.BAT" % os.path.relpath(bat, ROOT),
        "--cmd", "SERSAY HX-START console", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "VMODE", "--cmd", "SERSAY HX-DONE 0"],
        timeout=3600)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    checks, notes = {"listen": agent.listening()}, []
    rt = "C:\\TEST\\RUNTEST.EXE "

    def run(args, timeout=300):
        rc, o, e = agent.ssh(rt + "run " + args, timeout=timeout)
        o = o.replace("\r", "")
        text = "".join(re.sub(r"\\x([0-9a-f]{2})", lambda m: chr(int(m.group(1), 16)), l[4:])
                       .replace("\\n", "\n").replace("\\r", "").replace("\\\\", "\\")
                       for l in o.split("\n") if l.startswith("OUT "))
        states = [int(x) for x in re.findall(r"^STATE (\d+)$", o, re.M)]
        m = re.search(r"^DONE code=(\d+)$", o, re.M)
        return text, states, int(m.group(1)) if m else None, o

    def desktop_back(limit=60):
        t0 = time.time()
        while time.time() - t0 < limit:
            if agent.ssh("glos display")[1].startswith("display on mode="):
                return True
            time.sleep(0.5)
        return False

    def check(name, ok, why=""):
        checks[name] = bool(ok)
        if not ok:
            notes.append("%s: %s" % (name, why))

    try:
        checks["on"] = agent.ssh("glos display on 640x480x%d" % bits)[0] == 0 and desktop_back()
        text, st, code, o = run("C:\\TEST\\ECHOARGS.EXE one two")
        check("output", "one two" in text and "nine two six int29" in text and code == 7 and 2 not in st,
              repr(o[-400:]))
        text, st, code, o = run('--type "hello\\n" C:\\TEST\\CONIN.EXE line')
        check("keys-line", "LINE hello" in text and "hello" in text.split("LINE")[0], repr(o[-300:]))
        text, st, code, o = run('--type abc C:\\TEST\\CONIN.EXE bios 3')
        check("keys-bios", "BIOS 61 62 63" in text, repr(o[-300:]))
        text, st, code, o = run('--type xy C:\\TEST\\CONIN.EXE char 2')
        check("keys-char", "CHAR xy" in text, repr(o[-300:]))
        text, st, code, o = run("C:\\TEST\\CONIN.EXE code 5")
        check("code", code == 5, repr(o[-200:]))
        text, st, code, o = run('--now --type xyz C:\\TEST\\CONIN.EXE wait 3')  # (typed, never read: the app's again)
        check("type-ahead", re.search(r"^LEFT xyz$", o, re.M) is not None, repr(o[-200:]))
        text, st, code, o = run("C:\\TEST\\CONIN.EXE tty HELLO")
        check("teletype", "HELLO" in text and 2 not in st, repr(o[-200:]))
        text, st, code, o = run("C:\\TEST\\CONIN.EXE cls")
        check("cls", "\f" in text and "CLS done" in text and 2 not in st, repr(o[-200:]))
        text, st, code, o = run('--type "\\c" C:\\TEST\\CONIN.EXE line')
        check("ctrl-c", "^C" in text and code is not None, repr(o[-200:]))
        for what in ("mode", "b800", "port"):
            mark = len(agent.log())
            text, st, code, o = run("C:\\TEST\\CONIN.EXE " + what)
            check("full-" + what, 2 in st and ("%s done" % what.upper()) in text and "GLOS-SESSION full" in agent.log()[mark:]
                  and desktop_back(), repr(o[-300:]))
        text, st, code, o = run("C:\\TEST\\PMVGA.EXE")
        check("full-pm", 2 in st and "PMVGA done" in text and desktop_back(), repr(o[-300:]))
        text, st, code, o = run("--full C:\\TEST\\CONIN.EXE code 1")
        check("full-asked", st[:2] in ([2], [0, 2], [1, 2]) or (2 in st and 1 not in st), repr(st))
        text, st, code, o = run("--dir C:\\TEST CONIN.EXE code 3")
        check("dir", code == 3, repr(o[-200:]))
        text, st, code, o = run("C:\\TEST\\T.BAT one two")
        check("batch", "batch one two" in text and "level 4" in text, repr(o[-300:]))
        # An app beside a console job: it runs on (a session would pause it).
        side = subprocess.Popen(agent.opts + ["glos@127.0.0.1", rt + "beside 6"], stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE)
        text, st, code, o = run("C:\\TEST\\CONIN.EXE wait 4")
        so = side.communicate(timeout=120)[0].decode("latin-1")
        m = re.search(r"BESIDE (\d+)", so)
        check("beside", "WAIT done" in text and m and int(m.group(1)) > 0, so[-200:])
        # Watches: a job's file, the agent's, SFTP's.
        w = subprocess.Popen(agent.opts + ["glos@127.0.0.1", rt + "watch C:\\TEST 40"], stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE)
        time.sleep(4)
        n0 = 0
        run("C:\\COMMAND.COM /C ECHO job> C:\\TEST\\W1.TXT")
        time.sleep(2)
        agent.ssh("ECHO agent> C:\\TEST\\W2.TXT")
        time.sleep(2)
        src = os.path.join(out, "W3.TXT")
        open(src, "w").write("sftp\r\n")
        subprocess.run(["scp", "-P", str(agent.port), "-i", agent.key, "-o", "IdentitiesOnly=yes", "-o", "BatchMode=yes",
                        "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR",
                        src, "glos@127.0.0.1:/C/TEST/W3.TXT"], capture_output=True, timeout=120)
        wo = w.communicate(timeout=120)[0].decode("latin-1")
        n0 = wo.count("FILES ")
        check("watch", n0 >= 3, wo[-300:])
        # Figures.
        so = agent.ssh(rt + "stat")[1]
        m = re.search(r"^SYS .*screen=(\d+)x(\d+)x(\d+) accel=(\d+)", so, re.M)
        check("stat", m and (m.group(1), m.group(2), m.group(3)) == ("640", "480", str(bits))
              and (m.group(4) == "1") == (vcard in MATROX_CARDS) and "name=RUNTEST" in so
              and re.search(r"threads=[1-9]", so) and re.search(r"LOG bytes=[1-9]", so), so[-500:])
        # The shell: the launcher three ways, Ctrl-Alt-Del, its desktop at the bottom.
        sh = subprocess.Popen(agent.opts + ["glos@127.0.0.1", rt + "shell 30"], stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE)
        t0 = time.time()
        while time.time() - t0 < 60 and '"RUNTEST Desktop"' not in agent.ssh("glos desk")[1]:
            time.sleep(0.5)
        desk = agent.ssh("glos desk")[1]
        check("desktop", re.search(r'^window \d+ shown desktop at 0,0 640x460 "RUNTEST Desktop"$', desk.replace("\r", ""),
                                   re.M), desk[-400:])
        agent.ssh("glos key 0x1D:down,0.05:0x01,0.2:0x1D:up")
        time.sleep(1)
        agent.ssh("glos key 0x15B")
        time.sleep(1)
        m = re.search(r"pointer=(-?\d+),(-?\d+)", agent.ssh("glos desk")[1])
        if m:
            agent.ssh("glos mouse %d %d" % (5 - int(m.group(1)), 470 - int(m.group(2))))
            agent.ssh("glos key 0:mouse:0:0:1,0.05:mouse:0:0:0")
        time.sleep(1)
        agent.ssh("glos key 0x1D:down,0.05:0x38:down,0.1:0x153,0.25:0x38:up,0.3:0x1D:up")
        so = sh.communicate(timeout=120)[0].decode("latin-1")
        check("launch", so.count("LAUNCH 0 460") == 3, so[-300:])
        check("syskey", "SYSKEY" in so, so[-300:])
        # One app ending another.
        b = subprocess.Popen(agent.opts + ["glos@127.0.0.1", rt + "beside 60"], stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE)
        time.sleep(4)
        m = re.search(r"^app (\d+) RUNTEST", agent.ssh("glos ps")[1].replace("\r", ""), re.M)
        kill_o = agent.ssh(rt + "kill %s" % (m.group(1) if m else "0"))[1]
        b.communicate(timeout=60)
        check("kill", m and "KILLED" in kill_o and "reason=sys" in agent.log(), kill_o)     # (SYS's KILL)
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    for n in notes:
        print("    console-%s %s" % (tag, n))
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("console-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


# The native apps (M9 steps D-G): their scripts (tests/gui, all but GUITEST's) on the desktop, the apps beside
# GLOS.EXE.
NATIVE_APPS = ["NOTEPAD", "CALC", "IMAGES", "TERM", "FILES", "MONITOR", "CONTROL", "PAINT", "MIXER", "RECORDER", "PLAYER", "STUDIO", "PDF", "GAMES", "CHAT", "WEB", "DISKS", "HELP", "SKI"]
NATIVE_CASES = [("bf6", "vbe", "ne2kpci", 8), ("bf6", "g200", "ne2kpci", 16), ("bf6", "g400", "ne2kpci", 32),
                ("486dx2", "vbe", "ne2k", 8)]


def native_case(profile, vcard, card, bits):
    scripts = sorted(f for f in os.listdir(os.path.join(ROOT, "tests", "gui"))
                     if f.endswith(".txt") and "GUITEST" not in open(os.path.join(ROOT, "tests", "gui", f)).read()
                     and not open(os.path.join(ROOT, "tests", "gui", f)).read().startswith("#host-only"))
    only = os.environ.get("NATIVE_ONLY")        # e.g. NATIVE_ONLY=notepad,calc
    if only:
        scripts = [f for f in scripts if f[:-4] in only.split(",")]
    if profile.startswith("486"):               # (a script marked #pentium is of a program whose floor is one)
        scripts = [f for f in scripts if "#pentium" not in open(os.path.join(ROOT, "tests", "gui", f)).readline()]
    if not scripts:                             # (NATIVE_ONLY's are not this machine's: nothing to run, not all of them)
        return "  %-22s PASS (no script for it)" % ("native-%s-%s-%d" % (profile, vcard, bits)), True
    return gui_case(profile, vcard, card, bits, scripts=scripts, tag_prefix="native",
                    files=["build/apps/%s.EXE=/TEST/%s.EXE" % (a, a) for a in NATIVE_APPS]
                    + ["build/ow/dos/ECHOARGS.EXE=/TEST/ECHOARGS.EXE", "build/ow/dos/CONIN.EXE=/TEST/CONIN.EXE",
                       "build/apps/PDFFONTS.DAT=/TEST/PDFFONTS.DAT",        # (the PDF Viewer's stand-in fonts)
                       "build/apps/HELP.DAT=/TEST/HELP.DAT",                # (the user guide: Help, and any app's F1)
                       "build/apps/PCIIDS.DAT=/TEST/PCIIDS.DAT",            # (the Control Panel's names for PCI devices)
                       "build/apps/USBIDS.DAT=/TEST/USBIDS.DAT",            # (... and USB devices)
                       "tests/gui/bat/MKGAME.BAT=/TEST/MKGAME.BAT",          # (gameswatch.txt's: a game copied in
                       "tests/gui/bat/RMGAME.BAT=/TEST/RMGAME.BAT",          # and taken away)
                       "tests/gui/drives/C/GLOS/GLOS.CFG=/TEST/GLOS.CFG"])   # (the Control Panel's, beside GLOS.EXE)


# ---- the Control Panel (M9 step G): every setting the schema has, changed by keys alone

CONTROL_CASES = [("bf6", "g200", "ne2kpci")]
CONTROL_NUMBERS = {"gpu_watchdog": "1000", "repeat_rate": "20", "double_click": "400", "envsize": "2048",
                   "memory": "8192", "interval": "12", "size": "16", "range": "2000", "wait": "240", "power": "240",
                   "volume": "70", "timeout": "12"}
CONTROL_TEXTS = {"hostname": "cptest", "start": "NOTEPAD.EXE", "console": "C:\\KIOSK.BAT", "options": "/NOVME",
                 "ems": "4096", "card": "00:00.0",     # (a host bridge: GLOS refuses it, not-display)
                 "title": "CP Test", "args": "-a -b", "comspec": "C:\\COMMAND.COM",
                 "autoexec": "C:\\AUTOEXEC.BAT", "dir": "C:\\CP", "blaster": "A220 I7 D1 H5",
                 "env": "CPA=1\nPATH=C:\\A;C:\\B", "server": "time.example.org:1230",
                 "zone": "CET-1CEST,M3.5.0,M10.5.0/3", "stub_page": "D800", "wallpaper": "C:\\CP\\WALL.PNG",
                 "run": "NOSVC.EXE /Q",     # (a service that isn't there: tried, and tried again later)
                 "map": "rx ry lx -ly 2 1 4 none",
                 "default": "dos", "glos_name": "CP GLOS", "dos_name": "CP DOS",     # ([boot], 2026-11-25)
                 "colour": "204060",        # ([desktop] colour, 2026-11-26)
                 # ([net], C3a: applied at once, so SLiRP's own address and servers by hand: the suite's SSH
                 # connection stays, as the same address set by hand keeps its connections)
                 "address": "10.0.2.15/24", "gateway": "10.0.2.2", "dns": "10.0.2.3"}


def cfg_pages():
    """cfg_sections as sdk/config/cfg.c has them: the Control Panel's pages, in order."""
    src = open(os.path.join(ROOT, "sdk", "config", "cfg.c")).read()
    body = src[src.index("cfg_sections[] = {"):]
    return re.findall(r'"(\w+)"', body[:body.index("};")])


def cfg_schema():
    """The settings' schema as sdk/config/cfg.c has it: a dict a setting (section, key, type, when, min, max,
    choices, default, label)."""
    src = open(os.path.join(ROOT, "sdk", "config", "cfg.c")).read()
    at = src.index("cfg_schema[] = {")
    body = src[at:src.index("\n};", at)]
    keys = []
    for m in re.finditer(r'\{\s*"(\w+)",\s*"([^"]+)",\s*(CFG_\w+),\s*(CFG_\w+),\s*(-?\d+),\s*(-?\d+),\s*'
                         r'("[^"]*"|0),\s*"([^"]*)",\s*"([^"]*)"', body):
        sec, key, typ, when, mn, mx, ch, d, label = m.groups()
        keys.append({"section": sec, "key": key, "type": typ, "when": when, "min": int(mn), "max": int(mx),
                     "choices": None if ch == "0" else ch.strip('"').split("|"), "default": d, "label": label})
    return keys


def control_script(schema):
    """Keys for CONTROL.EXE that change every setting from its default (the file the suite gives it has none),
    a page at a time; the values each should then have: (section, key, value)."""
    lines, want, page = ["run CONTROL.EXE", 'wait "Control Panel"'], [], 0

    def to(p):
        nonlocal page
        if p != page:
            lines.append("quick" + " ctrl+tab" * ((p - page) % (len(cfg_pages()) + 1)))    # (and Secrets, the last)
            page = p

    def value(k):
        letter = k["label"][k["label"].index("&") + 1].lower()
        ch = k["choices"]
        if k["type"] == "CFG_CHOICE" and ch in (["on", "off"], ["0", "1"]):
            lines.append("quick alt+" + letter)  # (its letter presses a check box)
            return ch[1] if k["default"] == ch[0] else ch[0]
        if k["type"] == "CFG_CHOICE":
            i = (ch.index(k["default"]) + 1) % len(ch)
            lines.append("quick alt+%s home%s" % (letter, " down" * i))
            return ch[i]
        v = CONTROL_NUMBERS.get(k["key"]) if k["type"] == "CFG_NUMBER" else CONTROL_TEXTS.get(k["key"], "X")
        if k["type"] == "CFG_ENV":
            lines.append("quick alt+%s ctrl+a" % letter)
        else:
            lines.append("quick alt+%s home shift+end" % letter)
        lines.append("type " + v.replace("\\", "\\\\").replace("\n", "\\n"))  # (the script's escapes)
        return v

    for k in schema:
        if k["section"] in ("open", "program") or k["type"] == "CFG_MODE" or (k["section"], k["key"]) == ("display",
                                                                                                         "refresh"):
            continue                            # (the mode and the refresh rate are tried: the screen's case below)
        if k["type"] == "CFG_CHOICE" and len(k["choices"]) == 1:
            continue                            # (one choice: nothing to change it to)
        to(cfg_pages().index(k["section"]))
        want.append((k["section"], k["key"], value(k)))
    to(cfg_pages().index("open"))             # a kind of file
    lines += ["key alt+a", 'wait "Add"', "quick home shift+end", "type .doc\\n", "pause 1500", 'wait "Add"',
              "type NOTEPAD.EXE\\n", 'gone "Add"']
    want.append(("open", ".DOC", "NOTEPAD.EXE"))
    to(cfg_pages().index("program"))          # a new program's profile
    lines += ["key alt+n", 'wait "New Program"', "type cptest.exe\\n", 'gone "New Program"']
    for k in schema:
        if k["section"] == "program":
            want.append(("program CPTEST.EXE", k["key"], value(k)))
    lines += ["quick alt+p", "pause 3000"]
    for s, k, v in want:
        lines.append("expect CONTROL set [%s] %s = %s" % (s, k, v.replace("\n", "|")))
    to(0)                                       # the screen: a mode kept, and one let go back
    lines += ["quick alt+s home" + " down" * 5, "quick alt+p", 'wait "Screen"', "pause 2000", "key alt+k",
              'gone "Screen"', "pause 2000", "quick alt+s home" + " down" * 2, "quick alt+p", 'wait "Screen"',
              "pause 18000", 'gone "Screen"', "pause 2000", "key alt+f4", 'gone "Control Panel"',
              "expect CONTROL mode kept 800x600x16", "expect CONTROL mode back 800x600x16", "expect CONTROL end"]
    return lines, want


def control_case(profile, vcard, card):
    """Every setting in GLOS.CFG changed from the Control Panel (M9 step G; apps/control): from a file with none
    of them, the suite walks the schema (sdk/config/cfg.c), changes each setting from its default by keys alone
    (a page at a time, Alt and the label's letter, the value typed or chosen), adds a kind of file and a new
    program's profile with every key, and applies; then glos config get and the file agree with each; a screen
    mode kept and one let go back after fifteen seconds."""
    import time
    tag = "%s-%s" % (profile, vcard)
    out = os.path.join(ROOT, "out", "control-" + tag)
    os.makedirs(out, exist_ok=True)
    cfg = os.path.join(ROOT, "out", "control-%s.cfg" % tag)
    open(cfg, "w").write("; GLOS.CFG for the control suite: nothing set, every setting its default.\r\n[display]\r\n")
    lines, want = control_script(cfg_schema())
    script = os.path.join("out", "control-%s.txt" % tag)
    open(os.path.join(ROOT, script), "w").write("\n".join(lines) + "\n")
    agent = Agent("control-" + tag, profile, card, ["--card", vcard, "--sound", "sb16",
        "--pre", "SET BLASTER=A220 I5 D1 H5 T6", "--file", "%s=/TEST/GLOS.CFG" % os.path.relpath(cfg, ROOT),
        "--file", "build/apps/CONTROL.EXE=/TEST/CONTROL.EXE", "--file", "build/apps/PCIIDS.DAT=/TEST/PCIIDS.DAT", "--file", "build/apps/USBIDS.DAT=/TEST/USBIDS.DAT",
        "--cmd", "SERSAY HX-START control", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "VMODE",
        "--cmd", "SERSAY HX-DONE 0"], timeout=2400)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    checks, notes = {"listen": agent.listening()}, []
    try:
        checks["on"] = agent.ssh("glos display on 640x480x16")[0] == 0
        t0 = time.time()
        while time.time() - t0 < 60 and " 640x480x16 " not in agent.ssh("glos display")[1]:
            time.sleep(0.5)
        g = GuiDriver(agent, out, 16, False, "C:\\TEST\\")
        g.play(script)
        text = g.finish()
        open(os.path.join(out, "control.out"), "w").write(text)
        checks["script"] = not g.bad
        notes += g.notes + (["script: " + " ".join(g.bad)] if g.bad else [])
        # the Devices page (phase F): the emulated PC's devices read, every PCI device named from PCIIDS.DAT
        m = re.search(r"CONTROL devices names=(\d+) of (\d+)", text)
        checks["devices"] = bool(m) and int(m.group(2)) >= 5 and m.group(1) == m.group(2) \
            and bool(re.search(r"CONTROL devices=\d\d", text))
        if not checks["devices"]:
            notes.append("devices: %r" % [l for l in text.split("\n") if "CONTROL devices" in l][:4])
        bad = []
        for sec, key, val in want:
            rc, o, _ = agent.ssh("glos config get %s %s" % (sec.replace("program ", "program:"), key))
            if rc != 0 or o.replace("\r", "").rstrip("\n") != val:
                bad.append("%s.%s=%r" % (sec, key, o.strip()))
        checks["get"] = not bad
        if bad:
            notes.append("get: " + " ".join(bad))
        rc, o, _ = agent.ssh("glos config get display mode")
        checks["mode-kept"] = o.strip() == "800x600x16" and " 800x600x16 " in agent.ssh("glos display")[1]
        t0 = time.time()
        while time.time() - t0 < 30 and " pending" in agent.ssh("glos config")[1].split("\n")[0]:
            time.sleep(0.5)
        f = subprocess.run(["scp", "-P", str(agent.port), "-i", agent.key, "-o", "IdentitiesOnly=yes", "-o",
                            "BatchMode=yes", "-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null",
                            "-o", "LogLevel=ERROR", "glos@127.0.0.1:/C/TEST/GLOS.CFG", os.path.join(out, "GLOS.CFG")],
                           capture_output=True, timeout=120)
        ftext = open(os.path.join(out, "GLOS.CFG"), "rb").read().decode("latin-1") if f.returncode == 0 else ""
        sec, have = "", set()
        for l in ftext.replace("\r\n", "\n").split("\n"):
            if l.startswith("["):
                sec = l.strip("[]")
            elif " = " in l:
                k, v = l.split(" = ", 1)
                have.add((sec.lower(), k.lower(), v))
        missing = [(s, k, v) for s, k, v in want for one in v.split("\n") if (s.lower(), k.lower(), one) not in have]
        checks["file"] = not missing
        if missing:
            notes.append("the file lacks %r" % missing[:6])
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    for n in notes:
        print("    control-%s %s" % (tag, n))
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s" % ("control-" + tag, "PASS" if not bad else "FAIL",
                             "" if not bad else " failed: " + " ".join(bad)), not bad


# (machine, video card, network card, bits a pixel)
GUI_CASES = [("bf6", "vbe", "ne2kpci", 8), ("bf6", "g200", "ne2kpci", 16), ("bf6", "g400", "ne2kpci", 32),
             ("486dx2", "vbe", "ne2k", 8)]


def gui_case(profile, vcard, card, bits, scripts=None, files=None, tag_prefix="gui", appdir="C:\\TEST\\"):
    """The toolkit (M9 step A): GUITEST's gallery, dialogs and clipboard driven by the scripts in tests/gui on a
    640x480 desktop, each shot equal to the host's (make gui-goldens); its output lines as expected; then two
    GUITESTs copying and pasting between them through the clipboard, and glos clip."""
    import time
    tag = "%s-%s-%d" % (profile, vcard, bits)
    files = (files or ["build/dj/GUITEST.EXE=/TEST/GUITEST.EXE"]) + ["sdk/gui/fonts/SMOOTH.DAT=/TEST/SMOOTH.DAT",
                                                                         "sdk/gui/fonts/FONTS.DAT=/TEST/FONTS.DAT",
                                                                         "sdk/gui/fonts/ICONS.DAT=/TEST/ICONS.DAT"]
    extra = []
    for f in files:
        extra += ["--file", f]
    for root, _, names in os.walk(os.path.join(ROOT, "tests", "gui", "drives", "C")):
        for nm in names:
            src = os.path.join(root, nm)
            extra += ["--file", "%s=/%s" % (os.path.relpath(src, ROOT), os.path.relpath(src, os.path.join(
                ROOT, "tests", "gui", "drives", "C")).replace(os.sep, "/"))]
    agent = Agent("%s-%s" % (tag_prefix, tag), profile, card, ["--card", vcard] + extra + [
        "--cmd", "SERSAY HX-START gui", "--cmd", "C:\\TEST\\GLOS.EXE", "--cmd", "VMODE", "--cmd", "SERSAY HX-DONE 0"],
        timeout=3600)
    agent.opts += ["-o", "ControlMaster=auto", "-o", "ControlPath=" + os.path.join(agent.tmp, "cm"),
                   "-o", "ControlPersist=600"]
    out = os.path.join(ROOT, "out", "%s-%s" % (tag_prefix, tag))
    os.makedirs(out, exist_ok=True)
    checks, info, notes = {"listen": agent.listening()}, "", []
    try:
        checks["ver"] = agent.ssh("glos ver")[0] == 0
        checks["on"] = agent.ssh("glos display on 640x480x%d" % bits)[0] == 0
        line = ""
        t0 = time.time()
        while time.time() - t0 < 60 and not line.startswith("display on mode="):
            line = agent.ssh("glos display")[1]
            time.sleep(0.5)
        checks["mode"] = (" 640x480x%d " % bits) in line
        if os.environ.get("GUI_SCRIPTS"):       # e.g. GUI_SCRIPTS=dialogs,files
            scripts = [x + ".txt" for x in os.environ["GUI_SCRIPTS"].split(",")]
        for script in scripts or sorted(f for f in os.listdir(os.path.join(ROOT, "tests", "gui"))
                                        if f.endswith(".txt") and open(os.path.join(ROOT, "tests", "gui", f)).readline()
                                        and "GUITEST" in open(os.path.join(ROOT, "tests", "gui", f)).read()):
            name = os.path.splitext(os.path.basename(script))[0]
            if agent.proc.poll() is not None:   # (its PC gone, at its time limit or a crash: the scripts left can only
                                                # wait out every wait; N7's survey, 2026-11-27, waited 4 hours so)
                st = os.path.join(ROOT, "out", agent.proc.run_name, "status")
                checks["emulator"] = False
                notes.append("the run ended (%s) before %s: the scripts from there not run"
                             % (open(st).read().strip() if os.path.exists(st) else "?", name))
                break
            g = GuiDriver(agent, out, bits, " dac=6" in line, appdir)
            g.play(os.path.join("tests", "gui", os.path.basename(script)))
            with open(os.path.join(out, name + ".out"), "w") as f:
                f.write(g.finish())
            checks[name] = not g.bad
            if g.bad:
                notes.append("%s: %s" % (name, " ".join(g.bad)))
            notes += ["%s: %s" % (name, x) for x in g.notes]
        if tag_prefix == "gui":
            # The clipboard: one GUITEST's Ctrl+C, another's Ctrl+V, and glos clip between.
            g = GuiDriver(agent, out, bits, " dac=6" in line, appdir)
            a = subprocess.Popen(agent.opts + ["glos@127.0.0.1", appdir + "GUITEST.EXE clip one"],
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            g.until(lambda d: g.window("GUITEST Clip", d) is not None, 120)
            agent.ssh("glos key " + gui_key_list(["ctrl+a", "ctrl+c"]))
            time.sleep(1)
            checks["clip-copied"] = agent.ssh("glos clip")[1] == "one"
            agent.ssh("glos key " + gui_key_list(["alt+f4"]))
            b = subprocess.Popen(agent.opts + ["glos@127.0.0.1", appdir + "GUITEST.EXE clip two"],
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            time.sleep(1)
            g.until(lambda d: g.window("GUITEST Clip", d) is not None, 120)
            agent.ssh("glos key " + gui_key_list(["end", "ctrl+v"]))
            agent.ssh("glos clip three\\tand\\\\four")
            agent.ssh("glos key " + gui_key_list(["ctrl+v", "alt+f4"]))
            ob = b.communicate(timeout=120)[0].decode("latin-1").replace("\r", "")
            a.communicate(timeout=60)
            checks["clip-pasted"] = "GUI text twoone" in ob.split("\n")
            checks["clip-set"] = "GUI text twoonethree\tand\\four" in ob.split("\n")
            if not checks["clip-set"]:
                notes.append("clip: %r" % ob[-300:])
        checks["exit"] = agent.ssh("glos exit")[0] == 0
    except subprocess.TimeoutExpired:
        checks["timeout"] = False
    text = agent.wait()
    checks["no-panic"] = "GLOS-PANIC" not in text and "GLOS-WARN" not in text
    checks["done"] = "GLOS-EXIT code=0" in text and hx_done(text)
    for n in notes:
        print("    %s-%s %s" % (tag_prefix, tag, n))
    bad = [k for k, v in checks.items() if not v]
    return "  %-22s %s%s%s" % ("%s-%s" % (tag_prefix, tag), "PASS" if not bad else "FAIL", info,
                               "" if not bad else " failed: " + " ".join(bad)), not bad


def matrix(fn, combos, jobs):
    def one(pb):
        try:
            return fn(*pb)
        except HostedOnly as why:               # (the native variant: a case that needs a DOS under GLOS)
            return "  %-22s SKIP hosted only (%s)" % ("%s %s" % (fn.__name__, "-".join(str(x) for x in pb)), why), True
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as ex:
        results = list(ex.map(one, combos))
    for r in results:
        print(r[0], flush=True)
    return results


def main():
    if os.environ.get("LOOPA_BUILD_ONLY"):      # (tools/merge-gate-there.sh: a suite's make target, for what it builds)
        return 0
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("suite", choices=["m1", "refuse", "m2", "hostile", "sched", "mem", "shell", "net", "ssh", "dpmi",
                                      "djtst", "dpmitools", "hdpmireg", "ecm", "dpmi16", "tpx", "sess", "shot", "input", "gdb", "m5exit", "apps", "display", "desk", "win", "gpu", "audio", "glwin", "sdlwin", "games", "gui", "config", "console", "native", "control", "time", "netapp", "https", "sshc", "pkg", "vnc", "cache",
                                      "umaprobe", "mem-page", "int2f", "umb", "joy", "xfer", "api", "thr", "floppy", "ndos",
                                      "nboot", "cdrom", "fmsynth"])
    ap.add_argument("--profile", action="append", choices=PROFILES)
    ap.add_argument("--boot", action="append", choices=BOOTS)
    ap.add_argument("-j", "--jobs", type=int, default=3, help="runs at once (m2, hostile)")
    ap.add_argument("--native", action="store_true", help="the native variant: every case's PC starts GLOS from a "
                    "disk with no DOS on it (docs/v1/native-dos.md); cases that need a DOS under GLOS are skipped")
    a = ap.parse_args()
    if a.native or a.suite == "cdrom":         # (cdrom: GLOS's own CD-ROM driver and MSCDEX are a native boot's)
        global NATIVE
        NATIVE = True
    if a.suite == "refuse":
        return 0 if refuse() else 1
    combos = [(p, b) for p in a.profile or PROFILES for b in a.boot or BOOTS]
    if a.suite == "m2":
        res = matrix(m2, combos, a.jobs)
        for (p, b), r in zip(combos, res):
            if r[2]:
                print("    %s-%s XMSTEST: %s" % (p, b, "; ".join(l[11:] for l in r[2])))
        return 0 if all(r[1] for r in res) else 1
    if a.suite == "ssh":
        if os.environ.get("SSH_ONLY") == "lfn":         # (SSH_ONLY=lfn: long names in the shell, natively)
            return 0 if all(r[1] for r in matrix(lfn_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)) else 1
        if os.environ.get("SSH_ONLY") == "netcli":      # (SSH_ONLY=netcli: the network commands' cases alone)
            return 0 if all(r[1] for r in matrix(netcli_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)) else 1
        if os.environ.get("SSH_ONLY") == "edit":        # (SSH_ONLY=edit: EDIT's cases alone)
            return 0 if all(r[1] for r in matrix(edit_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)) else 1
        if os.environ.get("SSH_ONLY") == "shell":       # (SSH_ONLY=shell: `ssh pc`, the shell at a terminal, alone)
            return 0 if all(r[1] for r in matrix(shell_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)) else 1
        if os.environ.get("SSH_ONLY") == "cli":         # (SSH_ONLY=cli: the command-line tools' cases alone)
            return 0 if all(r[1] for r in matrix(cli_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)) else 1
        if os.environ.get("SSH_ONLY") == "batch":       # (SSH_ONLY=batch: the batch files' cases alone; SSH_PROFILE)
            cases = [c for c in [("bf6", "ne2kpci"), ("486dx2", "ne2k")]
                     if not os.environ.get("SSH_PROFILE") or c[0] == os.environ["SSH_PROFILE"]]
            return 0 if all(r[1] for r in matrix(batch_case, cases, a.jobs)) else 1
        if os.environ.get("SSH_ONLY") == "killed":      # (SSH_ONLY=killed: the killed clients' case alone)
            return 0 if all(r[1] for r in matrix(killed_case, [("bf6", "ne2kpci")], a.jobs)) else 1
        if os.environ.get("SSH_ONLY") == "devices":     # (SSH_ONLY=devices: the devices' cases alone)
            return 0 if all(r[1] for r in matrix(devices_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)) else 1
        res = matrix(ssh_case, SSH_CASES, a.jobs)
        if not os.environ.get("SSH_ONE") and not os.environ.get("SSH_ONLY"):
            res += matrix(reboot_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)
            res += matrix(restart_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)
            res += matrix(devices_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)
            res += matrix(idle_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)
            res += matrix(killed_case, [("bf6", "ne2kpci")], a.jobs)
            res += matrix(cli_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)
            res += matrix(edit_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)
            res += matrix(netcli_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)
            if NATIVE:                          # (long names: GLOS's own DOS has them; FreeDOS alone hasn't)
                res += matrix(lfn_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)
            res += matrix(shell_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)
            res += matrix(cable_case, [("bf6", "ne2kpci"), ("486dx2", "none"), ("bf6", "off")], a.jobs)
            res += matrix(batch_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)
            res += matrix(ownshell_case, [("bf6", "ne2kpci"), ("486dx2", "ne2k")], a.jobs)
            res += matrix(member_case, [("bf6", "ne2kpci")], a.jobs)
            res += matrix(plip_case, [("bf6", "plip"), ("486dx2", "plip")], a.jobs)
            res += matrix(lambda pr, c: member_case(pr, c, True), [("bf6", "ne2kpci")], a.jobs)
        return 0 if all(r[1] for r in res) else 1
    if a.suite == "desk":
        cases = [c for c in DESK_CASES if not a.profile or c[0] in a.profile]
        res = [] if os.environ.get("DESK_ONLY") in ("hover", "hoverpair", "tour") else matrix(desk_case, cases, a.jobs)
        # (the G100 since RetroGPU d51210f, 2026-11-18: its window's first lock divided by nothing, and on the real
        # card the memory's size was misread)
        savers = [c for c in [("bf6", "g200", "ne2kpci"), ("bf6", "vbe", "ne2kpci"), ("bf6", "g100", "ne2kpci")]
                  if not a.profile or c[0] in a.profile]
        hovers = [c for c in savers if c[1] != "g100"]  # ... and the hovercraft game, by the card and in software
        pairs = [c for c in [("bf6", "ne2kpci")] if not a.profile or c[0] in a.profile]    # ... and between two PCs
        if os.environ.get("DESK_ONLY") == "hover":      # (DESK_ONLY=hover: those alone; hoverpair: the two PCs)
            return 0 if all(r[1] for r in matrix(hover_case, hovers, a.jobs)) else 1
        if os.environ.get("DESK_ONLY") == "hoverpair":
            return 0 if all(r[1] for r in matrix(hover_pair_case, pairs, a.jobs)) else 1
        tours = [c for c in [("bf6", "g200", "ne2kpci")] if not a.profile or c[0] in a.profile]     # ... and Help's tour
        if os.environ.get("DESK_ONLY") == "saver":     # (DESK_ONLY=saver: the savers' cases alone)
            return 0 if all(r[1] for r in matrix(saver_case, savers, a.jobs)) else 1
        if os.environ.get("DESK_ONLY") == "tour":
            return 0 if all(r[1] for r in matrix(tour_case, tours, a.jobs)) else 1
        roms = [c for c in [("bf6", "g200", "ne2kpci"), ("bf6", "vbe", "ne2kpci")] if not a.profile or c[0] in a.profile]
        if os.environ.get("DESK_ONLY") == "termrom":    # (DESK_ONLY=termrom: the Terminal's ROM fonts, N6c)
            return 0 if all(r[1] for r in matrix(termrom_case, roms, a.jobs)) else 1
        if os.environ.get("DESK_ONLY") == "termmach":   # (DESK_ONLY=termmach: a machine's program in it, N6c)
            return 0 if all(r[1] for r in matrix(termmachine_case, roms, a.jobs)) else 1
        res += matrix(saver_case, savers, a.jobs)       # ... and a saver that is a program (phase D)
        res += matrix(hover_case, hovers, a.jobs)
        res += matrix(hover_pair_case, pairs, a.jobs)
        res += matrix(tour_case, tours, a.jobs)
        res += matrix(termrom_case, roms, a.jobs)       # ... and the Terminal's ROM fonts (N6c)
        res += matrix(termmachine_case, roms, a.jobs)   # ... and a machine's program in it, natively (N6c)
        return 0 if all(r[1] for r in res) else 1
    if a.suite == "win":
        cases = [(win_case,) + c for c in WIN_CASES if not a.profile or c[0] in a.profile] \
            + [(win_phys_case,) + c for c in WIN_PHYS_CASES if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(lambda fn, *c: fn(*c), cases, a.jobs)) else 1
    if a.suite == "config":
        cases = [c for c in CONFIG_CASES if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(config_case, cases, a.jobs)) else 1
    if a.suite == "time":
        cases = [c for c in TIME_CASES if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(time_case, cases, a.jobs)) else 1
    if a.suite == "vnc":
        cases = [c for c in VNC_CASES if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(vnc_case, cases, a.jobs)) else 1
    if a.suite == "pkg":
        cases = [c for c in PKG_CASES if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(pkg_case, cases, a.jobs)) else 1
    if a.suite == "sshc":
        cases = [c for c in SSHC_CASES if not a.profile or c[0] in a.profile]
        progs = [c for c in (("bf6", "ne2kpci"), ("486dx2", "ne2k")) if not a.profile or c[0] in a.profile]
        only = os.environ.get("SSHC_ONLY", "")  # (SSHC_ONLY=term, prog, filesnet, backup, telnet or serial: that part alone)
        res = []
        if only in ("", "term"):
            res += matrix(sshc_case, cases, a.jobs)
        if only in ("", "prog"):
            res += matrix(sshprog_case, progs, a.jobs)
        if only in ("", "filesnet"):            # Files' remote folders (phase F)
            res += matrix(filesnet_case, cases, a.jobs)
        if only in ("", "backup"):              # Disk Tools' backups on another computer (phase F)
            res += matrix(backup_case, cases, a.jobs)
        if only in ("", "telnet"):              # TELNET.EXE (phase F)
            res += matrix(telnet_case, progs, a.jobs)
        if only in ("", "serial"):              # SERIAL.EXE and API 2.10's serial line (phase F)
            res += matrix(serial_case, progs, a.jobs)
        return 0 if res and all(r[1] for r in res) else 1
    if a.suite == "https":
        cases = [c for c in HTTPS_CASES if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(https_case, cases, a.jobs)) else 1
    if a.suite == "floppy":
        cases = [c for c in FLOPPY_CASES if not a.profile or c[0] in a.profile]
        res = matrix(floppy_case, cases, a.jobs)
        res += matrix(mbr_case, [(p,) for p in ("bf6", "486dx2") if not a.profile or p in a.profile], a.jobs)
        res += matrix(bdisk_case, [c for c in (("bf6", "ne2kpci"), ("486dx2", "ne2k")) if not a.profile or c[0] in a.profile],
                      a.jobs)
        res += matrix(disk_case, [c for c in (("bf6", "ne2kpci", 8), ("486dx2", "ne2k", 40)) if not a.profile or c[0] in a.profile],
                      a.jobs)
        res += matrix(fdboot_case, [(p, k) for p in ("bf6", "486dx2") if not a.profile or p in a.profile
                                    for k in ("floppy", "disk", "disk32")], a.jobs)
        return 0 if all(r[1] for r in res) else 1
    if a.suite == "netapp":
        cases = [c for c in NETAPP_CASES if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(netapp_case, cases, a.jobs)) else 1
    if a.suite == "control":
        cases = [c for c in CONTROL_CASES if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(control_case, cases, a.jobs)) else 1
    if a.suite == "console":
        cases = [c for c in CONSOLE_CASES if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(console_case, cases, a.jobs)) else 1
    if a.suite == "native":
        cases = [c for c in NATIVE_CASES if not a.profile or c[0] in a.profile]
        if os.environ.get("GUI_ONLY"):
            cases = [c for c in cases if c[1] in os.environ["GUI_ONLY"].split(",")]
        return 0 if all(r[1] for r in matrix(native_case, cases, a.jobs)) else 1
    if a.suite == "gui":
        cases = [c for c in GUI_CASES if not a.profile or c[0] in a.profile]
        if os.environ.get("GUI_ONLY"):          # e.g. GUI_ONLY=g200
            cases = [c for c in cases if c[1] in os.environ["GUI_ONLY"].split(",")]
        return 0 if all(r[1] for r in matrix(gui_case, cases, a.jobs)) else 1
    if a.suite == "games":
        cases = [c for c in GAMES_CASES if not a.profile or c[0] in a.profile]
        if os.environ.get("GAMES_ONLY"):
            cases = [c for c in cases if c[1] in os.environ["GAMES_ONLY"].split(",")]
        return 0 if all(r[1] for r in matrix(games_case, cases, a.jobs)) else 1
    if a.suite == "sdlwin":
        cases = [c for c in SDLWIN_CASES if not a.profile or c[0] in a.profile]
        if os.environ.get("SDLWIN_ONLY"):
            cases = [c for c in cases if c[1] in os.environ["SDLWIN_ONLY"].split(",")]
        res = matrix(sdlwin_case, cases, a.jobs)
        if not os.environ.get("SDLWIN_ONLY"):       # ... and full-screen, through GLOS's mixer and the virtual card
            res += matrix(sdlsess_case, [c for c in [("bf6", "g200", "ne2kpci"), ("bf6", "vbe", "ne2kpci")]
                                         if not a.profile or c[0] in a.profile], a.jobs)
        return 0 if all(r[1] for r in res) else 1
    if a.suite == "glwin":
        cases = [c for c in GLWIN_CASES if not a.profile or c[0] in a.profile]
        if os.environ.get("GLWIN_ONLY"):        # e.g. GLWIN_ONLY=g200
            cases = [c for c in cases if c[1] in os.environ["GLWIN_ONLY"].split(",")]
        return 0 if all(r[1] for r in matrix(glwin_case, cases, a.jobs)) else 1
    if a.suite == "audio":
        cases = [c for c in AUDIO_CASES if not a.profile or c[0] in a.profile]
        if os.environ.get("LOOPA_AUDIO_SOUND"):    # e.g. LOOPA_AUDIO_SOUND=cs4236b,cs4232
            cases = [c for c in cases if (c[3] if len(c) > 3 else "sb16") in os.environ["LOOPA_AUDIO_SOUND"].split(",")]
        res = matrix(audio_case, cases, a.jobs)
        if not os.environ.get("LOOPA_AUDIO_SOUND"):     # ... and with the virtual Sound Blaster off: the card handed
            res += matrix(audio_case, [c for c in [("bf6", "g200", "ne2kpci", "sb16", False),      # to a session
                                                   ("bf6", "g200", "ne2kpci", "cs4236b", False)]
                                       if not a.profile or c[0] in a.profile], a.jobs)
        if not os.environ.get("LOOPA_AUDIO_SOUND") or "sharedos" in os.environ["LOOPA_AUDIO_SOUND"].split(","):
            res += matrix(share_dos_case, [c for c in [("bf6", "g200", "ne2kpci")] if not a.profile or c[0] in a.profile],
                          a.jobs)
        if not os.environ.get("LOOPA_AUDIO_SOUND") or "mpuhide" in os.environ["LOOPA_AUDIO_SOUND"].split(","):
            res += matrix(mpu_hidden_case, [c for c in [("bf6", "g200", "ne2kpci")] if not a.profile or c[0] in a.profile],
                          a.jobs)
        if not os.environ.get("LOOPA_AUDIO_SOUND") or "off" in os.environ["LOOPA_AUDIO_SOUND"].split(","):
            res += matrix(crystal_off_case, [c[:3] for c in AUDIO_CASES if len(c) > 3
                                             and (not a.profile or c[0] in a.profile)][:1], a.jobs)
        if not os.environ.get("LOOPA_AUDIO_SOUND") or "wss" in os.environ["LOOPA_AUDIO_SOUND"].split(","):
            res += matrix(crystal_wss_case, [c for c in [("bf6", "g200", "ne2kpci")] if not a.profile or c[0] in a.profile],
                          a.jobs)
        if not os.environ.get("LOOPA_AUDIO_SOUND"):     # the virtual Sound Blaster: on an SB16, on a Crystal chip, on
            vsb = [("bf6", "g200", "ne2kpci", "sb16", True), ("bf6", "g200", "ne2kpci", "cs4236b", True),   # the 486;
                   ("486dx2", "vbe", "ne2k", "sb16", True), ("bf6", "g200", "ne2kpci", "sb16", False),     # and off,
                   ("bf6", "g200", "ne2kpci", "sb16", "direct")]                                         # in direct mode
            res += matrix(vsb_case, [c for c in vsb if not a.profile or c[0] in a.profile], a.jobs)
        return 0 if all(r[1] for r in res) else 1
    if a.suite == "joy":
        cases = [c for c in JOY_CASES if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(joy_case, cases, a.jobs)) else 1
    if a.suite == "gpu":
        cases = [c for c in GPU_CASES if not a.profile or c[0] in a.profile]
        if os.environ.get("GPU_ONLY"):          # e.g. GPU_ONLY=g200
            cases = [c for c in cases if c[1] in os.environ["GPU_ONLY"].split(",")]
        return 0 if all(r[1] for r in matrix(gpu_case, cases, a.jobs)) else 1
    if a.suite == "display":
        cases = [c for c in DISPLAY_CASES if not a.profile or c[0] in a.profile]
        res = [] if os.environ.get("DISPLAY_ONLY") == "refresh" else matrix(display_case, cases, a.jobs)
        res += matrix(refresh_case, [c for c in REFRESH_CASES if not a.profile or c[0] in a.profile], a.jobs)
        return 0 if all(r[1] for r in res) else 1
    if a.suite == "apps":
        cases = [c for c in APPS_CASES if not a.profile or c[0] in a.profile]
        res = matrix(apps_case, cases, a.jobs)
        res += matrix(apps_run, [(p, b) for p in a.profile or PROFILES for b in a.boot or ["default"]], a.jobs)
        return 0 if all(r[1] for r in res) else 1
    if a.suite == "m5exit":
        return 0 if all(r[1] for r in matrix(exit_case, EXIT_CASES, a.jobs)) else 1
    if a.suite == "gdb":
        cases = [c for c in [("bf6", "ne2kpci"), ("486dx2", "ne2k")] if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(gdb_case, cases, a.jobs)) else 1
    if a.suite == "input":
        return 0 if all(r[1] for r in matrix(input_case, [c for c in INPUT_CASES if not a.profile or c[0] in a.profile],
                                             a.jobs)) else 1
    if a.suite == "shot":
        cases = [c for c in SHOT_CASES if not a.profile or c[0] in a.profile]
        if os.environ.get("SHOT_ONLY"):         # e.g. SHOT_ONLY=SHOTTEST-bf6-vbe
            cases = [c for c in cases if "%s-%s-%s" % (c[3], c[0], c[1]) in os.environ["SHOT_ONLY"].split(",")]
        return 0 if all(r[1] for r in matrix(shot_case, cases, a.jobs)) else 1
    if a.suite == "sess" and os.environ.get("SESS_ONLY") == "direct":   # (the direct-mode cases alone)
        return 0 if all(r[1] for r in matrix(sess_direct, combos, a.jobs)) else 1
    if a.suite == "sess" and os.environ.get("SESS_ONLY") == "kill":     # (the kill's cases alone)
        return 0 if all(r[1] for r in matrix(sess_kill, combos, a.jobs)) else 1
    if a.suite == "sess":
        res = matrix(sess, [(p, b, h) for p, b in combos for h in ("base", "run", "shell")], a.jobs)
        res += matrix(sess_prof, combos, a.jobs)
        res += matrix(sess_direct, combos, a.jobs)
        res += matrix(sess_kill, combos, a.jobs)
        res += matrix(sess_agent, [c for c in SESS_AGENT if not a.profile or c[0] in a.profile], a.jobs)
        res += matrix(panic_case, [c for c in SESS_AGENT if not a.profile or c[0] in a.profile], a.jobs)
        res += matrix(panic_case, [c + ("stuck",) for c in SESS_AGENT if not a.profile or c[0] in a.profile], a.jobs)
        res += matrix(panic_case, [c + ("fault",) for c in SESS_AGENT if not a.profile or c[0] in a.profile], a.jobs)
        return 0 if all(r[1] for r in res) else 1
    if a.suite == "dpmi":
        res = matrix(dpmi, combos, a.jobs) + matrix(dpmiconf, combos, a.jobs) + matrix(lazy, combos, a.jobs)
        res += matrix(lazy_oom, combos, a.jobs)
        res += matrix(cachewc, combos, a.jobs) + matrix(rmdeep, combos, a.jobs)
        res += matrix(dpmi_hello, [(b,) for b in a.boot or BOOTS], a.jobs)
        return 0 if all(r[1] for r in res) else 1
    if a.suite == "tpx":
        return 0 if all(r[1] for r in matrix(tpx, combos, max(1, a.jobs // 2))) else 1
    if a.suite == "dpmi16":
        return 0 if all(r[1] for r in matrix(dpmiconf16, combos, max(1, a.jobs // 2))) else 1
    if a.suite == "djtst":
        return 0 if all(r[1] for r in matrix(djtst, combos, max(1, a.jobs // 2))) else 1
    if a.suite == "ecm":
        return 0 if all(r[1] for r in matrix(ecm, combos, max(1, a.jobs // 2))) else 1
    if a.suite == "hdpmireg":
        return 0 if all(r[1] for r in matrix(hdpmireg, combos, max(1, a.jobs // 2))) else 1
    if a.suite == "dpmitools":
        return 0 if all(r[1] for r in matrix(dpmi_tools, [(b,) for b in a.boot or BOOTS], a.jobs)) else 1
    if a.suite == "net":
        return 0 if all(r[1] for r in matrix(net, NET_CASES, a.jobs)) else 1
    if a.suite == "shell":
        return 0 if all(r[1] for r in matrix(shell, combos, a.jobs)) else 1
    if a.suite == "int2f":
        return 0 if all(r[1] for r in matrix(int2f_exit, combos, a.jobs)) else 1
    if a.suite == "fmsynth":                    # (sdk/fm on plain DOS and in a GLOS session: bf6 raw)
        cases = [b for b in ([a.boot] if a.boot else ["default"])]
        return 0 if all(r[1] for r in matrix(lambda b: fmsynth_case(b), [(b,) for b in cases], a.jobs)) else 1
    if a.suite == "mem":
        res = matrix(mem, combos, a.jobs) + matrix(int2f_exit, combos, a.jobs) + matrix(mempage, combos, a.jobs)
        return 0 if all(r[1] for r in res) else 1
    if a.suite == "xfer":                       # (the DOS server's buffer at the top: bf6 raw, the 486 with HIMEMX)
        cases = combos if (a.profile or a.boot) else [("bf6", "default"), ("486dx2", "himemx")]
        return 0 if all(r[1] for r in matrix(xfer_case, cases, a.jobs)) else 1
    if a.suite == "api":                        # (API 2.0: bf6 raw, the 486 with HIMEMX)
        if os.environ.get("API_ONLY") == "net":     # (API_ONLY=net: the network's case alone)
            wins = [c for c in [("bf6", "g200", "ne2kpci"), ("486dx2", "vbe", "ne2k")] if not a.profile or c[0] in a.profile]
            return 0 if all(r[1] for r in matrix(api_net_case, wins, a.jobs)) else 1
        if os.environ.get("API_ONLY") in ("job", "audio", "midi", "set", "sched", "cap", "dbg", "sec"):  # (one of
            wins = [c for c in [("bf6", "g200", "ne2kpci"), ("486dx2", "vbe", "ne2k")] if not a.profile or c[0] in a.profile]
            fn = {"job": api_job_case, "audio": api_audio_case, "midi": api_midi_case,   # the window cases' groups)
                  "set": api_set_case, "sched": api_sched_case, "cap": api_cap_case, "dbg": api_dbg_case,
                  "sec": api_sec_case}[os.environ["API_ONLY"]]
            if os.environ["API_ONLY"] in ("audio", "midi"):
                wins += [w + ("cs4236b",) for w in wins[:1]]
            if os.environ["API_ONLY"] == "sched":
                wins = [(c[0], c[2]) for c in wins]
            return 0 if all(r[1] for r in matrix(fn, wins, a.jobs)) else 1
        cases = combos if (a.profile or a.boot) else [("bf6", "default"), ("486dx2", "himemx")]
        res = matrix(api_case, cases, a.jobs)
        res += matrix(api_lfn_case, cases, a.jobs)      # ... and long names, with DOSLFN loaded before GLOS
        if not a.boot:                          # ... and its windows under the user's hands, on a Matrox card and VBE
            wins = [c for c in [("bf6", "g200", "ne2kpci"), ("486dx2", "vbe", "ne2k")] if not a.profile or c[0] in a.profile]
            res += matrix(api_win_case, wins, a.jobs)
            res += matrix(api_set_case, wins, a.jobs)   # ... and its settings, theme and saver as they change
            res += matrix(api_dnd_case, wins, a.jobs)   # ... and two of them dragging and dropping, and the clipboard
            res += matrix(api_shell_case, wins, a.jobs) # ... and the shell: the tray, notifications, its events
            res += matrix(api_sched_case, [(c[0], c[2]) for c in wins], a.jobs)    # ... and the schedule, run by the kernel
            res += matrix(api_job_case, wins, a.jobs)   # ... and programs run for the app: JOB
            res += matrix(api_audio_case, wins + [w + ("cs4236b",) for w in wins[:1]], a.jobs)    # ... and sound
            res += matrix(api_midi_case, wins + [w + ("cs4236b",) for w in wins[:1]], a.jobs)     # ... and MIDI
            res += matrix(api_net_case, wins, a.jobs)   # ... and the network
            res += matrix(api_cap_case, wins, a.jobs)   # ... and a child's window seen and driven
            res += matrix(api_dbg_case, wins, a.jobs)   # ... and a program debugged
            res += matrix(api_sec_case, wins, a.jobs)   # ... and secrets kept
        return 0 if all(r[1] for r in res) else 1
    if a.suite == "nboot" and os.environ.get("NBOOT_ONLY") == "dual":     # (one part of it, while it is worked on)
        cases = [c for c in [("bf6", "ne2kpci"), ("486dx2", "ne2k")] if not a.profile or c[0] in a.profile]
        if os.environ.get("NBOOT_MSDOS"):
            cases = [c + (True,) for c in cases if c[0] == "bf6"]
        return 0 if all(r[1] for r in matrix(nboot_dual_case, cases, a.jobs)) else 1
    if a.suite == "nboot" and os.environ.get("NBOOT_ONLY") == "upgrade":  # (a hosted GLOS made native on its volume)
        cases = [c + (f,) for c in [("bf6", "ne2kpci"), ("486dx2", "ne2k")] if not a.profile or c[0] in a.profile
                 for f in (16, 32) if c[0] == "bf6" or f == 16]       # (the 486's FAT16 alone, as in the suite)
        if os.environ.get("NBOOT_MSDOS"):
            cases = [c[:2] + (32, True) for c in cases if c[0] == "bf6" and c[2] == 32]
        return 0 if all(r[1] for r in matrix(nboot_upgrade_case, cases, a.jobs)) else 1
    if a.suite == "nboot" and os.environ.get("NBOOT_ONLY") == "setuptext":    # (the on-PC installer alone)
        cases = [c for c in [("bf6", "ne2kpci"), ("486dx2", "ne2k")] if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(nboot_setup_text_case, cases, a.jobs)) else 1
    if a.suite == "nboot" and os.environ.get("NBOOT_ONLY") == "setup":    # (the setup floppy with no DOS alone)
        cases = [c for c in [("bf6", "ne2kpci"), ("486dx2", "ne2k")] if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(nboot_setup_case, cases, a.jobs)) else 1
    if a.suite == "nboot" and os.environ.get("NBOOT_ONLY") == "fda":      # (a floppy drive as A: alone)
        cases = [c for c in [("bf6", "ne2kpci"), ("486dx2", "ne2k")] if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(nboot_fda_case, cases, a.jobs)) else 1
    if a.suite == "nboot" and os.environ.get("NBOOT_ONLY") == "dos":      # (GLOS's own DOS alone: DOSDIFF, NDOSTEST)
        cases = [c for c in [("bf6", "ne2kpci"), ("486dx2", "ne2k")] if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(nboot_dos_case, cases, a.jobs)) else 1
    if a.suite == "nboot":                      # (native boot: the bf6, the 486)
        cases = [c for c in [("bf6", None), ("486dx2", None)] if not a.profile or c[0] in a.profile]
        res = matrix(nboot_case, cases, a.jobs)
        cases = [c for c in [("bf6", "ne2kpci"), ("486dx2", "ne2k")] if not a.profile or c[0] in a.profile]
        res += matrix(nboot_dos_case, cases, a.jobs)
        cases = [c + (True,) for c in cases]    # (C: by the BIOS's calls: a start from a USB stick's way)
        res += matrix(nboot_dos_case, cases, a.jobs)
        cases = [c for c in [("bf6", "ne2kpci", True), ("486dx2", "ne2k", False)] if not a.profile or c[0] in a.profile]
        res += matrix(nboot_install_case, cases, a.jobs)        # (DISK n INSTALL, and a start from what it made)
        cases = [c for c in [("bf6", "ne2kpci"), ("486dx2", "ne2k")] if not a.profile or c[0] in a.profile]
        res += matrix(nboot_floppy_case, cases, a.jobs)         # (from a drive of the floppies' numbers)
        res += matrix(nboot_fda_case, cases, a.jobs)            # (from the disk, a floppy drive as A: beside it)
        res += matrix(nboot_setup_case, cases, a.jobs)          # (the setup floppy with no DOS: the 486 for 13 min)
        res += matrix(nboot_setup_text_case, cases, a.jobs)     # (... and its installer at the PC itself)
        res += matrix(nboot_dual_case, cases, a.jobs)           # (GLOS beside another system: the start-up menu)
        res += matrix(nboot_dual_case, [c + (True,) for c in cases if c[0] == "bf6"], a.jobs)  # (... beside MS-DOS 7.1)
        res += matrix(nboot_upgrade_case, [c + (f,) for c in cases for f in (16, 32) if c[0] == "bf6" or f == 16],
                      a.jobs)                   # (a hosted GLOS made to start by itself on its own volume)
        res += matrix(nboot_upgrade_case, [c + (32, True) for c in cases if c[0] == "bf6"], a.jobs)    # (... MS-DOS 7.1's)
        return 0 if all(r[1] for r in res) else 1
    if a.suite == "cdrom":                      # (N4's CD-ROM natively: the bf6, the 486)
        cases = [c for c in [("bf6", "ne2kpci"), ("486dx2", "ne2k")] if not a.profile or c[0] in a.profile]
        res = matrix(cdrom_case, cases, a.jobs)
        res += matrix(cdimage_case, cases, a.jobs)              # (images as drives: no CD-ROM drive needed)
        res += matrix(xdisk_case, cases, a.jobs)                # (disks that come and go: USB storage's way in)
        res += matrix(ems_case, cases, a.jobs)                  # (EMS: GLOS's own LIM 4.0 manager)
        res += matrix(card_case, [c for c in cases if c[0] == "bf6"], a.jobs)    # ([display] card's setting)
        res += matrix(cdrom_audio_case, [c for c in cases if c[0] == "bf6"], a.jobs)    # (the 486's board: no sound)
        res += matrix(cdimage_audio_case, [c for c in cases if c[0] == "bf6"], a.jobs)   # (an image's audio)
        res += matrix(cdboot_case, [c + (f,) for c in cases for f in (False, True) if c[0] == "bf6" or not f],
                      a.jobs)                   # (the boot CD: all the disk; on the bf6 beside a volume too)
        return 0 if all(r[1] for r in res) else 1
    if a.suite == "ndos":                       # (native machines: the bf6 with VME, the 486 without)
        cases = [c for c in [("bf6", "ne2kpci"), ("486dx2", "ne2k")] if not a.profile or c[0] in a.profile]
        res = matrix(ndos_case, cases, a.jobs)
        if NATIVE:                              # (N6a: machines side by side on GLOS's own drives, a native boot's;
            res += matrix(ndos_side_case, cases, a.jobs)    # N6b: each machine's own devices)
            res += matrix(ndos_dev_case, cases, a.jobs)
            res += matrix(ndos_text_case, cases, a.jobs)    # (N6c: a machine's text screen through xterm)
            res += matrix(ndos_shell_case, cases, a.jobs)   # (N6c: the shell's programs in machines, seamless)
            res += matrix(ndos_dpmi_case, cases, a.jobs)    # (N6d: a DPMI client in a machine)
            res += matrix(ndos_ext_case, cases, a.jobs)     # (N6d: XMS and EMS in machines)
        return 0 if all(r[1] for r in res) else 1
    if a.suite == "thr":                        # (an app's own threads: the bf6, and the 486)
        cases = [c for c in [("bf6", "ne2kpci"), ("486dx2", "ne2k")] if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(thr_case, cases, a.jobs)) else 1
    if a.suite == "mem-page":
        return 0 if all(r[1] for r in matrix(mempage, combos, a.jobs)) else 1
    if a.suite == "umb":                        # (the bf6: a 440BX, which UMBPCI knows; MGA-Glide's umbpci boot)
        return 0 if all(r[1] for r in matrix(umb, [("bf6", "umbpci")], a.jobs)) else 1
    if a.suite == "umaprobe":
        cases = [c for c in UMA_CASES if not a.profile or c[0] in a.profile]
        return 0 if all(r[1] for r in matrix(umaprobe, cases, a.jobs)) else 1
    if a.suite == "cache":                      # (bf6 with HIMEMX and the 486 raw, unless asked)
        cc = combos if (a.profile or a.boot) else [("bf6", "default" if NATIVE else "himemx"), ("486dx2", "default")]
        return 0 if all(r[1] for r in matrix(cache, cc, a.jobs)) else 1
    if a.suite == "sched":
        return 0 if all(r[1] for r in matrix(lambda p, b: m2(p, b, True), combos, a.jobs)) else 1
    if a.suite == "hostile":
        return 0 if all(r[1] for r in matrix(hostile, combos, a.jobs)) else 1
    ok = True
    for p in a.profile or PROFILES:
        for b in a.boot or BOOTS:
            try:
                ok &= m1(p, b)
            except HostedOnly as why:           # (natively, as matrix says it: M1 is GLOS.EXE started from DOS)
                print("  %-22s SKIP hosted only (%s)" % ("m1 %s-%s" % (p, b), why), flush=True)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
