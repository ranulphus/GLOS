#!/usr/bin/env python3
"""shipstrip.py: GLOS's programs as they leave the build for a PC, without their symbols (the owner's, 2026-12-14:
docs/v1/shared-toolkit-plan.md, section 12's seventh question). A DJGPP program (its go32 stub, then COFF) carries
its symbol table and DWARF, a quarter of its bytes and of no use on the PC: DJGPP's strip takes them out.

  shipped("build/apps/CALC.EXE")    "build/ship/apps/CALC.EXE": the stripped copy, made now, beside the build
  strip_to(SRC, DST)                one program stripped to DST (tools/pkg/pkg.py make: a package's programs)
  shipstrip.py FILE...              each one's stripped copy made, and the bytes it saves said

Where programs leave the build: tools/floppy/install.py's list (and with it the USB stick, tools/ndos/stick.py, and
the CD, tools/ndos/cdimage.py, whose \\GLOS is SETUP's set), the setup floppy's EDIT.EXE (tools/ndos/nfloppy.py) and
a package's programs (tools/pkg/pkg.py make). Nowhere else: the build's own copies (build/apps, build/glos, build/dj)
keep their symbols, for Loop A, gdb and tools/symcrash.py.

- **Symbols:** each program shipped from the build leaves NAME.SYM in build/apps/sym (nm's list by address, as
  build/dj/GDBME.sym), which `symcrash.py --sym` reads as it reads the build's own EXE.
- **Checked:** a stripped copy has its source's stub byte for byte (GLOS's mark at 1Ch with it: tools/glosmark.py),
  the same a.out header, and the same .text, .data and .bss; else nothing is shipped.
- **Not stripped,** given back as they are: anything that isn't a DJGPP program (Open Watcom's, data files), and a
  program with bytes after its COFF image (a payload, which strip would lose).
- **DJGPP's binutils:** DJGPP_PREFIX's (the Makefile exports it; tools/dev passes it into the dev container), else
  config.mk's default, ~/.local/opt/djgpp-gcc1220.

Each copy is made again every time (a strip takes milliseconds), into a file of its own then renamed: never one older
than its source (GLBENCH.EXE is copied with its own date), and runs at once don't see each other's half-written."""
import os
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SHIP = os.path.join("build", "ship")            # (build/X/NAME as build/ship/X/NAME)
SYMS = os.path.join("build", "apps", "sym")


def tool(name):
    """DJGPP's binutils' NAME (strip, nm) and the environment it runs in."""
    prefix = os.environ.get("DJGPP_PREFIX") or os.path.expanduser("~/.local/opt/djgpp-gcc1220")
    exe = os.path.join(prefix, "bin", "i586-pc-msdosdjgpp-" + name)
    if not os.path.exists(exe):
        raise SystemExit("shipstrip: no %s (DJGPP's binutils: DJGPP_PREFIX)" % exe)
    return exe, dict(os.environ, LD_LIBRARY_PATH=os.path.join(prefix, "hostlib"))


def is_program(path):
    """Whether path is a DJGPP program, by its stub's header and the COFF's magic where the stub ends (a data file
    isn't read further)."""
    with open(path, "rb") as f:
        head = f.read(0x40)
        if len(head) < 0x40 or head[:2] != b"MZ":
            return False
        last, pages = struct.unpack_from("<HH", head, 2)
        stub = pages * 512 - (512 - last if last else 0)
        if stub <= 0:
            return False
        f.seek(stub)
        return f.read(2) == b"\x4c\x01"


def image(data):
    """A DJGPP program's parts: {stub, aout, secs: {name: (vaddr, size, scnptr, flags)}, nsyms, end}, or None if
    data isn't one (an MZ stub, then an i386 COFF where the stub ends)."""
    if len(data) < 0x40 or data[:2] != b"MZ":
        return None
    last, pages = struct.unpack_from("<HH", data, 2)
    stub = pages * 512 - (512 - last if last else 0)
    if stub <= 0 or stub + 20 > len(data):
        return None
    magic, nscns, _, symptr, nsyms, opthdr, _ = struct.unpack_from("<HHIIIHH", data, stub)
    if magic != 0x14C or stub + 20 + opthdr + 40 * nscns > len(data):
        return None
    secs, end = {}, stub + 20 + opthdr + 40 * nscns
    for i in range(nscns):
        name, _, vaddr, size, scnptr, relptr, lnptr, nrel, nln, flags = struct.unpack_from(
            "<8sIIIIIIHHI", data, stub + 20 + opthdr + 40 * i)
        secs[name.rstrip(b"\0").decode("latin-1")] = (vaddr, size, scnptr, flags)
        for at, n in ((scnptr, size), (relptr, 10 * nrel), (lnptr, 6 * nln)):
            if at and n:
                end = max(end, stub + at + n)
    if symptr:
        strtab = stub + symptr + 18 * nsyms
        end = max(end, strtab + (struct.unpack_from("<I", data, strtab)[0] if strtab + 4 <= len(data) else 0))
    return {"stub": stub, "aout": data[stub + 20:stub + 20 + opthdr], "secs": secs, "nsyms": nsyms, "end": end}


def same_program(src, dst):
    """Why the stripped dst isn't src's program (its stub, a.out header and loaded sections), or None."""
    a, b = image(src), image(dst)
    if not b:
        return "not a DJGPP program after strip"
    if b["stub"] != a["stub"] or dst[:b["stub"]] != src[:a["stub"]]:
        return "its stub changed"
    if b["aout"] != a["aout"]:
        return "its a.out header changed"
    if b["nsyms"]:
        return "symbols left"
    for name in (".text", ".data", ".bss"):
        if (name in a["secs"]) != (name in b["secs"]):
            return name + " lost"
        if name not in a["secs"]:
            continue
        (va, sa, pa, fa), (vb, sb, pb, fb) = a["secs"][name], b["secs"][name]
        if (va, sa, fa) != (vb, sb, fb):
            return name + "'s header changed"
        if pa and src[a["stub"] + pa:a["stub"] + pa + sa] != dst[b["stub"] + pb:b["stub"] + pb + sb]:
            return name + "'s bytes changed"
    return None


def strip_to(src, dst):
    """src (a path) stripped to dst: True; False (nothing written) if src isn't a DJGPP program or has bytes after
    its image. A strip that fails, or whose result isn't src's program, ends the run."""
    if not is_program(src):
        return False
    data = open(src, "rb").read()
    img = image(data)
    if not img:
        return False
    if img["end"] < len(data):
        print("shipstrip: %s has %d bytes after its COFF image: shipped as it is" % (src, len(data) - img["end"]),
              file=sys.stderr)
        return False
    os.makedirs(os.path.dirname(os.path.abspath(dst)), exist_ok=True)
    tmp = "%s.%d.tmp" % (dst, os.getpid())
    strip, env = tool("strip")
    r = subprocess.run([strip, "-o", tmp, src], env=env, capture_output=True)
    why = (r.stdout + r.stderr).decode("latin-1").strip() if r.returncode else None
    why = why or same_program(data, open(tmp, "rb").read())
    if why:
        if os.path.exists(tmp):
            os.unlink(tmp)
        raise SystemExit("shipstrip: %s: %s" % (src, why))
    os.replace(tmp, dst)
    return True


def write_sym(src):
    """build/apps/sym/NAME.SYM: nm's list of src's symbols by address (symcrash.py --sym)."""
    nm, env = tool("nm")
    r = subprocess.run([nm, "-n", src], env=env, capture_output=True)
    if r.returncode:
        raise SystemExit("shipstrip: nm %s: %s" % (src, (r.stdout + r.stderr).decode("latin-1").strip()))
    out = os.path.join(ROOT, SYMS, os.path.splitext(os.path.basename(src))[0].upper() + ".SYM")
    os.makedirs(os.path.dirname(out), exist_ok=True)
    tmp = "%s.%d.tmp" % (out, os.getpid())
    open(tmp, "wb").write(r.stdout)
    os.replace(tmp, out)


def shipped(src):
    """src (a path under build/, from the repository's root or absolute) as it goes to a PC: a DJGPP program's
    stripped copy in build/ship (its NAME.SYM in build/apps/sym), as src was given (relative or absolute);
    anything else src itself."""
    full = src if os.path.isabs(src) else os.path.join(ROOT, src)
    rel = os.path.relpath(full, ROOT)
    if rel.split(os.sep)[0] != "build" or rel.startswith(SHIP + os.sep):
        return src
    out = os.path.join(SHIP, os.path.relpath(rel, "build"))
    if not strip_to(full, os.path.join(ROOT, out)):
        return src
    write_sym(full)
    return out if not os.path.isabs(src) else os.path.join(ROOT, out)


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    before = after = 0
    for src in map(os.path.abspath, sys.argv[1:]):
        out = shipped(src)
        a, b = os.path.getsize(src), os.path.getsize(out)
        before, after = before + a, after + b
        print("%-28s %9d %s" % (src, a, "-> %9d %s" % (b, out) if out != src else "(as it is)"))
    print("%d bytes -> %d (%d less)" % (before, after, before - after))


if __name__ == "__main__":
    main()
