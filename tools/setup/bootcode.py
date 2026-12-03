#!/usr/bin/env python3
"""bootcode.py OUT.H FDBOOT.S MBRBOOT.S: GLOS's boot code as C arrays for SETUP.EXE (setup/, Open Watcom), the same
bytes the kernel lays down, so that SETUP and DISK INSTALL write the same sectors.

  fdboot12[], fdboot16[], fdboot32[]   kernel/disk/fdboot.S: a FAT volume's boot code (fat_boot, fatfmt.c),
                                       under BOOTCODE_FDBOOT
  mbr_code[], MBR_CODE_PART            kernel/disk/mbrboot.S: the disk's first sector's code (mbr_boot, mbr.c) and
                                       where it keeps GLOS's partition's number, under BOOTCODE_MBR

Each is assembled with the host's gcc and cut out of the object's .rodata by its symbols. (A file includes only the
arrays it uses: an unused static array is a warning, and SETUP is built with -we.)"""
import os
import subprocess
import sys
import tempfile


def rodata(src):
    """The object's .rodata, and its symbols' offsets there."""
    with tempfile.TemporaryDirectory() as t:
        obj, raw = os.path.join(t, "code.o"), os.path.join(t, "code.bin")
        subprocess.run(["gcc", "-m32", "-c", "-o", obj, src], check=True)
        subprocess.run(["objcopy", "-O", "binary", "-j", ".rodata", obj, raw], check=True)
        data = open(raw, "rb").read()
        syms = {}
        for line in subprocess.run(["nm", obj], check=True, capture_output=True, text=True).stdout.splitlines():
            parts = line.split()
            if len(parts) == 3:
                syms[parts[2]] = int(parts[0], 16)
    return data, syms


def array(lines, name, code):
    lines.append("static const unsigned char %s[%d] = {" % (name, len(code)))
    for i in range(0, len(code), 16):
        lines.append("    " + ", ".join("0x%02X" % c for c in code[i:i + 16]) + ",")
    lines.append("};")


def main():
    out, fdboot, mbrboot = sys.argv[1], sys.argv[2], sys.argv[3]
    lines = ["/* GLOS's boot code, from kernel/disk/fdboot.S and mbrboot.S by tools/setup/bootcode.py: made, not edited. */",
             "#ifdef BOOTCODE_FDBOOT"]
    data, syms = rodata(fdboot)
    for fat in ("12", "16", "32"):
        code = data[syms["fdboot%s_code" % fat]:syms["fdboot%s_end" % fat]]
        if not code or len(code) > 448:
            sys.exit("bootcode.py: fdboot%s is %d bytes" % (fat, len(code)))
        array(lines, "fdboot" + fat, code)
    lines += ["#endif", "#ifdef BOOTCODE_MBR"]
    data, syms = rodata(mbrboot)
    a = syms["mbr_code"]
    code = data[a:syms["mbr_code_end"]]
    if not code or len(code) > 440:
        sys.exit("bootcode.py: mbr_code is %d bytes" % len(code))
    array(lines, "mbr_code", code)
    lines += ["#define MBR_CODE_PART %d" % (syms["mbr_code_part"] - a), "#endif"]
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
    open(out, "w").write("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
