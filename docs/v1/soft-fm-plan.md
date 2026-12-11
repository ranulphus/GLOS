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

**As built (2026-12-11).** First cut 55754e63 (rendered in the mixer's period, in the card's interrupt); then, on
its cost (86Box's Pentium II 350: 3 ms of every 11.6 ms period for one voice, interrupts off throughout), the owner
(2026-12-11, "Allow the faster mode"): softopl's fast mode, and the rendering out of the interrupt. As it is now:
- **Fast mode** (`softopl_fast`, in softopl.c; the kernel uses it, exact mode stays the reference): a channel the
  chip's last look found idle (every operator released and quieter than -84 dB, nothing written since) is not
  clocked as ymfm clocks it. Its operators' phases stand still (an operator that quiet makes exactly 0 whatever its
  phase, an idle channel is not output at all, and only a key on brings it back, whose attack starts the phase at
  0); its envelopes still run until every operator is at the floor (EG_MAX), where clocking changes nothing, and
  from then on it is not clocked at all. Channels 7 and 8 are always clocked: the rhythm's hi-hat, snare and cymbal
  read operators 13 and 17's phases as they are, and rhythm mode may come on at any write (a first version that let
  them stand failed two of softopl_test's random scripts). So fast mode is still bit-exact: softopl_test runs all 16
  scripts in both modes against ymfm, every sample and status byte the same. What differs is only state no output
  reads: the idle operators' phases.
- **Out of the interrupt** (`kernel/drv/softfm.c`, midi.c's thread "softfm", PRIO_URGENT as the CD's audio reader
  is): the renderer keeps the chip's samples `want` ahead of the mixer (two periods and a chunk: 1,186 at 22,050 Hz)
  in a ring of 4,096, a chunk of 32 at a time with interrupts off (the tick's and the card's interrupts come between
  chunks), and sleeps when there is nothing to do; the mixer's period only takes the samples from the ring and
  resamples them (16.16, linear), at the Mixer's FM level, and wakes the renderer when the ring has room. A ring run
  dry while the renderer is awake is said (`short`): silence, the position held. One `struct softfm` (chip, queue,
  ring: about 23 KB) is kmalloc'd only when soft FM is chosen.
- **Writes**: fm.c's register writes wait in a queue of 512, each placed among the chip's samples by its tick: the
  mixer's position at its last period, the ticks since then at the chip's rate, and `lead` (want and a chunk: 24.5
  ms at 22,050 Hz) after that, so it is never behind what has been rendered and its spacing from the others is kept
  to the tick (to a tick: writes and periods are stamped in whole milliseconds). Written straight into the chip, a
  note begun and ended between two renders would never sound. A key on right after the same channel's key off (from
  on) gets one sample between (a stolen voice starts again from its attack). A full queue makes its oldest write at
  once (`early`); one made a chunk or more after its place is `late`.
- **Sleep**: once `softopl_quiet` (no channel active, nothing written since) and no write waits, the renderer stops;
  the mixer plays out the ring, then counts its periods as silence (`slept`) with the position moving on with the
  time; the next write wakes the renderer, which fills silence up to the write's place without clocking the chip.
  What drifts while it sleeps or fills silence: the chip's clocks stand still (LFO phase, noise, envelope clock,
  operators' phases), and its timers do not count (fm.c uses none; SF3's AdLib detection needs time counted by the
  tick).
- midi.c: after midi_late's searches, no FM chip, `[sound] soft_fm` allowing it and a mixer with a card: port FM is
  soft FM (`GLOS-MIDI fm soft`; otherwise `GLOS-MIDI fm none soft=off|cpu|no-mixer|thread`). fm.c is unchanged: its
  `fm_write` pointer is `fm_out` (the chip's ports, as before) or `soft_out` (the queue). The soft chip is never lent
  to a machine (`midi_lend`, `midi_fm_port`: as no chip; SF3). `glos audio`: `midi fm=soft`, and a line
  `midi soft samples= periods= slept= early= late= short= level=L,R [muted] [asleep]`; the device list's name
  `soft-opl3`. Level and mute: the Mixer's FM channel (`mixer_chan`'s `MX_CH_FM` is soft FM's own where it plays,
  whatever FM input the card's mixer has; full by default).
- The setting is `[sound] soft_fm = auto|on|off` (CFG_RESTART; the plan said [audio], but GLOS's sound settings are
  all [sound]: the Control Panel's Sound page, "Soft &FM"). auto, PROVISIONAL until SF4: CPUID family 6 or later
  (bootinfo's cpu_family: the Pentium Pro and after, the Athlon and after); CPURATE's rating is not known yet when
  midi_late decides (cpurate.c's thread measures it after GLOS.CFG).
- **Cost** (`glos pmc prof`: slot `softfm` is the mixer's part, in the interrupt; thread `softfm` the renderer's).
  The chip a sample on the dev server's Xeon E5-2690 v2 (3 GHz; the kernel's flags, -m32 -march=i486 -O2),
  exact/fast: silent 372/92 ns, one voice 407/142, eighteen 765/769 (eighteen voices sounding: nothing idle to skip).
  A 256-frame period at 22,050 Hz (577 of the chip's samples), host test: one voice, the renderer ~90 µs and the
  mixer's part ~4 µs; eighteen, ~420 µs and ~4 µs. SF2's first cut did both in the interrupt: ~180 µs (one voice,
  exact) and ~440 µs (eighteen). In Loop A (bf6, 86Box's Pentium II 350, its TSC: 86Box's cycle model, not
  silicon's), MIDI Studio's one flute note: first cut 1,067,242 cycles a period in the interrupt (3.05 ms of 11.6,
  26% of that CPU); now the mixer's part 14,496 cycles a period (41 µs) and the ES1371's whole handler 25,006 a call
  (was 1,014,782), the renderer 481,994 cycles a period with samples (1.38 ms: 12% of that CPU, fast mode halving
  exact's cost; interrupts off for a chunk of 32 samples at a time, about 27,000 cycles, 76 µs), no period short.
- Tests: `tests/host/softfm_test.c` (in host-test): at the chip's rate the mixer's frames are softopl's own samples
  (after the lead, two frames late); fm.c's flute F sharp at 22,050 Hz is 370 Hz; two keys on 18 ticks apart sound
  387.6 frames apart to a tick, 25.5 ms after their tick; a note of one tick is heard; sleep (the chip not clocked)
  and wake; level and mute; the rekey; a full queue; a late renderer (short, then caught up). Fast against exact at
  the ear's level (fm.c's notes: eight instruments, two drums, a bend; each by itself, and as a song): every note
  starts and stops on the same sample (±1 allowed), the same FFT peak (±1 bin of 6 Hz), its level within 0.5 dB,
  no sample-to-sample step larger than the exact render's largest; and the song sample for sample the same. The
  comparison is shown its teeth first: a note keyed on three samples late, and one at velocity 100 (2.25 dB down),
  are each told apart, and only they. Loop A's audio case on the ES1371 (and its /SHAREIRQ twin, the same checks):
  `GLOS-MIDI fm soft`, `midi fm=soft`, the Player's MIDI file and MIDI Studio play (370 and 293.7 Hz in the
  recording: wavcheck's ratios 716 and 452 on the first cut's run, 102 and 2408 on the renderer's; 8 passes), no
  write made early or late, the chip asleep after, the cost said; the real chip's cases unchanged.
- **The 370 Hz ratio (2026-12-11).** wavcheck's best ratio for the Player's flute fell from 716 (the first cut's
  run) to 102 and 101 (the renderer's two runs), while MIDI Studio's 293.7 Hz stayed high (2408, 789). Kept and
  measured, the note is whole: 2.6 s (its 2.5 s and the release), -37 dBFS as Studio's, a 25 ms attack, no cut at
  either end. The host's render of the same note through the same code has nothing beside the tone (at +-86 Hz, -87
  dB). The recording itself carries, in some runs, a disturbance at the ES1371's period: every 11.6 ms (256 frames
  at 22,050 Hz) about 3.5 ms of every sound comes out at 0.72 of its amplitude and 21 degrees off in phase, on
  stream tones too that never touch soft FM (AUDTEST's 880 Hz, the Player's 1175 Hz WAV: sidebands at +-86 and
  +-172 Hz, -15 to -18 dB). Those land beside the frequencies wavcheck compares 370 Hz with (296 and 462.5 Hz),
  not beside 293.7's (235, 367), so 370's ratio falls. The /SHAREIRQ twin's run had none (sidebands under -86 dB,
  the 1175 Hz tone flat in amplitude and phase): 370 Hz 321. So it comes and goes from run to run, and it is not
  soft FM's; whether it is 86Box's ES1371 or es1371.c's timing of its halves is still open (it was there before soft
  FM). wavcheck's best window alone also swings, 93 to 181 for the same note, as its 50 ms grid moves.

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
