#!/usr/bin/env python3
"""Loadable drivers' pack (docs/v1/loadable-drivers-plan.md K1; kernel/include/kmod.h).

  mkpack.py pack OUT [--kinds net,sound,gfx] [--names NAME,...] [--exports LIST] NAME:KIND:ORDER:OBJECT ...
      The pack: its header (KPAK, count, bytes, Adler-32 of all after it), an entry a driver (name, kind, order,
      offset, length, Adler-32), then the objects, each at a 4-byte boundary. --kinds: only those kinds (the setup
      floppy's and the stick's GLOSK.PAK carry the network cards' alone); --names: these drivers too, whatever their
      kind (K5c: the Matrox's graphics module in GLOSK.PAK, so that an install on a Matrox PC keeps its engine and
      own modes, the kernel's before K5c). --exports: kernel/kexports.list, every
      object's undefined symbols wanted in it (a driver naming one the kernel doesn't export fails the build here,
      not its start on a PC: GLOS-KMOD refuse why=unresolved).
  mkpack.py append KERNEL PACK IMAGE
      PACK and then its trailer added to the end of KERNEL (GLOSK.BIN, or GLOSK.PAK after its stream): the trailer is
      the file's last 24 bytes, GPAK, the pack's offset and length, its Adler-32, flags (0), and the stamp, IMAGE's
      own sum (its header's KERNEL_SUM word, bytes 20-23 after "ASUM" at 16): the kernel takes only a pack whose
      stamp is the sum in its own header. IMAGE is the plain image (GLOSK.BIN itself, or the one GLOSK.PAK was
      packed from). The pack is never deflated (the kernel has no inflater; the ten network cards' are ~66 KB).
"""
import struct
import sys
import zlib

KINDS = {"net": 1, "sound": 2, "gfx": 3}
KPACK_MAGIC = 0x4B41504B                        # "KPAK"
TRAILER_MAGIC = 0x4B415047                      # "GPAK"
ZMAGIC = 0x5A41504B                             # "KPAZ": a pack stored deflated (kmod.h's kpack_zhead)
DEFLATED = 1                                    # the trailer's flags: KPACK_DEFLATED
ENTRY = struct.Struct("<12sBBHIII")             # name, kind, order, pad, off, len, adler
HEAD = struct.Struct("<IIII")                   # magic, count, bytes, adler
TRAILER = struct.Struct("<IIIIII")              # magic, off, len, adler, flags, stamp


def adler(b):
    return zlib.adler32(b) & 0xFFFFFFFF


def undefined(data):
    """An ELF32 relocatable's undefined global and weak symbols."""
    if data[:4] != b"\x7fELF" or data[4] != 1:
        return None
    shoff, = struct.unpack_from("<I", data, 0x20)
    shentsize, shnum = struct.unpack_from("<HH", data, 0x2E)
    secs = [struct.unpack_from("<10I", data, shoff + i * shentsize) for i in range(shnum)]
    names = set()
    for sh in secs:
        if sh[1] != 2:                          # SHT_SYMTAB
            continue
        strtab = secs[sh[6]]
        for at in range(sh[4] + 16, sh[4] + sh[5], 16):     # (the first, the null symbol, skipped)
            name, _value, _size, info, _other, shndx = struct.unpack_from("<IIIBBH", data, at)
            if shndx == 0 and name and info >> 4 in (1, 2):
                end = data.index(b"\0", strtab[4] + name)
                names.add(data[strtab[4] + name:end].decode())
    return names


def exported(listfile):
    names = set()
    for line in open(listfile):
        line = line.split("#", 1)[0].strip()
        if line:
            names.add(line)
    return names


def pack(out, args):
    kinds = exports = None
    names = set()
    while args and args[0] in ("--kinds", "--names", "--exports"):
        if args[0] == "--kinds":
            kinds = {KINDS[k] for k in args[1].split(",")}
        elif args[0] == "--names":
            names = set(args[1].split(","))
        else:
            exports = exported(args[1])
        args = args[2:]
    drivers = []
    for a in args:
        name, kind, order, obj = a.split(":", 3)
        if kind not in KINDS:
            sys.exit("mkpack: %s: kind %s is not net, sound or gfx" % (a, kind))
        if kinds is not None and KINDS[kind] not in kinds and name not in names:
            continue
        if not 0 < len(name) < 12:
            sys.exit("mkpack: %s: a name of 1 to 11 characters" % a)
        data = open(obj, "rb").read()
        if exports is not None:
            und = undefined(data)
            if und is None:
                sys.exit("mkpack: %s isn't an ELF32 object" % obj)
            if und - exports:
                sys.exit("mkpack: %s names what the kernel doesn't export (kernel/kexports.list): %s"
                         % (obj, " ".join(sorted(und - exports))))
        drivers.append((name, KINDS[kind], int(order), data))
    at = HEAD.size + ENTRY.size * len(drivers)
    entries, blobs = [], b""
    for name, kind, order, data in drivers:
        at += (-at) % 4
        blobs += b"\0" * ((-(HEAD.size + ENTRY.size * len(drivers) + len(blobs))) % 4)
        entries.append(ENTRY.pack(name.encode(), kind, order, 0, at, len(data), adler(data)))
        blobs += data
        at += len(data)
    body = b"".join(entries) + blobs
    total = HEAD.size + len(body)
    open(out, "wb").write(HEAD.pack(KPACK_MAGIC, len(drivers), total, adler(body)) + body)
    print("mkpack: %s: %d drivers, %d bytes" % (out, len(drivers), total))


def append(kernel, packfile, image):
    p = open(packfile, "rb").read()
    head = open(image, "rb").read(24)
    if len(head) < 24 or head[16:20] != b"ASUM":
        sys.exit("mkpack: %s has no ASUM sum in its header: no stamp" % image)
    stamp = struct.unpack_from("<I", head, 20)[0]
    k = open(kernel, "rb").read()
    if len(k) >= TRAILER.size and struct.unpack_from("<I", k, len(k) - TRAILER.size)[0] == TRAILER_MAGIC:
        sys.exit("mkpack: %s has a pack already" % kernel)
    k += b"\0" * ((-len(k)) % 4)
    off = len(k)
    # (kpackz, 2026-12-18) stored deflated (raw deflate behind kmod.h's kpack_zhead: KPAZ, unpacked bytes, stored
    # bytes, the unpacked pack's Adler-32), the trailer's flags KPACK_DEFLATED: 67 KB of network drivers in 25 KB
    c = zlib.compressobj(9, zlib.DEFLATED, -15, 9)
    z = c.compress(p) + c.flush()
    s = struct.pack("<4I", ZMAGIC, len(p), 16 + len(z), adler(p)) + z
    k += s + TRAILER.pack(TRAILER_MAGIC, off, len(s), adler(s), DEFLATED, stamp)
    open(kernel, "wb").write(k)
    print("mkpack: %s: pack of %d bytes at %d, %d deflated, stamp %08x" % (kernel, len(p), off, len(s), stamp))


def main():
    if len(sys.argv) >= 3 and sys.argv[1] == "pack":
        pack(sys.argv[2], sys.argv[3:])
    elif len(sys.argv) == 5 and sys.argv[1] == "append":
        append(sys.argv[2], sys.argv[3], sys.argv[4])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
