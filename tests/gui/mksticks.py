#!/usr/bin/env python3
"""The removable drives' folders for the GUI scripts that ask for them with a line `#fixture sticks` (files-eject.txt,
disks-eject.txt): on a copy of the scripts' drives, E (the USB stick the host's shim has at E:, slot 1), F (the card
reader's card at F:, slot 3: Notepad holds NOTES\\TRIP.TXT open there) and .slot2 (the stick UNMOUNT gave up, slot 2:
its folder while it is unmounted; the shim renames a drive's folder as its disk is unmounted, mounted again or
gone: tests/host/glosshim.c, "the removable drives"). A few small files each, all of one date (12:00 on 2026-12-15,
the local time's: the pictures are the same each run). Made by the Makefile's gui-goldens-run before each run of such
a script; so the scripts are #host-only.

    python3 tests/gui/mksticks.py DRIVES          (DRIVES: GLOS_HOST_DRIVES's directory, build/host/gui-drives)"""
import os
import sys
import time

if len(sys.argv) != 2:
    sys.exit("usage: mksticks.py DRIVES")
when = time.mktime((2026, 12, 15, 12, 0, 0, 0, 0, -1))
FILES = {
    "E": {"README.TXT": b"Things for the trip.\r\n", "DOCS/LETTER.TXT": b"Dear Ann,\r\n", "DOCS/LIST.TXT": b"Tickets\r\n",
          "PHOTOS/": None},
    "F": {"NOTES/TRIP.TXT": b"Day one: the lake.\r\n", "DCIM/": None},
    ".slot2": {"BACKUP/OLD.TXT": b"An old backup.\r\n"},
}
for drive, files in FILES.items():
    root = os.path.join(sys.argv[1], drive)
    os.makedirs(root, exist_ok=True)
    for name, data in files.items():
        path = os.path.join(root, *name.rstrip("/").split("/"))
        if data is None:
            os.makedirs(path, exist_ok=True)
            continue
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)
        os.utime(path, (when, when))
    for here, dirs, _ in os.walk(root):
        for d in dirs:
            os.utime(os.path.join(here, d), (when, when))
    os.utime(root, (when, when))
