#!/usr/bin/env python3
"""The shared toolkit's committed lists and their checks (docs/v1/shared-toolkit-plan.md 4, 5.2-5.4 and 7; step S0),
and the library itself, GUI.SHL, and its stub's tables (2.1, 3.2, 4.3, 5.2 and 7; step S1).

  mkshlib.py --check            the tree against sdk/gui/exports.list, imports.list and abi.txt: a line for each
                                problem, exit 1 if there is one
  mkshlib.py --append-exports   gui.h's, gfx.h's, cp.h's and ttf.h's new public functions and variables appended to
                                exports.list (functions first, each header's in its order), never reordered
  mkshlib.py --append-imports   the toolkit's new imports appended to imports.list (from its built objects:
                                build/sdk/libgui.a and libglos.a's gfx and cp members; `make apps` first)
  mkshlib.py --write-abi        abi.txt made again from abi.c, when the change keeps 5.4's rules (new fields at the
                                end of a grow-at-end structure, a field renamed in place, a new structure, a stricter
                                rule, a field taking the front of a structure's spare words); refused, abi.txt
                                unchanged, when not
  mkshlib.py --generate         the library's generated files, from the lists and include/glos/shlib.h, into --out
                                (only those that change): layout.ld, ro.ld, rw.ld (sdk/gui/shlib.ld's fragments: the
                                window, the exported variables' places), jtab.s (the jump table: slot 0
                                __gui_lib_start, then exports.list's functions, 8 bytes each), imps.s (the import
                                stubs, `jmp *slot`, the slots, the fallbacks' table, the counts), abs.s (the stub's
                                absolute symbols: the slots, the variables), thunks/NAME.s (the stub's thunk of each
                                exported function but gui_init, an archive member of its own) and guishl.h (the
                                stub's import list and minor)
  mkshlib.py --link OBJECT...   the library linked from the toolkit's objects (built with -fdata-sections; make
                                shlib) by sdk/gui/shlib.ld with what --generate makes, the fallbacks and libgcc, into
                                --shl's .COF (with its .map); the link checked as --check does; then packed into
                                --shl (GUI.SHL: include/glos/shlib.h's header, then the code and initialised data),
                                its sizes printed. Refused, and neither file left, on any problem

Options:
  --root DIR         the tree (default: this script's)
  --djgpp PREFIX     DJGPP's cross toolchain (default: $DJGPP_PREFIX, else ~/.local/opt/djgpp-gcc1220)
  --minor 1.N        the minor appended entries came in (default: the lists' latest; never older than that)
  --fallback KIND    (--append-imports) each import appended after 1.0: libc (the C library's own function, linked
                     into the library privately) or libglos (the library's own code over glos_call); plan 4.3
  --base REV         the lists' order is compared with their copies at the merge base of HEAD and REV (default
                     origin/main): the base's entries must start the list unchanged (append only)
  --base-dir DIR     ... with DIR/exports.list and DIR/imports.list instead
  --no-base          ... with nothing
  --released 1.N     the latest minor a GLOS release shipped (default RELEASED: none yet): the base's entries of a
                     later minor may be taken out of the list (a note says so), the rest keeping their order; "none"
  --work DIR         scratch files (default ROOT/build/shlib)
  --out DIR          (--generate, --link) the generated files (default ROOT/build/sdk/shlib)
  --shl FILE         (--link) the library (default ROOT/build/sdk/GUI.SHL; FILE's .COF and .map beside it)
  --lists DIR        (--generate, --link) exports.list and imports.list from DIR, not ROOT/sdk/gui: another library
                     of the same objects (step S5's test library 1.(n+1): tests/dos/shlib/mknext.py writes its lists)

What --check holds the tree to:
  exports  every function gui.h, gfx.h, cp.h and ttf.h declare (gcc -aux-info) and every variable they declare
           extern is in exports.list with its kind (function, variable rw, variable ro), but NOT_EXPORTED's; nothing
           listed is gone from them; the minors only grow down the list; the base's entries start it, unchanged (those
           of a minor not yet released may have been taken out, the rest in order); and, with fresh objects, each
           export is defined by the toolkit's objects, and none is the library's private code (PRIVATE_MEMBERS)
  imports  each is a function: the C library's (code in libc.a, not data such as errno or __dj_ctype_flags) or
           one libglos declares (include/glos); not libgcc's (linked into the library); not an export; one that
           came after 1.0 names its fallback; the base's entries start the list (as exports'); and, with fresh
           objects, every undefined symbol of the toolkit's objects (nm -u, less what they and the private members
           define and libgcc's) is listed, every import listed is one of them or marked reserved (kept for
           fallbacks and later code: glos_call), and none is the library's private code (libglos's cfg.o and tz.o,
           PRIVATE_MEMBERS: linked into the library, in neither list)
  abi      every structure gui.h defines or declares is in abi.c, each with its rule; abi.c's layouts, read from
           the DWARF DJGPP's gcc -g writes, are abi.txt's exactly. A difference 5.4's rules allow says to run
           --write-abi; one they don't names the rule. The rules:
             grow-at-end, filled-by-callback  fields keep their offsets and sizes; new ones only at the end
             frozen                           size and layout as they are (more is a new structure, its size
                                              first, and a new function)
             opaque                           declared, never defined
           A structure's spare words (a member named spare, at its end: gui_widget's) are taken from their front,
           the array as much shorter, its end where it was.
  link     (build/sdk/GUI.COF and GUI.map, when there and newer than the lists, shlib.ld and shlib.h) nothing
           undefined; no .ctors or .dtors; no member of any archive but libgcc's (the C library's functions are
           imports; a fallback is a renamed copy, not a member); code at GLOS_MOD_AT, data at GLOS_MOD_DATA_AT with
           the bss right after it, each part within GLOS_MOD_PART; every slot a jump to its export; every exported
           variable at its place; the import table after the read-write exports
  Not this tool's to do: loosening a structure's rule (a decision: abi.c and abi.txt changed by hand), and taking
  an export out (plan 5.2: its slot stays, a function doing what the old one did; the list has no mark for such a
  slot yet, so --check refuses it)."""
import argparse
import glob
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import zlib

HEADERS = ("gui.h", "gfx.h", "cp.h", "ttf.h")       # the exports' headers, in exports.list's order (ttf.h: the
                                                    # TrueType reader, the toolkit's since the parity plan's R1)
# Declared in those headers, not the library's (plan 5.2):
NOT_EXPORTED = {
    "cp_active": "libglos's (glos.c reads the environment and DOS): the app's own, an import (plan 4.2)",
    "gfx_convert": "the kernel's own (kernel/gfx/convert.c is not in libglos; plan 5.2)",
    "gfx_fmt_ok": "the kernel's own (kernel/gfx/convert.c is not in libglos; plan 5.2)",
    "gfx_font_small": "the window manager's tool windows' titles (2026-12-14), not among plan 5.2's variables",
}
LIBGLOS_IN_HEADERS = {"cp_active"}         # (... and of those, libglos's: the toolkit may import it)
# libglos's headers besides those the exports' headers bring in: glos.h, and config.h (sdk/config's cfg.c, in
# libglos.a: the toolkit's checks import cfg_check and cfg_check_class, parity plan V3)
LIBGLOS_HEADERS = ("glos.h", "config.h")
ROOM = {"glos_theme": 1024}                 # a structure's room in the library (gui_theme's 1 KB, plan 5.2)
RULE = ("grow-at-end", "filled-by-callback", "frozen")          # in growing strictness; and "opaque"
FALLBACKS = ("libc", "libglos")
RESERVED = "reserved"           # (imports.list) an import kept though the toolkit's objects don't call it (glos_call)
FIRST = (1, 0)
# The latest minor a GLOS release has shipped (--released overrides; None: none yet, 1.0 is still being made). The
# lists' entries of a released minor are there for good; one of a later minor may be taken out of the list until its
# minor ships (no app or library built with it is anywhere but the tree's own builds), the rest keeping their order
# (check_base). Set to (1, 0) by the release that ships GUI.SHL 1.0.
RELEASED = None
KIND_OF_EXPORT = ("function", "variable rw", "variable ro")

# The toolkit's objects (the library's, plan 7): libgui.a whole, and libglos.a's 2D library and code pages.
LIBGLOS_MEMBERS = re.compile(r"(gfx_\w+|cp|cp_tables)\.o$")
# ... and libglos.a's members the library links as its own PRIVATE code (the plan's As built (S3)): GLOS.CFG's schema
# and its checks (sdk/config/cfg.c: cfg_check, cfg_check_class, cfg_find, the toolkit's checks' and binder's), and
# tz.c (cfg_check's time zones: tz_parse). GUI.SHL ships with the kernel, so its schema is the running GLOS's. Their
# symbols are neither exports nor imports: in neither list, never in abs.s, so no app's link sees them, and an app
# that links libglos's own cfg.o for itself (the Control Panel, Controls) has its own copy beside the library's, as
# it has its own C library. The Makefile's GUI_PRIVATE_SRCS compiles the same files into the library.
PRIVATE_MEMBERS = re.compile(r"(cfg|tz)\.o$")
# What those objects are made from (as the Makefile's rules for them have it): one newer than its archive, the
# objects are stale and not compared.
GUI_SOURCES = ("sdk/gui/*.c", "sdk/gui/guiint.h", "sdk/gui/vlistint.h", "sdk/gui/menuint.h", "include/glos/gui.h",
               "include/glos/gfx.h", "include/glos/glos.h", "include/glos/api.h", "sdk/config/mask.c",
               "include/glos/config.h", "include/glos/ttf.h",
               # (the window manager's frames and themes, linked in for MDI children: the parity plan's M2)
               "kernel/wm/frame.c", "kernel/wm/theme.c", "kernel/include/frame.h", "kernel/include/wm.h",
               "kernel/include/theme.h")
GLOS_SOURCES = ("kernel/gfx/gfx.c", "kernel/gfx/pal.c", "kernel/gfx/font.c", "kernel/gfx/region.c",
                "kernel/gfx/fonts/*.c", "sdk/config/cp.c", "sdk/config/cp_tables.c", "include/glos/gfx.h",
                "include/glos/cp.h", "sdk/config/cfg.c", "sdk/config/tz.c", "include/glos/config.h",
                "include/glos/tz.h")


class Stop(Exception):
    """a problem that ends the run (the toolchain missing, a list that can't be read)"""


class Report:
    def __init__(self):
        self.problems = 0

    def fail(self, msg):
        self.problems += 1
        print("mkshlib: FAIL " + msg)

    @staticmethod
    def note(msg):
        print("mkshlib: " + msg)


def defined(types):
    """nm's types of a symbol, less its references and its files' own (lower case) definitions"""
    return {t for t in types if t.isupper() and t != "U"}


def minor_of(text):
    m = re.fullmatch(r"(\d+)\.(\d+)", text)
    return (int(m.group(1)), int(m.group(2))) if m else None


def minor_text(m):
    return "%d.%d" % m


# ---- the toolchain

class Djgpp:
    def __init__(self, prefix):
        self.prefix = prefix
        self.env = dict(os.environ, LD_LIBRARY_PATH=os.path.join(prefix, "hostlib"))
        if not os.access(self.tool("gcc"), os.X_OK):
            raise Stop("no DJGPP cross compiler at %s (--djgpp, DJGPP_PREFIX)" % self.tool("gcc"))

    def tool(self, name):
        return os.path.join(self.prefix, "bin", "i586-pc-msdosdjgpp-" + name)

    def run(self, name, args, what):
        p = subprocess.run([self.tool(name)] + args, env=self.env, capture_output=True, text=True)
        if p.returncode:
            err = [l for l in p.stderr.splitlines() if "error" in l] or p.stderr.splitlines() or ["(no output)"]
            raise Stop("%s: %s failed: %s" % (what, os.path.basename(self.tool(name)), err[0].strip()))
        return p.stdout

    def lib(self, name):
        if name == "libgcc.a":
            out = self.run("gcc", ["-print-libgcc-file-name"], "libgcc").strip()
            return out
        return os.path.join(self.prefix, "i586-pc-msdosdjgpp", "lib", name)

    def symbols(self, archive, member=None):
        """{name: set of nm types} of the archive's (members') symbols, C's names (COFF's _ taken off)"""
        out = self.run("nm", ["-P", "-A", archive], os.path.basename(archive))
        syms = {}
        for line in out.splitlines():
            m = re.match(r"(.*?)(?:\[(.*)\])?: (\S+) (\S)", line)
            if not m or (member and not (m.group(2) and member.search(m.group(2)))):
                continue
            name = m.group(3)
            if not name.startswith("_"):
                continue                    # (sections, and DJGPP's own . names)
            syms.setdefault(name[1:], set()).add(m.group(4))
        return syms


# ---- the headers

def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", lambda m: " " + "\n" * m.group(0).count("\n"), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def header_functions(dj, root, work):
    """{header: [(line, name)]} for every include/glos header the exports' headers bring in: gcc -aux-info's
    declarations (no definitions: an inline function in a header is the app's own)"""
    inc = os.path.join(root, "include")
    src, aux = os.path.join(work, "headers.c"), os.path.join(work, "headers.aux")
    with open(src, "w") as f:
        f.write("#include <stddef.h>\n" + "".join('#include "glos/%s"\n' % h for h in HEADERS + LIBGLOS_HEADERS))
    if os.path.exists(aux):
        os.remove(aux)
    dj.run("gcc", ["-I" + inc, "-fsyntax-only", "-aux-info", aux, src], "the headers")
    found, seen = {}, set()
    for line in open(aux):
        m = re.match(r"/\* (.+?):(\d+):(\w+) \*/ (.*)$", line)
        if not m or m.group(3).endswith("F") or m.group(4).startswith("static"):
            continue
        rel = os.path.relpath(os.path.normpath(m.group(1)), inc)
        if not rel.startswith("glos" + os.sep):
            continue
        n = re.search(r"(\w+) \((?!\*)", m.group(4))
        if not n or n.group(1) in seen:
            continue
        seen.add(n.group(1))
        found.setdefault(rel[5:], []).append((int(m.group(2)), n.group(1)))
    for h in found:
        found[h].sort()
    return found


def header_variables(root, header):
    """[(name, 'variable rw' or 'variable ro')] of the header's extern declarations, in its order"""
    text = strip_comments(open(os.path.join(root, "include", "glos", header)).read())
    text = re.sub(r"^\s*#[^\n]*", "", text, flags=re.M)
    out = []
    for m in re.finditer(r"\bextern\s+(?!\"C\")([^;{}]*);", text):
        parts, depth, cur = [], 0, ""
        for ch in m.group(1):                 # (the declarators: split at the commas outside brackets)
            if ch in "([":
                depth += 1
            elif ch in ")]":
                depth -= 1
            if ch == "," and depth == 0:
                parts.append(cur)
                cur = ""
            else:
                cur += ch
        parts.append(cur)
        base = None
        for i, part in enumerate(parts):
            part = " ".join(part.split())
            if i == 0:
                d = re.match(r"(.*?)((?:\*\s*(?:const\s*)?)*)\s*(\(\s*\*\s*\w+\s*\).*|\w+(?:\s*\[[^\]]*\])*)$", part)
                if not d:
                    raise Stop("%s: can't read the declaration 'extern %s'" % (header, part))
                base, decl = d.group(1), d.group(2) + d.group(3)
            else:
                decl = part
            fp = re.match(r"[\s*]*\(\s*\*\s*(const\s+)?(\w+)\s*\)", decl)
            if "(" in decl and not fp:
                continue                    # (a function: -aux-info has it)
            name = fp.group(2) if fp else re.search(r"(\w+)\s*(?:\[[^\]]*\]\s*)*$", decl).group(1)
            if fp or "*" in decl:
                ro = bool(fp and fp.group(1)) or bool(re.search(r"\*\s*const\b", decl))
            else:
                ro = bool(re.search(r"\bconst\b", base))
            out.append((name, "variable ro" if ro else "variable rw"))
    return out


def header_structs(root):
    """the structures gui.h defines, and those it only declares"""
    text = strip_comments(open(os.path.join(root, "include", "glos", "gui.h")).read())
    defined = re.findall(r"\bstruct\s+(\w+)\s*\{", text)
    declared = [n for n in re.findall(r"(?m)^\s*struct\s+(\w+)\s*;", text) if n not in defined]
    return defined, declared


# ---- the lists

class Entry:
    def __init__(self, no, name, kind, minor, fallback=None, reserved=False):
        self.no, self.name, self.kind, self.minor, self.fallback = no, name, kind, minor, fallback
        self.reserved = reserved


def read_list(path, imports, rep, label):
    """the entries of exports.list or imports.list (None: no file)"""
    if not os.path.exists(path):
        return None
    return parse_list(open(path).read(), imports, rep, label)


def parse_list(text, imports, rep, label):
    out = []
    for no, raw in enumerate(text.splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        f = line.split()
        if imports:
            marks = f[2:]
            fb = [m for m in marks if m != RESERVED]
            ok = len(f) >= 2 and minor_of(f[1]) and len(fb) <= 1 and marks.count(RESERVED) <= 1
            e = Entry(no, f[0], "function", ok and minor_of(f[1]), fb[0] if fb else None, RESERVED in marks)
        else:
            ok = len(f) >= 3 and minor_of(f[-1]) and " ".join(f[1:-1]) in KIND_OF_EXPORT
            e = Entry(no, f[0], " ".join(f[1:-1]), ok and minor_of(f[-1]))
        if not ok:
            if rep:
                rep.fail("%s:%d: can't read '%s' (%s)" % (label, no, line, "NAME MINOR [FALLBACK] [reserved]" if imports
                                                         else "NAME function|variable rw|variable ro MINOR"))
            continue
        out.append(e)
    return out


def check_order(entries, rep, label):
    """names once each, major 1, the minors never going back"""
    seen, last = {}, None
    for e in entries:
        if e.name in seen:
            rep.fail("%s:%d: %s is listed again (line %d)" % (label, e.no, e.name, seen[e.name]))
        seen.setdefault(e.name, e.no)
        if e.minor[0] != 1:
            rep.fail("%s:%d: %s came in %s: the toolkit's major is 1 for good (plan 5.3)" % (label, e.no, e.name,
                                                                                            minor_text(e.minor)))
        if last and e.minor < last:
            rep.fail("%s:%d: %s came in %s, after an entry of %s: the list only grows" % (label, e.no, e.name,
                                                                                       minor_text(e.minor),
                                                                                       minor_text(last)))
        last = max(last or e.minor, e.minor)


def check_base(entries, base, rep, label, desc, released=None):
    """the base's entries start the list, unchanged. Before their minor is released (RELEASED, --released), base
    entries may be taken out of the list (said in a note), the rest keeping their order: never moved or changed"""
    if base is None:
        return
    names = {e.name for e in entries}
    gone = [b for b in base if b.name not in names and (released is None or b.minor > released)]
    for b in gone:
        rep.note("%s: %s (%s), the base's line %d, taken out: %s isn't released yet (%s)" % (
            label, b.name, minor_text(b.minor), b.no, minor_text(b.minor), desc))
    base = [b for b in base if b not in gone]
    bad = 0
    for i, b in enumerate(base):
        e = entries[i] if i < len(entries) else None
        if e and (e.name, e.kind, e.minor) == (b.name, b.kind, b.minor):
            continue
        bad += 1
        if bad > 5:
            continue
        if e is None:
            rep.fail("%s: the base's %s (its line %d) is gone, as are the %d after it: the list only grows (%s)"
                     % (label, b.name, b.no, len(base) - i - 1, desc))
            break
        rep.fail("%s:%d: %s (%s) where the base has %s (%s): entries are never moved, taken out or changed, only "
                 "appended (plan 5.2, 4.3; %s%s)" % (label, e.no, e.name, minor_text(e.minor), b.name,
                                                    minor_text(b.minor), desc,
                                                    "" if released is None else "; %s released" % minor_text(released)))
    if bad > 5:
        rep.fail("%s: ... and %d more lines unlike the base's" % (label, bad - 5))


def latest(*lists):
    return max([e.minor for entries in lists if entries for e in entries] or [FIRST])


def slots(entries):
    """each export's place: functions' slots and the variables' places, each counted on its own"""
    count, out = {}, {}
    for e in entries:
        k = "slot" if e.kind == "function" else e.kind
        out[e.name] = "%s %d" % (k, count.get(k, 0))
        count[k] = count.get(k, 0) + 1
    return out


def public(dj, root, work):
    """[(name, kind, where)] of the headers' exports, in exports.list's order for a new list (each header's
    functions, then each header's variables); and the function names libglos's headers declare"""
    funcs = header_functions(dj, root, work)
    out = []
    for h in HEADERS:
        out += [(n, "function", "%s:%d" % (h, line)) for line, n in funcs.get(h, [])]
    for h in HEADERS:
        out += [(n, k, h) for n, k in header_variables(root, h)]
    glos = {n for h, fs in funcs.items() if h not in HEADERS for _, n in fs} | LIBGLOS_IN_HEADERS
    return [p for p in out if p[0] not in NOT_EXPORTED], glos


def check_exports(entries, pub, objs, rep, label="exports.list"):
    check_order(entries, rep, label)
    listed = {e.name: e for e in entries}
    where = {n: (k, w) for n, k, w in pub}
    place = slots(entries)
    for n, k, w in pub:
        e = listed.get(n)
        if not e:
            rep.fail("%s: %s, a %s (%s), is not in the list: run tools/mkshlib.py --append-exports" % (label, n, k,
                                                                                                       w))
        elif e.kind != k:
            rep.fail("%s:%d: %s is a %s there, but %s in %s: its kind is never changed (another part, another "
                     "place)" % (label, e.no, n, e.kind, k, w))
    for e in entries:
        if e.name in NOT_EXPORTED:
            rep.fail("%s:%d: %s is not the library's: %s" % (label, e.no, e.name, NOT_EXPORTED[e.name]))
        elif e.name not in where:
            rep.fail("%s:%d: %s (%s, %s) is gone from %s: an export is never taken out (plan 5.2: its %s stays, "
                     "doing what the old one did)" % (label, e.no, e.name, place[e.name], minor_text(e.minor),
                                                      "/".join(HEADERS), place[e.name].split()[0]))
    if objs:
        defs, _, private = objs
        for e in entries:
            types = defs.get(e.name, set())
            if e.name in private:
                rep.fail("%s:%d: %s is the library's private code (libglos's %s, PRIVATE_MEMBERS), never an export: an "
                         "app that links libglos's own copy would meet it twice" % (label, e.no, e.name,
                                                                                   private[e.name]))
            elif e.name in where and not (types & set("TDBCR")):
                rep.fail("%s:%d: %s is exported, but no object of the toolkit's defines it" % (label, e.no, e.name))


def check_imports(entries, glos, exported, libc, libgcc, objs, rep, label="imports.list"):
    check_order(entries, rep, label)
    data = {"C": "common", "D": ".data", "B": ".bss", "R": ".rdata"}
    for e in entries:
        types = defined(libc.get(e.name, set()))
        if e.name in exported:
            rep.fail("%s:%d: %s is the library's own export, not an import" % (label, e.no, e.name))
        elif types and "T" not in types:
            kinds = sorted(data.get(t, t) for t in types)
            rep.fail("%s:%d: %s is data (the C library's %s), not a function: the toolkit imports functions only "
                     "(plan 4.1)" % (label, e.no, e.name, ", ".join(kinds)))
        elif not types and defined(libgcc.get(e.name, set())):
            rep.fail("%s:%d: %s is libgcc's: linked into the library, never imported (plan 4.1)" % (label, e.no,
                                                                                                   e.name))
        elif not types and e.name not in glos:
            rep.fail("%s:%d: %s is neither a function of the C library's (libc.a) nor one libglos declares "
                     "(include/glos)" % (label, e.no, e.name))
        if e.minor > FIRST and not e.fallback:
            rep.fail("%s:%d: %s came in %s and names no fallback: an import after 1.0 needs one, libc or libglos "
                     "(plan 4.3)" % (label, e.no, e.name, minor_text(e.minor)))
        elif e.fallback and e.fallback not in FALLBACKS:
            rep.fail("%s:%d: %s's fallback '%s' is neither libc nor libglos" % (label, e.no, e.name, e.fallback))
        elif e.fallback == "libc" and "T" not in types:
            rep.fail("%s:%d: %s's fallback is libc, but it isn't the C library's" % (label, e.no, e.name))
        elif e.fallback == "libglos" and e.name not in glos:
            rep.fail("%s:%d: %s's fallback is libglos, but libglos doesn't declare it" % (label, e.no, e.name))
    if objs:
        listed = {e.name for e in entries}
        for e in entries:
            if e.name in objs[2]:
                rep.fail("%s:%d: %s is the library's own private code now (libglos's %s, PRIVATE_MEMBERS): not an "
                         "import (its stub would be a second definition in the library's link); take it out while "
                         "its minor isn't released" % (label, e.no, e.name, objs[2][e.name]))
        for n in sorted(objs[1] - listed):
            rep.fail("%s: the toolkit calls %s (nm -u of its objects), not in the list: run tools/mkshlib.py "
                     "--append-imports" % (label, n))
        for e in entries:
            if e.name not in objs[1] and not e.reserved and e.name not in objs[2]:
                rep.fail("%s:%d: %s is listed, but the toolkit doesn't call it (nm -u of its objects): mark it "
                         "reserved (its slot kept, plan 4.3), or take it out if no library with it was ever released"
                         % (label, e.no, e.name))


def objects(dj, root, rep):
    """({name: types} defined, set of imports, {name: member} the private members define) of the toolkit's built
    objects (libgui.a, libglos.a's LIBGLOS_MEMBERS and PRIVATE_MEMBERS), or None when they aren't there or are older
    than their sources"""
    gui, glos = os.path.join(root, "build/sdk/libgui.a"), os.path.join(root, "build/sdk/libglos.a")
    for a, srcs in ((gui, GUI_SOURCES), (glos, GLOS_SOURCES)):
        if not os.path.exists(a):
            rep.note("objects: no %s (make apps): exports and imports not compared with the toolkit's objects"
                     % os.path.relpath(a, root))
            return None
        newer = [p for p in sources(root, srcs) if os.path.getmtime(p) > os.path.getmtime(a)]
        if newer:
            rep.note("objects: %s is older than %s (make apps): exports and imports not compared with the "
                     "toolkit's objects" % (os.path.relpath(a, root), os.path.relpath(newer[0], root)))
            return None
    syms = {}
    for a, member in ((gui, None), (glos, LIBGLOS_MEMBERS), (glos, PRIVATE_MEMBERS)):
        for n, t in dj.symbols(a, member).items():
            syms.setdefault(n, set()).update(t)
    private = {}
    for line in dj.run("nm", ["-P", "-A", glos], os.path.basename(glos)).splitlines():
        m = re.match(r".*?\[(.*)\]: _(\S+) ([A-Z])", line)
        if m and m.group(3) != "U" and PRIVATE_MEMBERS.search(m.group(1)):
            private[m.group(2)] = m.group(1)
    defs = {n: defined(t) for n, t in syms.items() if defined(t)}
    libgcc = dj.symbols(dj.lib("libgcc.a"))
    undef = {n for n, t in syms.items() if "U" in t and n not in defs and not defined(libgcc.get(n, set()))}
    rep.note("objects: build/sdk/libgui.a and libglos.a's gfx, cp and private (cfg, tz) members: %d definitions (%d "
             "private), %d undefined less libgcc's" % (len(defs), len(private), len(undef)))
    return defs, undef, private


NOT_LIBGUI = ("abi.c", "shlib.c", "stub.c")  # sdk/gui's files that aren't libgui.a's (the Makefile's GUI_SRCS)


def sources(root, paths):
    for p in paths:
        for f in sorted(glob.glob(os.path.join(root, p))):
            if not any(f.endswith(os.path.join("sdk", "gui", n)) for n in NOT_LIBGUI):
                yield f


# ---- the structures

class Struct:
    def __init__(self, name, kind, size, members):
        self.name, self.kind, self.size, self.members = name, kind, size, members    # members: [(name, off, size)]


def abi_from_dwarf(dj, root, work, src=None, obj="abi.o"):
    """[Struct] of abi.c (or src, its variables named as abi.c's), in its order, from the DWARF DJGPP's gcc -g writes
    into its COFF object"""
    src = src or os.path.join(root, "sdk/gui/abi.c")
    obj = os.path.join(work, obj)
    dj.run("gcc", ["-I" + os.path.join(root, "include"), "-g", "-O0", "-c", "-o", obj, src],
           os.path.relpath(src, root))
    text = dj.run("objdump", ["--dwarf=info", obj], "abi.o's DWARF")
    dies, parents, cur, ptr = {}, {}, None, 4
    for line in text.splitlines():
        m = re.match(r"\s*Pointer Size:\s*(\d+)", line)
        if m:
            ptr = int(m.group(1))
        m = re.match(r"\s*<(\d+)><([0-9a-f]+)>: Abbrev Number: (\d+)(?: \((\w+)\))?", line)
        if m:
            cur = None
            if m.group(3) == "0":
                continue
            lvl = int(m.group(1))
            cur = {"tag": m.group(4), "kids": [], "at": {}}
            dies[int(m.group(2), 16)] = cur
            parents[lvl] = cur
            if lvl:
                parents[lvl - 1]["kids"].append(cur)
            continue
        m = re.match(r"\s*<[0-9a-f]+>\s+(DW_AT_\w+)\s*: ?(.*)$", line)
        if m and cur is not None:
            v = m.group(2).strip()
            if v.startswith("(indirect"):
                v = v.split("): ", 1)[1]
            cur["at"][m.group(1)] = v

    def num(v):
        return int(v.split()[0], 0)

    def ref(d):
        v = d["at"].get("DW_AT_type")
        return dies[int(v.strip("<>"), 16)] if v else None

    def bare(d):
        while d and d["tag"] in ("DW_TAG_typedef", "DW_TAG_const_type", "DW_TAG_volatile_type",
                                 "DW_TAG_restrict_type", "DW_TAG_atomic_type"):
            d = ref(d)
        return d

    def size(d):
        if "DW_AT_byte_size" in d["at"]:
            return num(d["at"]["DW_AT_byte_size"])
        if d["tag"] == "DW_TAG_pointer_type":
            return ptr
        if d["tag"] == "DW_TAG_array_type":
            n = size(ref(d))
            for k in d["kids"]:
                if "DW_AT_count" in k["at"]:
                    n *= num(k["at"]["DW_AT_count"])
                elif "DW_AT_upper_bound" in k["at"]:
                    n *= num(k["at"]["DW_AT_upper_bound"]) + 1
                else:
                    n = 0
            return n
        t = ref(d)
        if d["tag"] != "DW_TAG_subroutine_type" and t:
            return size(t)
        raise Stop("abi.c's DWARF: no size for a %s" % d["tag"])

    def member_list(sd, prefix, base, owner, embedded):
        out = []
        for k in sd["kids"]:
            if k["tag"] != "DW_TAG_member":
                continue
            name = k["at"].get("DW_AT_name")
            if "DW_AT_bit_size" in k["at"]:
                raise Stop("abi.c: %s.%s is a bit-field: abi.txt has bytes only" % (owner, prefix + (name or "?")))
            loc = k["at"].get("DW_AT_data_member_location", "0")
            pm = re.search(r"DW_OP_plus_uconst: (\d+)", loc)
            off = base + (int(pm.group(1)) if pm else num(loc))
            t = ref(k)
            if name:
                out.append((prefix + name, off, size(t)))
            e = bare(t)
            while e and e["tag"] == "DW_TAG_array_type":
                e = bare(ref(e))
            if e and e["tag"] in ("DW_TAG_structure_type", "DW_TAG_union_type"):
                if "DW_AT_name" not in e["at"]:
                    out += member_list(e, prefix + (name + "." if name else ""), off, owner, embedded)
                else:
                    embedded.append((owner, prefix + (name or "?"), e["at"]["DW_AT_name"]))
        return out

    structs, embedded = [], []
    for d in dies.values():
        name = d["at"].get("DW_AT_name", "")
        if d["tag"] != "DW_TAG_variable" or not name.startswith("abi__"):
            continue
        m = re.fullmatch(r"abi__(\w+?)__(\w+)", name)
        kind = m and m.group(1).replace("_", "-")
        if not m or kind not in RULE + ("opaque",):
            raise Stop("abi.c: %s isn't abi__KIND__NAME with a kind of %s" % (name, ", ".join(RULE + ("opaque",))))
        t = bare(ref(d))
        if kind == "opaque":
            t = bare(ref(t)) if t["tag"] == "DW_TAG_pointer_type" else None
        if not t or t["tag"] != "DW_TAG_structure_type" or t["at"].get("DW_AT_name") != m.group(2):
            raise Stop("abi.c: %s isn't %s struct %s" % (name, "a pointer to" if kind == "opaque" else "a",
                                                          m.group(2)))
        if "DW_AT_declaration" in t["at"]:
            structs.append(Struct(m.group(2), kind, None, []))
        else:
            structs.append(Struct(m.group(2), kind, size(t), member_list(t, "", 0, m.group(2), embedded)))
    return structs, embedded


def read_abi(path):
    if not os.path.exists(path):
        return None
    out, cur = [], None
    for no, raw in enumerate(open(path), 1):
        line = raw.split("#", 1)[0].rstrip()
        if not line.strip():
            continue
        f = line.split()
        if not raw[0].isspace() and f[0] == "struct" and len(f) in (3, 4) and f[2] in RULE + ("opaque",) and \
                (len(f) == 3 or f[3].isdigit()):
            cur = Struct(f[1], f[2], int(f[3]) if len(f) == 4 else None, [])
            out.append(cur)
        elif raw[0].isspace() and cur and len(f) == 3 and f[1].isdigit() and f[2].isdigit():
            cur.members.append((f[0], int(f[1]), int(f[2])))
        else:
            raise Stop("abi.txt:%d: can't read '%s'" % (no, line.strip()))
    return out


def write_abi(path, structs):
    with open(path, "w") as f:
        f.write("# The toolkit's structures as apps see them (docs/v1/shared-toolkit-plan.md 5.4): made by\n"
                "# tools/mkshlib.py --write-abi from sdk/gui/abi.c's DWARF (DJGPP's gcc -g) and held to by\n"
                "# tools/mkshlib.py --check under each one's rule. Edited by hand only to loosen a rule (a decision).\n"
                "#   struct NAME RULE SIZE      grow-at-end, filled-by-callback, frozen; opaque (no size)\n"
                "#       MEMBER OFFSET SIZE     bytes; an unnamed structure's members as ITS.MEMBER\n")
        for s in structs:
            f.write("\nstruct %s %s%s\n" % (s.name, s.kind, "" if s.size is None else " %d" % s.size))
            for n, off, sz in s.members:
                f.write("    %-20s %5d %5d\n" % (n, off, sz))


def compare_abi(old, new, embedded, root):
    """[(allowed, message)]: abi.txt (old) against abi.c's layouts (new); allowed: --write-abi may take it"""
    out = []
    olds = {s.name: s for s in old}
    news = {s.name: s for s in new}
    defined, declared = header_structs(root)
    for n in defined + declared:
        if n not in news:
            out.append((False, "gui.h's struct %s is not in sdk/gui/abi.c: add it there with its rule (plan 5.4), "
                               "then run tools/mkshlib.py --write-abi" % n))
    seen = set()
    for s in new:
        if s.name in seen:
            out.append((False, "abi.c has struct %s twice" % s.name))
        seen.add(s.name)
    for owner, member, t in embedded:
        if t not in news:
            out.append((False, "%s.%s is a struct %s, not in sdk/gui/abi.c: add it there with its rule (plan 5.4)"
                        % (owner, member, t)))
    for s in old:
        if s.name not in news:
            out.append((False, "struct %s is in abi.txt but no longer in abi.c: a structure apps know stays known"
                        % s.name))
    for s in new:
        o = olds.get(s.name)
        if s.size is not None and s.name in ROOM and s.size > ROOM[s.name]:
            out.append((False, "%s is %d bytes, more than the %d the library gives it (plan 5.2)" % (s.name, s.size,
                                                                                                   ROOM[s.name])))
        if o is None:
            out.append((True, "struct %s (%s) is new: run tools/mkshlib.py --write-abi" % (s.name, s.kind)))
            continue
        if s.kind != o.kind:
            tighter = o.kind in RULE and s.kind in RULE and RULE.index(s.kind) > RULE.index(o.kind)
            out.append((tighter, "%s is %s in abi.c, %s in abi.txt: %s" % (
                s.name, s.kind, o.kind, "a stricter rule: run tools/mkshlib.py --write-abi" if tighter else
                "a rule is never loosened by the tool (plan 5.4): abi.txt is changed by hand, as a decision")))
        if o.kind == "opaque" or s.kind == "opaque":
            if (o.size is None) != (s.size is None):
                out.append((False, "struct %s is opaque in %s, but gui.h %s: %s" % (
                    s.name, "abi.txt" if o.size is None else "abi.c",
                    "defines it" if s.size is not None else "no longer defines it",
                    "opaque structures stay so (plan 5.4)")))
            continue
        out += compare_struct(o, s)
    return out


SPARE = "spare"                 # a structure's spare words at its end (gui_widget's eight, plan 5.4)


def spare_taken(o, oldm, newm, added):
    """([names], bytes) of the new fields that took the front of a grow-at-end structure's spare words (the spare
    array as much shorter, its end where it was; or gone, the new fields within its room), or None"""
    if o.kind == "frozen" or SPARE not in oldm:
        return None
    so, ss = oldm[SPARE]
    if SPARE in newm:
        no, ns = newm[SPARE]
        if no <= so or no + ns != so + ss:
            return None
        hi = no
    else:
        hi = so + ss
    took = [m for m in added if so <= m[1] and m[1] + m[2] <= hi]
    return ([m[0] for m in took], hi - so) if took else None


def compare_struct(o, s):
    out = []
    rule = "fields keep their offsets, new ones only at the end" if o.kind != "frozen" else \
        "frozen at 1.0: more is a new structure, its size first, and a new function"
    newm = {n: (off, sz) for n, off, sz in s.members}
    oldm = {n: (off, sz) for n, off, sz in o.members}
    added = [m for m in s.members if m[0] not in oldm]
    spare = spare_taken(o, oldm, newm, added)
    if spare:
        added = [m for m in added if m[0] not in spare[0]]
        out.append((True, "%s's %s took %d bytes of its spare words: run tools/mkshlib.py --write-abi" % (
            s.name, ", ".join(spare[0]), spare[1])))
    renamed = set()
    for n, off, sz in o.members:
        if spare and n == SPARE:
            continue
        if n in newm:
            if newm[n] != (off, sz):
                out.append((False, "%s.%s is at %d, %d bytes; abi.txt has %d, %d bytes: %s is %s, %s (plan 5.4)" % (
                    s.name, n, newm[n][0], newm[n][1], off, sz, s.name, o.kind, rule)))
            continue
        same = [m for m in added if (m[1], m[2]) == (off, sz) and m[0] not in renamed]
        if same:
            renamed.add(same[0][0])
            out.append((True, "%s.%s is now called %s (the same place and size): run tools/mkshlib.py --write-abi"
                        % (s.name, n, same[0][0])))
        else:
            out.append((False, "%s.%s (at %d, %d bytes) is gone: %s is %s, %s (plan 5.4)" % (s.name, n, off, sz,
                                                                                            s.name, o.kind, rule)))
    added = [m for m in added if m[0] not in renamed]
    inside = [m for m in added if m[1] < o.size]
    for n, off, sz in inside:
        out.append((False, "%s.%s is new at %d, inside abi.txt's %d bytes: %s is %s, %s (plan 5.4)" % (
            s.name, n, off, o.size, s.name, o.kind, rule)))
    at_end = [m for m in added if m[1] >= o.size]
    if s.size < o.size:
        out.append((False, "%s is %d bytes, abi.txt has %d: a structure never shrinks (plan 5.4)" % (s.name, s.size,
                                                                                                    o.size)))
    elif s.size > o.size or at_end:
        what = "grew from %d to %d bytes" % (o.size, s.size)
        if at_end:
            what += ", %s at its end" % ", ".join("%s at %d" % (n, off) for n, off, _ in at_end)
        if o.kind == "frozen":
            out.append((False, "%s %s: %s is frozen at 1.0 (plan 5.4: more is a new structure, its size first, and "
                               "a new function)" % (s.name, what, s.name)))
        else:
            out.append((True, "%s %s: %s allows it; run tools/mkshlib.py --write-abi" % (s.name, what, o.kind)))
    return out


# ---- the library (step S1): its layout, the generated files, the link and GUI.SHL (plan 2.1, 3.2, 4.3, 5.2, 7)

SHL_NAME = "GUI"
RO_EXPORTS_ROOM = 0x1000        # the code's first 4 KB: the read-only exports; the jump table after (plan 2.1)
RW_EXPORTS_ROOM = 0x800         # the data's first 2 KB: the read-write exports; the import table after
SLOT = 8                        # a jump table slot: jmp rel32, then three int3
PLACE_ALIGN = 32                # each exported variable's place
SLOT0 = "lib_start"             # slot 0: the library's own start, __gui_lib_start (plan 4.3); exports.list's from 1
# The bytes kept for each exported variable at its place. A variable's place is the end of the room of the one
# before it in exports.list (of its part), aligned to PLACE_ALIGN; the first's is its part's start. So a value here
# is NEVER changed once its variable is listed: every later variable would move, under every app built before.
# A grow-at-end structure has room to grow (gui_theme 1 KB, plan 5.2; a font twice its 32 bytes), the rest their
# size. A new exported variable gets its room here, appended.
VAR_ROOM = {
    "gui_theme": 1024, "gui_font": 4, "gui_bold": 4, "gui_mono": 4,
    "gfx_fmt8": 8, "gfx_fmt565": 8, "gfx_fmt555": 8, "gfx_fmt888": 8, "gfx_palette": 768,
    "gfx_fmt24": 8,                             # (K5's 24-bit packed format, 2026-12-18: a struct gfx_fmt as the others)
    "gfx_font_ui": 64, "gfx_font_bold": 64, "gfx_font_mono": 64,
}
# What the header (include/glos/shlib.h's struct glos_shl_header) has to say; its other fields are written 0.
HEADER_FIELDS = ("magic", "name", "major", "minor", "at", "code", "data", "bss", "exports", "imports", "stamp", "crc")
GENERATED = ("layout.ld", "ro.ld", "rw.ld", "jtab.s", "imps.s", "abs.s", "guishl.h")   # (and thunks/NAME.s each)


def shl_constants(dj, root):
    """include/glos/shlib.h's numbers and strings: {name: int or bytes} of its #defines (DJGPP's cpp: gcc -dM)"""
    out = dj.run("gcc", ["-I" + os.path.join(root, "include"), "-dM", "-E", "-x", "c",
                         os.path.join(root, "include/glos/shlib.h")], "include/glos/shlib.h")
    raw = {}
    for line in out.splitlines():
        m = re.match(r"#define (GLOS_\w+) (.+)$", line)
        if m:
            raw[m.group(1)] = m.group(2).strip()

    def value(name, depth=0):
        expr = raw.get(name)
        if expr is None or depth > 8:
            raise Stop("include/glos/shlib.h: no %s" % name)
        if expr.startswith('"'):
            return expr[1:-1].encode().decode("unicode_escape").encode("latin-1")
        expr = re.sub(r"\b(0[xX][0-9a-fA-F]+|\d+)[uUlL]*\b", r"\1", expr)
        expr = re.sub(r"\b[A-Za-z_]\w*\b", lambda m: "(%d)" % value(m.group(0), depth + 1), expr)
        if not re.fullmatch(r"[\s0-9a-fA-FxX()+*/<>|&-]+", expr):
            raise Stop("include/glos/shlib.h: can't read %s (%s)" % (name, raw[name]))
        return int(eval(expr.replace("/", "//"), {"__builtins__": {}}))

    return {n: value(n) for n in raw}


def shl_header(dj, root, work):
    """include/glos/shlib.h's struct glos_shl_header: (size, {member: (offset, size)}), from its DWARF"""
    src = os.path.join(work, "shlhdr.c")
    with open(src, "w") as f:
        f.write('#include "glos/shlib.h"\nstruct glos_shl_header abi__frozen__glos_shl_header;\n')
    structs, _ = abi_from_dwarf(dj, root, work, src, "shlhdr.o")
    h = structs[0]
    return h.size, {n: (off, sz) for n, off, sz in h.members}


class Layout:
    """where everything of the library is: from exports.list, imports.list and shlib.h's window"""

    def __init__(self, exports, imports, mac):
        self.at, self.data_at, self.part = mac["GLOS_MOD_AT"], mac["GLOS_MOD_DATA_AT"], mac["GLOS_MOD_PART"]
        self.minor = latest(exports, imports)
        self.jtab = self.at + RO_EXPORTS_ROOM
        self.slots = [SLOT0] + [e.name for e in exports if e.kind == "function"]
        self.imports = imports
        self.vars = []                      # (name, kind, address, room)
        for kind, start, room in (("variable ro", self.at, RO_EXPORTS_ROOM),
                                  ("variable rw", self.data_at, RW_EXPORTS_ROOM)):
            place = 0
            for e in exports:
                if e.kind != kind:
                    continue
                if e.name not in VAR_ROOM:
                    raise Stop("exports.list:%d: %s has no room in tools/mkshlib.py's VAR_ROOM: give it one there "
                               "(the bytes kept for it at its place, never changed after)" % (e.no, e.name))
                place = (place + PLACE_ALIGN - 1) // PLACE_ALIGN * PLACE_ALIGN
                if place + VAR_ROOM[e.name] > room:
                    raise Stop("exports.list:%d: %s doesn't fit the %d bytes kept for the %s exports (plan 2.1)"
                               % (e.no, e.name, room, kind.split()[1]))
                self.vars.append((e.name, kind, start + place, VAR_ROOM[e.name]))
                place += VAR_ROOM[e.name]

    def slot(self, i):
        return self.jtab + SLOT * i


def layout(dj, root, rep=None, lists=None):
    """the library's Layout from the tree's lists (sdk/gui), or another library's in the folder `lists` (--lists)"""
    rep = rep or Report()
    d = os.path.abspath(lists) if lists else os.path.join(root, "sdk/gui")
    exports = read_list(os.path.join(d, "exports.list"), False, rep, "exports.list")
    imports = read_list(os.path.join(d, "imports.list"), True, rep, "imports.list")
    if exports is None or imports is None or rep.problems:
        raise Stop("%s/exports.list and imports.list must be there and readable (tools/mkshlib.py --check)"
                   % os.path.relpath(d, root))
    return Layout(exports, imports, shl_constants(dj, root))


def generated(lay):
    """{file: text} of the generated files (GENERATED): the link's fragments, its tables, and the stub's"""
    head = "made by tools/mkshlib.py --generate from sdk/gui/exports.list, imports.list, include/glos/shlib.h"
    ro = [v for v in lay.vars if v[1] == "variable ro"]
    rw = [v for v in lay.vars if v[1] == "variable rw"]
    out = {}
    out["layout.ld"] = ("/* %s */\n__gui_at = 0x%08x;\n__gui_data_at = 0x%08x;\n" % (head, lay.at, lay.data_at))
    for f, base, vs, room, secs in (("ro.ld", "__gui_ro", ro, RO_EXPORTS_ROOM, (".rodata",)),
                                    ("rw.ld", "__gui_rw", rw, RW_EXPORTS_ROOM, (".data", ".bss"))):
        start = lay.at if base == "__gui_ro" else lay.data_at
        t = "/* %s */\n/* the %s exports at their places (VAR_ROOM), then the room kept for them */\n%s = .;\n" % (
            head, "read-only" if base == "__gui_ro" else "read-write", base)
        for name, _, addr, _ in vs:
            t += ". = %s + 0x%04x; *(%s)\n" % (base, addr - start, " ".join("%s.%s" % (s, name) for s in secs))
        t += ". = %s + 0x%04x;\n" % (base, room)
        out[f] = t
    t = ["# %s\n# GUI.SHL's jump table (plan 5.2): slot 0 the library's start, then exports.list's functions, in its "
         "order;"
         "\n# %d bytes a slot: jmp rel32, int3 to fill.\n\t.section .gui_jtab,\"x\"\n" % (head, SLOT)]
    for i, name in enumerate(lay.slots):
        target = "__gui_lib_start" if i == 0 else name
        t.append("\t.globl ___gui_slot_%s\n___gui_slot_%s:\n\tjmp _%s\n\t.balign %d, 0xcc\n" % (name, name, target,
                                                                                            SLOT))
    out["jtab.s"] = "".join(t)
    t = ["# %s\n# The imports (plan 4.3): each a stub that jumps through its slot; the slots in the read-write part "
         "(each "
         "app's own),\n# filled by __gui_lib_start (sdk/gui/shlib.c) from the app's table, past the app's count from "
         "the fallbacks.\n\t.text\n" % head]
    for e in lay.imports:
        t.append("\t.globl _%s\n_%s:\n\tjmp *___imp_%s\n" % (e.name, e.name, e.name))
    t.append("\t.p2align 2\n\t.globl ___gui_imp_fallback\n___gui_imp_fallback:\n")
    for e in lay.imports:
        t.append("\t.long %s\t# %s %s%s%s\n" % ("___gui_fb_" + e.name if e.fallback else "0", e.name,
                                                minor_text(e.minor), " " + e.fallback if e.fallback else "",
                                                " reserved" if e.reserved else ""))
    t.append("\t.globl ___gui_imp_count\n___gui_imp_count:\n\t.long %d\n" % len(lay.imports))
    t.append("\t.globl ___gui_lib_minor\n___gui_lib_minor:\n\t.long %d\n" % lay.minor[1])
    t.append("\t.section .gui_imp,\"w\"\n\t.p2align 2\n\t.globl ___gui_imp\n___gui_imp:\n")
    for e in lay.imports:
        t.append("___imp_%s:\n\t.long 0\n" % e.name)
    out["imps.s"] = "".join(t)
    t = ["# %s\n# The stub's absolute symbols (build/sdk/libguis.a, plan 5.2): each slot of GUI.SHL's jump table at "
         "its address in the\n# window, by the slot's name (__gui_slot_NAME: what a function's thunk, thunks/NAME.s, "
         "binds to), and each exported\n# variable at its place, by its own name.\n" % head]
    for i, name in enumerate(lay.slots):
        t.append("\t.globl ___gui_slot_%s\n___gui_slot_%s = 0x%08x\n" % (name, name, lay.slot(i)))
    for name, _, addr, _ in lay.vars:
        t.append("\t.globl _%s\n_%s = 0x%08x\n" % (name, name, addr))
    out["abs.s"] = "".join(t)
    # (lazy-map) Each exported function but gui_init (the stub's own) is a thunk in the app, an archive member of its
    # own, so that an app links only those it calls: `jmp *` its word, which leads to the stub until the function's
    # first call and to its slot from then on (sdk/gui/stub.c's __gui_resolve: GUI.SHL is mapped at the program's first
    # toolkit call, and each word bound at its function's first). 16 bytes of code and 8 of data.
    for name in lay.slots[1:]:
        if name == "gui_init":
            continue
        out["thunks/%s.s" % name] = (
            "# %s\n# %s's thunk (sdk/gui/stub.c): its word leads to the stub's resolver until its first call (GUI.SHL "
            "mapped\n# if it isn't yet, the word bound), then straight to its slot.\n"
            "\t.text\n\t.globl _%s\n_%s:\n\tjmp *___gui_word_%s\n___gui_lazy_%s:\n\tpushl $___gui_word_%s\n"
            "\tjmp ___gui_resolve\n\t.data\n\t.p2align 2\n___gui_word_%s:\n\t.long ___gui_lazy_%s\n"
            "\t.long ___gui_slot_%s\n" % ((head, name) + (name,) * 8))
    t = ["/* %s */\n#define GUI_SHL_NAME \"%s\"\n#define GUI_SHL_MAJOR %d\n#define GUI_SHL_MINOR %d   /* the lists' "
         "latest: what an app built now needs */\n#define GUI_SHL_SLOTS %d\n#define GUI_SHL_IMPORTS %d\n"
         "#define GUI_SHL_IMPORT_LIST(X) \\\n" % (head, SHL_NAME, lay.minor[0], lay.minor[1], len(lay.slots),
                                                 len(lay.imports))]
    t += ["    X(%s) \\\n" % e.name for e in lay.imports]
    out["guishl.h"] = "".join(t) + "\n"
    return out


def write_generated(lay, gen):
    os.makedirs(os.path.join(gen, "thunks"), exist_ok=True)
    changed = 0
    files = generated(lay)
    for name, text in files.items():
        path = os.path.join(gen, name)
        if os.path.exists(path) and open(path).read() == text:
            continue
        with open(path, "w") as f:
            f.write(text)
        changed += 1
    for f in os.listdir(os.path.join(gen, "thunks")):     # (one of a function no list has, and its object: never in a
        if f[-2:] in (".s", ".o") and "thunks/" + f[:-2] + ".s" not in files:      # libguis.a, which takes thunks/*.o)
            os.remove(os.path.join(gen, "thunks", f))
            changed += f.endswith(".s")
    return changed


def coff(path):
    """(bytes, {name: (vaddr, size, file offset)}) of a COFF file's sections"""
    data = open(path, "rb").read()
    if len(data) < 20:
        raise Stop("%s: not a COFF file" % path)
    magic, nscns, _, symptr, nsyms, opthdr, _ = struct.unpack_from("<HHIIIHH", data, 0)
    if magic != 0x14C:
        raise Stop("%s: not an i386 COFF file (magic %04x)" % (path, magic))
    secs = {}
    for i in range(nscns):
        name, _, vaddr, size, scnptr = struct.unpack_from("<8sIIII", data, 20 + opthdr + 40 * i)
        name = name.rstrip(b"\0").decode("latin-1")
        if name.startswith("/"):                # (a long name: in the string table after the symbols)
            strtab = symptr + 18 * nsyms
            start = strtab + int(name[1:])
            name = data[start:data.index(b"\0", start)].decode("latin-1")
        secs[name] = (vaddr, size, scnptr)
    return data, secs


def link_symbols(dj, path):
    """{name: (nm type, value)} of a linked file's symbols, assembler names (with their _)"""
    out = {}
    for line in dj.run("nm", ["-P", path], os.path.basename(path)).splitlines():
        f = line.split()
        if len(f) >= 3:
            out.setdefault(f[0], (f[1], int(f[2], 16)))
        elif len(f) == 2:
            out.setdefault(f[0], (f[1], None))
    return out


def map_members(mapfile):
    """[(archive, member)] the link's map says it took from archives"""
    out, on = [], False
    for line in open(mapfile, errors="replace"):
        if line.startswith("Archive member included"):
            on = True
            continue
        if on and line.strip() and not line[0].isspace():
            m = re.match(r"(\S+?)\(([^()]+)\)\s*$", line.strip()) or re.match(r"(\S+?)\(([^()]+)\)", line.strip())
            if not m:
                break
            out.append((m.group(1), m.group(2)))
        elif on and (line.startswith("Discarded") or line.startswith("Memory") or line.startswith("Linker")):
            break
    return out


def check_link(dj, root, lay, cof, mapfile, rep):
    """GUI.COF (and its map) held to the plan: nothing undefined, no constructor, nothing of libc.a (fallbacks are
    copies, not members), the window's parts where shlib.h has them and within 2 MB each, every slot a jump to its
    export, every variable at its place. (text, data, bss) sizes"""
    data, secs = coff(cof)
    syms = link_symbols(dj, cof)
    for n, (t, _) in sorted(syms.items()):
        if t == "U":
            rep.fail("GUI.COF: %s is undefined: neither the toolkit's nor an import (imports.list)" % n)
    for n in secs:
        if re.match(r"\.(c|d)tors?\b", n):
            rep.fail("GUI.COF: a %s section: the toolkit has no constructor or destructor (plan 3.2)" % n)
    alloc = [n for n in secs if not n.startswith(".debug") and n not in (".stab", ".stabstr")]
    if sorted(alloc) != [".bss", ".data", ".text"]:
        rep.fail("GUI.COF: sections %s: .text, .data and .bss only (sdk/gui/shlib.ld)" % ", ".join(sorted(alloc)))
        return None
    for archive, member in map_members(mapfile):
        if os.path.basename(archive) != "libgcc.a":
            rep.fail("GUI.map: %s of %s linked: nothing of the C library or another archive but libgcc's (plan 4.3: an "
                     "import, or a fallback)" % (member, os.path.relpath(archive, root) if archive.startswith(root)
                                                  else archive))
    (tv, ts, tp), (dv, ds, _), (bv, bs, _) = secs[".text"], secs[".data"], secs[".bss"]
    if tv != lay.at or dv != lay.data_at:
        rep.fail("GUI.COF: code at %08x and data at %08x, not GLOS_MOD_AT %08x and GLOS_MOD_DATA_AT %08x" % (
            tv, dv, lay.at, lay.data_at))
    if bv != dv + ds:
        rep.fail("GUI.COF: .bss at %08x, not right after the data (%08x)" % (bv, dv + ds))
    if ts > lay.part or ds + bs > lay.part:
        rep.fail("GUI.COF: code %d bytes, data and bss %d: more than a part's %d (plan 2.1)" % (ts, ds + bs, lay.part))
    text = data[tp:tp + ts]
    for i, name in enumerate(lay.slots):
        target = "___gui_lib_start" if i == 0 else "_" + name
        at = lay.slot(i) - tv
        want = syms.get(target, (None, None))[1]
        if at + SLOT > len(text) or text[at] != 0xE9:
            rep.fail("GUI.COF: slot %d (%s) at %08x is not a jump" % (i, name, lay.slot(i)))
            continue
        got = (lay.slot(i) + 5 + struct.unpack_from("<i", text, at + 1)[0]) & 0xFFFFFFFF
        if want is None or got != want:
            rep.fail("GUI.COF: slot %d (%s) jumps to %08x, not %s (%s)" % (
                i, name, got, target[1:], "undefined" if want is None else "%08x" % want))
    for name, kind, addr, room in lay.vars:
        t, v = syms.get("_" + name, (None, None))
        if v != addr:
            rep.fail("GUI.COF: %s (%s) is at %s, not its place %08x: its definition's section isn't %s.%s "
                     "(-fdata-sections) or another takes the room" % (
                         name, kind, "nowhere" if v is None else "%08x" % v, addr,
                         ".rodata" if kind == "variable ro" else ".data", name))
    imp = syms.get("___gui_imp", (None, None))[1]
    if imp is None or not dv + RW_EXPORTS_ROOM <= imp < dv + ds:
        rep.fail("GUI.COF: the import table (__gui_imp) isn't in the data after the read-write exports")
    return ts, ds, bs


def pack(dj, root, work, lay, cof, out):
    """GUI.SHL from GUI.COF: shlib.h's header, then the code and the initialised data. The header's fields"""
    data, secs = coff(cof)
    (_, ts, tp), (_, ds, dp), (_, bs, _) = secs[".text"], secs[".data"], secs[".bss"]
    payload = data[tp:tp + ts] + data[dp:dp + ds]
    if len(payload) != ts + ds:
        raise Stop("GUI.COF: its code or data is cut short")
    mac = shl_constants(dj, root)
    hsize, members = shl_header(dj, root, work)
    if hsize != mac["GLOS_SHL_HEADER"]:
        raise Stop("include/glos/shlib.h: struct glos_shl_header is %d bytes, GLOS_SHL_HEADER %d" % (
            hsize, mac["GLOS_SHL_HEADER"]))
    stamp = int.from_bytes(hashlib.sha1(SHL_NAME.encode() + bytes(lay.minor) + payload).digest()[:4], "little") or 1
    fields = {"magic": mac["GLOS_SHL_MAGIC"], "name": SHL_NAME.encode(), "major": lay.minor[0],
              "minor": lay.minor[1], "at": lay.at, "code": ts, "data": ds, "bss": bs, "exports": len(lay.slots),
              "imports": len(lay.imports), "stamp": stamp, "crc": zlib.crc32(payload) & 0xFFFFFFFF}
    head = bytearray(hsize)
    for n in HEADER_FIELDS:
        if n not in members:
            raise Stop("include/glos/shlib.h: struct glos_shl_header has no %s" % n)
        off, sz = members[n]
        v = fields[n]
        if isinstance(v, bytes):
            if len(v) > sz:
                raise Stop("GUI.SHL's %s '%s' is longer than its %d bytes" % (n, v.decode(), sz))
            head[off:off + len(v)] = v
        else:
            head[off:off + sz] = v.to_bytes(sz, "little")
    tmp = out + ".tmp"
    with open(tmp, "wb") as f:
        f.write(bytes(head) + payload)
    os.replace(tmp, out)
    return fields


def fallbacks(dj, root, lay, gen, exported, objects, rep):
    """the fallbacks (plan 4.3; the As built section): each import after 1.0 has one, __gui_fb_NAME, which
    __gui_lib_start puts in the slot of an app older than the import.
      libc     a copy of the member of libc.a that defines it, every global it defines renamed __gui_fb_*, so that it
               meets neither the import stubs nor another copy (in gen/libcfb: the objects returned). It may hold none
               of the C library's state (data) and call nothing but imports, libgcc's and the toolkit's
      libglos  the library's own code among its objects (sdk/gui/fb/NAME.c, make shlib), written over glos_call, the
               app's (imports.list's reserved import): libglos's own wrappers reach into the app's C library and
               crt0 (glos.o: DJGPP's DPMI calls, getenv, __djgpp_base_address), so no copy of them can be the
               library's"""
    fb = os.path.join(gen, "libcfb")
    shutil.rmtree(fb, ignore_errors=True)
    wanted = [e for e in lay.imports if e.fallback]
    if not wanted:
        return []
    os.makedirs(fb)
    imported = {"_" + e.name for e in lay.imports}
    libgcc = {"_" + n for n, t in dj.symbols(dj.lib("libgcc.a")).items() if defined(t)}
    own = set()
    if any(e.fallback == "libglos" for e in wanted):
        for line in dj.run("nm", ["-P"] + list(objects), "the library's objects").splitlines():
            f = line.split()
            if len(f) >= 2 and f[1] == "T":
                own.add(f[0])
    made, out = {}, []
    for e in wanted:
        if e.fallback == "libglos":
            if "___gui_fb_" + e.name not in own:
                rep.fail("imports.list:%d: %s's fallback is libglos: the library's own __gui_fb_%s (sdk/gui/fb/%s.c, "
                         "written over glos_call) is in none of its objects" % (e.no, e.name, e.name, e.name))
            continue
        archive = dj.lib("libc.a")
        members = {}
        for line in dj.run("nm", ["-A", "-P", archive], os.path.basename(archive)).splitlines():
            m = re.match(r".*?\[(.*)\]: (\S+) (\S)", line)
            if m:
                members.setdefault(m.group(1), {})[m.group(2)] = m.group(3)
        member = next((mb for mb, ss in members.items() if ss.get("_" + e.name, "U") in "TD"
                       and ss.get("_" + e.name) != "U"), None)
        if member is None:
            rep.fail("imports.list:%d: %s's fallback is %s, but %s defines no %s" % (e.no, e.name, e.fallback,
                                                                                    os.path.basename(archive), e.name))
            continue
        key = (archive, member)
        if key in made:
            continue
        ss = members[member]
        if e.fallback == "libc":
            state = sorted(n for n, t in ss.items() if t in "DdBbCc" and not n.startswith("."))
            if state:
                rep.fail("imports.list:%d: %s's fallback (libc.a's %s) has the C library's state: %s" % (
                    e.no, e.name, member, ", ".join(state)))
                continue
        glob_defs = sorted(n for n, t in ss.items() if t.isupper() and t != "U")
        calls = sorted(n for n, t in ss.items() if t == "U" and n not in imported and n not in libgcc and
                       n[1:] not in exported and n not in glob_defs)
        if calls:
            rep.fail("imports.list:%d: %s's fallback (%s's %s) calls or reads %s: neither imports, libgcc's nor the "
                     "toolkit's (the C library's state stays the app's, plan 4.3)" % (
                         e.no, e.name, os.path.basename(archive), member, ", ".join(c[1:] for c in calls)))
            continue
        obj = os.path.join(fb, member)
        p = subprocess.run([dj.tool("ar"), "p", archive, member], env=dj.env, capture_output=True)
        if p.returncode:
            raise Stop("%s: can't take %s out" % (archive, member))
        open(obj, "wb").write(p.stdout)
        ren = []
        for n in glob_defs:
            ren += ["--redefine-sym", "%s=___gui_fb_%s" % (n, n[1:])]
        dj.run("objcopy", ren + [obj], "the fallback " + member)
        made[key] = obj
        out.append(obj)
    return out


def cmd_generate(args, dj, root, work):
    lay = layout(dj, root, lists=args.lists)
    gen = os.path.abspath(args.out or os.path.join(root, "build/sdk/shlib"))
    n = write_generated(lay, gen)
    print("mkshlib --generate: %s: %d of %d files written (%d slots, %d variables, %d imports; %d.%d)" % (
        os.path.relpath(gen, root), n, len(GENERATED) + len(lay.slots) - 2, len(lay.slots), len(lay.vars),
        len(lay.imports), lay.minor[0], lay.minor[1]))
    return 0


def cmd_link(args, dj, root, work):
    rep = Report()
    lay = layout(dj, root, lists=args.lists)
    shl = os.path.abspath(args.shl or os.path.join(root, "build/sdk/GUI.SHL"))
    base = os.path.splitext(shl)[0]
    cof, mapfile = base + ".COF", base + ".map"
    gen = os.path.abspath(args.out or os.path.join(root, "build/sdk/shlib"))
    write_generated(lay, gen)
    if not args.objects:
        raise Stop("--link: the toolkit's objects (built with -fdata-sections) are named after it")
    objs = []
    for s in ("jtab", "imps"):
        o = os.path.join(gen, s + ".o")
        dj.run("gcc", ["-c", "-o", o, os.path.join(gen, s + ".s")], s + ".s")
        objs.append(o)
    exported = {e for e in lay.slots[1:]} | {v[0] for v in lay.vars}
    objs += fallbacks(dj, root, lay, gen, exported, args.objects, rep)
    for f in (shl, cof, mapfile):
        if os.path.exists(f):
            os.remove(f)
    if rep.problems:
        print("mkshlib --link: %d problem%s, no %s" % (rep.problems, "" if rep.problems == 1 else "s",
                                                       os.path.basename(shl)))
        return 1
    p = subprocess.run([dj.tool("ld"), "-L", gen, "-T", os.path.join(root, "sdk/gui/shlib.ld"), "-Map", mapfile,
                        "-o", cof] + [os.path.abspath(o) for o in args.objects] + objs + [dj.lib("libgcc.a")],
                       env=dj.env, capture_output=True, text=True)
    if p.returncode:
        undef = sorted(set(re.findall(r"undefined reference to `_?([^']+)'", p.stderr)))
        for n in undef:
            rep.fail("the link: %s is undefined: neither the toolkit's nor an import (imports.list)" % n)
        if not undef:
            for line in p.stderr.splitlines()[:8]:
                rep.fail("the link: " + line.strip().replace(dj.tool("ld") + ": ", ""))
        for f in (cof, mapfile):
            if os.path.exists(f):
                os.remove(f)
        print("mkshlib --link: the link failed, no %s" % os.path.basename(shl))
        return 1
    sizes = check_link(dj, root, lay, cof, mapfile, rep)
    if rep.problems or not sizes:
        os.remove(cof)
        print("mkshlib --link: %d problem%s in the link, no %s" % (rep.problems, "" if rep.problems == 1 else "s",
                                                                    os.path.basename(shl)))
        return 1
    h = pack(dj, root, work, lay, cof, shl)
    print("mkshlib --link: %s %d.%d: code %d, data %d, bss %d; payload %d, file %d bytes; %d slots, %d imports, "
          "stamp %08x" % (os.path.relpath(shl, root), h["major"], h["minor"], h["code"], h["data"], h["bss"],
                          h["code"] + h["data"], os.path.getsize(shl), h["exports"], h["imports"], h["stamp"]))
    return 0


def check_built(dj, root, rep):
    """--check's part for the built library: build/sdk/GUI.COF and GUI.map, when there and newer than what makes
    them"""
    cof, mapfile = os.path.join(root, "build/sdk/GUI.COF"), os.path.join(root, "build/sdk/GUI.map")
    if not os.path.exists(cof) or not os.path.exists(mapfile):
        rep.note("link: no build/sdk/GUI.COF (make shlib): the library's link not checked")
        return
    makers = [os.path.join(root, p) for p in ("sdk/gui/exports.list", "sdk/gui/imports.list", "sdk/gui/shlib.ld",
                                              "include/glos/shlib.h")]
    newer = [p for p in makers if os.path.exists(p) and os.path.getmtime(p) > os.path.getmtime(cof)]
    if newer:
        rep.note("link: build/sdk/GUI.COF is older than %s (make shlib): the library's link not checked"
                 % os.path.relpath(newer[0], root))
        return
    try:
        lay = layout(dj, root)
    except Stop as e:
        rep.note("link: %s: the library's link not checked" % e)
        return
    sizes = check_link(dj, root, lay, cof, mapfile, rep)
    if sizes:
        rep.note("link: build/sdk/GUI.COF: code %d, data %d, bss %d bytes; %d slots, %d imports" % (
            sizes + (len(lay.slots), len(lay.imports))))


# ---- the commands

def base_lists(args, root, rep):
    """({'exports.list': text or None, ...}, a description) of the lists to start with, or (None, why)"""
    names = ("exports.list", "imports.list")
    if args.no_base:
        return None, "--no-base"
    if args.base_dir:
        return ({n: open(os.path.join(args.base_dir, n)).read() if os.path.exists(os.path.join(args.base_dir, n))
                 else None for n in names}, args.base_dir)
    git = ["git", "-C", root]
    p = subprocess.run(git + ["merge-base", "HEAD", args.base], capture_output=True, text=True)
    if p.returncode:
        return None, "no merge base with %s here" % args.base
    mb = p.stdout.strip()
    out = {}
    for n in names:
        q = subprocess.run(git + ["show", "%s:sdk/gui/%s" % (mb, n)], capture_output=True, text=True)
        out[n] = q.stdout if q.returncode == 0 else None
    return out, "the merge base %s with %s" % (mb[:8], args.base)


def cmd_check(args, dj, root, work):
    rep = Report()
    gui = os.path.join(root, "sdk/gui")
    try:
        pub, glos = public(dj, root, work)
    except Stop as e:
        rep.fail(str(e))
        pub, glos = None, set()
    objs = objects(dj, root, rep)
    base, desc = base_lists(args, root, rep)
    exports = read_list(os.path.join(gui, "exports.list"), False, rep, "exports.list")
    imports = read_list(os.path.join(gui, "imports.list"), True, rep, "imports.list")
    for label, entries in (("exports.list", exports), ("imports.list", imports)):
        if entries is None:
            rep.fail("no sdk/gui/%s: make it with tools/mkshlib.py --append-%s" % (label, label.split(".")[0]))
        elif base is None:
            rep.note("%s: its order not compared with a base (%s)" % (label, desc))
        elif base[label] is None:
            rep.note("%s: %s has none: its order not compared" % (label, desc))
        else:
            check_base(entries, parse_list(base[label], label == "imports.list", None, label), rep, label, desc,
                       released(args))
    exported = set()
    if exports is not None and pub is not None:
        check_exports(exports, pub, objs, rep)
        exported = {n for n, _, _ in pub} | {e.name for e in exports}
    if imports is not None and pub is not None:
        libc = dj.symbols(dj.lib("libc.a"))
        libgcc = dj.symbols(dj.lib("libgcc.a"))
        check_imports(imports, glos, exported, libc, libgcc, objs, rep)
    structs = None
    try:
        old = read_abi(os.path.join(gui, "abi.txt"))
        structs, embedded = abi_from_dwarf(dj, root, work)
        if old is None:
            rep.fail("no sdk/gui/abi.txt: make it with tools/mkshlib.py --write-abi")
        else:
            for allowed, msg in compare_abi(old, structs, embedded, root):
                rep.fail("abi.txt: " + msg)
    except Stop as e:
        rep.fail(str(e))
    try:
        check_built(dj, root, rep)
    except Stop as e:
        rep.fail(str(e))
    if rep.problems:
        print("mkshlib --check: %d problem%s" % (rep.problems, "" if rep.problems == 1 else "s"))
        return 1
    fn = sum(e.kind == "function" for e in exports)
    print("mkshlib --check: PASS (%d functions, %d variables; %d imports; %d structures, %d of them opaque)" % (
        fn, len(exports) - fn, len(imports), len(structs), sum(s.size is None for s in structs)))
    return 0


def released(args):
    """the latest released minor: --released (a minor, or none), else RELEASED"""
    if args.released is None:
        return RELEASED
    if args.released == "none":
        return None
    m = minor_of(args.released)
    if not m:
        raise Stop("--released %s: a minor (1.N) or none" % args.released)
    return m


def appended_minor(args, *lists):
    have = latest(*lists)
    if args.minor is None:
        return have
    m = minor_of(args.minor)
    if not m or m[0] != 1 or m < have:
        raise Stop("--minor %s: a minor of major 1, not older than the lists' latest, %s" % (args.minor,
                                                                                         minor_text(have)))
    return m


HEADER_EXPORTS = """\
# The shared toolkit's exports (docs/v1/shared-toolkit-plan.md 5.2): one line an export, its kind and the minor it
# came in. APPEND ONLY: an export's place is its slot (functions: 8 bytes each in the jump table, after the code's
# first 4 KB; slot 0 is the library's own start, this list's functions from slot 1, in this order) or its variable's
# place (rw ones from the start of the data, ro ones from the start of the code, each in this order, with the room
# tools/mkshlib.py's VAR_ROOM keeps for it). Made from include/glos/gui.h, gfx.h, cp.h and ttf.h (gcc -aux-info) by
# tools/mkshlib.py --append-exports, which appends what is new; tools/mkshlib.py --check holds the tree to it.
# NAME                          KIND        MINOR
"""

HEADER_IMPORTS = """\
# The shared toolkit's imports (docs/v1/shared-toolkit-plan.md 4): the C library's and libglos's functions the
# library calls, each through a slot the app fills from its own link, in this order. APPEND ONLY. An import that
# came after 1.0 names its fallback, which the library fills in for an app older than it: libc (the C library's own
# function, a renamed copy linked into the library) or libglos (the library's own code: __gui_fb_NAME in
# sdk/gui/fb/NAME.c, written over glos_call, the app's). One the toolkit's objects don't call is marked reserved, its
# slot kept for fallbacks and later code (glos_call). Made from the toolkit's objects' nm -u by
# tools/mkshlib.py --append-imports; tools/mkshlib.py --check holds the tree to it.
# NAME                  MINOR   FALLBACK|reserved
"""


def append_lines(path, header, lines):
    new = not os.path.exists(path)
    end = "" if new else open(path).read()[-1:]
    with open(path, "a") as f:
        if new:
            f.write(header)
        elif end not in ("", "\n"):
            f.write("\n")
        f.writelines(lines)


def cmd_append_exports(args, dj, root, work):
    path = os.path.join(root, "sdk/gui/exports.list")
    rep = Report()
    entries = read_list(path, False, rep, "exports.list") or []
    imports = read_list(os.path.join(root, "sdk/gui/imports.list"), True, None, "imports.list")
    if rep.problems:
        raise Stop("exports.list can't be read: nothing appended")
    minor = appended_minor(args, entries, imports)
    pub, _ = public(dj, root, work)
    listed = {e.name for e in entries}
    lines = ["%-31s %-11s %s\n" % (n, k, minor_text(minor)) for n, k, _ in pub if n not in listed]
    append_lines(path, HEADER_EXPORTS, lines)
    for line in lines:
        print("mkshlib: exports.list: appended %s" % " ".join(line.split()))
    print("mkshlib --append-exports: %d appended" % len(lines))
    return 0


def cmd_append_imports(args, dj, root, work):
    path = os.path.join(root, "sdk/gui/imports.list")
    rep = Report()
    entries = read_list(path, True, rep, "imports.list") or []
    exports = read_list(os.path.join(root, "sdk/gui/exports.list"), False, None, "exports.list")
    if rep.problems:
        raise Stop("imports.list can't be read: nothing appended")
    objs = objects(dj, root, rep)
    if not objs:
        raise Stop("--append-imports needs the toolkit's objects, built and fresh (make apps)")
    minor = appended_minor(args, entries, exports)
    if minor > FIRST and args.fallback not in FALLBACKS:
        raise Stop("imports appended in %s need a fallback: --fallback libc or --fallback libglos (plan 4.3)"
                   % minor_text(minor))
    listed = {e.name for e in entries}
    new = objs[1] - listed
    libc = dj.symbols(dj.lib("libc.a"))
    # (a new list: the C library's, then libglos's, each by name)
    order = sorted(new, key=lambda n: ("T" not in defined(libc.get(n, set())), n))
    fb = " " + args.fallback if minor > FIRST else ""
    lines = ["%-23s %s%s\n" % (n, minor_text(minor), fb) for n in order]
    append_lines(path, HEADER_IMPORTS, lines)
    for line in lines:
        print("mkshlib: imports.list: appended %s" % " ".join(line.split()))
    print("mkshlib --append-imports: %d appended" % len(lines))
    return 0


def cmd_write_abi(args, dj, root, work):
    path = os.path.join(root, "sdk/gui/abi.txt")
    old = read_abi(path)
    structs, embedded = abi_from_dwarf(dj, root, work)
    diffs = compare_abi(old or [], structs, embedded, root)
    refused = [m for allowed, m in diffs if not allowed]
    if refused:
        for m in refused:
            print("mkshlib: FAIL abi.txt: " + m)
        print("mkshlib --write-abi: refused (%d problem%s), abi.txt unchanged" % (len(refused),
                                                                                 "" if len(refused) == 1 else "s"))
        return 1
    if old is not None and not diffs:
        print("mkshlib --write-abi: abi.txt is abi.c's already")
        return 0
    write_abi(path, structs)
    for allowed, m in diffs if old is not None else []:
        print("mkshlib: abi.txt: " + m.split(": run tools/")[0].split("; run tools/")[0])
    print("mkshlib --write-abi: abi.txt written (%d structures)" % len(structs))
    return 0


def main():
    ap = argparse.ArgumentParser(usage="mkshlib.py --check | --append-exports | --append-imports | --write-abi | "
                                       "--generate | --link OBJECT... [options]  (see the file's head)")
    cmd = ap.add_mutually_exclusive_group(required=True)
    for c in ("check", "append-exports", "append-imports", "write-abi", "generate", "link"):
        cmd.add_argument("--" + c, dest="cmd", action="store_const", const=c)
    ap.add_argument("objects", nargs="*")
    ap.add_argument("--out")
    ap.add_argument("--shl")
    ap.add_argument("--lists")
    ap.add_argument("--root", default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    ap.add_argument("--djgpp", default=os.environ.get("DJGPP_PREFIX") or os.path.expanduser(
        "~/.local/opt/djgpp-gcc1220"))
    ap.add_argument("--minor")
    ap.add_argument("--fallback")
    ap.add_argument("--base", default="origin/main")
    ap.add_argument("--base-dir")
    ap.add_argument("--no-base", action="store_true")
    ap.add_argument("--released")
    ap.add_argument("--work")
    args = ap.parse_args()
    root = os.path.abspath(args.root)
    work = os.path.abspath(args.work or os.path.join(root, "build", "shlib"))
    os.makedirs(work, exist_ok=True)
    try:
        dj = Djgpp(args.djgpp)
        if args.objects and args.cmd != "link":
            raise Stop("objects are --link's alone")
        if args.lists and args.cmd not in ("generate", "link"):
            raise Stop("--lists is --generate's and --link's alone (--check holds the tree's own lists)")
        return {"check": cmd_check, "append-exports": cmd_append_exports, "append-imports": cmd_append_imports,
                "write-abi": cmd_write_abi, "generate": cmd_generate, "link": cmd_link}[args.cmd](args, dj, root,
                                                                                                    work)
    except Stop as e:
        print("mkshlib: FAIL " + str(e))
        return 1


if __name__ == "__main__":
    sys.exit(main())
