#!/usr/bin/env python3
"""No scaled fonts for the GUI scripts that ask for that with a line `#fixture nofaces` (calc-nofaces.txt): on a copy
of the scripts' drives, C:\\GLOS without PDFFONTS.DAT (the toolkit's TrueType faces, sdk/gui/faces.c), as a GLOS
installed without them has it: gui_font_scaled gives NULL there, and an app falls back to the bitmap faces (the
host tests' rtext_test nofaces, the same with the toolkit alone). Done by the Makefile's gui-goldens-run before each
run of such a script; so the scripts are #host-only.

    python3 tests/gui/mknofaces.py DRIVES          (DRIVES: GLOS_HOST_DRIVES's directory, build/host/gui-drives)"""
import os
import sys

if len(sys.argv) != 2:
    sys.exit("usage: mknofaces.py DRIVES")
path = os.path.join(sys.argv[1], "C", "GLOS", "PDFFONTS.DAT")
if os.path.exists(path):
    os.remove(path)
