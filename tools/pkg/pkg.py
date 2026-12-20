#!/usr/bin/env python3
"""GLOS packages on the build host (M10 step E, PRD D58): keys, packages, a source's signed index.

  pkg.py keygen KEY [COMMENT]       an Ed25519 key: KEY (the private seed, base64; keep it offline) and KEY.PUB
                                    ("glos-pkg-ed25519 BASE64 COMMENT", for C:\\GLOS\\KEYS\\PKG\\ on GLOS)
  pkg.py make DIR OUT.ZIP           a package: DIR's files (DOS 8.3 names) with DIR/GLOSPKG.INI, which names it;
                                    its DJGPP programs without their symbols (tools/shipstrip.py; DIR's own kept);
                                    the zip's GLOSPKG.INI says the GUI.SHL its programs need (needs, below)
  pkg.py index REPO KEY             REPO/INDEX.TXT for every REPO/*.ZIP (each one's GLOSPKG.INI read), and
                                    REPO/INDEX.SIG, the signature over INDEX.TXT's bytes made with KEY
  pkg.py verify REPO KEY.PUB        the signature checked, and each zip's size and SHA-256

INDEX.TXT is "GLOS-PKG-INDEX 1", then a line a package: NAME, VERSION, SIZE, SHA256, FILE, SUMMARY, tab-separated,
and NEEDS (GLOSPKG.INI's needs) after them when it has one (a PKG before it reads six fields and passes a seventh by).
INDEX.SIG is "glos-pkg-ed25519 BASE64 KEYCOMMENT". GLOSPKG.INI:

  [package]
  name = NOTES                      (8 letters or digits at most)
  version = 1.2
  summary = A small notes app
  dir = C:\\APPS\\NOTES              (where it goes; C:\\APPS\\NAME if not given)
  needs = GUI-1.0                   (the shared libraries its programs need, NAME-MAJOR.MINOR: written by make)
  [program NOTES.EXE]               (profiles, as GLOS.CFG has them: set when installed, taken out when removed)
  title = Notes
  menu = 1

needs (the shared toolkit's S9, docs/v1/shared-toolkit-plan.md): a program built with GLOS's shared toolkit (linked
with build/sdk/libguis.a) needs GUI.SHL 1.N or later, N its SDK's minor, which its stub keeps (sdk/gui/stub.c's
__gui_need_minor; the plan's 5.3, the owner's choice: the SDK's minor at build time, not the newest export it calls).
make reads it from each such program's own symbols (DIR's copy: the build's) and writes the largest into the zip's
GLOSPKG.INI (DIR's is left as it is; one the author wrote is kept where it asks for more); index copies it into the
package's line. PKG asks GLOS's MODULES INFO and refuses to install a package that needs a newer library than the
PC's GLOS has, with the line the program itself would say ("NOTES needs GLOS's toolkit 1.5 or later; this GLOS has
1.3. Update GLOS.").
"""
import base64
import configparser
import hashlib
import os
import re
import struct
import sys
import tempfile
import zipfile

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import shipstrip                                # noqa: E402  (a package's programs as they leave the build: stripped)

NAME_83 = re.compile(r"^[A-Z0-9_$~!#%&\-{}()@'^]{1,8}(\.[A-Z0-9_$~!#%&\-{}()@'^]{1,3})?$")
NEED = re.compile(r"^([A-Z0-9_]{1,8})-(\d+)\.(\d+)$")       # (a needs word: GUI-1.0)
NEED_SYM = b"___gui_need_minor"                 # (sdk/gui/stub.c's __gui_need_minor: the GUI.SHL minor the app needs)
NEED_LIB = ("GUI", 1)                           # (the stub's library: GUI.SHL, major 1 for good: plan 5.3)
STUB_WORDS = b"needs GLOS's toolkit"            # (the stub's own line, in every program it is linked into)


def keys():
    from cryptography.hazmat.primitives.asymmetric import ed25519
    from cryptography.hazmat.primitives import serialization
    return ed25519, serialization


def load_private(path):
    ed25519, _ = keys()
    seed = base64.b64decode(open(path).read().split()[0])
    return ed25519.Ed25519PrivateKey.from_private_bytes(seed)


def public_line(pk_bytes, comment):
    return "glos-pkg-ed25519 %s %s\n" % (base64.b64encode(pk_bytes).decode(), comment)


def cmd_keygen(path, comment="glos-packages"):
    ed25519, serialization = keys()
    k = ed25519.Ed25519PrivateKey.generate()
    seed = k.private_bytes(serialization.Encoding.Raw, serialization.PrivateFormat.Raw, serialization.NoEncryption())
    pk = k.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    os.write(fd, (base64.b64encode(seed).decode() + "\n").encode())
    os.close(fd)
    open(path + ".PUB", "w").write(public_line(pk, comment))
    print("pkg: %s and %s.PUB" % (path, path))


def manifest(text):
    c = configparser.ConfigParser(interpolation=None, strict=False)
    c.optionxform = str
    c.read_string(text)
    if not c.has_section("package"):
        raise SystemExit("pkg: GLOSPKG.INI has no [package]")
    p = c["package"]
    name, version = p.get("name", "").strip().upper(), p.get("version", "").strip()
    if not re.match(r"^[A-Z0-9_]{1,8}$", name) or not version or "\t" in version:
        raise SystemExit("pkg: GLOSPKG.INI: a name of 8 letters or digits, and a version")
    return name, version, p.get("summary", "").strip().replace("\t", " ")


def toolkit_need(path):
    """The GUI.SHL minor a DJGPP program built with the shared toolkit needs (its stub's __gui_need_minor), read from
    the program's own symbols; None for any other file (a program with the static toolkit or none, Open Watcom's, a
    data file). A program with the stub and no symbols (stripped already) is refused: the build's copy says it."""
    data = open(path, "rb").read()
    if len(data) < 0x40 or data[:2] != b"MZ":
        return None
    last, pages = struct.unpack_from("<HH", data, 2)
    off = pages * 512 - (512 - last if last else 0)
    if off <= 0 or off + 20 > len(data):
        return None
    magic, nscns, _, symptr, nsyms, opthdr, _ = struct.unpack_from("<HHIIIHH", data, off)
    if magic != 0x14C:
        return None
    secs = [struct.unpack_from("<8sIIII", data, off + 20 + opthdr + 40 * i) for i in range(nscns)]
    strtab, i = off + symptr + 18 * nsyms, 0
    while i < nsyms:
        raw, value, scnum, _, sclass, naux = struct.unpack_from("<8sIhHBB", data, off + symptr + 18 * i)
        if raw[:4] == b"\0\0\0\0":
            so = strtab + struct.unpack_from("<I", raw, 4)[0]
            name = data[so:data.index(b"\0", so)]
        else:
            name = raw.rstrip(b"\0")
        if name == NEED_SYM and sclass == 2 and 1 <= scnum <= nscns:
            _, _, vaddr, size, scnptr = secs[scnum - 1]
            if not vaddr <= value <= vaddr + size - 4:
                raise SystemExit("pkg: %s: its %s isn't in its section" % (path, NEED_SYM.decode()))
            return struct.unpack_from("<I", data, off + scnptr + value - vaddr)[0]
        i += 1 + naux
    if STUB_WORDS in data:
        raise SystemExit("pkg: %s is built with GLOS's shared toolkit but has no symbols (stripped already?): the "
                         "build's copy, whose symbols say the GUI.SHL it needs" % path)
    return None


def needs_of(text):
    """GLOSPKG.INI's [package] needs, as {NAME: (major, minor)}; each word checked."""
    c = configparser.ConfigParser(interpolation=None, strict=False)
    c.optionxform = str
    c.read_string(text)
    got = {}
    for w in (c["package"].get("needs", "") if c.has_section("package") else "").replace(",", " ").split():
        m = NEED.match(w.upper())
        if not m:
            raise SystemExit("pkg: GLOSPKG.INI: needs %r: a library's name, a dash and its version (GUI-1.0)" % w)
        lib, ver = m.group(1), (int(m.group(2)), int(m.group(3)))
        if lib in got and got[lib][0] != ver[0]:
            raise SystemExit("pkg: GLOSPKG.INI: needs %s twice, of two majors" % lib)
        got[lib] = max(got.get(lib, ver), ver)
    return got


def needs_words(needs):
    return " ".join("%s-%d.%d" % (lib, v[0], v[1]) for lib, v in sorted(needs.items()))


def with_needs(text, needs):
    """GLOSPKG.INI's text with [package]'s needs line saying `needs` (its line replaced, or one put after the section's
    head), its other lines and their ends as they were."""
    lines = text.splitlines(True)
    eol = "\r\n" if "\r\n" in text else "\n"
    line = "needs = %s%s" % (needs_words(needs), eol)
    head = next(i for i, l in enumerate(lines) if l.strip().lower() == "[package]")
    end = next((i for i in range(head + 1, len(lines)) if lines[i].lstrip().startswith("[")), len(lines))
    at = next((i for i in range(head + 1, end) if re.match(r"\s*needs\s*=", lines[i], re.I)), None)
    if at is not None:
        lines[at] = line
    else:
        if not lines[head].endswith(("\n", "\r")):
            lines[head] += eol
        lines.insert(head + 1, line)
    return "".join(lines)


def cmd_make(src, out):
    files = []
    for root, _, names in os.walk(src):
        for n in sorted(names):
            full = os.path.join(root, n)
            rel = os.path.relpath(full, src).replace(os.sep, "/")
            if any(not NAME_83.match(part.upper()) for part in rel.split("/")):
                raise SystemExit("pkg: %s isn't a DOS (8.3) name" % rel)
            files.append((rel.upper(), full))
    if not any(r == "GLOSPKG.INI" for r, _ in files):
        raise SystemExit("pkg: no GLOSPKG.INI in " + src)
    ini_path = [f for r, f in files if r == "GLOSPKG.INI"][0]
    ini = open(ini_path, newline="").read()
    manifest(ini)
    needs, said = needs_of(ini), dict(needs_of(ini))
    for rel, full in files:                     # (the shared toolkit's programs: the GUI.SHL each needs)
        minor = toolkit_need(full)
        if minor is not None:
            lib, major = NEED_LIB
            if lib in needs and needs[lib][0] != major:
                raise SystemExit("pkg: GLOSPKG.INI needs %s-%d.x, but %s is built for %s %d" % (
                    lib, needs[lib][0], rel, lib, major))
            needs[lib] = max(needs.get(lib, (major, minor)), (major, minor))
    stripped, saved = 0, 0
    with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        for rel, full in sorted(files):
            if rel == "GLOSPKG.INI" and needs != said:     # (the zip's says what the programs need; DIR's kept)
                st = os.stat(full)
                full = os.path.join(tmp, "GLOSPKG.INI")
                open(full, "w", newline="").write(with_needs(ini, needs))
                os.utime(full, (st.st_atime, st.st_mtime))
            bare = os.path.join(tmp, "%d.EXE" % stripped)
            if shipstrip.strip_to(full, bare):      # (a DJGPP program: its stripped copy, with the file's date)
                st = os.stat(full)
                os.utime(bare, (st.st_atime, st.st_mtime))
                stripped, saved = stripped + 1, saved + st.st_size - os.path.getsize(bare)
                full = bare
            z.write(full, rel)
    print("pkg: %s, %d files%s%s" % (out, len(files), ", %d program%s stripped (%d bytes less)"
                                       % (stripped, "s" if stripped > 1 else "", saved) if stripped else "",
                                       ", needs " + needs_words(needs) if needs else ""))


def index_text(repo):
    lines = ["GLOS-PKG-INDEX 1"]
    for f in sorted(os.listdir(repo)):
        if not f.upper().endswith(".ZIP"):
            continue
        data = open(os.path.join(repo, f), "rb").read()
        with zipfile.ZipFile(os.path.join(repo, f)) as z:
            ini = z.read("GLOSPKG.INI").decode("latin-1")
        name, version, summary = manifest(ini)
        needs = needs_words(needs_of(ini))
        lines.append("\t".join([name, version, str(len(data)), hashlib.sha256(data).hexdigest(), f, summary]
                               + ([needs] if needs else [])))
    return ("\n".join(lines) + "\n").encode("latin-1")


def cmd_index(repo, key):
    text = index_text(repo)
    k = load_private(key)
    sig = k.sign(text)
    comment = open(key + ".PUB").read().split(None, 2)[2].strip() if os.path.exists(key + ".PUB") else "key"
    open(os.path.join(repo, "INDEX.TXT"), "wb").write(text)
    open(os.path.join(repo, "INDEX.SIG"), "w").write("glos-pkg-ed25519 %s %s\n" % (base64.b64encode(sig).decode(),
                                                                                      comment))
    print("pkg: %s/INDEX.TXT (%d packages), INDEX.SIG" % (repo, text.count(b"\n") - 1))


def cmd_verify(repo, pub):
    ed25519, _ = keys()
    pk = ed25519.Ed25519PublicKey.from_public_bytes(base64.b64decode(open(pub).read().split()[1]))
    from cryptography.exceptions import InvalidSignature
    text = open(os.path.join(repo, "INDEX.TXT"), "rb").read()
    try:
        pk.verify(base64.b64decode(open(os.path.join(repo, "INDEX.SIG")).read().split()[1]), text)
    except InvalidSignature:
        raise SystemExit("pkg: %s: INDEX.SIG isn't the signature of this INDEX.TXT by %s" % (repo, pub))
    for line in text.decode("latin-1").splitlines()[1:]:
        name, version, size, sha, f = line.split("\t")[:5]
        data = open(os.path.join(repo, f), "rb").read()
        if len(data) != int(size) or hashlib.sha256(data).hexdigest() != sha:
            raise SystemExit("pkg: %s doesn't match the index" % f)
    print("pkg: %s verified" % repo)


def main(argv):
    if len(argv) >= 2 and argv[0] == "keygen":
        cmd_keygen(*argv[1:3])
    elif len(argv) == 3 and argv[0] == "make":
        cmd_make(argv[1], argv[2])
    elif len(argv) == 3 and argv[0] == "index":
        cmd_index(argv[1], argv[2])
    elif len(argv) == 3 and argv[0] == "verify":
        cmd_verify(argv[1], argv[2])
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
