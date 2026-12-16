#!/usr/bin/env python3
"""Loadable drivers' pack (docs/v1/loadable-drivers-plan.md K1; kernel/include/kmod.h).

  mkpack.py pack OUT [--kinds net,sound,gfx] NAME:KIND:ORDER:OBJECT ...
      The pack: its header (KPAK, count, bytes, Adler-32 of all after it), an entry a driver (name, kind, order,
      offset, length, Adler-32), then the objects, each at a 4-byte boundary. --kinds: only those kinds (the setup
      floppy's and the stick's GLOSK.PAK carry the network cards' alone).
  mkpack.py append KERNEL PACK IMAGE
      PACK and then its trailer added to the end of KERNEL (GLOSK.BIN, or GLOSK.PAK after its stream): the trailer is
      the file's last 24 bytes, GPAK, the pack's offset and length, its Adler-32, flags (0), and the stamp, IMAGE's
      own sum (its header's KERNEL_SUM word, bytes 20-23 after "ASUM" at 16): the kernel takes only a pack whose
      stamp is the sum in its own header. IMAGE is the plain image (GLOSK.BIN itself, or the one GLOSK.PAK was
      packed from). The pack is never deflated (the kernel has no inflater; the network cards' alone are ~35 KB).
"""
import struct
import sys
import zlib

KINDS = {"net": 1, "sound": 2, "gfx": 3}
KPACK_MAGIC = 0x4B41504B                        # "KPAK"
TRAILER_MAGIC = 0x4B415047                      # "GPAK"
ENTRY = struct.Struct("<12sBBHIII")             # name, kind, order, pad, off, len, adler
HEAD = struct.Struct("<IIII")                   # magic, count, bytes, adler
TRAILER = struct.Struct("<IIIIII")              # magic, off, len, adler, flags, stamp


def adler(b):
    return zlib.adler32(b) & 0xFFFFFFFF


def pack(out, args):
    kinds = None
    if args and args[0] == "--kinds":
        kinds = {KINDS[k] for k in args[1].split(",")}
        args = args[2:]
    drivers = []
    for a in args:
        name, kind, order, obj = a.split(":", 3)
        if kind not in KINDS:
            sys.exit("mkpack: %s: kind %s is not net, sound or gfx" % (a, kind))
        if kinds is not None and KINDS[kind] not in kinds:
            continue
        if not 0 < len(name) < 12:
            sys.exit("mkpack: %s: a name of 1 to 11 characters" % a)
        drivers.append((name, KINDS[kind], int(order), open(obj, "rb").read()))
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
    k += p + TRAILER.pack(TRAILER_MAGIC, off, len(p), adler(p), 0, stamp)
    open(kernel, "wb").write(k)
    print("mkpack: %s: pack of %d bytes at %d, stamp %08x" % (kernel, len(p), off, stamp))


def main():
    if len(sys.argv) >= 3 and sys.argv[1] == "pack":
        pack(sys.argv[2], sys.argv[3:])
    elif len(sys.argv) == 5 and sys.argv[1] == "append":
        append(sys.argv[2], sys.argv[3], sys.argv[4])
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
