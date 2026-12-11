#!/usr/bin/env python3
"""Marks a DOS program as a GLOS app: "GLOSAPP1" at offset 1Ch of the file,
in the padding of its MZ header (a DJGPP program has a comment of its stub's
there; DOS reads nothing of it).

  glosmark.py PROGRAM.EXE ...     mark
  glosmark.py --system PROGRAM.EXE ...  mark as an app of the system VM's ("GLOSAPPS")
  glosmark.py --check PROGRAM.EXE ...   say which are marked (status 1 if any isn't)

(N6g.6b) "GLOSAPPS", the 8th byte S in place of 1: an app that must run in the
system VM whatever [dos] apps_in_machines says (the desktop's shell, the disk
tools: SHELL's DESKTOP and FS's sectors, format and defrag are the system VM's).
GLOS reads it as an app linking DOS-GL is read (kernel/ndos/exe.c, kind 3).

GLOS reads the mark when the program is started (kernel/vm/session.c). A
marked program is expected to call the GLOS API's init at once: until it
does, the apps already running are not paused for it, and it is not given
the screen. An unmarked program can still become an app by asking; it starts
as the exclusive session any DOS program is. Plain DOS ignores the mark."""
import sys

MARK, SYSTEM, AT = b"GLOSAPP1", b"GLOSAPPS", 0x1C


def main():
    args = sys.argv[1:]
    check = args[:1] == ["--check"]
    if check:
        args = args[1:]
    mark = MARK
    if args[:1] == ["--system"]:
        mark, args = SYSTEM, args[1:]
    if not args:
        sys.exit(__doc__)
    bad = 0
    for path in args:
        with open(path, "r+b") as f:
            head = f.read(0x40)
            if head[:2] not in (b"MZ", b"ZM"):
                sys.exit("%s: not an MZ executable" % path)
            first = int.from_bytes(head[0x18:0x1A], "little")    # the relocation table, the header's first user
            size = int.from_bytes(head[0x08:0x0A], "little") * 16
            relocs = int.from_bytes(head[0x06:0x08], "little")
            if size < AT + len(MARK) or (relocs and first < AT + len(MARK)):
                sys.exit("%s: no room in its header at %02Xh" % (path, AT))
            if check:
                got = head[AT:AT + len(MARK)]
                marked = got in (MARK, SYSTEM)
                print("%s: %s" % (path, "not marked" if not marked else "marked, the system VM's" if got == SYSTEM
                                  else "marked"))
                bad += not marked
            else:
                f.seek(AT)
                f.write(mark)
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
