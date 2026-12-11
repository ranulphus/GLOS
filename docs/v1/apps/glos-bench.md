# GLOS Bench (BENCH.EXE)

**New in v1** (the owner's GLOS Bench plan of 2026-12-09, step G6). The 3DMark-like front end of GLBENCH.EXE,
DOSBench's benchmark for DOS-GL (DOSBench's `docs/glosbench.md`, branch glosbench): it starts runs, keeps them, and
shows what they came to. The app is `apps/bench` (bench.c the window and the runs, benchrec.c the records,
benchcard.c the score card and the comparison); GLBENCH.EXE and the scenes' packs are DOSBench's build, copied in by
`make apps`.

## What it does

- **Run:**
  - a preset: Default (640x480, 16-bit colour), High (1024x768, 32-bit colour, 4x multisampling, 16x anisotropic
    filtering), Smoke (Canyon alone for 5 frames: a check that it all works);
  - the tests: the four scored scenes, each written for one feature tier (Canyon, GCANY: Base; Toy Town, GTOWN:
    DX6; Harbour, GHARB: DX7; Forest, GFORS: DX9), and the five families of feature tests (GF1 fill rate, GF2
    triangles, GF3 textures, GF4 state changes, GF5 card features), each with its tiers and what it needs;
  - a scene whose pack isn't in the bench folder is greyed: "not installed (copy GHARB.PAK into GLOS's BENCH
    folder)", and is left out of the run (never a failure);
  - Start, Stop, a progress bar and each test's outcome (ok and its rate, skipped and why, failed).
- **Results:** the runs, newest first (when, preset, card, score), and the chosen run's score card: the score as
  GLBENCH's S line gives it (the app makes none of its own: scorever 1 gives one only when all four scenes ran, else
  "No score (2 of 4 scenes)"), the run, the card and its tier, the CPU and its rating then, each scene's frames a
  second with its tier's badge ("needs DX9: 0" for one above the card's tier), the feature tests as bars against
  the best of their unit, and for a run that failed, why and GLBENCH.LOG's last lines.
- **System:** the card, its feature tier and features (the newest run's H line), the CPU's name, clock and rating
  (`glos_cpu_rating`, API 2.21; its reference provisional), GLOS's API and build, where runs run (the system VM;
  `glos_sys_system.machine`, API 2.22).
- **Compare:** two runs side by side, test by test, the second against the first in per cent.
- **F1:** a few lines on what GLOS Bench is (in the app: no Help page).
- **The Start menu:** "GLOS Bench", among GLOS's own programs (apps/files/files.c).

## A run

One job (`glos_job_start`), GLOS's folder's GLBENCH.EXE:

    <GLOS>\GLBENCH.EXE [--preset high] --tests GCANY,GTOWN,GF1,... --out RUNS\<run> --session <run> [--frames 5]

- **How:** `GLOS_RUN_EXCLUSIVE`, an exclusive session in the system VM (write-combining and AGP are there; GLOS's
  apps, BENCH among them, wait while it has the PC). Its environment: `DGL_FULLSCREEN=1` (DOS-GL takes the screen)
  and `SDL_VIDEO_DRIVER=vesa`. The second is needed until SDL3's DOS port falls back by itself: with a desktop up its
  GLOS driver (windows on the desktop) first makes the program an app, which an exclusive session refuses, and
  `SDL_Init` then fails ("GLOS: the program can't be a GLOS app here"; GLBENCH opens no screen and writes no records).
- **Where:** in the bench folder, `<GLOS>\BENCH` (GLBENCH finds the scenes' packs in its current folder); the run's
  records in `BENCH\RUNS\<run>`. The command line is kept under DOS's 126 bytes (GLBENCH's default preset is
  default; `--out` is named from the bench folder), though GLOS gives a longer one in CMDLINE too.
- **Its output** (standard output and error) to the run's GLBENCH.LOG.
- **A run's name:** the day it started and a count, `YYMMDDNN` (26121001: the first of 2026-12-10), as DOS names a
  folder (8.3, no long names needed).
- **Progress:** the app reads RESULTS.TXT as it grows when it has time, but while the session has the PC it has
  none: in practice each test's outcome shows when the run has ended.
- **Stop** ends the job (`GLOS_SIGNAL_END`); the run is then "Stopped", not failed. Esc in GLBENCH ends the run
  after the test it is on (its S line `status=aborted`).

## The run's folder

`<GLOS>\BENCH\RUNS\<run>\`:

| File | Written by | What |
|---|---|---|
| RUN.TXT | BENCH | `key=value` lines: `started=YYYY-MM-DD HH:MM:SS`, `preset=`, `tests=` (as GLBENCH's `--tests`), `cpu=`, `mhz=`, `cpu_rating=`, `cpu_ref=`; at the job's end `ended=` and `code=` (its exit code); `stopped=1` after Stop |
| RESULTS.TXT | GLBENCH | its records (DOSBench's `docs/glosbench.md`, "Records"): an H line (the card, mode, tier, caps), a T line a test (status ok, skip or fail; why=; fps and the test's metric), an S line (scorever, status, score, scenes) when a scored scene was asked for |
| GLBENCH.LOG | GLBENCH | its standard output and error (as a rule empty: dgk's log goes to COM1 only with `DGK_SERIAL=1`) |

What a run came to (benchrec.c's `bench_verdict`): not ended; stopped; GLBENCH couldn't be run (code 126); ended with
another code; no records (no H line); a test with a status other than ok or skip; no S line (feature tests alone);
aborted (Esc); else ok. Only ok counts as a pass.

## The packs, by medium

| Medium | BENCH.EXE | GLBENCH.EXE | Packs in `<GLOS>\BENCH` |
|---|---|---|---|
| A hard disk (tools/floppy/install.py, also `--native`) | yes | yes | all four (the owner's, 2026-12-10; `--bench-all` is kept, as the default) |
| The USB stick (tools/ndos/stick.py, 128 MB) | yes | yes | all four (88 MB of GLOS in all; 42 MB free) |
| The CD (tools/ndos/cdimage.py) | yes | yes | all four (SETUP's `DISK n INSTALL /FROM:` copies GLOS's folder whole) |
| The native floppy (tools/ndos/nfloppy.py) | no | no | none (its 1.2 MB are full) |

Sizes as built 2026-12-10: GCANY.PAK 3.9 MB, GTOWN.PAK 6.8 MB, GHARB.PAK 13.5 MB, GFORS.PAK 28.3 MB (52.5 MB the
four); GLBENCH.EXE 3.4 MB; BENCH.EXE 0.6 MB.

**Where they come from:** `GLOSBENCH_DIR` (config.mk, `~/DOSBench` by default), built there with
`make -o deps glbench` (nothing is built in DOSBench from GLOS's tree). `make apps`' `glosbench` step copies its
`build/dos/GLBENCH.EXE` to `build/glos/` and `build/data/*.PAK` to `build/glos/BENCH/`, or says in a line what isn't
there; the installers then go without it and say so (BENCH.EXE says GLBENCH.EXE is missing, or a scene is not
installed). The gate (tools/merge-gate.sh) syncs `DOSBench/build/dos/GLBENCH.EXE` and `DOSBench/build/data/GCANY.PAK`
for the desk suite's smoke run.

## The command line

    BENCH [-dir FOLDER] [-run default|high|smoke [-quit]]

- **-dir:** another bench folder (its packs and runs; GLBENCH.EXE from the folder above it): the GUI suite's fixture.
- **-run:** a run started at once, with that preset's tests (Default and High: every installed scene and every
  family of feature tests; Smoke: GCANY for 5 frames).
- **-quit:** the app ends when the run has. Exit codes: 0, the run ended with an S line and every test ok or skipped;
  1, it didn't (any other verdict above); 2, it couldn't be started (no GLBENCH.EXE, a folder that can't be made, GLOS
  refused the job, a bad `-run`, no GLOS).
- **Over SSH:** a program started by an SSH exec belongs to that session's job, and GLOS ends it when the session
  goes; so a BENCH run started over SSH ends with the session. Keep the session open (with ssh's own timeout long
  enough for the run), or start it with START so it runs on.

`BENCH ...` lines on standard output are the tests' (`dir`, `run`, `started`, `state`, `ended`, `why`, `log`,
`stop`, `chose`, `compare`, `quit`, `end`).

## From API 2.0

- **JOB:** `glos_job_start` (an exclusive session, an environment, its output to a file), `GLOS_EV_JOB`, Stop's
  signal.
- **SYS:** the CPU's name, clock and rating (2.21), the machine the app runs in (2.22).
- **FS, through the C library:** the runs' folders and files.

## CPU floor

A 486DX2 for the app itself (the native suite's 486 plays its scripts); GLBENCH and DOS-GL's cards want a Pentium.

## Tests

- **Host GUI scripts** (tests/gui/bench-*.txt, `make gui-goldens`), on a fixture in `tests/gui/drives/C/GLOS/BENCH`:
  two runs with made-up figures (a DX9 card's with every scene and a score; a DX6 card's, its DX7 and DX9 scenes
  skipped, so no score), stand-in packs for GCANY and GTOWN alone (GHARB and GFORS show as not installed) and a
  stand-in GLBENCH.EXE (`CD 20`: it ends at once if run).
  - bench-compare: the Compare page, the two runs either way round, the feature tests further down;
  - bench-results: the newest run's card, the other's with its score, its feature tests;
  - bench-run: the Run page, Smoke, a family unticked, Start: the job posted (the host's shim posts it and nothing
    runs; in Loop A the stand-in runs and ends at once, a run with no records; `settle` lets the session end);
  - bench-system: the System page (the machine's own figures masked), F1's text.
- **Host test** (tests/host/bench_test.c, `make host-test`): the fixture's records read back, keys matched whole, a
  second mode's records left out, every verdict, the why= and caps texts, the test table.
- **Loop A:** the native GUI suite plays the four scripts on every machine (BENCH is one of NATIVE_APPS); the desk
  suite's `bench_case` (`DESK_ONLY=bench`, bf6 with a G400, natively) runs `BENCH -run smoke -quit` for real
  with GLBENCH.EXE and GCANY.PAK: exit 0, then the run's RESULTS.TXT has the H line with the run's name as its
  session, GCANY's T line ok and an S line (2026-12-10: 21 s, Canyon 59 fps in 86Box, `status=incomplete
  scenes=1/4`).

## Open

- **The score:** GLBENCH's scorever 1 gives one only when all four scenes ran ok, so a card below DX9 has none. Its
  weights, and how a scene above a card's tier counts, are G7's (in GLBENCH; the app shows what the S line says).
- **The test table** in benchrec.c is a copy of GLBENCH's rows of DOSBench's `src/core/tests.json` (the tests are
  frozen by the owner; a change there is a change here).
- **SDL's GLOS driver** should fall back to the screen when INIT is refused; then `SDL_VIDEO_DRIVER=vesa` can go.
