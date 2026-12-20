#!/usr/bin/env python3
"""PKG's source for the GUI scripts that ask for it with a line `#fixture pkgsrc` (pkg-*.txt): on a copy of the
scripts' drives, a FreeDOS source on the host's made-up network (tests/host/pkgshim.c: http://pkg.shim/fd/ is
DRIVES/net/pkg.shim/fd/, served a kilobyte a tenth of a second) named in C:\\GLOS\\PKG\\SOURCES.TXT, with two packages:
SLOWPKG 1.1 (BIN\\SLOWPKG.COM, 20,000 bytes stored, and DOC\\SLOWPKG.TXT; a SOURCE folder PKG leaves out: about two
seconds to download) and TINY 1.0 (TINY.TXT); and TINY 0.9 installed already, as PKG installs one (its list in
C:\\GLOS\\PKG\\TINY.LST, its file in C:\\OLD), for Upgrade All. A FreeDOS source is unsigned, so nothing here needs a
key. Made by the Makefile's gui-goldens-run before each run of such a script; so the scripts are #host-only.

    python3 tests/gui/mkpkgsrc.py DRIVES          (DRIVES: GLOS_HOST_DRIVES's directory, build/host/gui-drives)"""
import io
import os
import sys
import zipfile
import zlib

if len(sys.argv) != 2:
    sys.exit("usage: mkpkgsrc.py DRIVES")
drives = sys.argv[1]
WHEN = (2026, 12, 20, 12, 0, 0)


def zip_of(files):
    """a zip of (name, bytes, deflated) in that order, of one date: its bytes"""
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w") as z:
        for name, data, deflated in files:
            info = zipfile.ZipInfo(name, WHEN)
            info.compress_type = zipfile.ZIP_DEFLATED if deflated else zipfile.ZIP_STORED
            info.external_attr = 0o644 << 16
            z.writestr(info, data)
    return out.getvalue()


def made_up(n, seed):
    """n bytes that don't deflate (a linear congruential generator's), the same each time"""
    out, x = bytearray(n), seed
    for i in range(n):
        x = (x * 1103515245 + 12345) & 0x7FFFFFFF
        out[i] = (x >> 16) & 255
    return bytes(out)


src = os.path.join(drives, "net", "pkg.shim", "fd")
os.makedirs(src, exist_ok=True)
slow = zip_of([("BIN/SLOWPKG.COM", made_up(20000, 7), False),
               ("DOC/SLOWPKG.TXT", b"SLOWPKG: a package served slowly\r\n", True),
               ("SOURCE/SLOWPKG/SLOWPKG.ASM", b"; its source, left out\r\n", True)])
tiny = zip_of([("TINY.TXT", b"tiny 1.0\r\n", True)])
open(os.path.join(src, "slowpkg.zip"), "wb").write(slow)
open(os.path.join(src, "tiny.zip"), "wb").write(tiny)
open(os.path.join(src, "index.lst"), "wb").write(
    b"FD-REPOv1\n"
    + b"slowpkg\t1.1\tA package served slowly\t%08x\n" % zlib.crc32(slow)
    + b"tiny\t1.0\tA small one\t%08x\n" % zlib.crc32(tiny))
pkg = os.path.join(drives, "C", "GLOS", "PKG")
os.makedirs(pkg, exist_ok=True)
open(os.path.join(pkg, "SOURCES.TXT"), "wb").write(b"freedos http://pkg.shim/fd/\r\n")
open(os.path.join(pkg, "TINY.LST"), "wb").write(
    b"GLOS-PKG-LIST 1\r\nname TINY\r\nversion 0.9\r\nsource freedos http://pkg.shim/fd/\r\n"
    b"file C:\\OLD\\TINY.TXT\r\ndir C:\\OLD\r\n")
os.makedirs(os.path.join(drives, "C", "OLD"), exist_ok=True)
open(os.path.join(drives, "C", "OLD", "TINY.TXT"), "wb").write(b"tiny 0.9\r\n")
