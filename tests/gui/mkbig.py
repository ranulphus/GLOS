#!/usr/bin/env python3
"""A big folder for the GUI scripts that ask for it with a line `#fixture big` (files-end.txt): C:\\BIG on a copy of
the scripts' drives, 3,040 empty files F0000.TXT to F3039.TXT and no folders, all of one date (12:00 on 2026-12-15,
the local time's: the pictures are the same each run). Made by the Makefile's gui-goldens-run before each run of
such a script, not kept in the tree (the files would be thousands); so the scripts are #host-only.

    python3 tests/gui/mkbig.py DRIVES          (DRIVES: GLOS_HOST_DRIVES's directory, build/host/gui-drives)

Bigger than Files' first piece of a listing (LIST_FIRST, 256: apps/files/folder.c), so most of it comes from the
worker's thread, 64 entries at a time, in the host directory's own order."""
import os
import sys
import time

if len(sys.argv) != 2:
    sys.exit("usage: mkbig.py DRIVES")
here = os.path.join(sys.argv[1], "C", "BIG")
os.makedirs(here, exist_ok=True)
when = time.mktime((2026, 12, 15, 12, 0, 0, 0, 0, -1))
for i in range(3040):
    path = os.path.join(here, "F%04d.TXT" % i)
    open(path, "wb").close()
    os.utime(path, (when, when))
