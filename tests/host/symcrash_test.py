#!/usr/bin/env python3
"""tools/symcrash.py on made-up crash reports (the shared toolkit's S6, docs/v1/shared-toolkit-plan.md 10 and 11.2):
the library's addresses named from its link (build/sdk/GUI.COF) beside the program's own, by --lib or found in the
build by the report's `lib name= ver= stamp= at=` line (kernel/dbg/crash.c).

    python3 tests/host/symcrash_test.py BUILD_SDK     (BUILD_SDK: build/sdk, with GUI.COF and GUI.SHL; make shlib)

The program's symbols are a made-up nm list (--sym), so no app is built for it. The library's addresses are its own
link's (two functions of the toolkit, read from GUI.COF by symcrash.py's own reader): a report with EIP in gfx_fill
and gui_button's return address on the stack, a word in the program's main, and words in neither."""
import os
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import symcrash                                 # noqa: E402

fails = 0


def check(name, ok, what=""):
    global fails
    print("symcrash_test %s %s%s" % (name, "ok" if ok else "FAIL", "" if ok else ": " + what))
    if not ok:
        fails += 1


def run(*args):
    p = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "symcrash.py")] + list(args),
                       capture_output=True, text=True)
    return p.returncode, p.stdout, p.stderr


def main():
    sdk = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "sdk")
    cof, shl = os.path.join(sdk, "GUI.COF"), os.path.join(sdk, "GUI.SHL")
    syms, (lo, hi) = symcrash.coff_symbols(cof)
    at = dict((n, a) for a, n in syms)
    h = open(shl, "rb").read(64)
    major, minor = struct.unpack_from("<HH", h, 16)
    stamp = "%08x" % struct.unpack_from("<I", h, 44)[0]
    ver = "%d.%d" % (major, minor)
    fill, button = at["_gfx_fill"], at["_gui_button"]
    check("library-link", lo == 0x7F400000 and lo < fill < hi and lo < button < hi,
          "text %x-%x gfx_fill %x gui_button %x" % (lo, hi, fill, button))
    eip, ret, mine = fill + 0x12, button + 0x20, 0x2E790 + 0x10
    d = tempfile.mkdtemp(prefix="symcrash-")
    sym = os.path.join(d, "PROG.SYM")           # (nm's list of a made-up program: its text from 19E8h to etext)
    open(sym, "w").write("000019e8 T start\n0002e790 T _main\n0002e800 T _other\n0002eaa0 T etext\n00034e00 B _bss\n")

    def report(name, lib_line, crlf=True, tagged=False):
        lines = ["why=exception vec=0e err=0004 prog=C:\\TEST\\PROG.EXE psp=1234 bits=32 mode=pm",
                 "cs:eip=00af:%08x ss:esp=00b7:0008ff00 eflags=00010246 cr2=00000004" % eip,
                 "eax=00000000 ebx=00000000 ecx=00000000 edx=00000000 esi=00000000 edi=00000000 ebp=00000000",
                 "code=8b 40 04 c3", "stack=%08x %08x 00000001 deadbeef" % (ret, mine)]
        if lib_line:
            lines.append(lib_line)
        lines += ["seg cs=00af base=00400000 limit=ffffffff", "handlers=0 lstack=0 nesting=0"]
        if tagged:                              # (a serial log: GLOS-CRASH lines among others)
            lines = ["GLOS-VM something"] + ["GLOS-CRASH " + l for l in lines] + ["GLOS-CRASH file=C:\\TEST\\CRASH\\"
                                                                                 "CRASH000.TXT", "GLOS-APP end"]
        path = os.path.join(d, name)
        open(path, "wb").write(("\r\n" if crlf else "\n").join(lines).encode("latin-1") + b"\r\n")
        return path

    want = ["why=exception vec=0e", "eip   %08x  GUI:_gfx_fill+0x12" % eip,
            "stack %08x  GUI:_gui_button+0x20" % ret, "stack %08x  _main+0x10" % mine]

    def lines(out):
        return [l for l in out.split("\n") if l]

    # The report's library found in the build by its stamp: GUI.COF beside the GUI.SHL that ran.
    good = report("CRASH000.TXT", "lib name=GUI ver=%s stamp=%s at=7f400000" % (ver, stamp))
    rc, out, err = run(good, "--sym", sym)
    got = lines(out)
    check("found-by-stamp", rc == 0 and got[:1] + got[2:] == want and got[1].startswith("lib   GUI %s stamp=%s: " % (
        ver, stamp)) and got[1].endswith("GUI.COF") and not err, "rc=%d out=%r err=%r" % (rc, out, err))
    # --lib, the same names; the words in neither the program's code nor the library's left out.
    rc, out, err = run(good, "--sym", sym, "--lib", cof)
    got = lines(out)
    check("lib-given", rc == 0 and got[:1] + got[2:] == want and got[1] == "lib   GUI %s stamp=%s: %s" % (ver, stamp, cof)
          and "deadbeef" not in out and "00000001" not in out and not err, "rc=%d out=%r err=%r" % (rc, out, err))
    # A serial log, LF, two reports: the second a crash in the program alone (no lib line: the window's words aren't
    # the library's to name, nor the program's).
    log = report("serial.log", "lib name=GUI ver=%s stamp=%s at=7f400000" % (ver, stamp), crlf=False, tagged=True)
    text = open(log, "rb").read().replace(("%08x" % eip).encode(), b"0002e805").replace(b"stack=%08x" % ret, b"stack=")
    text = text.replace(b"GLOS-CRASH lib name=", b"GLOS-CRASH xlib name=")
    open(log, "ab").write(text)
    rc, out, err = run(log, "--sym", sym)
    got = lines(out)
    check("two-reports", rc == 0 and len(got) == 8 and got[:1] + got[2:5] == want
          and got[5:] == ["why=exception vec=0e", "eip   0002e805  _other+0x5", "stack %08x  _main+0x10" % mine],
          "rc=%d out=%r err=%r" % (rc, out, err))
    # Another stamp: GUI.COF used all the same, with a warning (its names may be wrong).
    other = report("CRASH001.TXT", "lib name=GUI ver=%s stamp=0badf00d at=7f400000" % ver)
    rc, out, err = run(other, "--sym", sym)
    check("stamp-differs", rc == 0 and lines(out)[2:] == want[1:] and "stamp 0badf00d" in err and "may be wrong" in err,
          "rc=%d out=%r err=%r" % (rc, out, err))
    rc, out, err = run(other, "--sym", sym, "--lib", cof)
    check("lib-stamp-differs", rc == 0 and lines(out)[2:] == want[1:] and "is stamp 0badf00d" in err
          and stamp in err, "rc=%d out=%r err=%r" % (rc, out, err))
    # The library's names alone (--lib, no program's): its words named, the program's EIP-less words left out.
    rc, out, err = run(good, "--lib", cof)
    got = lines(out)
    check("lib-alone", rc == 0 and got[2:] == want[1:3] and not err, "rc=%d out=%r err=%r" % (rc, out, err))
    # A library the build hasn't: its window's addresses said to be its, unnamed.
    rc, out, err = run(report("CRASH002.TXT", "lib name=XYZ ver=1.3 stamp=12345678 at=7f400000"), "--sym", sym)
    got = lines(out)
    check("lib-unknown", rc == 0 and got[1] == "lib   XYZ 1.3 stamp=12345678: no XYZ.COF (--lib)"
          and got[2:] == ["eip   %08x  XYZ:?" % eip, "stack %08x  XYZ:?" % ret, "stack %08x  _main+0x10" % mine],
          "rc=%d out=%r err=%r" % (rc, out, err))
    # Nothing to name with: refused.
    rc, out, err = run(good)
    check("needs-symbols", rc != 0 and "--lib alone" in err, "rc=%d err=%r" % (rc, err))
    print("symcrash_test: %d failures" % fails)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
