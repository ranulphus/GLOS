#!/usr/bin/env python3
"""unpack32_cases.py DIR [IMAGE]: NAME.raw and NAME.lz pairs for tests/host/unpack32_test.c: each raw input's calls
turned (packkernel.py's calls) and packed as packkernel.py --lzma packs a kernel ("GLOL"'s stream: raw LZMA1, lc 3,
lp 0, pb 2, LZMA's end marker), so that the unpacker must give back the raw bytes: text, zeros, noise, a run of every
byte, short inputs, E8h/E9h-heavy code-like bytes, and IMAGE (the kernel's image) if given. Prints the pairs'
names, for the test's arguments."""
import lzma
import os
import random
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
import packkernel  # noqa: E402  (its lzma_stream() and calls())

out = sys.argv[1]
os.makedirs(out, exist_ok=True)
rnd = random.Random(1224)
cases = {
    "one": b"A",
    "two": b"AB",
    "text": open(__file__, "rb").read() * 7,
    "zeros": bytes(300000),
    "noise": bytes(rnd.getrandbits(8) for _ in range(70000)),
    "bytes": bytes(range(256)) * 400,
    "calls": bytes(b for _ in range(9000) for b in (0xE8, rnd.getrandbits(8), rnd.getrandbits(8), 0, 0,
                                                     0xE9, rnd.getrandbits(8), 0xFF, 0xFF, 0xFF, 0x90)),
    "mixed": b"".join((bytes(rnd.getrandbits(8) for _ in range(rnd.randrange(1, 300))) + b"GLOS " * rnd.randrange(1, 40))
                      for _ in range(600)),
}
if len(sys.argv) > 2:
    cases["kernel"] = open(sys.argv[2], "rb").read()
names = []
for name, raw in cases.items():
    base = os.path.join(out, name)
    open(base + ".raw", "wb").write(raw)
    open(base + ".lz", "wb").write(packkernel.lzma_stream(packkernel.calls(raw, True)))
    names.append(base)
print(" ".join(names))
