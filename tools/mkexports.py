#!/usr/bin/env python3
"""build/kernel/kexports.c from kernel/kexports.list (loadable drivers, K2): the names a driver may link against and
their addresses, as kernel/core/kmod.c looks them up. Each is declared as a char array under a name of its own,
kx_NAME, bound to the symbol NAME (its address all that is taken; a header's declaration of NAME, kmod.h's included
here, then never meets it).

  mkexports.py kernel/kexports.list build/kernel/kexports.c
"""
import re
import sys

names = []
for line in open(sys.argv[1]):
    line = line.split("#", 1)[0].strip()
    if not line:
        continue
    if not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", line):
        sys.exit("mkexports: %r isn't a C name" % line)
    if line in names:
        sys.exit("mkexports: %s twice" % line)
    names.append(line)
out = ["/* Made by tools/mkexports.py from kernel/kexports.list: don't edit. */", '#include "kmod.h"', ""]
out += ['extern char kx_%s[] __asm__("%s");' % (n, n) for n in names]
out += ["", "const struct kmod_export kmod_exports[] = {"]
out += ['    { "%s", (u32)kx_%s },' % (n, n) for n in names]
out += ["};", "const u32 kmod_nexports = %d;" % len(names), ""]
open(sys.argv[2], "w").write("\n".join(out))
