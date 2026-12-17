#!/usr/bin/env python3
"""Many pictures for the GUI scripts that ask for them with a line `#fixture many` (images-open.txt): C:\\MANY on a
copy of the scripts' drives, P01.PNG to P16.PNG, each a copy of C:\\GUI\\IMG\\A.PNG. Made by the Makefile's
gui-goldens-run before each run of such a script, not kept in the tree; so the scripts are #host-only.

    python3 tests/gui/mkmany.py DRIVES          (DRIVES: GLOS_HOST_DRIVES's directory, build/host/gui-drives)

Images opens a picture a child each (toolkit-parity-plan.md 5, M5) up to its cap from the PC's memory: 16 on the
host's stand-in for GLOS (64 MB), so with the three images-open.txt has open, the fourteenth of these is refused."""
import os
import shutil
import sys

if len(sys.argv) != 2:
    sys.exit("usage: mkmany.py DRIVES")
here = os.path.join(sys.argv[1], "C", "MANY")
os.makedirs(here, exist_ok=True)
for i in range(1, 17):
    shutil.copyfile(os.path.join(sys.argv[1], "C", "GUI", "IMG", "A.PNG"), os.path.join(here, "P%02d.PNG" % i))
