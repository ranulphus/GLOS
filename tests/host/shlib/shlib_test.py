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
    it: gui_split_gone (branch sftppane2) by --append-exports, appended last, the list's old lines unchanged; two
    ints at gui_window's end (branch sizegrip) by --write-abi;
  - --write-abi refuses gui_file_opts grown and leaves abi.txt as it was;
  - with the tree's objects built and fresh (build/sdk/libgui.a, libglos.a: copied with their sources, their times
    kept), an import the toolkit calls taken out of the list fails --check until --append-imports puts it back.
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
GUI_FILES = ("exports.list", "imports.list", "abi.c", "abi.txt")
failures = 0


# (the toolkit's built objects, and what mkshlib.py looks at to see they are fresh: its GUI_SOURCES, GLOS_SOURCES)
OBJECTS = ("build/sdk/libgui.a", "build/sdk/libglos.a", "sdk/gui/*.c", "sdk/gui/guiint.h", "kernel/gfx/gfx.c",
           "kernel/gfx/pal.c", "kernel/gfx/font.c", "kernel/gfx/region.c", "kernel/gfx/fonts/*.c", "sdk/config/cp.c",
           "sdk/config/cp_tables.c")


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

    # (sftppane2's line, as it is there)
    root = tree(work, "split_gone")
    edit(root, "include/glos/gui.h", "void gui_split_fold(struct gui_widget *split, int which);      /* fold pane 1 "
         "or 2 away (0: neither) */\n", "void gui_split_fold(struct gui_widget *split, int which);      /* fold pane "
         "1 or 2 away (0: neither) */\nvoid gui_split_gone(struct gui_widget *split, int which);      /* (2026-12-14:"
         " an app's too) pane 1 or 2 folded away\n                                           with the bar, so nothing "
         "of it shows or takes room (0: both back) */\n")
    refused("split_gone", root, r"exports\.list: gui_split_gone, a function \(gui\.h:\d+\), is not in the list: run "
                                r"tools/mkshlib\.py --append-exports", nb)
    rc, out = run(root, "--append-exports")
    added = lists_start_with("split_gone --append-exports", root, "exports.list")
    if rc != 0 or added is None or added.split() != ["gui_split_gone", "function", "1.0"]:
        bad("split_gone --append-exports", "should have appended gui_split_gone alone (exit %d, %r)" % (rc, added),
            out)
    else:
        print("shlib_test: split_gone --append-exports: appended " + " ".join(added.split()))
    passes("split_gone appended", root, "--base-dir", os.path.join(ROOT, "sdk", "gui"))

    # (sizegrip's lines, as they are there)
    root = tree(work, "grip")
    edit(root, "include/glos/gui.h", "    int steps[4];                       /* (2.18) gui_window_steps': base_w, "
         "base_h, step_w, step_h */\n};\n", "    int steps[4];                       /* (2.18) gui_window_steps': "
         "base_w, base_h, step_w, step_h */\n    int grip;                           /* (2026-12-14) its size grip is "
         "drawn: resizable, and as the user left it\n                                           (not maximised, "
         "snapped to a half or full screen) */\n    int grip_ptr;                       /* (the pointer's shape is "
         "the grip's) */\n};\n")
    refused("grip", root, r"abi\.txt: gui_window grew from 1148 to 1156 bytes, grip at 1148, grip_ptr at 1152 at its "
                          r"end: grow-at-end allows it; run tools/mkshlib\.py --write-abi", nb)
    rc, out = run(root, "--write-abi")
    if rc != 0:
        bad("grip --write-abi", "refused (exit %d)" % rc, out)
    else:
        print("shlib_test: grip --write-abi: " + out[-1])
    passes("grip written", root, nb)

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
        if rc != 0 or new != open(os.path.join(ROOT, "sdk/gui/imports.list")).read():
            bad("objects --append-imports", "should have put glos_windows back as it was (exit %d)" % rc, out)
        else:
            print("shlib_test: objects --append-imports: " + out[-2].split("imports.list: ")[1])
        passes("objects appended", root, nb)

    print("shlib_test: %d failures" % failures)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
