#!/usr/bin/env python3
"""symcrash.py REPORT (--exe PROG.EXE | --sym PROG.SYM | --map PROG.MAP [--base ADDR]) [--lib GUI.COF]:
name the code in a GLOS crash report (supervisor.md §19).

REPORT is a serial log with GLOS-CRASH lines, or a C:\\GLOS\\CRASH\\CRASHnnn.TXT
file. The report's CS:EIP, and the stack words that fall inside the
program's code (likely return addresses), are looked up in:

  --exe  a DJGPP program (stub + COFF): its own symbol table. DJGPP code
         runs in a segment whose base is the block it was loaded into, so
         EIP is the image's own address. The build's copy: an installed
         one is stripped (tools/shipstrip.py), and is refused here.
  --sym  nm's list of a DJGPP program's symbols (build/apps/sym/PROG.SYM,
         which tools/shipstrip.py leaves for each program it ships): the
         same names as --exe, without the program.
  --map  an Open Watcom map: flat programs (DOS/4GW) run with CS base 0, so
         EIP is linear; --base gives the linear address object 1 was loaded
         at (DOS/4GW reports it), and map addresses are taken from there.
  --lib  a shared library's unstripped link (the toolkit's build/sdk/GUI.COF,
         docs/v1/shared-toolkit-plan.md 3.2): EIP and the stack words in its
         code are named from it, "GUI:name+offset", beside the program's own.
         Its addresses are the program's own too (the library is mapped at
         CS's base plus GLOS_MOD_AT, 7F400000h, in every program). A report
         of a crash with EIP or a return address there has a line "lib
         name=GUI ver=1.N stamp=S at=7f400000" (kernel/dbg/crash.c); without
         --lib that line's library is looked for as build/sdk/NAME.COF and
         build/sdk/next/NAME.COF, the one whose NAME.SHL beside it has the
         report's stamp (the copy that ran). A --lib whose NAME.SHL has
         another stamp is used, with a warning: its names may be wrong.
         With --lib, --exe, --sym and --map may be left out (the library's
         names alone).

Prints, for each report, its why= and vec=, the library used ("lib NAME VER
stamp=S: PATH", when there is one), then one line per address: "eip  ADDRESS
name+offset" (or "?"), then "stack ADDRESS name+offset" for the stack words in
the program's code or the library's."""
import argparse
import os
import re
import struct
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MOD_PART = 2 << 20                              # (include/glos/shlib.h: GLOS_MOD_PART; the code from `at`, 2 MB)


def coff_symbols(path):
    """The text symbols of a DJGPP image: [(address, name)], and the text range."""
    data = open(path, "rb").read()
    off = 0
    if data[:2] == b"MZ":                                   # the go32 stub in front
        last, pages = struct.unpack_from("<HH", data, 2)
        off = pages * 512 - (512 - last if last else 0)
    magic, nscns, _, symptr, nsyms, opthdr, _ = struct.unpack_from("<HHIIIHH", data, off)
    if magic != 0x14C:
        raise ValueError("%s: no COFF image at %#x" % (path, off))
    sec = off + 20 + opthdr
    text = None
    for i in range(nscns):
        name, _, vaddr, size = struct.unpack_from("<8sIII", data, sec + 40 * i)
        if name.rstrip(b"\0") == b".text":
            text = (i + 1, vaddr, vaddr + size)
    if not text:
        raise ValueError("%s: no .text section" % path)
    if not nsyms:
        raise ValueError("%s has no symbols: an installed copy, stripped (tools/shipstrip.py)? The build's own "
                         "(build/apps/PROG.EXE), or --sym build/apps/sym/PROG.SYM" % path)
    strtab = off + symptr + 18 * nsyms
    syms, i = [], 0
    while i < nsyms:
        e = off + symptr + 18 * i
        raw, value, scnum, _, sclass, naux = struct.unpack_from("<8sIhHBB", data, e)
        if raw[:4] == b"\0\0\0\0":
            so = strtab + struct.unpack_from("<I", raw, 4)[0]
            name = data[so:data.index(b"\0", so)].decode("latin-1")
        else:
            name = raw.rstrip(b"\0").decode("latin-1")
        if scnum == text[0] and sclass in (2, 3) and not name.startswith("."):
            syms.append((value, name))
        i += 1 + naux
    syms.sort()
    return syms, (text[1], text[2])


def sym_symbols(path):
    """nm's list (ADDRESS TYPE NAME a line): the text symbols, and the text to etext."""
    syms = []
    for line in open(path, encoding="latin-1"):
        w = line.split()
        if len(w) == 3 and w[1] in ("T", "t") and not w[2].startswith("."):
            syms.append((int(w[0], 16), w[2]))
    if not syms:
        raise ValueError("%s: no text symbols (nm's list of a DJGPP program)" % path)
    syms.sort()
    end = next((a for a, n in syms if n in ("etext", "_etext")), syms[-1][0] + 1)
    return syms, (syms[0][0], end)


def map_symbols(path, base):
    """An Open Watcom map's symbols in object 1, at base + their offset."""
    syms, lo, hi = [], None, None
    for line in open(path, encoding="latin-1"):
        m = re.match(r"\s*0*1:([0-9a-fA-F]{8})[+*]?\s+(\S+)", line)
        if m:
            a = base + int(m.group(1), 16)
            syms.append((a, m.group(2)))
            lo = a if lo is None else min(lo, a)
            hi = a if hi is None else max(hi, a)
    syms.sort()
    return syms, (lo or 0, (hi or 0) + 0x10000)


def name_of(syms, addr):
    best = None
    for a, n in syms:
        if a > addr:
            break
        best = (a, n)
    if not best:
        return "?"
    return "%s+%#x" % (best[1], addr - best[0]) if addr != best[0] else best[1]


def parse(path):
    """The reports in a log or file: [{why, vec, eip, stack}], in order."""
    lines = open(path, "rb").read().decode("latin-1").replace("\r", "").splitlines()
    tagged = [l[len("GLOS-CRASH "):] for l in lines if l.startswith("GLOS-CRASH ")]
    reps = []
    for line in tagged or lines:                # a log's own lines, or a CRASHnnn.TXT
        m = re.match(r"why=(\S+) vec=(\S+)", line)
        if m:
            reps.append({"why": m.group(1), "vec": m.group(2)})
            continue
        if not reps:
            continue
        m = re.search(r"cs:eip=([0-9a-f]{4}):([0-9a-f]{8})", line)
        if m:
            reps[-1]["eip"] = int(m.group(2), 16)
        m = re.match(r"stack=(.*)", line)
        if m and m.group(1) != "?":
            reps[-1]["stack"] = [int(w, 16) for w in m.group(1).split()]
        m = re.match(r"lib name=(\w+) ver=(\d+\.\d+) stamp=([0-9a-f]{8}) at=([0-9a-f]{8})", line)
        if m:                                   # (the shared library's line: kernel/dbg/crash.c)
            reps[-1]["lib"] = {"name": m.group(1), "ver": m.group(2), "stamp": m.group(3), "at": int(m.group(4), 16)}
    reps = [r for r in reps if "eip" in r]
    if not reps:
        raise ValueError("%s: no GLOS-CRASH report" % path)
    return reps


def shl_stamp(cof):
    """The stamp of the library whose link cof is: its NAME.SHL's header beside it (offset 44), as 8 hex digits; None
    without one."""
    shl = os.path.splitext(cof)[0] + ".SHL"
    try:
        h = open(shl, "rb").read(64)
    except OSError:
        return None
    return "%08x" % struct.unpack_from("<I", h, 44)[0] if h[:8] == b"GLOSSL1\n" else None


def find_lib(lib):
    """(no --lib) The report's library's link in the build: build/sdk/NAME.COF or build/sdk/next/NAME.COF, the one
    whose NAME.SHL has the report's stamp; else the first there is, with a warning; None if neither is."""
    found = [c for c in (os.path.join(ROOT, "build", "sdk", lib["name"] + ".COF"),
                         os.path.join(ROOT, "build", "sdk", "next", lib["name"] + ".COF")) if os.path.exists(c)]
    found = [c if os.path.relpath(c).startswith("..") else os.path.relpath(c) for c in found]
    for c in found:
        if shl_stamp(c) == lib["stamp"]:
            return c
    if found:
        print("symcrash: no %s.COF in the build has the report's stamp %s (%s has %s): its names may be wrong"
              % (lib["name"], lib["stamp"], os.path.relpath(found[0], ROOT), shl_stamp(found[0])), file=sys.stderr)
        return found[0]
    return None


class Lib:
    """A shared library's names: its link's text symbols and its code's range (offsets in the program's segments)."""

    def __init__(self, cof):
        self.path = cof
        self.syms, (self.lo, self.hi) = coff_symbols(cof)
        self.stamp = shl_stamp(cof)

    def has(self, addr):
        return self.lo <= addr < self.hi


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("report")
    ap.add_argument("--exe")
    ap.add_argument("--sym")
    ap.add_argument("--map")
    ap.add_argument("--base", type=lambda s: int(s, 0), default=0)
    ap.add_argument("--lib")
    a = ap.parse_args()
    if [bool(a.exe), bool(a.sym), bool(a.map)].count(True) != 1 and not (a.lib and not (a.exe or a.sym or a.map)):
        ap.error("one of --exe, --sym and --map (or --lib alone)")
    syms, lo, hi, libs = [], 0, 0, {}
    try:
        if a.exe or a.sym or a.map:
            syms, (lo, hi) = coff_symbols(a.exe) if a.exe else sym_symbols(a.sym) if a.sym else \
                map_symbols(a.map, a.base)
        if a.lib:
            libs[None] = Lib(a.lib)
        reps = parse(a.report)
    except (ValueError, OSError, struct.error) as e:
        print("symcrash: %s" % e, file=sys.stderr)
        return 1
    for rep in reps:
        print("why=%s vec=%s" % (rep["why"], rep["vec"]))
        lib, want = libs.get(None), rep.get("lib")
        if want and not lib:                    # (the report's own library, found in the build by its stamp)
            key = (want["name"], want["stamp"])
            if key not in libs:
                cof = find_lib(want)
                try:
                    libs[key] = Lib(cof) if cof else None
                except ValueError as e:
                    print("symcrash: %s" % e, file=sys.stderr)
                    libs[key] = None
            lib = libs[key]
        if want and lib and lib.stamp != want["stamp"] and a.lib:
            print("symcrash: the report's %s is stamp %s; %s's (%s.SHL beside it) is %s: its names may be wrong"
                  % (want["name"], want["stamp"], lib.path, want["name"], lib.stamp or "not known"), file=sys.stderr)
        if want:
            print("lib   %s %s stamp=%s: %s" % (want["name"], want["ver"], want["stamp"],
                                               lib.path if lib else "no %s.COF (--lib)" % want["name"]))
        tag = (want["name"] if want else os.path.splitext(os.path.basename(lib.path))[0].upper()) if lib else ""

        def named(w):
            if lib and lib.has(w):
                return "%s:%s" % (tag, name_of(lib.syms, w))
            if want and want["at"] <= w < want["at"] + MOD_PART:
                return "%s:?" % want["name"]
            return name_of(syms, w) if syms else "?"

        print("eip   %08x  %s" % (rep["eip"], named(rep["eip"])))
        for w in rep.get("stack", []):
            if lo <= w < hi or (lib and lib.has(w)) or (want and not lib and want["at"] <= w < want["at"] + MOD_PART):
                print("stack %08x  %s" % (w, named(w)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
