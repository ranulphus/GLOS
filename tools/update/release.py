#!/usr/bin/env python3
"""GLOS's releases for the update server (docs/v1/update-plan.md 2; apps/update's UPDATE reads them).

  release.py make OUT VERSION KEY [--notes TEXT] [--loader VERSION] [--no-bench] [--only SRC=PATH ...]
      OUT/releases/VERSION/: files/<path> for each of the system's files (tools/floppy/install.py's glos_files, as a
      hard disk's install has them, the PC's own left out: KEYS but KEYS/PKG/*.PUB), MANIFEST.TXT and MANIFEST.SIG
      signed with KEY (the owner's offline key, tools/pkg/pkg.py's form; KEY.PUB beside it names it). --only: those
      files alone (a test's release).
  release.py latest OUT CHANNEL VERSION KEY
      OUT/CHANNEL/LATEST.TXT and LATEST.SIG: the channel's release (stable; testing for the benches).
  release.py verify OUT KEY.PUB
      every channel's LATEST and every release's MANIFEST against KEY.PUB, and each file's size and SHA-256.

MANIFEST.TXT: "GLOS-RELEASE 1", then "version:", "build:" (git describe), "api:" (include/glos/api.h's), "loader:"
(the oldest loader it starts under), "notes:" (a line for the desktop), a blank line, then a line a file: its path
under GLOS's folder ('/' between its parts), its size, its SHA-256 and its kind (kernel, loader, program, data),
tab-separated. LATEST.TXT: "GLOS-LATEST 1", "version:", "folder: releases/VERSION/". OUT is the server's /glos/
(/srv/bulk/glos-server/updates on the build host: tools/server/deploy.sh made it).
"""
import argparse
import base64
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools", "pkg"))
sys.path.insert(0, os.path.join(ROOT, "tools", "floppy"))


def own(path):
    """What is the PC's own, never a release's (apps/update/update.c's own(), the same rule)."""
    p = path.replace("\\", "/").upper()
    names = {"GLOS.CFG", "GLOS.DAT", "STARTS", "BOOTNEXT", "INSTALL.ID", "NETRESC.TXT", "SECRETS.DAT", "SECRETS.NEW",
             "GLOSK.RCV", "GLOSK.PRV"}
    if p in names or p.startswith(("CRASH/", "REPORTS/", "UPDATE/", "SSH/")):
        return True
    if p.startswith("KEYS/"):
        return not (p.startswith("KEYS/PKG/") and p.endswith(".PUB"))
    return False


def kind(path):
    p = path.upper()
    if p == "GLOSK.BIN":
        return "kernel"
    if p == "GLOSLDR.SYS":
        return "loader"
    return "program" if p.rsplit(".", 1)[-1] in ("EXE", "COM", "SCR", "SHL") else "data"


def sign(text, key):
    import pkg
    sig = pkg.load_private(key).sign(text)
    comment = open(key + ".PUB").read().split(None, 2)[2].strip() if os.path.exists(key + ".PUB") else "key"
    return "glos-pkg-ed25519 %s %s\n" % (base64.b64encode(sig).decode(), comment)


def build_id():
    r = subprocess.run(["git", "describe", "--always", "--dirty"], cwd=ROOT, capture_output=True, text=True)
    return r.stdout.strip() or "unknown"


def api():
    t = open(os.path.join(ROOT, "include", "glos", "api.h")).read()
    return "%s.%s" % (re.search(r"#define GLOS_MAJOR (\d+)", t).group(1), re.search(r"#define GLOS_MINOR (\d+)", t).group(1))


def system_files(no_bench):
    import install
    keys = tempfile.mkdtemp()
    open(os.path.join(keys, "AUTHKEYS"), "w").close()
    args = argparse.Namespace(keys=keys, no_bench=no_bench)
    return [(os.path.join(ROOT, src), dst) for src, dst in install.glos_files(args) if not own(dst)]


def cmd_make(a):
    if not re.fullmatch(r"[0-9A-Za-z._-]{1,30}", a.version):
        sys.exit("release: a version is letters, digits, '.', '_' and '-': %s" % a.version)
    files = [(s.split("=", 1)[0], s.split("=", 1)[1]) for s in a.only] if a.only else system_files(a.no_bench)
    rel = os.path.join(a.out, "releases", a.version)
    if os.path.exists(rel):
        sys.exit("release: %s is there already (a release is never changed once made)" % rel)
    lines = []
    for src, dst in files:
        if own(dst) or ".." in dst or dst.startswith("/"):
            sys.exit("release: %s is the PC's own, or not a path under GLOS's folder" % dst)
        data = open(src, "rb").read()
        out = os.path.join(rel, "files", dst)
        os.makedirs(os.path.dirname(out), exist_ok=True)
        with open(out, "wb") as f:
            f.write(data)
        lines.append("%s\t%d\t%s\t%s" % (dst, len(data), hashlib.sha256(data).hexdigest(), kind(dst.split("/")[-1])))
    text = ("GLOS-RELEASE 1\nversion: %s\nbuild: %s\napi: %s\nloader: %s\nnotes: %s\n\n%s\n"
            % (a.version, build_id(), api(), a.loader, a.notes, "\n".join(lines))).encode()
    open(os.path.join(rel, "MANIFEST.TXT"), "wb").write(text)
    open(os.path.join(rel, "MANIFEST.SIG"), "w").write(sign(text, a.key))
    print("release: %s, %d files, %d bytes" % (rel, len(lines), sum(int(l.split("\t")[1]) for l in lines)))


def cmd_latest(a):
    if not re.fullmatch(r"[0-9A-Za-z]{1,15}", a.channel):
        sys.exit("release: a channel is letters and digits: %s" % a.channel)
    if not os.path.exists(os.path.join(a.out, "releases", a.version, "MANIFEST.TXT")):
        sys.exit("release: no release %s in %s" % (a.version, a.out))
    text = ("GLOS-LATEST 1\nversion: %s\nfolder: releases/%s/\n" % (a.version, a.version)).encode()
    d = os.path.join(a.out, a.channel)
    os.makedirs(d, exist_ok=True)
    tmp = os.path.join(d, ".LATEST.TXT")
    open(tmp, "wb").write(text)
    open(os.path.join(d, ".LATEST.SIG"), "w").write(sign(text, a.key))
    os.replace(os.path.join(d, ".LATEST.SIG"), os.path.join(d, "LATEST.SIG"))     # (the signature first: a PC
    os.replace(tmp, os.path.join(d, "LATEST.TXT"))                                 #  between the two refuses)
    print("release: %s's latest is %s" % (a.channel, a.version))


def cmd_verify(a):
    import pkg
    ed25519, _ = pkg.keys()
    from cryptography.exceptions import InvalidSignature
    pk = ed25519.Ed25519PublicKey.from_public_bytes(base64.b64decode(open(a.pub).read().split()[1]))

    def check(txt, sig):
        try:
            pk.verify(base64.b64decode(open(sig).read().split()[1]), open(txt, "rb").read())
        except (InvalidSignature, OSError, IndexError):
            sys.exit("release: %s isn't signed by %s" % (txt, a.pub))
    n = 0
    for ch in sorted(os.listdir(a.out)):
        if os.path.exists(os.path.join(a.out, ch, "LATEST.TXT")):
            check(os.path.join(a.out, ch, "LATEST.TXT"), os.path.join(a.out, ch, "LATEST.SIG"))
    for v in sorted(os.listdir(os.path.join(a.out, "releases"))) if os.path.isdir(os.path.join(a.out, "releases")) else []:
        rel = os.path.join(a.out, "releases", v)
        check(os.path.join(rel, "MANIFEST.TXT"), os.path.join(rel, "MANIFEST.SIG"))
        body = open(os.path.join(rel, "MANIFEST.TXT"), "rb").read().decode("latin-1").split("\n\n", 1)[1]
        for line in body.splitlines():
            if not line:
                continue
            path, size, sha = line.split("\t")[:3]
            data = open(os.path.join(rel, "files", path), "rb").read()
            if len(data) != int(size) or hashlib.sha256(data).hexdigest() != sha:
                sys.exit("release: %s/%s doesn't match its manifest" % (v, path))
            n += 1
    print("release: %s verified (%d files)" % (a.out, n))


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    m = sub.add_parser("make")
    m.add_argument("out"), m.add_argument("version"), m.add_argument("key")
    m.add_argument("--notes", default=""), m.add_argument("--loader", default="1")
    m.add_argument("--no-bench", action="store_true"), m.add_argument("--only", nargs="*", default=[])
    lt = sub.add_parser("latest")
    lt.add_argument("out"), lt.add_argument("channel"), lt.add_argument("version"), lt.add_argument("key")
    v = sub.add_parser("verify")
    v.add_argument("out"), v.add_argument("pub")
    a = ap.parse_args()
    {"make": cmd_make, "latest": cmd_latest, "verify": cmd_verify}[a.cmd](a)


if __name__ == "__main__":
    main()
