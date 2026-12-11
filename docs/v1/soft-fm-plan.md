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

**As built (2026-12-11).**
- `kernel/drv/softfm.c` (`softfm.h`): the soft chip as a source of the mixer's, no globals (one `struct softfm`,
  about 4.5 KB, kmalloc'd by midi.c only when soft FM is chosen: nothing in the image's bss). fm.c's writes wait in a
  queue of 512 with their kernel tick; each mixer period places the writes of the ticks since the period before
  across its own chip samples in proportion, so their spacing is kept to the tick (a period later) and a note of a
  millisecond is heard (written straight into the chip, a key on and off within one 11.6 ms period would never
  sound). A key on right after the same channel's key off (from on) gets one sample between, as a real chip's sample
  clock sees one between fm.c's writes: a stolen voice starts again from its attack. A full queue makes its oldest
  write at once (counted, `early`). The chip renders in chunks of 32 samples cut at the next write's place; the
  mixer's frames are taken between two of its samples, 16.16 apart (linear). Level and mute: the Mixer's FM channel
  (`mixer_chan`'s `MX_CH_FM` is soft FM's own where it plays, whatever FM input the card's mixer has; full by
  default).
- Sleep: once `softopl_quiet` (new in softopl.c: no channel active by the chip's own rule, every operator released
  and below -84 dB, and nothing written since) and no write waits, a period renders nothing and counts `slept`; the
  next write wakes it, from silence. What drifts while it sleeps: the chip's clocks stand still (LFO phase, noise,
  envelope clock, operators' phases), and its timers do not count (fm.c uses none; SF3's AdLib detection needs time
  counted by the tick).
- midi.c: after midi_late's searches, no FM chip, `[sound] soft_fm` allowing it and a mixer with a card: port FM is
  soft FM (`GLOS-MIDI fm soft`; otherwise `GLOS-MIDI fm none soft=off|cpu|no-mixer`). fm.c is unchanged: its
  `fm_write` pointer is `fm_out` (the chip's ports, as before) or `soft_out` (the queue). The soft chip is never lent
  to a machine (`midi_lend`, `midi_fm_port`: as no chip; SF3). `glos audio`: `midi fm=soft`, and a line
  `midi soft samples= periods= slept= early= level=L,R [muted] [asleep]`; the device list's name `soft-opl3`.
- The setting is `[sound] soft_fm = auto|on|off` (CFG_RESTART; the plan said [audio], but GLOS's sound settings are
  all [sound]: the Control Panel's Sound page, "Soft &FM"). auto, PROVISIONAL until SF4: CPUID family 6 or later
  (bootinfo's cpu_family: the Pentium Pro and after, the Athlon and after); CPURATE's rating is not known yet when
  midi_late decides (cpurate.c's thread measures it after GLOS.CFG).
- Cost: `glos pmc prof`'s slot `softfm` is the mixer's call into it (its periods rendered are `glos audio`'s
  `periods`). The host test times a 256-frame period at 22,050 Hz (577 of the chip's samples) on the dev server's
  Xeon E5-2690 v2 (3 GHz), -O1: asleep 0.6 µs, one voice ~180 µs, eighteen ~440 µs (1.6% and 3.8% of the period).
  Loop A's ES1371 case (bf6, 86Box's Pentium II 350, its TSC: 86Box's cycle model, not silicon's) profiles MIDI
  Studio's one flute note: 1,067,242 cycles a period rendered (259 rendered, 23 asleep), 3.05 ms of every 11.6 ms:
  26% of that Pentium II for one voice, so perhaps 60% for eighteen (the host's ratio), and the card's handler
  (1,014,782 cycles a call over the same time) is nearly all soft FM. About twice the Xeon's cycles a sample.
  It all runs in the card's interrupt with interrupts off, as the mixer's streams do: there, 3 ms or more a period
  (lost RTC ticks are put back by the PIT's check; serial and network interrupts wait). SF4: the floor (a Pentium
  II 350 is likely under it), and if the benches find the time with interrupts off too long, rendering ahead in the
  tick (48 samples a millisecond) or in a thread.
- Tests: `tests/host/softfm_test.c` (in host-test): at the chip's rate the mixer's frames are softopl's own samples
  through the queue (two frames late); fm.c's flute F sharp at 22,050 Hz is 370 Hz; a key on at tick 6 of 12 sounds
  from frame ~129 of 256; a note of one tick is heard; sleep and wake; level and mute; the rekey; a full queue.
  Loop A's audio case on the ES1371 (and its /SHAREIRQ twin, the same checks): `GLOS-MIDI fm soft`, `midi fm=soft`,
  the Player's MIDI file and MIDI Studio play (370 and 293.7 Hz in the recording: wavcheck's ratios 716 and 452 on
  2026-12-11's run), no write made early, the chip asleep after, the cost said; the real chip's cases unchanged.

### SF3: DOS programs' FM
- The system VM's virtual Sound Blaster (vsbdev.c) and 388h-38Bh: with soft FM, the FM ports go to a soft chip of
  the session's (as the real chip is the session's while it has the machine), status reads with the timers' flags
  (AdLib detection runs timer 1 and reads them back), rendered into the mixer as the virtual DSP's samples are.
- Machines: the same through midi_lend/midi_unlend's soft counterpart.
- Loop A: FMTEST (tests/dos/fmtest.c) and a game's AdLib music on the ES1371; the AdLib detection a game runs.

### SF4: the policy and the benches
- `[sound] soft_fm = auto|on|off`; auto: no FM chip and the CPU rating at or over a floor measured on the benches
  (the P3, p4cuda, athlon64; the 486 below it). `glos audio` and Device Manager say which.
- Silicon: a bench with an FM-less card (an ES1371 or AC'97/HDA board) plays a MIDI file and a DOS game's music.

## Not in this plan
- A wavetable (SoundFont) synthesiser for General MIDI: soft FM plays MIDI through fm.c's GENMIDI bank, as a real
  OPL3 does.
- OPL4's sample half, OPLL, ESFM's own mode.
