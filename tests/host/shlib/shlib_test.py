#!/usr/bin/env python3
"""tools/mkshlib.py's own tests (docs/v1/shared-toolkit-plan.md, step S0), in make host-test.

  shlib_test.py WORK          (a scratch folder: build/host/shlib)

Each case copies the tree's include/ and sdk/gui's lists, abi.c and abi.txt into WORK/CASE, changes the copy (never
the tree), and runs mkshlib.py on it:
  - the copy unchanged passes --check;
  - --check refuses, each with its line and nothing else: a function taken out of gui.h; two exports swapped
    (against the tree's list as the base); a field of gui_widget moved; gui_file_opts grown; an import of errno;
    an import added after 1.0 with no fallback;
  - the changes on their way (2026-12-14) fail --check until the update command, which takes them, and pass after
    it: a new public function by --append-exports, appended last, the list's old lines unchanged; two ints at
    gui_window's end by --write-abi;
  - --write-abi refuses gui_file_opts grown and leaves abi.txt as it was;
  - a field that takes the front of gui_widget's spare words is taken by --write-abi; one at their end is refused;
  - with the tree's objects built and fresh (build/sdk/libgui.a, libglos.a: copied with their sources, their times
    kept), an import the toolkit calls taken out of the list fails --check until --append-imports puts it back (at
    the list's end); an import it doesn't call fails --check until marked reserved;
  - (S3) the library's private code (libglos's cfg.o and tz.o, mkshlib.py's PRIVATE_MEMBERS) is refused as an import
    (cfg_check) and as an export (cfg_find);
  - (S3) a base entry taken out of the list passes while its minor isn't released (a note names it), and is refused
    once it is (--released 1.0).
Step S1's (the library's link, with the objects make shlib built, by tools/mkshlib.py --link on copies):
  - the tree's GUI.COF has 1.0's slots and variables at 1.0's places (PLACES_1_0, never changed);
  - an import after 1.0 with libc's fallback links: the library's minor is 1.1, its fallback table has libc.a's copy
    of the function past 1.0's imports;
  - one with libglos's fallback (glos_notify 1.1) is refused with no __gui_fb_glos_notify among the objects, and links
    with fb_glos_notify.c's (the library's own code over glos_call, the reserved import): the table's last entry is
    it, its one call glos_call's import stub, `jmp *` the app's slot;
  - --link refuses: a fallback that reads the C library's state (strtod: errno); an import taken out of the list (an
    undefined symbol); a constructor; a member of an archive other than libgcc's (the C library's);
  - GUITEST links with build/sdk/libguis.a in place of libgui.a: its variables and slots at the library's absolute
    addresses, each toolkit function it calls a thunk of its own (lazy-map: `jmp *` its word, whose way in is the
    stub's resolver and whose slot the library's), only those it calls, gui_init the stub's own, no object of the
    toolkit's linked, and the stub with no constructor (nothing mapped before main: at the first toolkit call).
Step S5's (versions: the test library 1.(n+1), build/sdk/next, as make shlib-next built it from tests/dos/shlib):
  - its file: one minor past the toolkit's GUI.SHL, one slot and one import more, the same window, another stamp;
  - every address an app built for 1.n links (the tree's abs.s: each slot, each variable) is the same in it, and its
    one new symbol, gui_next_probe's slot, is the first slot past them, a jump to the export;
  - its import table is the tree's with glos_time appended (guishl.h's list), and its fallbacks' table has 0 for
    each of the tree's imports and the library's own __gui_fb_glos_time for the new one, whose one call is
    glos_call's import stub (`jmp *` the app's slot); gui_next_probe's one call is glos_time's import stub;
  - SHLTEST linked with each stub: with the tree's it needs 1.n and has no gui_next_probe; with the test library's
    (SHLNEXT, SHLTEST_NEXT) it needs 1.(n+1) and calls gui_next_probe through a thunk bound to its slot, its other
    exports where the tree's stub has them.
The tree itself is checked by `tools/mkshlib.py --check`, run before this."""
import glob
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
MKSHLIB = os.path.join(ROOT, "tools", "mkshlib.py")
sys.path.insert(0, os.path.join(ROOT, "tools"))
import mkshlib  # noqa: E402  (S1's cases: its COFF reader, nm and DJGPP's tools)
GUI_FILES = ("exports.list", "imports.list", "abi.c", "abi.txt")
failures = 0


# (the toolkit's built objects, and what mkshlib.py looks at to see they are fresh: its GUI_SOURCES, GLOS_SOURCES)
OBJECTS = ("build/sdk/libgui.a", "build/sdk/libglos.a", "sdk/gui/*.c", "sdk/gui/guiint.h", "kernel/gfx/gfx.c",
           "kernel/gfx/pal.c", "kernel/gfx/font.c", "kernel/gfx/region.c", "kernel/gfx/fonts/*.c", "sdk/config/cp.c",
           "sdk/config/cp_tables.c", "sdk/config/mask.c", "sdk/config/cfg.c", "sdk/config/tz.c")


def tree(work, case, objects=False):
    """a copy of what mkshlib.py reads, at WORK/CASE (with objects: the built ones too, times kept)"""
    root = os.path.join(work, case)
    shutil.rmtree(root, ignore_errors=True)
    shutil.copytree(os.path.join(ROOT, "include"), os.path.join(root, "include"))
    os.makedirs(os.path.join(root, "sdk", "gui"))
    for pat in OBJECTS if objects else ():
        for f in glob.glob(os.path.join(ROOT, pat)):
            os.makedirs(os.path.dirname(os.path.join(root, os.path.relpath(f, ROOT))), exist_ok=True)
            shutil.copy2(f, os.path.join(root, os.path.relpath(f, ROOT)))
    for f in GUI_FILES:
        shutil.copy(os.path.join(ROOT, "sdk", "gui", f), os.path.join(root, "sdk", "gui", f))
    return root


def import_count(root):
    """the imports ROOT's imports.list has (the table's length a link of it gives)"""
    return sum(1 for line in open(os.path.join(root, "sdk/gui/imports.list"))
               if line.strip() and not line.lstrip().startswith("#"))


def spare_words():
    """gui_widget's spare words as the tree has them: how many (gui.h's unsigned spare[N]) and where (abi.txt)"""
    m = re.search(r"^    unsigned spare\[(\d+)\];", open(os.path.join(ROOT, "include", "glos", "gui.h")).read(), re.M)
    text = open(os.path.join(ROOT, "sdk", "gui", "abi.txt")).read()
    w = re.search(r"^struct gui_widget .*?^    spare +(\d+) +\d+$", text, re.M | re.S)
    if not m or not w:
        sys.exit("shlib_test: gui_widget's spare words not found in gui.h and abi.txt: the test needs updating")
    return int(m.group(1)), int(w.group(1))


def edit(root, rel, old, new, count=1):
    path = os.path.join(root, rel)
    text = open(path).read()
    if text.count(old) != count:
        raise SystemExit("shlib_test: %s: '%s' found %d times, not %d: the test needs updating"
                         % (rel, old.strip()[:60], text.count(old), count))
    open(path, "w").write(text.replace(old, new))


def run(root, *args):
    p = subprocess.run([sys.executable, MKSHLIB, "--root", root] + list(args), capture_output=True, text=True)
    return p.returncode, p.stdout.splitlines() + p.stderr.splitlines()


def bad(case, why, out):
    global failures
    failures += 1
    print("shlib_test: FAIL %s: %s" % (case, why))
    for line in out:
        print("    " + line.replace("FAIL", "fail"))


def passes(case, root, *args):
    rc, out = run(root, "--check", *args)
    if rc != 0:
        bad(case, "--check refused it (exit %d)" % rc, out)
    else:
        print("shlib_test: %s: passes" % case)


def refused(case, root, pattern, *args, cmd="--check"):
    """cmd exits 1, and every problem it names matches the pattern"""
    rc, out = run(root, cmd, *args)
    lines = [l for l in out if l.startswith("mkshlib: FAIL ")]
    if rc != 1 or not lines or not all(re.search(pattern, l) for l in lines):
        bad(case, "%s should have refused it with /%s/ alone (exit %d)" % (cmd, pattern, rc), out)
        return
    for l in lines:
        print("shlib_test: %s: refused: %s" % (case, l[len("mkshlib: FAIL "):]))


def lists_start_with(case, root, name):
    old = open(os.path.join(ROOT, "sdk", "gui", name)).read()
    new = open(os.path.join(root, "sdk", "gui", name)).read()
    if not new.startswith(old):
        bad(case, "%s's old lines changed" % name, [])
        return None
    return new[len(old):]


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    work = os.path.abspath(sys.argv[1])
    os.makedirs(work, exist_ok=True)
    nb = "--no-base"

    root = tree(work, "copy")
    passes("copy", root, nb)

    root = tree(work, "gone")
    edit(root, "include/glos/gui.h", "void gui_show(struct gui_window *w, int on);\n", "")
    refused("gone", root, r"exports\.list:\d+: gui_show \(slot \d+, 1\.0\) is gone from", nb)

    root = tree(work, "swapped")
    edit(root, "sdk/gui/exports.list", "gui_show                        function    1.0\n"
                                       "gui_close                       function    1.0\n",
         "gui_close                       function    1.0\n"
         "gui_show                        function    1.0\n")
    refused("swapped", root, r"exports\.list:\d+: gui_(show|close) \(1\.0\) where the base has gui_(close|show)",
            "--base-dir", os.path.join(ROOT, "sdk", "gui"))

    root = tree(work, "moved")
    edit(root, "include/glos/gui.h", "    int id;                             /* the app's */\n", "")
    edit(root, "include/glos/gui.h", "    void *user;                         /* the app's */\n",
         "    void *user;                         /* the app's */\n    int id;\n")
    refused("moved", root, r"abi\.txt: gui_widget\.(id|on|user) is at \d+, 4 bytes; abi\.txt has \d+, 4 bytes: "
                           r"gui_widget is grow-at-end", nb)

    root = tree(work, "grown")
    edit(root, "include/glos/gui.h", "                                           chosen file in the pane (NULL: no "
         "pane) */\n    void *ctx;\n};\n", "                                           chosen file in the pane (NULL: "
         "no pane) */\n    void *ctx;\n    int extra;\n};\n")
    refused("grown", root, r"abi\.txt: gui_file_opts grew from 32 to 36 bytes, extra at 32 at its end: gui_file_opts "
                           r"is frozen", nb)
    before = open(os.path.join(root, "sdk/gui/abi.txt")).read()
    refused("grown --write-abi", root, r"gui_file_opts grew .* is frozen", cmd="--write-abi")
    if open(os.path.join(root, "sdk/gui/abi.txt")).read() != before:
        bad("grown --write-abi", "abi.txt changed", [])

    root = tree(work, "errno")
    with open(os.path.join(root, "sdk/gui/imports.list"), "a") as f:
        f.write("errno                   1.0\n")
    refused("errno", root, r"imports\.list:\d+: errno is data \(the C library's common\), not a function", nb)

    root = tree(work, "nofallback")
    with open(os.path.join(root, "sdk/gui/imports.list"), "a") as f:
        f.write("strtod                  1.1\n")
    refused("nofallback", root, r"imports\.list:\d+: strtod came in 1\.1 and names no fallback", nb)
    edit(root, "sdk/gui/imports.list", "strtod                  1.1\n", "strtod                  1.1 libc\n")
    passes("nofallback, libc's named", root, nb)

    # A new public function (as gui_split_gone came, 2026-12-14): refused until --append-exports appends it alone,
    # last, the list's old lines unchanged. (Made at the header's end, so the case needs no line of today's gui.h.)
    root = tree(work, "newfn")
    path = os.path.join(root, "include/glos/gui.h")
    text = open(path).read()
    at = text.rindex("#ifdef __cplusplus")
    open(path, "w").write(text[:at] + "void gui_shlib_test_new(struct gui_widget *w);\n" + text[at:])
    refused("newfn", root, r"exports\.list: gui_shlib_test_new, a function \(gui\.h:\d+\), is not in the list: run "
                           r"tools/mkshlib\.py --append-exports", nb)
    rc, out = run(root, "--append-exports")
    added = lists_start_with("newfn --append-exports", root, "exports.list")
    if rc != 0 or added is None or added.split() != ["gui_shlib_test_new", "function", "1.0"]:
        bad("newfn --append-exports", "should have appended gui_shlib_test_new alone (exit %d, %r)" % (rc, added),
            out)
    else:
        print("shlib_test: newfn --append-exports: appended " + " ".join(added.split()))
    passes("newfn appended", root, "--base-dir", os.path.join(ROOT, "sdk", "gui"))

    # Two ints at gui_window's end (as the size grip's came, 2026-12-14): refused until --write-abi, which grow-at-end
    # allows. (Put before the struct's own end, wherever that is today.)
    root = tree(work, "grow")
    path = os.path.join(root, "include/glos/gui.h")
    text = open(path).read()
    at = text.index("\n};\n", text.index("struct gui_window {"))
    open(path, "w").write(text[:at] + "\n    int shlib_test_a;\n    int shlib_test_b;" + text[at:])
    refused("grow", root, r"abi\.txt: gui_window grew from (\d+) to \d+ bytes, shlib_test_a at \1, shlib_test_b at \d+ "
                          r"at its end: grow-at-end allows it; run tools/mkshlib\.py --write-abi", nb)
    rc, out = run(root, "--write-abi")
    if rc != 0:
        bad("grow --write-abi", "refused (exit %d)" % rc, out)
    else:
        print("shlib_test: grow --write-abi: " + out[-1])
    passes("grow written", root, nb)

    # (gui_widget's spare words, plan 5.4: a new field takes the front of them; not their end. As many as are left,
    # where abi.txt has them: eight at 104 at 1.0, seven at 108 once ext took the first, the parity plan's P1)
    n, at = spare_words()
    spare = "    unsigned spare[%d];" % n
    root = tree(work, "spare")
    edit(root, "include/glos/gui.h", spare, "    int later;\n    unsigned spare[%d];" % (n - 1))
    refused("spare", root, r"abi\.txt: gui_widget's later took 4 bytes of its spare words: run tools/mkshlib\.py "
                           r"--write-abi", nb)
    rc, out = run(root, "--write-abi")
    if rc != 0:
        bad("spare --write-abi", "refused (exit %d)" % rc, out)
    passes("spare written", root, nb)
    root = tree(work, "spare-end")
    edit(root, "include/glos/gui.h", spare, "    unsigned spare[%d];\n    int later;" % (n - 1))
    refused("spare-end", root, r"abi\.txt: gui_widget\.(spare is at %d, %d bytes; abi\.txt has %d, %d|later is new "
                               r"at %d, inside)" % (at, 4 * (n - 1), at, 4 * n, at + 4 * (n - 1)), nb)

    # (S3: an entry of the base taken out of the list: allowed while its minor isn't released, the rest in order;
    # refused once it is. glos_windows, from the middle of the imports: the lines after it all move up)
    sd = os.path.join(ROOT, "sdk", "gui")
    root = tree(work, "unreleased")
    edit(root, "sdk/gui/imports.list", "glos_windows            1.0\n", "")
    rc, out = run(root, "--check", "--base-dir", sd, "--released", "none")
    if rc != 0 or not any(re.search(r"imports\.list: glos_windows \(1\.0\), the base's line \d+, taken out: 1\.0 "
                                    r"isn't released yet", l) for l in out):
        bad("unreleased", "--check should have passed it with a note naming glos_windows (exit %d)" % rc, out)
    else:
        print("shlib_test: unreleased: passes, with its note")
    refused("released", root, r"imports\.list(:\d+: \w+ \(1\.0\) where the base has \w+ \(1\.0\): .*; 1\.0 released\)|"
                              r": \.\.\. and \d+ more lines unlike the base's)", "--base-dir", sd, "--released", "1.0")

    # (the toolkit's last import taken out of the list: the objects still call it)
    rc, out = run(ROOT, "--check", nb)
    skip = [l.split("objects: ")[1] for l in out if "objects: " in l and "not compared" in l]
    if skip:
        print("shlib_test: objects: skipped (%s)" % skip[0])
    else:
        root = tree(work, "objects", objects=True)
        edit(root, "sdk/gui/imports.list", "glos_windows            1.0\n", "")
        refused("objects", root, r"imports\.list: the toolkit calls glos_windows \(nm -u of its objects\), not in the "
                                 r"list: run tools/mkshlib\.py --append-imports", nb)
        rc, out = run(root, "--append-imports")
        new = open(os.path.join(root, "sdk/gui/imports.list")).read()
        want = open(os.path.join(ROOT, "sdk/gui/imports.list")).read().replace("glos_windows            1.0\n", "") \
            + "glos_windows            1.0\n"
        if rc != 0 or new != want:
            bad("objects --append-imports", "should have put glos_windows back at the list's end (exit %d)" % rc, out)
        else:
            print("shlib_test: objects --append-imports: " + out[-2].split("imports.list: ")[1])
        passes("objects appended", root, nb)

        # (an import the toolkit doesn't call: refused unless reserved, as glos_call is)
        root = tree(work, "unused", objects=True)
        with open(os.path.join(root, "sdk/gui/imports.list"), "a") as f:
            f.write("strnlen                 1.0\n")
        refused("unused", root, r"imports\.list:\d+: strnlen is listed, but the toolkit doesn't call it \(nm -u of its "
                                r"objects\): mark it reserved", nb)
        edit(root, "sdk/gui/imports.list", "strnlen                 1.0\n", "strnlen                 1.0     reserved\n")
        passes("unused, reserved", root, nb)

        # (S3: the library's private code, libglos's cfg.o and tz.o (PRIVATE_MEMBERS), is in neither list: as an
        # import its stub would be a second definition in the library's link; as an export the stub's absolute
        # symbol would meet the app's own cfg.o)
        root = tree(work, "private-import", objects=True)
        with open(os.path.join(root, "sdk/gui/imports.list"), "a") as f:
            f.write("cfg_check               1.0\n")
        refused("private-import", root, r"imports\.list:\d+: cfg_check is the library's own private code now "
                                        r"\(libglos's cfg\.o", nb)
        root = tree(work, "private-export", objects=True)
        with open(os.path.join(root, "sdk/gui/exports.list"), "a") as f:
            f.write("cfg_find                        function    1.0\n")
        rc, out = run(root, "--check", nb)
        lines = [l for l in out if l.startswith("mkshlib: FAIL ")]
        if rc != 1 or not any(re.search(r"exports\.list:\d+: cfg_find is the library's private code \(libglos's "
                                        r"cfg\.o, PRIVATE_MEMBERS\), never an export", l) for l in lines) or \
                not all("cfg_find" in l for l in lines):
            bad("private-export", "--check should have refused cfg_find as the library's private code (exit %d)" % rc,
                out)
        else:
            for l in lines:
                print("shlib_test: private-export: refused: %s" % l[len("mkshlib: FAIL "):])

    link_cases(work)
    next_cases(work)
    print("shlib_test: %d failures" % failures)
    return 1 if failures else 0


# ---- step S1: the library's link and the stub, on copies, with the tree's objects as make shlib built them


def link_inputs():
    """the toolkit's objects the tree's own link took (build/sdk/GUI.map's LOAD lines, less what --link makes)"""
    path = os.path.join(ROOT, "build/sdk/GUI.map")
    if not os.path.exists(path):
        return None
    out = []
    for line in open(path, errors="replace"):
        f = line.split(None, 1)
        if f and f[0] == "LOAD" and f[1].strip().endswith(".o") and not re.search(r"/(jtab|imps)\.o$|/libcfb/", f[1]):
            out.append(f[1].strip())
    return out


def lib_tree(work, case):
    root = tree(work, case)
    shutil.copy(os.path.join(ROOT, "sdk/gui/shlib.ld"), os.path.join(root, "sdk/gui/shlib.ld"))
    return root


def link(root, objs, *more):
    gen, shl = os.path.join(root, "build/sdk/shlib"), os.path.join(root, "build/sdk/GUI.SHL")
    os.makedirs(gen, exist_ok=True)
    return ("--out", gen, "--shl", shl) + tuple(objs) + more


def word(data, secs, addr):
    for vaddr, size, ptr in secs.values():
        if vaddr <= addr < vaddr + size and ptr:
            return int.from_bytes(data[ptr + addr - vaddr:ptr + addr - vaddr + 4], "little")
    return None


# 1.0's places, as every app built with the stub has them: never changed (a slot or a variable that moved would be
# another function or another variable under each of them; the lists only grow, and VAR_ROOM's rooms stay)
PLACES_1_0 = {
    "___gui_slot_lib_start": 0x7F401000, "___gui_slot_gui_init": 0x7F401008, "___gui_slot_gui_window": 0x7F401010,
    "___gui_slot_cp_utf8_next": 0x7F401F38,
    "_gfx_fmt8": 0x7F400000, "_gfx_fmt565": 0x7F400020, "_gfx_fmt555": 0x7F400040, "_gfx_fmt888": 0x7F400060,
    "_gfx_palette": 0x7F400080, "_gfx_font_ui": 0x7F400380, "_gfx_font_bold": 0x7F4003C0,
    "_gfx_font_mono": 0x7F400400,
    "_gui_theme": 0x7F600000, "_gui_font": 0x7F600400, "_gui_bold": 0x7F600420, "_gui_mono": 0x7F600440,
}


def link_cases(work):
    dj = mkshlib.Djgpp(os.environ.get("DJGPP_PREFIX") or os.path.expanduser("~/.local/opt/djgpp-gcc1220"))
    objs = link_inputs()
    if not objs:
        bad("link", "no build/sdk/GUI.map: make shlib first", [])
        return

    syms = mkshlib.link_symbols(dj, os.path.join(ROOT, "build/sdk/GUI.COF"))
    moved = ["%s at %s, not %08x" % (n[1:], "%08x" % syms[n][1] if n in syms else "nowhere", v)
             for n, v in sorted(PLACES_1_0.items()) if syms.get(n, (None, None))[1] != v]
    if moved:
        bad("places", "1.0's places moved: " + "; ".join(moved), [])
    else:
        print("shlib_test: places: 1.0's %d slots and variables where they were" % len(PLACES_1_0))

    # (an import after 1.0 with the C library's own function as its fallback: in the table past 1.0's, a copy)
    root = lib_tree(work, "fallback")
    with open(os.path.join(root, "sdk/gui/imports.list"), "a") as f:
        f.write("strnlen                 1.1     libc\n")
    rc, out = run(root, "--link", *link(root, objs))
    shl, cof = os.path.join(root, "build/sdk/GUI.SHL"), os.path.join(root, "build/sdk/GUI.COF")
    if rc != 0:
        bad("fallback", "--link refused it (exit %d)" % rc, out)
    else:
        data, secs = mkshlib.coff(cof)
        syms = mkshlib.link_symbols(dj, cof)
        head = open(shl, "rb").read(64)
        table, fb = syms.get("___gui_imp_fallback", (0, None))[1], syms.get("___gui_fb_strnlen", (0, None))[1]
        n = int.from_bytes(head[40:44], "little")
        got = [word(data, secs, table + 4 * i) for i in (0, n - 2, n - 1)] if table else []
        want = import_count(root)
        if head[16:20] != bytes([1, 0, 1, 0]) or n != want or fb is None or got != [0, 0, fb]:
            bad("fallback", "GUI.SHL %r with %d imports (the list %d), fallbacks %r, __gui_fb_strnlen %r"
                % (head[16:20], n, want, got, fb), out)
        else:
            print("shlib_test: fallback: 1.1, %d imports, strnlen's fallback libc.a's copy at %08x" % (n, fb))

    # (an import after 1.0 with libglos's fallback: the library's own code over glos_call, the reserved import)
    root = lib_tree(work, "fallback-libglos")
    with open(os.path.join(root, "sdk/gui/imports.list"), "a") as f:
        f.write("glos_notify             1.1     libglos\n")
    refused("fallback-libglos, none written", root, r"imports\.list:\d+: glos_notify's fallback is libglos: the "
                                                     r"library's own __gui_fb_glos_notify .* is in none of its objects",
            *link(root, objs), cmd="--link")
    fbo = os.path.join(root, "fb_glos_notify.o")
    dj.run("gcc", ["-O2", "-Wall", "-Wextra", "-Werror", "-fdata-sections", "-I" + os.path.join(ROOT, "include"),
                   "-c", "-o", fbo, os.path.join(HERE, "fb_glos_notify.c")], "fb_glos_notify.c")
    rc, out = run(root, "--link", *link(root, objs, fbo))
    if rc != 0:
        bad("fallback-libglos", "--link refused it (exit %d)" % rc, out)
    else:
        cof, shl = os.path.join(root, "build/sdk/GUI.COF"), os.path.join(root, "build/sdk/GUI.SHL")
        data, secs = mkshlib.coff(cof)
        syms = mkshlib.link_symbols(dj, cof)
        head = open(shl, "rb").read(64)
        n = int.from_bytes(head[40:44], "little")
        val = {k: syms.get(k, (None, None))[1] for k in ("___gui_imp_fallback", "___gui_fb_glos_notify", "_glos_call",
                                                        "___imp_glos_call")}
        table = val["___gui_imp_fallback"] or 0
        got = [word(data, secs, table + 4 * i) for i in range(n - 2, n)] if table else []
        stub = word(data, secs, val["_glos_call"]) if val["_glos_call"] else None
        dis = dj.run("objdump", ["-d", "--start-address=0x%x" % (val["___gui_fb_glos_notify"] or 0),
                                 "--stop-address=0x%x" % ((val["___gui_fb_glos_notify"] or 0) + 0x80), cof], "objdump")
        calls = re.findall(r"call\s+([0-9a-f]+) <(\w+)>", dis)
        wrong = []
        if head[16:20] != bytes([1, 0, 1, 0]) or n != import_count(root):
            wrong.append("GUI.SHL is %d.%d with %d imports, not 1.1 with %d" % (head[16], head[18], n,
                                                                          import_count(root)))
        if got != [0, val["___gui_fb_glos_notify"]]:
            wrong.append("the fallbacks' table ends %r, not the last 1.0 import's 0 and __gui_fb_glos_notify's %r" % (
                got, val["___gui_fb_glos_notify"]))
        if stub is None or stub & 0xFFFF != 0x25FF or word(data, secs, val["_glos_call"] + 2) != val["___imp_glos_call"]:
            wrong.append("glos_call in the library isn't `jmp *___imp_glos_call`")
        if [c[1] for c in calls] != ["_glos_call"]:
            wrong.append("__gui_fb_glos_notify calls %s, not glos_call's import alone" % calls)
        if wrong:
            bad("fallback-libglos", "; ".join(wrong), out)
        else:
            print("shlib_test: fallback-libglos: 1.1, %d imports, glos_notify's fallback __gui_fb_glos_notify at %08x "
                  "(the library's own), its call to glos_call's import stub (jmp *%08x, the app's slot)"
                  % (n, val["___gui_fb_glos_notify"], val["___imp_glos_call"]))

    root = lib_tree(work, "fallback-state")
    with open(os.path.join(root, "sdk/gui/imports.list"), "a") as f:
        f.write("strtod                  1.1     libc\n")
    refused("fallback-state", root, r"imports\.list:\d+: strtod's fallback \(libc\.a's strtod\.o\) calls or reads "
                                    r".*\berrno\b", *link(root, objs), cmd="--link")

    root = lib_tree(work, "undefined")
    edit(root, "sdk/gui/imports.list", "strlen                  1.0\n", "")
    refused("undefined", root, r"the link: strlen is undefined: neither the toolkit's nor an import", *link(root, objs),
            cmd="--link")

    root = lib_tree(work, "ctor")
    src, obj = os.path.join(root, "ctor.c"), os.path.join(root, "ctor.o")
    with open(src, "w") as f:
        f.write("int ctor_ran;\n__attribute__((constructor)) static void start(void) { ctor_ran = 1; }\n")
    dj.run("gcc", ["-O2", "-c", "-o", obj, src], "ctor.c")
    refused("ctor", root, r"the link: .*a constructor or destructor in the toolkit", *link(root, objs, obj),
            cmd="--link")

    root = lib_tree(work, "libc")
    src, obj = os.path.join(root, "uses.c"), os.path.join(root, "uses.o")
    with open(src, "w") as f:
        f.write("#include <string.h>\nsize_t uses(const char *s) { return strnlen(s, 8); }\n")
    dj.run("gcc", ["-O2", "-c", "-o", obj, src], "uses.c")
    # (libc.a's strnlen.o alone in an archive: the whole libc.a before the import stubs would also answer the
    # toolkit's malloc and the rest, and bring its start and main with them, undefined)
    arc = os.path.join(root, "libc.a")
    p = subprocess.run([dj.tool("ar"), "p", dj.lib("libc.a"), "strnlen.o"], env=dj.env, capture_output=True)
    open(os.path.join(root, "strnlen.o"), "wb").write(p.stdout)
    dj.run("ar", ["rcs", arc, os.path.join(root, "strnlen.o")], "libc.a")
    refused("libc", root, r"GUI\.map: strnlen\.o of \S*libc\.a linked: nothing of the C library",
            *link(root, objs, obj, arc), cmd="--link")

    # (a program linked with the stub in place of libgui.a: GUITEST, as S3's GUITESTS.EXE will be)
    exe = os.path.join(work, "GUITESTS.EXE")
    mp = os.path.join(work, "guitests.map")
    p = subprocess.run([dj.tool("gcc"), "-O2", "-Wall", "-Werror", "-I" + os.path.join(ROOT, "include"), "-o", exe,
                        os.path.join(ROOT, "tests/dos/guitest.c"), os.path.join(ROOT, "build/sdk/libguis.a"),
                        os.path.join(ROOT, "build/sdk/libglos.a"), "-lm", "@" + os.path.join(ROOT,
                                                                                          "build/sdk/gloswrap.opt"),
                        "-Wl,-Map," + mp], env=dj.env, capture_output=True, text=True, cwd=ROOT)
    if p.returncode:
        bad("stub", "GUITEST didn't link with libguis.a", p.stderr.splitlines()[:10])
        return
    lib = mkshlib.link_symbols(dj, os.path.join(ROOT, "build/sdk/GUI.COF"))
    app = mkshlib.link_symbols(dj, exe)
    wrong = []
    for name, want in (("___gui_slot_gui_window", lib["___gui_slot_gui_window"]), ("_gui_theme", lib["_gui_theme"]),
                       ("___gui_slot_gfx_fill", lib["___gui_slot_gfx_fill"]), ("_gfx_font_ui", lib["_gfx_font_ui"]),
                       ("___gui_slot_gui_init", lib["___gui_slot_gui_init"])):
        if app.get(name, (None, None)) != ("A", want[1]):
            wrong.append("%s is %r, not the library's %08x" % (name[1:], app.get(name), want[1]))
    if app.get("_gui_init", ("?",))[0] != "T":
        wrong.append("gui_init isn't the stub's own function")
    # (lazy-map) each function it calls a thunk: `jmp *` its word, the word's way in the stub's resolver (the thunk's
    # own next instruction, pushing the word and jumping there), its slot the library's
    resolver = app.get("___gui_resolve", (None, None))[1]
    for name in ("_gui_window", "_gfx_fill"):
        t = thunk(dj, exe, app, name)
        if t is None or t[1] != app[name][1] + 6 or t[2] != lib["___gui_slot_" + name[1:]][1] or resolver is None \
                or exe_word(dj, exe, t[1]) != (0x68 | t[0] << 8) & 0xFFFFFFFF \
                or (exe_word(dj, exe, t[1] + 5) or 0) & 0xFF != 0xE9 \
                or (t[1] + 10 + (exe_word(dj, exe, t[1] + 6) or 0)) & 0xFFFFFFFF != resolver:
            wrong.append("%s isn't a thunk bound to its slot through the resolver: %r" % (name[1:], t))
    members = mkshlib.map_members(mp)
    toolkit = ["%s(%s)" % (os.path.basename(a), m) for a, m in members if os.path.basename(a) == "libgui.a" or
               (os.path.basename(a) == "libglos.a" and re.fullmatch(r"(gfx_\w+|cp|cp_tables)\.o", m))]
    if toolkit:
        wrong.append("the toolkit's own objects linked: " + ", ".join(toolkit))
    # ... only those it calls: one thunk for each exported function its object names (gui_init the stub's own)
    funcs = {l.split()[0] for l in open(os.path.join(ROOT, "sdk/gui/exports.list"))
             if l.strip() and not l.startswith("#") and l.split()[1] == "function"} - {"gui_init"}
    obj = os.path.join(work, "guitest.o")
    p = subprocess.run([dj.tool("gcc"), "-O2", "-Iinclude", "-c", "-o", obj, "tests/dos/guitest.c"], env=dj.env,
                       capture_output=True, text=True, cwd=ROOT)
    called = {l.split()[-1][1:] for l in dj.run("nm", ["-u", obj], "nm").splitlines() if l.strip()} & funcs \
        if p.returncode == 0 else None
    thunks = {m[:-2] for a, m in members if os.path.basename(a) == "libguis.a" and m not in ("abs.o", "stub.o")}
    if called is None or thunks != called:
        wrong.append("thunks linked %d, functions called %r (the difference: %s)" % (
            len(thunks), None if called is None else len(called), sorted((thunks ^ (called or set())))[:8]))
    # ... and nothing mapped before main: the stub has no constructor (the first toolkit call maps)
    secs = dj.run("objdump", ["-h", os.path.join(ROOT, "build/sdk/shlib/stub.o")], "objdump")
    if re.search(r"\s\.ctors?\b", secs):
        wrong.append("the stub has a constructor")
    if wrong:
        bad("stub", "GUITEST with libguis.a: " + "; ".join(wrong), [])
    else:
        print("shlib_test: stub: GUITEST links with libguis.a (%d bytes; libglos.a's %s), its %d toolkit functions "
              "thunks bound to their slots, the stub with no constructor"
              % (os.path.getsize(exe), " ".join(m for a, m in members if os.path.basename(a) == "libglos.a"),
                 len(thunks)))



# ---- step S5: the test library 1.(n+1) (make shlib-next: build/sdk/next), against the toolkit's own GUI.SHL


def abs_symbols(path):
    """{symbol: address} of a generated abs.s (the stub's absolute symbols)"""
    out = {}
    for line in open(path):
        m = re.match(r"(\S+) = 0x([0-9a-f]+)$", line.strip())
        if m:
            out[m.group(1)] = int(m.group(2), 16)
    return out


def guishl(path):
    """(minor, slots, imports, [the import list's names]) of a generated guishl.h"""
    text = open(path).read()
    num = [int(re.search(r"#define %s (\d+)" % n, text).group(1)) for n in ("GUI_SHL_MINOR", "GUI_SHL_SLOTS",
                                                                            "GUI_SHL_IMPORTS")]
    return num[0], num[1], num[2], re.findall(r"^    X\((\w+)\) \\$", text, re.M)


def shl_head(path):
    """GUI.SHL's header: {major, minor, at, code, data, bss, exports, imports, stamp}"""
    import struct
    v = struct.unpack("<HHIIIIIIII", open(path, "rb").read(64)[16:52])
    return dict(zip(("major", "minor", "at", "code", "data", "bss", "exports", "imports", "stamp", "crc"), v))


def calls(dj, cof, syms, name):
    """[(kind, target)] of the calls and jumps in a function of the link, up to the next symbol after it"""
    at = syms[name][1]
    after = min([v for t, v in syms.values() if v is not None and v > at] + [at + 0x100])
    dis = dj.run("objdump", ["-d", "--start-address=0x%x" % at, "--stop-address=0x%x" % after, cof], "objdump")
    return re.findall(r"\s(call|jmp)\s+[0-9a-f]+ <(\w+)>", dis)


def exe_word(dj, exe, addr):
    """the 32-bit word at addr in a linked program (objdump -s), or None"""
    out = dj.run("objdump", ["-s", "--start-address=0x%x" % addr, "--stop-address=0x%x" % (addr + 4), exe], "objdump")
    data = b""                                  # (its hex in up to four groups, split where the address is 4-aligned)
    for line in out.splitlines():
        m = re.match(r"^ [0-9a-f]+ (.{35})", line)
        if m and re.fullmatch(r"[0-9a-f ]+", m.group(1)):
            data += bytes.fromhex(m.group(1).replace(" ", ""))
    return int.from_bytes(data[:4], "little") if len(data) >= 4 else None


def thunk(dj, exe, syms, name):
    """(lazy-map) a function's thunk in a program linked with the stub (thunks/NAME.s): (its word's address, the word
    as linked: its way into the stub's resolver, the slot it binds the word to), or None when `name` isn't code that
    begins `jmp *word`"""
    kind, at = syms.get(name, (None, None))
    if kind not in ("T", "t") or at is None or (exe_word(dj, exe, at) or 0) & 0xFFFF != 0x25FF:
        return None
    word = exe_word(dj, exe, at + 2)
    return (word, exe_word(dj, exe, word), exe_word(dj, exe, word + 4)) if word is not None else None


def next_cases(work):
    dj = mkshlib.Djgpp(os.environ.get("DJGPP_PREFIX") or os.path.expanduser("~/.local/opt/djgpp-gcc1220"))
    tree, nxt = os.path.join(ROOT, "build/sdk"), os.path.join(ROOT, "build/sdk/next")
    need = [os.path.join(d, f) for d in (tree, nxt) for f in ("GUI.SHL", "GUI.COF", "shlib/abs.s", "shlib/guishl.h",
                                                               "libguis.a")]
    gone = [os.path.relpath(f, ROOT) for f in need if not os.path.exists(f)]
    if gone:
        bad("next", "no %s: make shlib shlib-next first" % ", ".join(gone), [])
        return
    t, n = shl_head(os.path.join(tree, "GUI.SHL")), shl_head(os.path.join(nxt, "GUI.SHL"))
    tv, nv = "%d.%d" % (t["major"], t["minor"]), "%d.%d" % (n["major"], n["minor"])
    wrong = []
    if (n["major"], n["minor"]) != (t["major"], t["minor"] + 1) or n["at"] != t["at"]:
        wrong.append("the test library is %s at %08x, the toolkit's %s at %08x" % (nv, n["at"], tv, t["at"]))
    if n["exports"] != t["exports"] + 1 or n["imports"] != t["imports"] + 1 or n["stamp"] == t["stamp"]:
        wrong.append("%d slots and %d imports (the toolkit's %d, %d), stamp %08x (its %08x)" % (
            n["exports"], n["imports"], t["exports"], t["imports"], n["stamp"], t["stamp"]))
    if wrong:
        bad("next-file", "; ".join(wrong), [])
    else:
        print("shlib_test: next-file: GUI.SHL %s (the toolkit's) and the test library %s: %d slots and %d imports, one "
              "of each more; code %d bytes (%+d)" % (tv, nv, n["exports"], n["imports"], n["code"],
                                                      n["code"] - t["code"]))

    # (an app built for 1.n: every slot and variable its stub links at the same address in 1.(n+1))
    ta, na = abs_symbols(os.path.join(tree, "shlib/abs.s")), abs_symbols(os.path.join(nxt, "shlib/abs.s"))
    tm, ts, ti, tl = guishl(os.path.join(tree, "shlib/guishl.h"))
    nm_, ns, ni, nl = guishl(os.path.join(nxt, "shlib/guishl.h"))
    moved = ["%s %08x, was %08x" % (k[1:], na[k], ta[k]) if k in na else k[1:] + " gone" for k in sorted(ta)
             if na.get(k) != ta[k]]
    new = sorted(set(na) - set(ta))
    slot = ta["___gui_slot_lib_start"] + 8 * ts
    cof = os.path.join(nxt, "GUI.COF")
    syms = mkshlib.link_symbols(dj, cof)
    data, secs = mkshlib.coff(cof)
    jumps = None
    probe = "___gui_slot_gui_next_probe"        # (abs.s has the slots: lazy-map's thunks bind to them)
    if new == [probe] and na[new[0]] == slot and word(data, secs, slot) is not None:
        rel = word(data, secs, slot + 1)
        jumps = (slot + 5 + rel - (1 << 32 if rel >= 1 << 31 else 0)) & 0xFFFFFFFF \
            if word(data, secs, slot) & 0xFF == 0xE9 else None
    if moved or new != [probe] or na.get(probe) != slot or jumps != syms.get("_gui_next_probe", (None, None))[1]:
        bad("next-places", "moved: %s; new: %s at %s (want the first slot past the toolkit's, %08x, jumping to "
            "gui_next_probe: %s)" % (moved[:5] or "none", new, ["%08x" % na[k] for k in new], slot,
                                     None if jumps is None else "%08x" % jumps), [])
    else:
        print("shlib_test: next-places: the toolkit's %d slots and variables where they were in %s; gui_next_probe at "
              "the next slot, %08x" % (len(ta), nv, slot))

    # (the import table: the tree's, then glos_time; its fallback the library's own, over glos_call's stub)
    wrong = []
    if (nm_, ns, ni) != (tm + 1, ts + 1, ti + 1) or nl != tl + ["glos_time"]:
        wrong.append("guishl.h: %d.%d, %d slots, %d imports ending %s (the toolkit's %d, %d, %d)" % (
            1, nm_, ns, ni, nl[-2:], tm, ts, ti))
    val = {k: syms.get(k, (None, None))[1] for k in ("___gui_imp_fallback", "___gui_fb_glos_time", "___gui_imp_count",
                                                      "___gui_lib_minor", "_glos_call", "___imp_glos_call",
                                                      "_glos_time", "___imp_glos_time", "_gui_next_probe")}
    if None in val.values():
        wrong.append("symbols missing: %s" % [k for k, v in val.items() if v is None])
    else:
        table = [word(data, secs, val["___gui_imp_fallback"] + 4 * i) for i in range(ni)]
        if table[:-1] != [0] * (ni - 1) or table[-1] != val["___gui_fb_glos_time"]:
            wrong.append("the fallbacks' table: %d not 0 of the toolkit's %d; its last %r, not __gui_fb_glos_time's "
                         "%08x" % (sum(1 for x in table[:-1] if x), ni - 1, table[-1], val["___gui_fb_glos_time"]))
        if word(data, secs, val["___gui_imp_count"]) != ni or word(data, secs, val["___gui_lib_minor"]) != nm_:
            wrong.append("__gui_imp_count %r, __gui_lib_minor %r" % (word(data, secs, val["___gui_imp_count"]),
                                                                     word(data, secs, val["___gui_lib_minor"])))
        for stub, slotsym in (("_glos_call", "___imp_glos_call"), ("_glos_time", "___imp_glos_time")):
            if word(data, secs, val[stub]) & 0xFFFF != 0x25FF or word(data, secs, val[stub] + 2) != val[slotsym]:
                wrong.append("%s in the library isn't `jmp *%s`" % (stub[1:], slotsym[1:]))
        fb, probe = calls(dj, cof, syms, "___gui_fb_glos_time"), calls(dj, cof, syms, "_gui_next_probe")
        if [c[1] for c in fb] != ["_glos_call"]:
            wrong.append("__gui_fb_glos_time calls %s, not glos_call's import alone" % fb)
        if [c[1] for c in probe] != ["_glos_time"]:
            wrong.append("gui_next_probe calls %s, not glos_time's import alone" % probe)
    if wrong:
        bad("next-imports", "; ".join(wrong), [])
    else:
        print("shlib_test: next-imports: the toolkit's %d imports, then glos_time: its fallback the library's own "
              "(%08x, its one call glos_call's import stub), the others' 0; gui_next_probe's one call glos_time's "
              "import stub" % (ti, val["___gui_fb_glos_time"]))

    # (SHLTEST linked with each stub: what it needs, and how it reaches the new export)
    for label, inc, lib, more in (("tree", os.path.join(tree, "shlib"), os.path.join(tree, "libguis.a"), []),
                                  ("next", os.path.join(nxt, "shlib"), os.path.join(nxt, "libguis.a"),
                                   ["-DSHLTEST_NEXT"])):
        exe = os.path.join(work, "SHL%s.EXE" % label.upper())
        p = subprocess.run([dj.tool("gcc"), "-O1", "-Wall", "-Wextra", "-Werror", "-I" + os.path.join(ROOT, "include"),
                            "-I" + inc, "-I" + os.path.join(ROOT, "tests/dos/shlib")] + more +
                           ["-o", exe, os.path.join(ROOT, "tests/dos/shltest.c"), lib,
                            os.path.join(ROOT, "build/sdk/libglos.a"), "@" + os.path.join(ROOT, "build/sdk/gloswrap.opt")],
                           env=dj.env, capture_output=True, text=True, cwd=ROOT)
        if p.returncode:
            bad("next-stub-" + label, "SHLTEST didn't link with %s" % os.path.relpath(lib, ROOT),
                p.stderr.splitlines()[:10])
            continue
        app = mkshlib.link_symbols(dj, exe)
        minor = exe_word(dj, exe, app.get("___gui_need_minor", (None, 0))[1] or 0)
        want = (tm if label == "tree" else nm_)
        wrong = []
        if minor != want:
            wrong.append("it needs 1.%r, not 1.%d" % (minor, want))
        probe = app.get("_gui_next_probe")
        if label == "tree" and probe:
            wrong.append("it has gui_next_probe (%r): the toolkit's stub has no such export" % (probe,))
        if label == "next":                     # (lazy-map: its thunk, bound to the test library's slot)
            t = thunk(dj, exe, app, "_gui_next_probe")
            if t is None or t[2] != slot:
                wrong.append("its gui_next_probe is %r, thunk %r, not one bound to the test library's slot %08x" % (
                    probe, t, slot))
        for k in ("___gui_slot_gui_window", "_gui_theme", "___gui_slot_gui_init"):
            if app.get(k, (None, None))[1] != ta.get(k):
                wrong.append("%s at %r, not %r" % (k[1:], app.get(k), ta.get(k)))
        if wrong:
            bad("next-stub-" + label, "SHLTEST with the %s stub: %s" % (label, "; ".join(wrong)), [])
        else:
            print("shlib_test: next-stub-%s: SHLTEST%s needs 1.%d%s" % (
                label, " (SHLNEXT)" if label == "next" else "", minor,
                ", gui_next_probe a thunk bound to %08x" % slot if label == "next" else ", no gui_next_probe"))


if __name__ == "__main__":
    sys.exit(main())
