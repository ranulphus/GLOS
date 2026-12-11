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
  note begun and ended between two renders would never sound. With no period for two periods and more (the card
  stopped: a full-screen session with the virtual DSP idle), a write is placed from then and there, a lead after
  where the card stopped (SF3: placed from the old period, writes made while it was stopped went after the ones
  made once it played again, and held them up: `late`). A key on right after the same channel's key off (from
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

**As built (2026-12-11).**
- **The chip is shared as a real one is.** One soft chip (SF2's: queue, renderer, ring). GLOS's MIDI drives it
  through fm.c; a DOS program reaches it at its ports as it would a real chip's, and its writes join the same queue
  (a lead later, their spacing kept to the tick). A session that takes the machine gets it as it gets a real chip
  (`midi_desktop`, `fm_leave`); a session's program that runs beside the desktop shares it with GLOS's MIDI, as with
  a real chip (the MIDI suite's case plays both at once). Machines borrow it through `midi_lend` as they borrow a
  real chip (no app has port FM open; one machine at a time; another finds FFh), and `midi_unlend` silences it.
  A session's end silences what its program left sounding (`midi_session_end`, unless an app or a machine has the
  chip), so a program that leaves notes on does not keep the renderer at work for ever.
- **The ports.** The system VM: 388h-38Bh are trapped while there is soft FM (vdev.c: `midi_soft_in`/`out`), and its
  virtual Sound Blaster's FM ports (base+0-3, +8, +9) go there too (vsbdev.c) where they went to a real chip at
  388h. A machine: `chip_port` answers soft FM's ports (SOFT_FM) where there is no chip but soft FM (ndm.c), at
  388h-38Bh and its Sound Blaster's FM ports, once `chip_mine` has the chip. Direct-mode sessions reach the PC's own
  ports, untrapped, as before: no chip there.
- **The status and its timers** (softfm.c's `softfm_port_in/out`, `t_*`). A program's address latch is kept, folded
  as an OPL2's while 105h's NEW bit is clear (as last written, queued or not). Writes to 02h-04h (timer 1, timer 2,
  their control) never reach the chip: they run a model of the YMF262's timers (ymfm's engine_mode_write: 04h's
  bit 7 resets the flags and keeps the rest; masks clear and hide their flags; a start bit starts a stopped timer;
  timer 1 4 of the chip's samples a step, timer 2 16; periodic) counted by the microsecond, so the status read
  shows the flags when the program expects them (AdLib's detection: timer 1 at its shortest, 80.5 us). The status
  is read at port 0 alone (ymfm's YMF262: FFh elsewhere), its low bits an OPL3's (zero). The microseconds (midi.c's
  `now_us`): the tick's, finer by the TSC where vjoy.c has measured it (a base that moves on every half second);
  without a TSC each call within a tick counts 4 us. The chip's own timers, which only rendering moves, hear
  nothing of this, and no sound depends on them (no CSM mode). The renderer need not stay awake for the timers.
- **The card**: soft FM that sounds keeps the mixer's card (`midi_soft_busy` in `card_want` and the idle check),
  and a write that wakes the renderer refreshes the mixer: a session's AdLib music with no desktop and the virtual
  DSP idle is still heard.
- **Cost of a DOS program's FM** (host, the kernel's flags, fast mode, a chip sample): one voice 142 ns, nine (an
  OPL2 game: all its melodic voices) 426 ns, eighteen (an OPL3 game) about 780 ns, against SF2's one-voice Pentium
  II 350 figure (482,000 cycles a period: 12% of that CPU) nine voices would be about 36% and eighteen about 65% of
  it, all in the renderer's thread (the card's interrupt takes ~15,000 cycles a period whatever plays).
- Tests: softfm_test's program section (FMTEST's detection by the microsecond: no flag at 79 us, C0h at 81; the
  interrupt's reset and the timer running on; a masked flag; timer 2's 644 us; 04h through port 2 a timer while
  NEW is clear and 104h when set; timer writes never queued; a note through the ports sounds). Loop A's ES1371 case:
  FMTEST finds the chip and plays its note in the system VM (`glos run`, at 388h: 330 Hz, and at the virtual Sound
  Blaster's 220h: 392 Hz) and in a machine (an ssh line, at 388h: 587 Hz, and at its Sound Blaster's: 659 Hz,
  `GLOS-NDOS fm ... lent`), every tone in the recording (wavcheck: 69.5, 1482.8, 269.6 and 1960.0 on 2026-12-11's
  run), no write early or late. The case then waits for the soft chip to sleep before GLOS leaves: a card stopped
  at the exit holds its last sample, and a recording that ends on a level (FMTEST's last release cut, -71 for
  minutes) is not cut back to its last sound by wav_for_check, so its last two minutes were all that was checked
  (the first SF3 run: every tone "missing"). The first run also counted 6 late writes: the session's FMTEST played
  with the card idle (full-screen, the virtual DSP unused), and writes placed from the stale period held up those
  made once the card ran again; now placed from then and there (SF2's writes above).
- **A game's music** (2026-12-11; Loop A's `fmgame` case in the audio suite, `LOOPA_AUDIO_SOUND=fmgame`): Duke
  Nukem 3D's shareware 1.3D, its own DUKE3D.EXE (DOS/4GW Professional, the Apogee Sound System's FM driver), out
  of the zip DOS Ports' tools/duke3d/fixtures.py fetched (MGA_CACHE's downloads/dn3dsw13.zip; the GRP, which has
  the music, is the duke3d fixture's D:), on 86Box's ES1371. Its DUKE3D.CFG: sound effects off (FXDevice 13), so
  all that is heard is FM; the music first on the Sound Blaster (MusicDevice 0: AdLib's detection at 388h, then
  an OPL3 at BLASTER's 220h and 222h, NEW set, both halves) from an ssh line, in a machine; that one killed, then
  on the AdLib (MusicDevice 3: an OPL2 at 388h) by `glos run --profile DUKE3D.EXE` of its batch file, in the
  system VM. Each plays 15 s of the PC's time
  (the mixer's periods: 86Box ran at about a third of the wall's speed with the game's 18 voices on a busy host)
  and is killed. The game checks the chip itself (Apogee's AL_DetectFM, timer 1 as FMTEST does; without it the
  game ends, "Could not detect FM chip."): in the machine it says "Checking music inits." then "Checking sound
  inits."; in the system VM its text is not had (a full-screen job's screen is said at its end, a killed one's
  never, and redirected it waits in the C library's buffer), so there it is that it ran on to the kill with its
  music heard. Its profile has `direct = library`, as the Games library writes it for the game (its library's
  POPF at IOPL 0 leaves its interrupts off: GLOS-WARN vif-stuck, in both places), and soft FM wins (below).
  Checked: `GLOS-NDOS fm prog=DUKE3D.EXE ... lent`; the renderer awake through every period of the 15 s, no write
  early or late, none short; the chip asleep after each kill; and 86Box's recording, each run's stretch (by the
  wall's time counted back from the recording's end) a tune: `wav_music` (jobs.py; wavcheck's fixed tones are no
  use for a game's music) has the strongest semitone of 200 windows over it, from 110 Hz up four octaves: many
  of them (18 in the machine's 39 loud seconds, 15 in the system VM's 30), none more than half the windows (0.20,
  0.36), and tones, not noise (0.98 and 1.00 of the windows' strongest note ten times their median's). Cost
  (86Box's cycles, glos pmc prof): the renderer 2,472,769 cycles a period for the OPL3 music (7.1 ms of 11.6 on
  the Pentium II 350: 61%), 1,487,127 for the OPL2's (37%), as estimated above; the mixer's part ~14,600. No
  write was early (the queue of 512 never filled; likely because Apogee's driver reads the port 33 times about
  each write, each read trapped, so even its bursts, its reset and a song's start, come slowly).
- **A program's turn handed back** (`softfm_hand_back`, at a session's end and a machine's): the first game run
  had the system VM's AdLib music made and never heard (the renderer awake throughout, the recording silent). The
  killed Sound Blaster run had left the chip an OPL3's, NEW set, and the next program, an OPL2's, writes C0h
  without OPL3's left and right bits: with NEW set, such a channel is heard on neither side. A real OPL3 would
  stay so too (a game killed, or one that leaves without its shutdown); a program given the soft chip now gets it
  as a PC's start leaves it: what was left sounding keyed off in both sets, the rhythm off, four operators off,
  then NEW clear, queued after the program's own writes, its timers stopped. The real chip lent to a machine is
  still only keyed off (not this plan's). softfm_test: an OPL2 note after an OPL3 program's turn, peak 0 with its
  voices keyed off alone (as before), 8202 handed back; and in Loop A the system VM's AdLib music then heard.
- **Music wins: no direct mode where soft FM plays** (the owner, 2026-12-11, AskUserQuestion, "Music wins"). In direct
  mode a program has the PC's ports, and with no FM chip there its AdLib music is silent; the Apogee games that GLOS
  gives direct mode (their POPF at IOPL 0) are the ones with FM music. So where soft FM plays (no FM chip, soft FM on:
  `midi_soft_on`), GLOS's own direct mode is given up and the program runs trapped, its music the soft chip's, its
  interrupts off for stretches (vif-stuck; its timing not yet measured against direct mode's). GLOS's own is told from
  the user's by its value: the watchdog's learning writes `direct = learned` (it wrote `1` until now), the Games
  library's `direct_defaults` writes `direct = library` (gamedb's direct games: Duke Nukem 3D, Shadow Warrior, Rise of
  the Triad); `1` is the user's (by hand, or the Control Panel's or the Games library's Direct mode box).
  `session_direct_value` (session.c) decides for the shell's choice of a machine or the system VM (shsess.c's
  machine_wanted, a batch's line) and for a session's direct mode (said at its start: the profile's flags
  BI_PROF_LEARNED and BI_PROF_LIBRARY): the user's 1 always; learned or library unless soft FM plays, `GLOS-SESSION
  direct skipped prog=... direct=learned|library: soft FM ...` once a boot for each program. `session_learn_direct`
  learns nothing where soft FM plays (`GLOS-SESSION direct-learn skipped: soft FM prog=...`, once), unless the user's
  own 0 or 1 is there (then as before). Where a real FM chip is, learned and library are direct mode exactly as 1 was.
  A learning from before this wrote `1`, which can't be told from the user's: it stays direct everywhere until the
  user changes it. The schema's choices are `0|1|learned|library`; the Control Panel still shows a check box (on for
  1, learned and library; Apply leaves GLOS's own word as it is unless the box is changed), and so does the Games
  library's page. Loop A: `fmgame` (above) with `direct = library` and no pin: the machine's line in a machine all the
  same, glos run's session not direct (begin line `profile=DUKE3D.EXE` without `direct=1`), nothing learned, GLOS.CFG
  still `library` after, the music heard in both; the dpmi suite's `vifdirect` (IFTEST) with an SB16's OPL3
  (`SSH_EXTRA="--sound sb16"`) and without a card learns `direct = learned` and starts it direct the next time, as
  before.

### SF4: the policy and the benches
- `[sound] soft_fm = auto|on|off`; auto: no FM chip and the CPU rating at or over a floor measured on the benches
  (the P3, p4cuda, athlon64; the 486 below it). `glos audio` and Device Manager say which.
- Silicon: a bench with an FM-less card (an ES1371 or AC'97/HDA board) plays a MIDI file and a DOS game's music.

## Not in this plan
- A wavetable (SoundFont) synthesiser for General MIDI: soft FM plays MIDI through fm.c's GENMIDI bank, as a real
  OPL3 does.
- OPL4's sample half, OPLL, ESFM's own mode.
