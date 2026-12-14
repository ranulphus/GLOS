#!/usr/bin/env python3
"""The shared toolkit's committed lists and their checks (docs/v1/shared-toolkit-plan.md 4, 5.2-5.4 and 7; step S0).

  mkshlib.py --check            the tree against sdk/gui/exports.list, imports.list and abi.txt: a line for each
                                problem, exit 1 if there is one
  mkshlib.py --append-exports   gui.h's, gfx.h's and cp.h's new public functions and variables appended to
                                exports.list (functions first, each header's in its order), never reordered
  mkshlib.py --append-imports   the toolkit's new imports appended to imports.list (from its built objects:
                                build/sdk/libgui.a and libglos.a's gfx and cp members; `make apps` first)
  mkshlib.py --write-abi        abi.txt made again from abi.c, when the change keeps 5.4's rules (new fields at the
                                end of a grow-at-end structure, a field renamed in place, a new structure, a stricter
                                rule); refused, abi.txt unchanged, when not

Options:
  --root DIR         the tree (default: this script's)
  --djgpp PREFIX     DJGPP's cross toolchain (default: $DJGPP_PREFIX, else ~/.local/opt/djgpp-gcc1220)
  --minor 1.N        the minor appended entries came in (default: the lists' latest; never older than that)
  --fallback KIND    (--append-imports) each import appended after 1.0: libc (the C library's own function, linked
                     into the library privately) or libglos (a renamed copy of libglos's wrapper); plan 4.3
  --base REV         the lists' order is compared with their copies at the merge base of HEAD and REV (default
                     origin/main): the base's entries must start the list unchanged (append only)
  --base-dir DIR     ... with DIR/exports.list and DIR/imports.list instead
  --no-base          ... with nothing
  --work DIR         scratch files (default ROOT/build/shlib)

What --check holds the tree to:
  exports  every function gui.h, gfx.h and cp.h declare (gcc -aux-info) and every variable they declare extern is
           in exports.list with its kind (function, variable rw, variable ro), but NOT_EXPORTED's; nothing listed
           is gone from them; the minors only grow down the list; the base's entries start it, unchanged; and,
           with fresh objects, each export is defined by the toolkit's objects
  imports  each is a function: the C library's (code in libc.a, not data such as errno or __dj_ctype_flags) or
           one libglos declares (include/glos); not libgcc's (linked into the library); not an export; one that
           came after 1.0 names its fallback; the base's entries start the list; and, with fresh objects, every
           undefined symbol of the toolkit's objects (nm -u, less what they define and libgcc's) is listed
  abi      every structure gui.h defines or declares is in abi.c, each with its rule; abi.c's layouts, read from
           the DWARF DJGPP's gcc -g writes, are abi.txt's exactly. A difference 5.4's rules allow says to run
           --write-abi; one they don't names the rule. The rules:
             grow-at-end, filled-by-callback  fields keep their offsets and sizes; new ones only at the end
             frozen                           size and layout as they are (more is a new structure, its size
                                              first, and a new function)
             opaque                           declared, never defined
  Not this tool's to do: loosening a structure's rule (a decision: abi.c and abi.txt changed by hand), and taking
  an export out (plan 5.2: its slot stays, a function doing what the old one did; the list has no mark for such a
  slot yet, so --check refuses it)."""
import argparse
import glob
import os
import re
import subprocess
import sys

HEADERS = ("gui.h", "gfx.h", "cp.h")        # the exports' headers, in exports.list's order
# Declared in those headers, not the library's (plan 5.2):
NOT_EXPORTED = {
    "cp_active": "libglos's (glos.c reads the environment and DOS): the app's own, an import (plan 4.2)",
    "gfx_convert": "the kernel's own (kernel/gfx/convert.c is not in libglos; plan 5.2)",
    "gfx_fmt_ok": "the kernel's own (kernel/gfx/convert.c is not in libglos; plan 5.2)",
    "gfx_font_small": "the window manager's tool windows' titles (2026-12-14), not among plan 5.2's variables",
}
LIBGLOS_IN_HEADERS = {"cp_active"}         # (... and of those, libglos's: the toolkit may import it)
ROOM = {"glos_theme": 1024}                 # a structure's room in the library (gui_theme's 1 KB, plan 5.2)
RULE = ("grow-at-end", "filled-by-callback", "frozen")          # in growing strictness; and "opaque"
FALLBACKS = ("libc", "libglos")
FIRST = (1, 0)
KIND_OF_EXPORT = ("function", "variable rw", "variable ro")

# The toolkit's objects (the library's, plan 7): libgui.a whole, and libglos.a's 2D library and code pages.
LIBGLOS_MEMBERS = re.compile(r"(gfx_\w+|cp|cp_tables)\.o$")
# What those objects are made from (as the Makefile's rules for them have it): one newer than its archive, the
# objects are stale and not compared.
GUI_SOURCES = ("sdk/gui/*.c", "sdk/gui/guiint.h", "include/glos/gui.h", "include/glos/gfx.h", "include/glos/glos.h",
               "include/glos/api.h")
GLOS_SOURCES = ("kernel/gfx/gfx.c", "kernel/gfx/pal.c", "kernel/gfx/font.c", "kernel/gfx/region.c",
                "kernel/gfx/fonts/*.c", "sdk/config/cp.c", "sdk/config/cp_tables.c", "include/glos/gfx.h",
                "include/glos/cp.h")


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
        f.write("#include <stddef.h>\n" + "".join('#include "glos/%s"\n' % h for h in HEADERS + ("glos.h",)))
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
    def __init__(self, no, name, kind, minor, fallback=None):
        self.no, self.name, self.kind, self.minor, self.fallback = no, name, kind, minor, fallback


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
            ok = len(f) in (2, 3) and minor_of(f[1])
            e = Entry(no, f[0], "function", ok and minor_of(f[1]), f[2] if len(f) == 3 else None)
        else:
            ok = len(f) >= 3 and minor_of(f[-1]) and " ".join(f[1:-1]) in KIND_OF_EXPORT
            e = Entry(no, f[0], " ".join(f[1:-1]), ok and minor_of(f[-1]))
        if not ok:
            if rep:
                rep.fail("%s:%d: can't read '%s' (%s)" % (label, no, line, "NAME MINOR [FALLBACK]" if imports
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


def check_base(entries, base, rep, label, desc):
    """the base's entries start the list, unchanged"""
    if base is None:
        return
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
                 "appended (plan 5.2, 4.3; %s)" % (label, e.no, e.name, minor_text(e.minor), b.name,
                                                    minor_text(b.minor), desc))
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
        defs, _ = objs
        for e in entries:
            types = defs.get(e.name, set())
            if e.name in where and not (types & set("TDBCR")):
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
        for n in sorted(objs[1] - listed):
            rep.fail("%s: the toolkit calls %s (nm -u of its objects), not in the list: run tools/mkshlib.py "
                     "--append-imports" % (label, n))


def objects(dj, root, rep):
    """({name: types} defined, set of imports) of the toolkit's built objects, or None when they aren't there or
    are older than their sources"""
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
    for a, member in ((gui, None), (glos, LIBGLOS_MEMBERS)):
        for n, t in dj.symbols(a, member).items():
            syms.setdefault(n, set()).update(t)
    defs = {n: defined(t) for n, t in syms.items() if defined(t)}
    libgcc = dj.symbols(dj.lib("libgcc.a"))
    undef = {n for n, t in syms.items() if "U" in t and n not in defs and not defined(libgcc.get(n, set()))}
    rep.note("objects: build/sdk/libgui.a and libglos.a's gfx and cp members: %d definitions, %d undefined less "
             "libgcc's" % (len(defs), len(undef)))
    return defs, undef


def sources(root, paths):
    for p in paths:
        for f in sorted(glob.glob(os.path.join(root, p))):
            if not f.endswith(os.path.join("sdk", "gui", "abi.c")):
                yield f


# ---- the structures

class Struct:
    def __init__(self, name, kind, size, members):
        self.name, self.kind, self.size, self.members = name, kind, size, members    # members: [(name, off, size)]


def abi_from_dwarf(dj, root, work):
    """[Struct] of abi.c, in its order, from the DWARF DJGPP's gcc -g writes into its COFF object"""
    obj = os.path.join(work, "abi.o")
    dj.run("gcc", ["-I" + os.path.join(root, "include"), "-g", "-O0", "-c", "-o", obj,
                   os.path.join(root, "sdk/gui/abi.c")], "sdk/gui/abi.c")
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


def compare_struct(o, s):
    out = []
    rule = "fields keep their offsets, new ones only at the end" if o.kind != "frozen" else \
        "frozen at 1.0: more is a new structure, its size first, and a new function"
    newm = {n: (off, sz) for n, off, sz in s.members}
    oldm = {n: (off, sz) for n, off, sz in o.members}
    added = [m for m in s.members if m[0] not in oldm]
    renamed = set()
    for n, off, sz in o.members:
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
            check_base(entries, parse_list(base[label], label == "imports.list", None, label), rep, label, desc)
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
    if rep.problems:
        print("mkshlib --check: %d problem%s" % (rep.problems, "" if rep.problems == 1 else "s"))
        return 1
    fn = sum(e.kind == "function" for e in exports)
    print("mkshlib --check: PASS (%d functions, %d variables; %d imports; %d structures, %d of them opaque)" % (
        fn, len(exports) - fn, len(imports), len(structs), sum(s.size is None for s in structs)))
    return 0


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
# came in. APPEND ONLY: an export's place is its slot (functions: 8 bytes each in the jump table at the library's
# start, in this order) or its variable's place (rw ones at the start of the data, ro ones at the start of the
# code, each in this order). Made from include/glos/gui.h, gfx.h and cp.h (gcc -aux-info) by
# tools/mkshlib.py --append-exports, which appends what is new; tools/mkshlib.py --check holds the tree to it.
# NAME                          KIND        MINOR
"""

HEADER_IMPORTS = """\
# The shared toolkit's imports (docs/v1/shared-toolkit-plan.md 4): the C library's and libglos's functions the
# library calls, each through a slot the app fills from its own link, in this order. APPEND ONLY. An import that
# came after 1.0 names its fallback (libc: the C library's own, linked into the library; libglos: a renamed copy of
# libglos's wrapper), which the library fills in for an app older than it. Made from the toolkit's objects' nm -u
# by tools/mkshlib.py --append-imports; tools/mkshlib.py --check holds the tree to it.
# NAME                  MINOR   FALLBACK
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
    ap = argparse.ArgumentParser(usage="mkshlib.py --check | --append-exports | --append-imports | --write-abi "
                                       "[options]  (see the file's head)")
    cmd = ap.add_mutually_exclusive_group(required=True)
    for c in ("check", "append-exports", "append-imports", "write-abi"):
        cmd.add_argument("--" + c, dest="cmd", action="store_const", const=c)
    ap.add_argument("--root", default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    ap.add_argument("--djgpp", default=os.environ.get("DJGPP_PREFIX") or os.path.expanduser(
        "~/.local/opt/djgpp-gcc1220"))
    ap.add_argument("--minor")
    ap.add_argument("--fallback")
    ap.add_argument("--base", default="origin/main")
    ap.add_argument("--base-dir")
    ap.add_argument("--no-base", action="store_true")
    ap.add_argument("--work")
    args = ap.parse_args()
    root = os.path.abspath(args.root)
    work = os.path.abspath(args.work or os.path.join(root, "build", "shlib"))
    os.makedirs(work, exist_ok=True)
    try:
        dj = Djgpp(args.djgpp)
        return {"check": cmd_check, "append-exports": cmd_append_exports, "append-imports": cmd_append_imports,
                "write-abi": cmd_write_abi}[args.cmd](args, dj, root, work)
    except Stop as e:
        print("mkshlib: FAIL " + str(e))
        return 1


if __name__ == "__main__":
    sys.exit(main())
