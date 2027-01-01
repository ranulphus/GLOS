#!/usr/bin/env python3
"""No font files for the GUI scripts that ask for that with a line `#fixture nofonts` (dash-nofonts.txt): on a copy
of the scripts' drives, C:\\GLOS without FONTS.DAT, SMOOTH.DAT or PDFFONTS.DAT (the toolkit's small and large bitmap
sizes, their smoothing and its TrueType faces: sdk/gui/fonts.c, faces.c), as a program copied somewhere alone has it
(the Loop A desk suite's dashboard case had DASH.EXE so till 2027-01-01, and it faulted). gui_font_scaled gives NULL
there, and gui_font_get NULL for every size but the normal one, built in (the host tests' rtext_test nofonts, the same
with the toolkit alone). Done by the Makefile's gui-goldens-run before each run of such a script; so the scripts are
#host-only.

    python3 tests/gui/mknofonts.py DRIVES          (DRIVES: GLOS_HOST_DRIVES's directory, build/host/gui-drives)"""
import os
import sys

if len(sys.argv) != 2:
    sys.exit("usage: mknofonts.py DRIVES")
for name in ("FONTS.DAT", "SMOOTH.DAT", "PDFFONTS.DAT"):
    path = os.path.join(sys.argv[1], "C", "GLOS", name)
    if os.path.exists(path):
        os.remove(path)
