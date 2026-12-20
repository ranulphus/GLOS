#!/usr/bin/env python3
"""PKG's packages that need GLOS's shared toolkit (the shared toolkit's S9, docs/v1/shared-toolkit-plan.md), for the GUI
script that asks for them with a line `#fixture pkgtool` (pkg-toolkit.txt), on a copy of the scripts' drives:
- GLOS's GUI.SHL as an older GLOS has it: C:\\GLOS\\GUI.SHL, its header alone, saying GUI 1.0 (tests/host/pkgshim.c's
  MODULES INFO reads it as the kernel's INFO reads the file's header);
- a signed GLOS source on the host's made-up network (http://pkg.shim/glos/: DRIVES/net/pkg.shim/glos/), named in
  C:\\GLOS\\PKG\\SOURCES.TXT, its INDEX.TXT made by tools/pkg/pkg.py's own index (each package's needs its line's last
  field), signed with a key made here (Ed25519, RFC 8032's, below: the dev container has no cryptography module), whose
  public half is C:\\GLOS\\KEYS\\PKG\\PKGTOOL.PUB. Its packages, each one text file and a GLOSPKG.INI:
    NEWAPP 2.0   needs = GUI-1.9    (a newer toolkit than this GLOS's: refused from the index, nothing fetched)
    LIBAPP 1.0   needs = FOO-1.0    (a library this GLOS hasn't: FOO.SHL missing)
    OLDIDX 1.0   needs = GUI-1.7    (in its GLOSPKG.INI, not in its index line: an index made before needs were
                                     written; refused once its own GLOSPKG.INI is read)
    OLDAPP 1.0   needs = GUI-1.0    (what this GLOS has: installed)
Made by the Makefile's gui-goldens-run before each run of the script; so it is #host-only.

    python3 tests/gui/mkpkgtool.py DRIVES          (DRIVES: GLOS_HOST_DRIVES's directory, build/host/gui-drives)"""
import base64
import hashlib
import io
import os
import struct
import sys
import zipfile

if len(sys.argv) != 2:
    sys.exit("usage: mkpkgtool.py DRIVES")
drives = sys.argv[1]
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools", "pkg"))
sys.path.insert(0, os.path.join(HERE, "..", "..", "tools"))
import pkg                                      # noqa: E402  (tools/pkg/pkg.py: its index lines)

WHEN = (2026, 12, 20, 12, 0, 0)

# ---- Ed25519 signing (RFC 8032, 5.1), for the index's signature alone: a key made up here, its seed fixed
P = 2 ** 255 - 19
Q = 2 ** 252 + 27742317777372353535851937790883648493
D = -121665 * pow(121666, P - 2, P) % P
SQRT_M1 = pow(2, (P - 1) // 4, P)


def _add(a, b):
    A = (a[1] - a[0]) * (b[1] - b[0]) % P
    B = (a[1] + a[0]) * (b[1] + b[0]) % P
    C = 2 * a[3] * b[3] * D % P
    E = 2 * a[2] * b[2] % P
    e, f, g, h = B - A, E - C, E + C, B + A
    return (e * f % P, g * h % P, f * g % P, e * h % P)


def _mul(s, pt):
    q = (0, 1, 1, 0)
    while s:
        if s & 1:
            q = _add(q, pt)
        pt = _add(pt, pt)
        s >>= 1
    return q


def _x(y, sign):
    x2 = (y * y - 1) * pow(D * y * y + 1, P - 2, P)
    x = pow(x2, (P + 3) // 8, P)
    if (x * x - x2) % P:
        x = x * SQRT_M1 % P
    return P - x if (x & 1) != sign else x


GY = 4 * pow(5, P - 2, P) % P
G = (_x(GY, 0), GY, 1, _x(GY, 0) * GY % P)


def _enc(pt):
    zi = pow(pt[2], P - 2, P)
    x, y = pt[0] * zi % P, pt[1] * zi % P
    return (y | ((x & 1) << 255)).to_bytes(32, "little")


def _expand(seed):
    h = hashlib.sha512(seed).digest()
    return (int.from_bytes(h[:32], "little") & ((1 << 254) - 8)) | (1 << 254), h[32:]


def sign(seed, msg):
    a, prefix = _expand(seed)
    pub = _enc(_mul(a, G))
    r = int.from_bytes(hashlib.sha512(prefix + msg).digest(), "little") % Q
    rs = _enc(_mul(r, G))
    h = int.from_bytes(hashlib.sha512(rs + pub + msg).digest(), "little") % Q
    return pub, rs + ((r + h * a) % Q).to_bytes(32, "little")


def zip_of(files):
    """a zip of (name, text) in that order, of one date, deflated: its bytes"""
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w") as z:
        for name, text in files:
            info = zipfile.ZipInfo(name, WHEN)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o644 << 16
            z.writestr(info, text.encode("latin-1"))
    return out.getvalue()


def package(name, version, needs):
    ini = "[package]\r\nname = %s\r\nversion = %s\r\nsummary = %s, needing %s\r\nneeds = %s\r\n" % (
        name, version, name.capitalize(), needs, needs)
    return zip_of([("GLOSPKG.INI", ini), ("%s.TXT" % name, "%s %s\r\n" % (name.lower(), version))])


glos = os.path.join(drives, "C", "GLOS")
os.makedirs(os.path.join(glos, "KEYS", "PKG"), exist_ok=True)
os.makedirs(os.path.join(glos, "PKG"), exist_ok=True)
# GLOS's library, 1.0: its header (include/glos/shlib.h), no payload
open(os.path.join(glos, "GUI.SHL"), "wb").write(struct.pack("<8s8sHHIIIIIIII12x", b"GLOSSL1\n", b"GUI", 1, 0, 0x7F400000,
                                                            0, 0, 0, 1, 0, 0x1E5F00D, 0))
src = os.path.join(drives, "net", "pkg.shim", "glos")
os.makedirs(src, exist_ok=True)
for name, version, needs in (("NEWAPP", "2.0", "GUI-1.9"), ("LIBAPP", "1.0", "FOO-1.0"), ("OLDIDX", "1.0", "GUI-1.7"),
                             ("OLDAPP", "1.0", "GUI-1.0")):
    open(os.path.join(src, "%s.ZIP" % name), "wb").write(package(name, version, needs))
lines = pkg.index_text(src).decode("latin-1").split("\n")
lines = [l.rsplit("\t", 1)[0] if l.startswith("OLDIDX\t") else l for l in lines]    # (an index from before needs)
index = "\n".join(lines).encode("latin-1")
pub, sig = sign(hashlib.sha256(b"mkpkgtool's key").digest(), index)
open(os.path.join(src, "INDEX.TXT"), "wb").write(index)
open(os.path.join(src, "INDEX.SIG"), "w").write("glos-pkg-ed25519 %s pkgtool-test\n" % base64.b64encode(sig).decode())
open(os.path.join(glos, "KEYS", "PKG", "PKGTOOL.PUB"), "w").write("glos-pkg-ed25519 %s pkgtool-test\n"
                                                                % base64.b64encode(pub).decode())
open(os.path.join(glos, "PKG", "SOURCES.TXT"), "wb").write(b"glos http://pkg.shim/glos/\r\n")
