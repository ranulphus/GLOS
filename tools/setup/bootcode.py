#!/usr/bin/env python3
"""bootcode.py FDBOOT.S OUT.H: GLOS's volume boot code (kernel/disk/fdboot.S: FAT12, FAT16 and FAT32), the same
bytes the kernel's fat_boot() lays over a volume's boot sector, as C arrays for SETUP.EXE (setup/, Open Watcom):
fdboot12[], fdboot16[], fdboot32[] and their sizes. Assembled with the host's gcc, cut out of the object's .rodata
by its symbols, so SETUP and DISK INSTALL write the same boot sector."""
import os
import subprocess
import sys
import tempfile


def main():
    src, out = sys.argv[1], sys.argv[2]
    with tempfile.TemporaryDirectory() as t:
        obj, raw = os.path.join(t, "fdboot.o"), os.path.join(t, "fdboot.bin")
        subprocess.run(["gcc", "-m32", "-c", "-o", obj, src], check=True)
        subprocess.run(["objcopy", "-O", "binary", "-j", ".rodata", obj, raw], check=True)
        text = open(raw, "rb").read()
        syms = {}
        for line in subprocess.run(["nm", obj], check=True, capture_output=True, text=True).stdout.splitlines():
            parts = line.split()
            if len(parts) == 3 and parts[2].startswith("fdboot"):
                syms[parts[2]] = int(parts[0], 16)
    lines = ["/* GLOS's volume boot code, from kernel/disk/fdboot.S by tools/setup/bootcode.py: made, not edited. */"]
    for fat in ("12", "16", "32"):
        a, b = syms["fdboot%s_code" % fat], syms["fdboot%s_end" % fat]
        code = text[a:b]
        if not code or len(code) > 448:
            sys.exit("bootcode.py: fdboot%s is %d bytes" % (fat, len(code)))
        lines.append("static const unsigned char fdboot%s[%d] = {" % (fat, len(code)))
        for i in range(0, len(code), 16):
            lines.append("    " + ", ".join("0x%02X" % c for c in code[i:i + 16]) + ",")
        lines.append("};")
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
    open(out, "w").write("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
