#!/usr/bin/env python3
"""tools/pkg/pkg.py and the shared toolkit (docs/v1/shared-toolkit-plan.md S9): a package's GUI.SHL needs, read from its
programs and written into its zip's GLOSPKG.INI (make) and its index line (index).

    python3 tests/host/pkgtool_test.py          (in make host-test-run: build/dj/SHLTEST.EXE and SHLNEXT.EXE built,
                                                 the first linked with the toolkit's stub for 1.n, the second with the
                                                 test library's, 1.(n+1); DJGPP's strip, as pkg.py make uses it)

No key is made or used (the index's signature is the pkg suite's, Loop A's, and the dev container has no
cryptography module): make and index_text alone."""
import os
import shutil
import struct
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools", "pkg"))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import pkg                                      # noqa: E402
import shipstrip                                # noqa: E402

fails = 0


def check(name, ok, what=""):
    global fails
    print("pkgtool_test %s %s%s" % (name, "ok" if ok else "FAIL", "" if ok else ": " + what))
    if not ok:
        fails += 1


def refused(fn, *args):
    """fn's SystemExit's words, or None if it went through"""
    try:
        fn(*args)
    except SystemExit as e:
        return str(e)
    return None


def minor(path):
    return struct.unpack_from("<HH", open(path, "rb").read(20), 16)


def main():
    d = tempfile.mkdtemp(prefix="pkgtool-")
    shltest, shlnext = (os.path.join(ROOT, "build", "dj", n) for n in ("SHLTEST.EXE", "SHLNEXT.EXE"))
    n = minor(os.path.join(ROOT, "build", "sdk", "GUI.SHL"))
    n1 = minor(os.path.join(ROOT, "build", "sdk", "next", "GUI.SHL"))
    # The minor each program's stub keeps: its SDK's.
    check("need-1n", pkg.toolkit_need(shltest) == n[1], "%r, GUI.SHL %r" % (pkg.toolkit_need(shltest), n))
    check("need-1n1", pkg.toolkit_need(shlnext) == n1[1] and n1[1] == n[1] + 1, "%r, next %r" % (
        pkg.toolkit_need(shlnext), n1))
    txt = os.path.join(d, "README.TXT")
    open(txt, "wb").write(b"MZ not a program\r\n" * 8)
    check("need-none", pkg.toolkit_need(txt) is None and pkg.toolkit_need(os.path.join(ROOT, "tools", "pkg", "GLOS.PUB"))
          is None)
    bare = os.path.join(d, "BARE.EXE")
    check("stripped-made", shipstrip.strip_to(shlnext, bare))
    why = refused(pkg.toolkit_need, bare)
    check("stripped-refused", why is not None and "no symbols" in why, repr(why))

    def make(name, ini, progs, extra=()):
        src = os.path.join(d, "src-" + name)
        os.makedirs(src)
        open(os.path.join(src, "GLOSPKG.INI"), "wb").write(ini)
        for dst, p in progs:
            shutil.copy(p, os.path.join(src, dst))
        for dst, data in extra:
            open(os.path.join(src, dst), "wb").write(data)
        out = os.path.join(d, "%s.ZIP" % name)
        why = refused(pkg.cmd_make, src, out)
        got = zipfile.ZipFile(out).read("GLOSPKG.INI") if why is None else None
        return why, got, open(os.path.join(src, "GLOSPKG.INI"), "rb").read(), out

    ini = b"; NOTES' package\r\n[package]\r\nname = NOTES\r\nversion = 1.2\r\nsummary = Notes\r\n\r\n[program NOTES.EXE]\r\n" \
          b"title = Notes\r\n"
    # Two programs, 1.n and 1.(n+1): the zip's GLOSPKG.INI needs the newer, put after [package]'s head; DIR's as it was.
    why, got, kept, out = make("two", ini, [("NOTES.EXE", shltest), ("NEXT.EXE", shlnext)], [("README.TXT", b"hi\r\n")])
    want = ini.replace(b"[package]\r\n", b"[package]\r\nneeds = GUI-1.%d\r\n" % n1[1])
    check("make-needs", why is None and got == want, "%r %r" % (why, got))
    check("make-dir-kept", kept == ini)
    with zipfile.ZipFile(out) as z:
        check("make-stripped", z.read("NEXT.EXE") == open(bare, "rb").read() and z.read("README.TXT") == b"hi\r\n")
    # No program of the shared toolkit: GLOSPKG.INI as it was, byte for byte.
    why, got, kept, plain = make("plain", ini, [], [("README.TXT", b"hi\r\n")])
    check("make-plain", why is None and got == ini, "%r %r" % (why, got))
    # The author's needs: kept where it asks for more, raised where the programs need more, other libraries kept.
    lf = ini.replace(b"\r\n", b"\n")
    why, got, _, _ = make("lower", lf.replace(b"[package]\n", b"[package]\nneeds = GUI-1.0\n"), [("NEXT.EXE", shlnext)])
    check("make-raised", why is None and got == lf.replace(b"[package]\n", b"[package]\nneeds = GUI-1.%d\n" % n1[1]),
          "%r %r" % (why, got))
    why, got, _, _ = make("higher", lf.replace(b"version = 1.2\n", b"version = 1.2\nneeds = GUI-1.99\n"),
                          [("NEXT.EXE", shlnext)])
    check("make-kept", why is None and got == lf.replace(b"version = 1.2\n", b"version = 1.2\nneeds = GUI-1.99\n"),
          "%r %r" % (why, got))
    why, got, _, _ = make("other", lf.replace(b"[package]\n", b"[package]\nneeds = foo-2.3\n"), [("NEXT.EXE", shlnext)])
    check("make-other-lib", why is None and got == lf.replace(b"[package]\n", b"[package]\nneeds = FOO-2.3 GUI-1.%d\n"
                                                              % n1[1]), "%r %r" % (why, got))
    why, _, _, _ = make("badword", lf.replace(b"[package]\n", b"[package]\nneeds = GUI1.0\n"), [])
    check("make-bad-word", why is not None and "GUI1.0" in why, repr(why))
    why, _, _, _ = make("major", lf.replace(b"[package]\n", b"[package]\nneeds = GUI-2.0\n"), [("NEXT.EXE", shlnext)])
    check("make-other-major", why is not None and "GUI-2.x" in why, repr(why))
    why, _, _, _ = make("bare", ini, [("NEXT.EXE", bare)])
    check("make-stripped-refused", why is not None and "no symbols" in why, repr(why))
    # The index: the needs as its line's last field, a package without them its six fields as before.
    repo = os.path.join(d, "repo")
    os.makedirs(repo)
    shutil.copy(out, os.path.join(repo, "NOTES.ZIP"))
    shutil.copy(plain, os.path.join(repo, "PLAIN.ZIP"))
    lines = pkg.index_text(repo).decode("latin-1").split("\n")
    check("index-needs", lines[0] == "GLOS-PKG-INDEX 1" and len(lines) == 4 and lines[3] == ""
          and lines[1].split("\t")[4:] == ["NOTES.ZIP", "Notes", "GUI-1.%d" % n1[1]]
          and lines[2].split("\t")[4:] == ["PLAIN.ZIP", "Notes"], repr(lines))
    # with_needs on its own: the section last in the file, no line end after it.
    check("with-needs-last", pkg.with_needs("[x]\na=1\n[package]\nname = A", {"GUI": (1, 3)})
          == "[x]\na=1\n[package]\nneeds = GUI-1.3\nname = A")
    shutil.rmtree(d)
    print("pkgtool_test: %d failures" % fails)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
