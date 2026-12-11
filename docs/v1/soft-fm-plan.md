# Software FM (soft OPL3): plan

The owner, 2026-12-11: "we need to have software FM". A card with no FM chip (the ES1371/ES1373/CT5880, AC'97 and
VIA codecs, Intel HD Audio) plays no FM: GLOS's MIDI port FM (kernel/drv/midi.c, fm.c) is a real OPL2/OPL3's only,
so the Player and MIDI Studio refuse a MIDI file there, and a DOS game's AdLib music (388h, the Sound Blaster's FM
ports) goes to no chip. The owner's choices (AskUserQuestion, 2026-12-11):

- **The core:** a C port of Aaron Giles's ymfm OPL3 (YMF262) core, BSD-3 (MAME's; its notice kept). GPL and LGPL
  cores (DOSBox's DBOPL, MAME's old YMF262, Nuked OPL3) are behaviour references only.
- **The scope:** GLOS's MIDI first, then DOS programs' AdLib/OPL music (a virtual OPL at 388h and the virtual
  Sound Blaster's FM ports, in the system VM and in machines).
- **When:** only with no real FM chip, and only where the CPU rating says the PC can afford it (a 486 keeps needing
  a card with FM, as the owner said); `[audio] soft_fm = auto|on|off` overrides.

SBEMU (crazii, on plain DOS) is the same idea outside an OS: HDPMI32i (IOPL 0) and JEMM's QPIEMU or QEMM trap the
Sound Blaster's and the OPL's ports, DOSBox's DBOPL makes the FM, and MPXPlay's drivers (HDA, AC'97, VIA, ES1371)
play the mix. GLOS already has the trapping (its IOPL-0 system VM and machines, the virtual Sound Blaster) and the
drivers and mixer; the core is what is missing.

## Steps

### SF1: the core (host only)
- `third_party/ymfm/`: upstream's `src/ymfm.h, ymfm_fm.h, ymfm_fm.ipp, ymfm_opl.h, ymfm_opl.cpp` and `LICENSE`
  as they are (a pinned commit), for the host oracle only.
- `kernel/drv/softopl.c`, `kernel/include/softopl.h`: the OPL3 path in C99, freestanding (the kernel's KCFLAGS: `-m32
  -march=i486`, no libc beyond memset/memcpy, integer only: ymfm's core has no floating point, and the kernel's
  mixer period must not touch the FPU). One `struct softopl` per chip, no globals but const tables. API:
  `softopl_reset`, `softopl_write(s, addr_port, data)` (the chip's four ports: address/data for each half),
  `softopl_status(s)` (timer flags), `softopl_render(s, s16 *stereo, n)` at the chip's rate (14.318180 MHz / 288,
  about 49,716 Hz), timers counted in its samples. OPL2 compatibility (NEW bit clear) as the chip has it.
- `tests/host/softopl_test.c`: the C port against the C++ original built on the host (g++): register scripts
  (GENMIDI notes from fm.c's own writes, percussion mode, every waveform, 4-op, OPL2 mode, the timers' flags, key
  scaling, vibrato and tremolo) rendered both ways, **bit-identical**. `make host-test` runs it.
- Size: under 24 KB of code (the kernel image is near its page-table ceiling: glos-kernel-image-ceiling).

### SF2: GLOS's MIDI on the soft chip
- midi.c: no FM chip found and soft FM allowed: port FM is the soft chip (`GLOS-MIDI fm soft`); fm.c's register
  writes go through one function pointer (hardware out, or `softopl_write`).
- The mixer: the soft chip is a stream, rendered in the mixer's period at its own rate and resampled to the
  mixer's; the Mixer's FM slider is its level.
- Loop A: the ES1371 audio case plays the Player's MIDI file and MIDI Studio (tones 370 and 293.7 Hz found) where it
  refused them; `glos audio` says `fm=soft`. CPU cost measured per profile (`glos pmc prof`).

### SF3: DOS programs' FM
- The system VM's virtual Sound Blaster (vsbdev.c) and 388h-38Bh: with soft FM, the FM ports go to a soft chip of
  the session's (as the real chip is the session's while it has the machine), status reads with the timers' flags
  (AdLib detection runs timer 1 and reads them back), rendered into the mixer as the virtual DSP's samples are.
- Machines: the same through midi_lend/midi_unlend's soft counterpart.
- Loop A: FMTEST (tests/dos/fmtest.c) and a game's AdLib music on the ES1371; the AdLib detection a game runs.

### SF4: the policy and the benches
- `[audio] soft_fm = auto|on|off`; auto: no FM chip and the CPU rating at or over a floor measured on the benches
  (the P3, p4cuda, athlon64; the 486 below it). `glos audio` and Device Manager say which.
- Silicon: a bench with an FM-less card (an ES1371 or AC'97/HDA board) plays a MIDI file and a DOS game's music.

## Not in this plan
- A wavetable (SoundFont) synthesiser for General MIDI: soft FM plays MIDI through fm.c's GENMIDI bank, as a real
  OPL3 does.
- OPL4's sample half, OPLL, ESFM's own mode.
