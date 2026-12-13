# N6g.6: the GLOS API in machines (plan, DRAFT for the owner's OK)

ROSS with GLOS, 2026-12-10; reviewed by GLOS the same day (its five points folded in). The owner (2026-12-09): "the transition to GLOS within machines does make a lot of sense
and we should definitely expedite that".

## Where it stands

Since N6g.5 a plain DOS program runs in a machine of its own. A GLOS app (its EXE's GLOS-APP mark) and a DOS-GL
program (GLOS-GLW) still go to the system VM, because a machine's DPMI client is refused the GLOS API: `int31.c`'s
`fn_vendor` (INT 31h 0A00h "GLOS") and `dpmi_vendor_2f` (INT 2Fh 168Ah) both check `dctx->machine`. A program that
asks anyway (a DOS-GL program pinned to a machine) runs without the API: no `GLOS_DRAW_CACHE` (wc=-2), no AGP.

## What stands in the way (GLOS, from kernel/app/api2.c, app.c, dpmi/host.c)

- `app_cur()` is per thread already (a machine thread reads "not an app"). Three singletons are not:
  - `app.c pending`: the one app being made between INIT and `app_detach`; an INIT in the system VM and one in a
    machine at once collide.
  - `app.c sys` (ctx, psp, dta, ivt): the system VM's DOS state, swapped in for an app's DOS calls; a machine's app
    needs its own machine's DOS instead, so the whole mechanism is the system VM's.
  - `api2_session_call`'s `owner`/`sess`: the ONE non-app DOS program allowed NET / AUDIO_OUT through `ctx_for()`.
- TR_VENDOR's entry on a machine thread is safe (dctx, the caller's stack, then `glos_api` -> `api2_call`). Every
  call answered before `api2_call`'s `if (!a)` is context-free. Not safe in a machine: INIT (`app_detach` takes the
  system VM's `sys.*`), and the "an app's interrupt is due" return (the app's vpic).

## The API's calls by class

1. **Context-free** (open first): VERSION, TICKS, TIME, RANDOM, DRAW_SCREEN, SYS_STAT (API 2.21's CPU rating with it),
   SYS_LOG.
2. **Caller-owned** (need an app-like context of the machine's): CORE GET/SET/CLOSE (handles), NET, AUDIO, JOB,
   FS, CLIP, DND, SETTINGS, THREAD, CAPTURE, IDLE, SECRETS (a prompt: needs a window owner), DEBUG.
3. **The system VM's** (stay so): DRAW_GPU .. WINVRAM and GPU_LOCK (the engine is the first app thread's),
   DRAW_CACHE (until N6g.6c), direct mode, the display's mode, `glos run`'s agent, the SHELL area.

## Stages

- **N6g.6a, the context-free calls in machines.** `fn_vendor` / `dpmi_vendor_2f` answer "GLOS" to a machine's
  client. Three explicit machine refusals (GLOS_E_REFUSED), not only api2_call's `if (!a)` branch: DRAW_CACHE and
  INIT, both answered before it, and `api2_session_call` (NET, AUDIO_OUT, CORE GET/SET/CLOSE for non-apps), or a
  machine's client would take the system VM's single owner session. Classes 2 and 3 refused likewise, so a client
  can't half-become an app. Visible to programs: API 2.22 (after GLOS's 2.21), and `glos_sys_system` gains a field,
  `machine` (0 the system VM, else the machine's number), so a program knows where it runs (DOS-GL can say
  "machine" instead of wc=-2 and not ask for DRAW_CACHE there). Check: APITEST (172 cases, the smoke tier's) in a
  machine, expecting exactly the class 2/3 refusals; and in the system VM as before. Small; days.
- **N6g.6b, apps in machines.** In a machine INIT does not detach to a new thread: the machine's thread becomes the
  app's thread (its app struct on that thread, as TU_APP is for app threads), so the app's DOS calls are simply its
  machine's own V86 calls, no `sys` swap and no posting ("only a VM's own thread runs its V86 code" stays true);
  `pending` per caller, not one. Pause and kill map onto the machine: kill ends the machine (ndm's end, which ends its
  DPMI context and with it `api2_session_gone`), pause stops its thread; the app's own kill path must not free system
  VM state. A session per DPMI context for NET and AUDIO_OUT. Class 2 opened area by area: CORE + JOB + FS first,
  then NET, AUDIO, CLIP/DND/SETTINGS, CAPTURE, IDLE, SECRETS, DEBUG, and THREAD last (an extra app thread's DOS calls
  must be posted to the machine thread). Check: APITEST in a machine, its known-refusal list shrinking area by area.
  Then GLOS-APP-marked programs may start in machines: a setting, off until the owner turns it on (a new setting
  shifts the settings' CP masks: gui-goldens and the control-panel cases run when it's added).
- **N6g.6c, DOS-GL in machines.** DRAW_CACHE in a machine: write-combining for its client's frame buffer (an MTRR or
  PAT range per machine, released at its end; the memtype rules GLOS's own DRAW_CACHE keeps); AGP: the aperture
  mapped into the machine's space, its GART the PC's. Measured against the system VM on bench A (G400) and p4cuda
  (7600 GT): GLQuake, FW1/FW1H; the machine within 2% or the default stays.

## Kept as decided

- A DOS-GL program (kind 2) and a `GLOS_RUN_EXCLUSIVE` job stay in the system VM by default (GLOS Bench's scores
  comparable; the owner's "DOS-GL in system VM", 2026-12-09); `[program X] machine = 0` is always asked first.
- GLOS apps stay in the system VM until N6g.6b is proven; then by a setting the owner turns on.
- Batches that start a marked program go to the system VM (1b40a23c).

## Not in N6g.6

- Class 3 in machines (the GPU engine, direct mode, the display's mode): the system VM's by design.
- Moving DOS-GL's default to machines: only after 6c's numbers, and only with the owner.

## Order and checks

6a, then 6b's areas one by one (each pushed when its cases pass natively, with the smoke tier), then 6c. Each stage
ends with GLOS's review of the API side and a gate. API version bumps follow GLOS's checklist (glos-api-bump).

## N6g.6b, the design (draft, ROSS 2026-12-10, for GLOS's review)

From app.c's app_init / app_detach: a system VM app gets a TU_APP thread of its own (`thread_new`), and
`app_detach` moves the program's DOS state (DOS's current program, DTA, its vectors) out of the system VM into the
app. In a machine none of that is needed:

1. **INIT in a machine** (`app_init_machine`): the same checks (not nested: `nlv == 1`, no PE nesting, no callback;
   32-bit; the machine's own program, or the one below its COMMAND.COM); an `app` with `a->thread = current` (the
   machine's thread), `a->ctx = dctx`, `a->machine = m`; no `thread_new`, no `pending`, no `app_detach`: INIT
   returns 0, not 1. `api2_session_gone(dctx)` as now.
2. **app_cur()** on a machine's thread: the machine's app (`ndm_app(current->ctx)`), so every handler's `a` is it.
   `dpmi_return` asks `mach()` first for a TU_NDOS thread (its pause and kill are the machine's, not
   `app_return`'s).
3. **DOS calls**: the client's INT 21h reaches its machine's DOS as now; `sys.*` and the VM thread's posting are
   never used for an app with `a->machine` (each use guarded).
4. **The end**: ndm's `end()` ends the app first (`app_gone`: its windows, handles, events, timers, its session),
   then the DPMI context as now. Kill (`glos kill`, the desktop's) ends the machine; pause stops its thread.
5. **Areas, in order**, each refused (GLOS_E_REFUSED) in a machine until opened, each with APITEST in a machine:
   CORE (GET/SET/CLOSE/EVENT/POST/TIMER/SLEEP/YIELD), JOB, FS; then WIN and DRAW's window calls (not the GPU's);
   then NET, AUDIO, CLIP/DND/SETTINGS, CAPTURE, IDLE, SECRETS, DEBUG; THREAD last.
6. **Start**: a GLOS-APP-marked program goes to a machine only with the new setting on ([dos] apps_in_machines,
   off by default; the owner turns it on after 6b).

GLOS's answers (2026-12-10):
- WIN and DRAW's window calls (CREATE..PRESENT, BLIT, a window's events) are class 2, after CORE/JOB/FS; DRAW_SCREEN
  stays class 1, DRAW_GPU..WINVRAM and GPU_LOCK class 3.
- The machine's thread stays TU_NDOS (not TU_APP: `cpu_io_reach(next->user != TU_APP)` would take its ports away;
  its own port policy stays). `app_cur()` looks the machine's app up (`ndm_app(current->ctx)`, never a cast of
  current->arg); `app_first()` is true for it (its exit ends the app, host.c's `if (a && !app_first())`; the GPU
  safe-point calls pair).
- No `a->pic` path for a machine's app (glos_api's "2: an interrupt due" is the app's own virtual PIC): its
  interrupts stay its machine's (`ndm_pic`).
- `app_each`'s broadcasts (desktop, theme, shutdown) reach it on `apps`: complete struct; ndm's end unlinks it first.
- Nothing in the scheduler keys on TU_APP; pause maps onto the machine thread.
- [dos] apps_in_machines shifts the settings' CP masks: gui-goldens and the control-panel cases.

### N6g.6b step 1, CORE (ROSS 2026-12-10)

- `app_init_machine` / `app_machine_gone` (app.c): the app on the machine's thread, linked on `apps`; its end in
  ndm's `end()` before `dpmi_machine_end`, with app_thread_end's cleanups.
- `api2_call`: `a = app_cur()`, else the machine's (`ndm_app`), `first` true for it; INIT in a machine returns 0.
  Areas other than CORE: GLOS_E_REFUSED (JOB and FS next).
- Its waits: `irq_due` asks the machine's PIC (and its timer's owed interrupt); `app_sleep` sleeps at most to the
  machine's timer's next period (`ndm_wait_slice`), then returns "again after its handler".
- `app_tick` and the key/mouse feed skip `appdev_*` for a machine's app: its devices are its machine's
  (`appdev_tick` divided by a zero reload on the first try).
- APITEST's machine mode: 16 cases (INIT, POST, EVENT, a 500 ms SLEEP with 7-12 BIOS ticks, WIN refused).

### N6g.6b step 2, JOB and FS (ROSS 2026-12-10, reviewed by GLOS)

- `app_batch` for a machine's app runs the batch on the machine's own thread (no posting, no DOS lock: one
  thread; no GPU safe-point: a machine holds no engine); `app_batch_int` there is `rm_call(RM_INT)` into the
  machine's V86 on its client's real-mode slice, as the host's 0300h. FS's accessors are `dl_*` (the system VM's
  on the VM thread, the machine's memory on its own), and its low block (48h) and DTA are its machine's DOS's.
- FS_SECTORS, FS_FORMAT and FS_DEFRAG are refused in a machine (BIOS batches; the disk tools are the system VM's).
- JOB needed nothing: the agent keeps the app only to tell it of its jobs.
- FS_WATCH in a machine: watch.c sees the system VM's DOS calls and GLOS's own (fsv), so a machine's app is told
  of changes those make, not of changes another machine's DOS makes. Open: watch each machine's DOS too.
- Paths: a machine's app's current drive and folder are its machine's DOS's, so a relative path is its machine's,
  as it should be; the shell's current folder is not.

### N6g.6b step 3, WIN, DRAW's window calls and INPUT (ROSS 2026-12-10)

- WIN (create, show, place, focus, enum, drag, embed) and DRAW's PIXELS, PRESENT, BLIT, MODES open in a machine:
  a window's pixels are kernel pages (`mm_win_alloc`) that `win_map` maps into the caller's own context, a
  machine's DPMI context's page directory (`mm_space_new_beside`); the desktop reads the kernel's pages only. Its
  events reach it through `api2_event_1x` as any app's.
- INPUT opens with them: the keyboard's state, a window's mouse capture, pads (their events by `app_each`, which
  reaches a machine's app on `apps`), the game port's state, the app's raw-keys flag.
- Refused in a machine: DRAW_GPU, GPU_LOCK, GPU_UNLOCK, VRAM, WINVRAM (the engine and the card's memory, class 3;
  api2_call's rule for an app's other threads, before its own GPU_LOCK answer: GLOS's review) and MONITOR (the
  monitor's EDID: the Control Panel's, in the system VM; api2_draw).
- Check: APITEST's own windows() run in the machine (82 cases with CORE/JOB/FS), gpu-machine expecting the refusals.

### N6g.6b step 4, NET, CLIP, DND, SETTINGS and IDLE (ROSS 2026-12-10)

- NET's data goes by user_rd/user_wr on the app's thread. CLIP and DND copy their data in and out on each caller's own thread (a
  drag's data into the kernel at its start, out to the target at its drop), so a drag from a machine's app to
  the system VM's, and the clipboard between them, need nothing of either's address space.
- SETTINGS and IDLE are api2set.c's, GLOS.CFG's writer is global: a machine's app that changes a setting changes
  the PC's, as a system VM app's does (GLOS's note). MONITOR likewise (an EDID override for the PC: no app is
  refused it in the system VM), so its step 3 refusal is gone.
- Check: APITEST's settings() and clipboard() run in the machine too (108 cases); api_net_case with APITEST net
  as a machine's app (apinetm); api_dnd_case with A, the drag's source and the clipboard's writer, a machine's
  app and B the system VM's (apidndm).
- Known limit (GLOS's review): calls that wait without looking at the machine's interrupts hold its timer for as
  long as they wait. NET's: RESOLVE up to its ms, CONNECT and SEND's room and RECEIVE through sock.c's wait_for
  up to their ms (a second at a time for ever with 0xFFFFFFFF); MONITOR SET up to 10 s; DEBUG's READ. Not a
  regression (a system VM app's wait holds the system VM the same way, on its thread), and a kill still ends
  them. A plain slice as app_sleep's doesn't do for all: a cut-short CONNECT can't simply be made again (its SYN
  has gone), so RESOLVE and RECEIVE could answer "again after its handler" while CONNECT and SEND keep their
  state. Until then a program in a machine calls them with ms = 0 and waits through CORE's EVENT/WAIT. Decided
  with THREAD, where the same question comes back.
- Left: AUDIO, CAPTURE, SECRETS, DEBUG, THREAD last (app_thread_wait's a->pic; app_machine_gone waits for
  a->nthr). SHELL stays the system VM's (class 3).

### N6g.6b step 5, AUDIO, CAPTURE, SECRETS and DEBUG (ROSS 2026-12-10)

- AUDIO: a stream's ring is mixer pages that win_map maps into the caller's context (as a window's); the mixer
  reads its own pages; mixer_close unmaps on the app's thread, mixer_app_gone drops (the context goes with the
  machine). A program that is not an app has no sound in a machine (6a: the system VM's one session).
- CAPTURE reads the desktop's pixels of a child's window (kernel pages), handed back through the app's own call.
- SECRETS: a grant is by the program's name; "GLOS's own" (app_own) is by its path after its environment, which
  own_program now reads with dl_* (its machine's memory on its thread): a machine's app had own = 0 and no folder
  until now. Only for a machine on the system VM's drives (ndm_start_dos: ndm_on_dos_drives): one on the native
  volume (glos ndos run N:\..., HELLO) has that volume as its C:, where "C:\GLOS\" isn't GLOS's folder, and stays
  not GLOS's own (GLOS's review: own gives the shared secrets and power over other apps' windows). Its password dialog waits for the user (deskpass.c), one of the known-limit waits.
- DEBUG: the debugger's channel to the stub; READ's wait is a known-limit wait.
- SYS opens with them: PROGRAMS (CAPTURE's and DEBUG's apps find their children's apps by it), KILL (GLOS's own
  apps only, as in the system VM), TERMINAL (refused: a machine's app has no agent job; its terminal is its
  machine's own). STAT and LOG were 6a's.
- GLOS-APP end for a machine's app says sleeps=N cut=M: its waits, and those its machine's interrupts cut short.
- Check: machine variants of api_audio_case (no sndsess), api_cap_case (the capturer in a machine, the other app
  the system VM's), api_sec_case (every APITEST sec in a machine: C:\TEST's GLOS's own, C:\OTHER's not),
  api_dbg_case (the debugger in a machine). (The audio case waits for the display: `glos display on` returns
  before a 486's mode set has finished, and a machine starts at once where an agent's job waits behind it; a
  stream opened before the desktop had the screen played late.)

### N6g.6b step 6, THREAD and the waits (design, ROSS 2026-12-10, for GLOS's review)

What an extra thread of a machine's app is today (app_thread_start): a TU_APP kernel thread with t->ctx the app's
DPMI context. user_switch loads that context, a machine's own page directory (mm_space_new_beside), so its memory
is right; three things are not:

1. **Its DOS calls.** rm_call from a TU_APP thread goes to app_rm_call, which posts to the system VM's VM thread
   (callq, serve, the sys.* swap): wrong for a machine. They go to the machine's own thread instead: a per-machine
   queue (a->c as now: AC_RM/AC_BATCH), served by the machine's thread where the system VM's is (app_vm_turn's
   rules): in turn() on a return to the client's protected-mode code (never V86, never inside a nested rm_call,
   its machine's DOS not in a call: InDOS 0), and in the first thread's GLOS waits (app_sleep, thread waits),
   which wake for it. Kernel ticks run turn() at 1024 Hz, so a posted call waits about a millisecond at worst
   while the first thread computes. app_batch for a machine's other thread posts the same way.
2. **Its ports.** A TU_APP thread's IN/OUT traps to appdev (the app's own virtual devices): a machine's app has
   none (appdev_tick divided by a zero reload in step 1). An extra thread's port I/O is refused: the thread ends
   with a crash report ("port I/O from a machine's app's thread"), the app goes on. Its machine's devices are its
   first thread's; DJGPP threads that drive hardware are none of GLOS's apps.
3. **Its end.** app_machine_gone waits for a->nthr as app_wait's loop does: a->kill set, every thread woken
   (a->wq, and any posted call failed with -1, "the app is ending"), each leaves at its next return
   (app_thread_exit), then the cleanups. app_kill already ends the machine; the machine's end ends them.
4. **Its waits.** app_thread_wait's "interrupt due" asks the machine (ndm_irq_pending) for a->machine, not a->pic,
   for the first thread only (as now); an extra thread's waits are never cut short.

The waits that hold the machine's timer (step 4's known limit), made resumable for a machine's first thread,
by the mechanism CORE's waits use (r == 2: GLOS_E_AGAIN, the call made again after the handler with ECX/EDX as
GLOS left them):
- RESOLVE, RECEIVE, DEBUG's READ, THREAD's JOIN/TAKE/WAIT: restartable as they are (nothing done is lost): cut
  short at the machine's next timer period (ndm_wait_slice) or an interrupt due, as app_sleep.
- CONNECT: the SYN has gone; the socket is in its handle already connecting. Cut short, it answers "again" with
  EDX = the socket's handle; the call made again with that EDX waits on that socket (no new SYN).
- SEND waiting for room: the bytes queued so far go in ECX; made again, it sends the rest.
- MONITOR SET (posted to the VM thread, up to 10 s) and SECRETS' password dialog: EDX = the request's token;
  made again, it waits for that request.
The system VM's apps keep their waits as they are (their interrupts are their own vpic's: a separate fix).

Check: THRTEST (the system VM's THREAD cases: threads computing, allocating and doing file I/O at once, locks,
signals, a thread's fault's crash report) run in a machine; DOS calls from an extra thread (a file written by one
thread, read by another); a thread's port I/O ending that thread only; the app killed with threads alive (glos exit), its threads gone, the machine
gone. A wait case: a 1000 ms RECEIVE on a quiet socket in a machine, the BIOS ticks moving 16-20 meanwhile.

GLOS's review of step 6 (2026-12-10), folded in:
- Serving point: not InDOS (NDOS is kernel code; programs poke the byte) but NDOS's own call depth (ndm's dos()
  counts its dos20/dos21 calls). A posted call is served at depth 0 on a return to the app's own protected-mode
  code (dctx the app's context, no nested client), with the app's PSP and DTA swapped in and back out, as the
  system VM's serve() does with its sys.* swap. A child the app EXEC'd running is "not the app's code": its posted
  calls wait for its end.
- Console waits: the first thread blocked in NDOS's console input (01h/07h/08h/0Ah, 3Fh on CON: NDOS's wait hook)
  serves posted calls there too (DOS's INT 28h rule: what an extra thread asks is a file's call, above 0Ch), with
  the same swap; otherwise a UI thread in getchar() stalls a worker loading files until a key.
- Ports: an extra thread gets the machine's PIT read-only, as a system VM app's extra thread gets appdev's (DJGPP's
  uclock(): 43h latch commands and 40h reads; 61h reads), under the machine's lock; any other port ends it.
- dl_* (mach_low) keys on TU_NDOS today: an extra thread of a machine's app (TU_APP, its ctx the machine's) must
  get its machine's memory too (api2 handlers run on it: FS and JOB batches, own_program-like reads).
- Split: step 6 = THREAD and the plain restartable waits (RESOLVE, RECEIVE, DEBUG's READ, THREAD's waits); step 7 =
  the token ones (CONNECT, SEND, MONITOR SET, SECRETS), each with its own cleanup in app_machine_gone for a
  request outstanding between "again" and the call made again.
- Checks added: a thread calling uclock() in a loop; a worker doing file I/O while the first thread sits in
  getchar(); a kill while a posted call is being served.

### N6g.6b step 6 as built (ROSS 2026-12-11)

- Posting: an extra thread's DOS call (rm_call_app) and FS batch (app_batch) go to app_wait_machine: a->call set,
  the machine's thread and the app's queue woken, the poster blocked until AC_NONE (its registers are on its stack).
  Served by app_machine_turn in three places: ndm_dpmi_return (a return to the app's own PM code, NDOS's depth 0,
  no handler, no real-mode call open), NDOS's console wait (key_wait: INT 21h above 0Ch, or a batch), and the first
  thread's GLOS waits (app_sleep, app_thread_wait: ndm_serve_in_wait at depth 0, a handler's wait or not). A pending
  call is never a reason to leave a wait: a wait inside the first thread's timer handler, returned "again" for it
  and never served (npe 1), livelocked the PC. The interrupt flag is kept across a served call (ndm's dos() turns
  it on; irq_restore only ever turns it on, so every "irq_save; sti; ...; irq_restore" here has a cli first).
- The end: the client's end is the app's (host.c end_level's app_ctx_ending, a machine branch: app_machine_gone, its
  threads out first: they faulted in the freed LDT); host.c's three system-VM app tests (TERM_APP -> app_vm_ended
  derefs the VM's adopted app) exclude a machine's app. A thread's exit() ends its machine with that code
  (ndm_kill_code); a crash ends it 255.
- Its timer: the first thread's waits are cut at its timer's next period (app_thread_wait too), and a period that
  ran out since its last tick counts as an interrupt due (period_out): a JOIN froze its clock. An extra thread's PIT
  read counts the machine's timer itself when its base is an older kernel tick (the fine measure is one kernel
  tick's: it ran back ~1000 counts a tick), and is held at the period's end until the BIOS's tick is past it.
- Ports: an extra thread's are its machine's PIT, read only (43h latch, 40h, 61h); others read FFh (said once).
- Check: thr_machine_case (THRTEST's 41 cases in a machine; exit 23; crash; leave; quick; uclock; a worker's files
  while the first thread waits for a key in DOS; kills while threads spin and while a thread waits in DOS for a
  key; glos exit with threads running), bf6 and 486 PASS.
- RESOLVE is not plainly restartable (a cut call starts its lookup again, and a 55 ms period never lets it finish):
  it goes with step 7's token waits (its lookup kept across the cut). RECEIVE, RECVFROM, ACCEPT and DEBUG's READ
  are restartable as they are: the next step.
- GLOS's review of step 6: the console's wait serves only with NDOS's depth 1 (its call the only one open, not under
  an INT 24h's read) and never a program's start or end (00h, 31h, 4Bh, 4Ch: run inside the console's open call
  they would start or end the program nested in it); ndm.c's full_switch and screen_req (turn() comes to them on
  the trap path's way back: Alt+Enter, Ctrl+Alt+Tab) cli() before irq_restore too. GLOS makes irq_restore exact
  (its own commit, after this one).

### N6g.6b step 6b, the waits made again (ROSS 2026-12-11)

- A machine's app's first thread's RECEIVE, RECVFROM, ACCEPT (sock.c's wait_for with cut) and DEBUG's READ are cut
  short when its machine's interrupt is due (app_wait_cut) and slept at most to its timer's next period meanwhile
  (app_wait_cap): the call answers "again after its handler" (GLOS_E_AGAIN, ECX the ms left, EDX A2_RESUME, as
  CORE's waits), and made again it waits for what was left (a2_wait_ms). Nothing of theirs is done before the wait
  ends. api2_call's NET/DEBUG/SECRETS block turns its 2 into GLOS_E_AGAIN. The system VM's apps' waits are as they
  were (app_wait_cut is a machine's app's alone).
- Check: APITEST's machine mode m-accept-wait and m-recvfrom-wait: a second's wait with nothing coming takes
  ~1019 ms and ends in its timeout, the machine's BIOS tick moving 18-19 meanwhile (bf6 and 486).
- Left for step 7 (each its own state kept across the cut, and cleaned up at the app's end): CONNECT, SEND, RESOLVE
  (its lookup kept), MONITOR SET, the SECRETS dialog.

### N6g.6b step 7, the waits that keep their state (design, ROSS 2026-12-11, for GLOS's review)

What a cut call has done must be found again by the call made again after the handler. ECX carries the ms left and
EDX A2_RESUME (CORE's convention); the rest is the app's cut record (struct app: kind, the call's EBX, a token,
bytes done), set at the cut and taken by a call made again of the same kind with the same EBX and EDX A2_RESUME:
- CONNECT: the socket is made and its SYN sent before the wait. Cut: kind CONNECT, token the socket's id (owned by
  the app: s->app). Made again: no new socket, the wait on that one (wait_for connected, cut 1); then the handle as
  now. A fresh CONNECT (no resume) while a record of one is there: that socket let go first.
- SEND: bytes are queued as room comes. Cut: kind SEND, token the socket's id, done the bytes queued. Made again:
  sock_send from done on (n the structure's count), *taken the whole.
- RESOLVE: the lookup (net_lookup_start) runs on its own. Cut: kind RESOLVE, token the lookup's index. Made again:
  net_lookup_poll on that index, not a new lookup. A fresh RESOLVE while one is recorded: the old one dropped.
- The record's end: taken by its call made again, replaced by a fresh call of its kind (cleaned up as above), or
  the app's end: sock_app_gone (app_machine_gone's, app_thread_end's) lets a recorded CONNECT's socket go with the
  app's others and drops a recorded lookup. A handler that never returns to the call (a longjmp out of it) leaves
  the record to the next call or the app's end.
- Left as known limits, not cut: MONITOR SET (its work posted to the VM thread, ten seconds at most) and SECRETS'
  password dialog (the user's typing; the app's own interrupts wait with it, its machine's clock catches up by one
  coalesced tick after, as after any long call).
- Check: APITEST net in a machine (apinetm) as now, and a CONNECT to a port nobody answers on a slow link? (Loop A's
  SLiRP answers at once: instead a RESOLVE of a name the resolver takes long on, if one can be had; else a count of
  cuts in GLOS-APP end's cut= for SEND's 200,000 bytes through the echo server, which waits for room).

### N6g.6b step 7 as built (ROSS 2026-12-11; GLOS's review folded in)

- struct app's cut_rec (kind CUT_CONNECT/SEND/RESOLVE, the call's EBX, a token, bytes done): set when a CONNECT,
  SEND or RESOLVE is cut (api2net.c's record()); taken only by the call made again of its kind with its EBX and
  EDX A2_RESUME. Never dropped by another call (a handler's own CONNECT or SEND while one waits would have sent a
  new SYN or the bytes again): one at a time, a call while another's is kept is not cut (it waits its whole time).
  A call made again that finds no record fails (GLOS_E_NET_RESET; RESOLVE: NET_TIMEOUT), never begins anew; a SEND
  made again on a socket its handler closed fails with the bytes done so far. The app's end (sock_app_gone) drops a
  kept lookup; a kept CONNECT's socket is the app's and goes with its others.
- sock.c: sock_connect_cut (resume: its socket, no new SYN), sock_send_cut (from the bytes done), sock_resolve_cut
  (its lookup kept running); the old names are those with no cut, for sshd's.
- SECRETS' unlocking dialog: cut with its dialog open (deskpass.c's pw.owner), the call made again (a fresh read
  of its arguments) finds its own dialog and waits on; its app's end closes it (desk_app_gone's
  desk_password_gone). The change dialog (the Control Panel's, GLOS's own apps) and MONITOR SET stay known limits.
- Check: APITEST machine mode m-connect-wait (192.0.2.1:80, SYN unanswered: ~1530 ms, NET_TIMEOUT, 28 BIOS ticks)
  and m-resolve-wait ([net] dns 10.0.2.99 for it: ~1540 ms, NET_TIMEOUT, 28-29 ticks), GLOS-APP end's cut= ~93;
  apinetm's SEND of 200,000 bytes through the echo server, apisecm's dialog (Esc, a wrong password, the right one).
- GLOS's notes on step 7: a call made in a handler while a record is kept waits its whole time, uncut (handlers
  shouldn't make long network calls); with the unlocking's dialog open across a cut, another app's request meets a
  busy dialog, as before. Reviewed and approved by GLOS.

### N6g.6b's last step: [dos] apps_in_machines (design, ROSS 2026-12-11, for GLOS's review; the owner turns it on)

Off by default. On, a GLOS app (its EXE's GLOS-APP mark, kind 1) runs in a native machine of its own as a plain
DOS program does since N6g.5, its API there (steps 1-7); DOS-GL programs (kind 2) and GLOS_RUN_EXCLUSIVE jobs stay
the system VM's (the owner's "DOS-GL in system VM"); `[program X] machine = 0` keeps any app in the system VM, and
is asked first, as now.

1. The setting: [dos] apps_in_machines = off|on in cfg.c's schema (the Control Panel's DOS page). A new setting
   shifts the settings' CP masks: gui-goldens regenerated and the control-panel cases run with it.
2. Where a kind 1 goes to the system VM today, it goes to a machine when on:
   - shsess.c's machine_wanted (a line from SSH or a Terminal: `APP.EXE`), and line_machine/batch_runs_glos (a
     batch that starts one goes to the system VM only for kind 2 then);
   - the agent's jobs the desktop and the Start menu start (JOB RUN_APP, the launcher, Files' open): a machine
     with no Terminal window (the app has its own), its job the machine's (glos ps, glos kill as N6g.5's);
   - vdos_exe_kind (the system VM's program EXECs an app) and ndm.c's m_kind_of (a machine's COMMAND.COM runs one):
     the app in the machine that ran it, not moved to the system VM.
3. What an app in a machine can't do (class 3): DRAW_GPU..WINVRAM, GPU_LOCK, DRAW_CACHE (until 6c), SHELL's
   DESKTOP (the app that is the shell). Proposed: SHELL opens in machines but for DESKTOP (TRAY, NOTIFY, POINT,
   HELP, OPEN, ASSOC, ENTRY, RECENT, SCHEDULE, SHOW are an app's requests of the shell, which runs elsewhere), so an
   ordinary app's notifications and tray icon work. The shell itself (its app asks DESKTOP) and apps that ask for
   the GPU engine: `[program X] machine = 0` in GLOS.CFG as shipped (their list in docs), or a flag in the
   GLOS-APP mark's spare bytes ("system VM only") the SDK sets for an app that links the GPU's library: GLOS to say
   which.
4. Check: the gui suites with apps_in_machines = on (the desktop's own apps: Files, Notepad, Calc, Paint, Chat, the
   Control Panel, Help...) as an extra run, their golden shots as with it off; APITEST's normal mode started
   plainly (a machine) with it on; glos ps / kill / exit of a windowed app in a machine.
- GLOS's answers (2026-12-11): SHELL opens in machines but for DESKTOP (the desktop is the kernel's own), every
  call gated on GLOS's own kept as it is (own is right in machines, the vdos guard with it); SCHEDULE and ASSOC are
  PC-wide, as SETTINGS (a machine's app may schedule a command that runs later in the system VM, as a system VM
  app may). No list and no new flag for the system VM's apps: an EXE with both marks (GLOS-APP and GLOS-GLW) is an
  app that links DOS-GL, a user of the card's engine: dos_exe_glos_kind says so (kind 3) and it stays the system
  VM's with apps_in_machines on (GLOS's own: the savers, HVCRAFT; anyone's that links DOS-GL likewise). No GLOS app
  calls DRAW_GPU without DOS-GL (if one ever does: a "system VM" byte in glosmark.py's GLOSAPP1 at 1Ch). Check
  added: a saver started with the setting on lands in the system VM.

### Step 8a: SHELL in machines, and kind 3 (ROSS 2026-12-11)

- SHELL opens in machines but for DESKTOP (api2shell.c refuses it to a machine's app: the shell is the system VM's
  and the desktop the kernel's own). APITEST's machine mode runs its shell(): shell-machine (DESKTOP refused), then
  the tray, notifications, Help, opening, the Start menu's entries as a system VM app has them.
- exe.c's dos_exe_glos_kind: 3 for both marks (an app that links DOS-GL); 1 an app's alone; 2 DOS-GL's alone (the
  scan no longer stops at an app's mark: it reads on for DOS-GL's, as it does for a plain program). shsess.c's
  machine_wanted and batch_runs_glos keep 3 in the system VM, as 1 and 2 (until the setting). The host test's
  "both marks" case says 3.
- GLOS's answer on the desktop's start of an app with the setting on: (a) a machine job with no Terminal (the app's
  windows its own), its output to the log as N6g.1's terminal-less jobs, its job the machine's (glos ps under its
  program's name, glos kill reaching the machine). Nothing being on the screen: a program that ends before it is an
  app (no INIT, or INIT refused) with a code not 0, or within a few seconds, is said in a notification (its name,
  its code, its last output lines: the job's last ~1 KB kept), so a double-click that can't start isn't silent.

### Step 8b as built: [dos] apps_in_machines (ROSS 2026-12-11; off until the owner turns it on)

- cfg.c: `[dos] apps_in_machines = off|on` (off), the DOS page's last row, "&GLOS apps in machines" (G: free there
  beside AUTOEXEC's A, Memory's M, every's E and Apply's P). [dos] machines = off still wins (only machine = 1's).
- shsess.c: `kind_system_vm(k)` is 2, 3, and 1 while the setting is off; machine_wanted and batch_runs_glos (each
  line's kind from 0 again; the scan stops at a system VM's kind) ask it. A line typed over SSH or in a Terminal that
  starts an app runs it in a machine with the setting on; a batch whose lines start apps runs in a COMMAND.COM
  machine; one with an app linking DOS-GL, or DOS-GL's program, stays the system VM's.
- The desktop's launchers (GLOS_RUN_HIDDEN by a whole path, api2job's run): `shsess_desktop_app` (setting on, an
  .EXE or .COM of kind 1, machine_wanted) before shsess_desktop_line's Terminal. Detached (Files, the Start menu,
  Help): `deskjob_start`, the line a session's with no terminal (shsess_app, cols 0) in its folder (the one asked,
  else its own), nobody's; its machine a job (ndm_job: glos ps `job N running machine LINE`, glos kill N). The
  session's kicks keep its last 1 KB; at its end, if its machine was never made an app (ndm's was_app, set by
  ndm_app_set at INIT, read by mjob_turn before ndm_free: shsess_was_app) and its code isn't 0 or it ended within
  3 s, the log has `told=1` and its lines (`GLOS-JOB desktop app out=`) and desk_notify_own says so (title its name,
  text its code and its last line). Not detached (Games, a preview: the app keeps its job's handle and finds the
  program by the agent's number, glos_programs' job = STATUS's id, gui_preview's embedding): the system VM's as
  before, the agent's (a session's job, tried first, had no number: GUITEST's preview never embedded, GLOS-review
  run with the setting on). An app linking DOS-GL, machine = 0, direct = 1: the system VM's as before (the agent).
- A machine's app's FS drives call counts the floppies by the PC's equipment word (0040:0010): its machine's says
  none (0820h), though its DOS has the PC's floppies (N6g.2); the file dialogs had no A: with the setting on.
- Check: ndos's `ndapps` (bf6, NDOS_ONLY=apps): an app typed over SSH in a machine; RUNTEST the launcher in one;
  APITEST machine started by the desktop, its cases there, no Terminal, nothing told; held, in glos ps, glos kill
  N; APITEST early 5 / early 0 (a new mode: a line, then its code, before INIT) told; SYSAPP (machine = 0) the
  agent's; APPB.BAT in a machine, SAVB.BAT (a kind 3 line skipped by GOTO) the system VM's; the PIPES saver from
  the desktop the agent's, its system VM session (GLOS-SESSION begin), no machine.

### Default on (the owner's choice of 2026-12-11: "Make it the default"; GLOS's review folded in)

[dos] apps_in_machines defaults to on. What the gate showed with it on, and what is done about it:
- Programs run at a terminal (GLOS_INIT_TERMINAL) have no terminal in a machine: glosmark --system on EDIT's rule,
  ssh_exe's (SSH, SFTP, SSHKEY) and telnet_exe's (TELNET, SERIAL). **The real fix (#84):** a machine's app gets
  the terminal of the session that started its machine (SYS TERMINAL routed to that session, its keys to TERMINAL
  READ while it runs, its bytes to the terminal); then these six marks go.
- The Terminal (TERM.EXE, APP_MARK_term) is the system VM's: its ROM fonts are the VGA BIOS's, and the programs it
  runs go to machines of their own anyway.
- A machine's program built as a GLOS app (the 1Ch mark: ndm_client_marked) that skipped INIT and asks for the
  network or a stream out is made its machine's app as INIT makes it ("GLOS-APP implicit"), a safety net; a plain
  DOS program's network in a machine stays refused. WEB -dump now calls INIT itself, as FETCH does.
- Tests about the system VM's own behaviour, their programs marked --system: GPUTEST (an app on the GPU's API
  without DOS-GL: the engine is the system VM's), APPTEST (the system VM's app model: a session pauses it, the
  BIOS's tick stays the system's; and GLOS_INIT_TERMINAL), WINTEST (an app beside the system VM's sessions: their
  keys, ports, mouse and turns), NETTEST (a program that is not an app on the network: the system VM's one session).
  Cases pinned by a profile in jobs.py (pin_sysvm): apishell (the app as the desktop's shell), apiaudio's sndsess
  (a program that is not an app on the mixer), apimidi (an app a session pauses), console's shell step (RTSHELL).

### N6g.6c, DOS-GL's write-combining rings and AGP in machines (design, ROSS 2026-12-11, for GLOS's review)

The owner's choice of 2026-12-11, "Fix machines instead": a DOS-GL program that runs in a machine (its launcher was
one: RUN.BAT, DBMENU's BENCHGL) is as fast there as in the system VM. Today a machine's DOS-GL gets cached rings and
PCI cycles (DGL-WARP ring=1 wc=-2 agp=0x against the system VM's ring=3 wc=1 agp=1x; bench A's G400: FW1 -18.7%,
FW1H -15.2%, GLQuake -3.4%, 2026-12-09).

What DOS-GL asks (RetroGPU hal/include/mga/warp.h): its rings in conventional memory made write-combining by
GLOS's DRAW_CACHE (warp_wc_status: 1 given, -2 refused); with them, the WARP's DMA fetches by AGP cycles
(PRIMEND/SECEND bit 1), AGP switched on in the card's and the host bridge's AGP command registers at the rate both
have (1x on an Intel 440BX). No GART: the rings are fetched where they are.

1. **DRAW_CACHE in a machine, its own conventional memory.** The system VM's way (mtrr.c's fixed ranges below
   A0000h, physical = linear there) can't serve a machine: its conventional memory is kernel frames anywhere. So a
   machine's range goes by the page tables:
   - PAT where CPUID says so (EDX bit 16, GLOS's note a): the PAT MSR's entry 7 made WC once at start, on every CPU
     path (BSP only: GLOS is uniprocessor), its other entries as reset (WB, WT, UC-, UC). A page of the range gets
     PAT=1 PCD=1 PWT=1 in its machine's entry (entry 7). On the machine's end its pages go back to WB with the
     frames (they are freed; a frame given out later starts from WB entries).
   - No PAT (a Pentium II, K6: **bench A's 300PL is a Pentium II Deschutes**, the case the owner's numbers come
     from, so this path is needed, not optional): the range's frames are replaced by one physically contiguous
     block aligned to its power-of-two size (pmm's runs; the range at most 256 KB, warp_ring_bytes), its bytes
     copied, the machine's entries pointed at it, and one variable MTRR made WC over it (mtrr.c's wc_reg, the one
     GLOS takes: one owner at a time, refused while the MTRR command or another machine holds it). DOS-GL asks
     DRAW_CACHE before it VDS-locks the rings (hal/src/warp.c:658: sys_cache_wc, then vds_lock_life), so the lock
     sees the new frames. No free variable range, or no contiguous block: GLOS_E_FUNCTION, DOS-GL keeps cached
     rings as today. Every other view of those pages follows the swap (GLOS's review): the kernel's own mapping of
     the machine's memory (m->mem, which ndm, its DOS and the API's dl_* read and write through) remapped to the
     new block in the same step, and DRAW_CACHE refused (GLOS_E_REFUSED) while any VDS lock or DMA address is out
     for a page of the range (DOS-GL asks before it locks, so it never meets this).
   - The range must be the machine's DOS memory (its MCB chain, as glos_cache_range checks the system VM's), whole
     pages; A000h-BFFFFh stays UC. WBINVD after the change: a WB line must not linger beside the WC alias. The
     kernel's own WB mapping of machine memory: nothing of GLOS's writes into a range while the program owns it
     WC, or the write is refused (GLOS's note 6): a DOS read (3Fh) or any machine DOS call whose buffer lies in a
     WC range is checked against the machine's WC range and refused with 05h (the rings are the WARP's alone; DOS-GL
     never reads into them), said once in the log.
   - PAT MSR (GLOS's note 2): no PTE GLOS makes today sets bit 7 (checked: mm.h's flags are W, U, UC = PCD|PWT
     and AVL bits); GLOS has no 4 MB pages (cpu.c probes CR4.PSE and puts CR4 back; where bit 7 is PS, PAT is bit 12). Programmed with interrupts off: WBINVD, the write, WBINVD and
     a CR3 reload, per the SDM.
   - The end (GLOS's note 3): the pages back to WB (PAT) or the MTRR given back (the MTRR path), INVLPG each or a CR3
     reload, SFENCE, WBINVD, all before the frames go back to pmm (the contiguous block too). On switch-away the ring
     stays WC while the program is paused (nothing writes it then).
   - Card memory a machine maps (its LFB by DPMI 0800h): cache_card already sets PCD over GLOS's MTRR in the
     caller's page tables: allowed in a machine as it is.
   - The query (2.19) answers from the machine's entries likewise.
2. **AGP in a machine.** The card's AGP command register is its card's (pci_cfg_out already lets the full-screen
   machine write its card). The host bridge's AGP command register (its AGP capability's command dword, found by
   the capability list) is opened to the full-screen machine that owns the card, that dword alone:
   - its value before the machine's first write kept; put back when the machine ends, and when it is switched away
     (the desktop's own engine use doesn't want AGP on with a ring that isn't there), then written again on its
     return, before the program resumes, as the machine had it. Order (GLOS's note 4): the card's engine quiesced
     first (the WARP stopped: the card settle on switch-away, mga_display_down's quiet at the end), then the bridge's
     dword back: a fetch in flight with AGP off may hang the bus;
   - one owner at a time (GLOS's note b): refused while the system VM's DOS-GL has AGP on (the system VM's write
     recorded the same way: its ndscreen / session state), and the system VM's refused while a machine has it.
   - No GART is touched (none is used on this path). Should a later back end want the aperture, its GART entries
     are dropped and the GART TLB flushed before the machine's VDS locks are released (GLOS's note b), in the same
     end path.
3. **Tests (GLOS's note c, and note 1):** 86Box's bf6 is a Deschutes (no PAT): there the MTRR path, Loop A's glwin
   suite with a G400 machine running FW1 (its log DGL-WARP ring=3 wc=1 agp=1x in the machine, frames' CRCs the
   same as the system VM's run). The PAT path in QEMU/KVM's pentium3: the gpu suite's DRAW_CACHE set and query in a
   machine and its end (the pages WB again, the MTRR or PAT state as found). A refusal: no free variable range.
4. **Measure** on bench A (G400, Pentium II, 440BX: the MTRR path): FW1, FW1H, GLQuake, the same binaries, a
   machine (launched by a batch file) against the system VM; each bench step asked of the owner first. p4cuda has
   the 7600 GT now (G73: DOS-GL's NV back end, its own ring and WC path, GLOS's note 5): its own note, measured
   after the Matrox one.

5. **DRAW_GPU from a machine's app (added 2026-12-12, GLOS):** the owner-approved windowed-GL-on-every-card plan
   (~/.claude/plans/ok-let-s-plan-this-vectorized-goblet.md) has GLOS map a card's registers and a VRAM view into the
   app (DRAW_GPU, one hardware-windowed GL app per card). Apps in machines are refused the GPU calls today
   (api2.c's in_machine check), so GLOS's first proposal limits GPU windows to system-VM apps. N6g.6c is to map the
   card's BARs (MMIO, the VRAM view) into a machine's page tables with the same ownership as the system VM's (one
   app per card, taken back for sessions, mode sets and kills, the HAL's settle hook first). The WC part (1) and
   cache_card's PCD over the MTRR apply to those mappings too. To be planned with GLOS, as part of this step.

### N6g.6c part 1 revised: no WC variable range over RAM (ROSS 2026-12-12; GLOS agreed)

The design above made a machine's ring block WC by one variable MTRR. That is undefined: where two variable ranges
overlap, the SDM (11.11.4.1) defines only identical types, UC over anything, and WT over WB, and every BIOS seen
covers RAM with WB variable ranges (bf6: var 0, 0-128 MB, type 6; bench A's low ranges). 86Box would never show it.
So:
- **PAT path (as built):** the PAT's **entry 1** (PWT alone) is made WC at start (mtrr.c, `GLOS-PAT entry1=wc`),
  not entry 7. Entries 4-7 need the PAT bit of a 4 KB entry, which P6-family errata say can be ignored (Linux keeps
  WC at entry 1 too). Nothing in GLOS maps with PWT alone. PAT WC over MTRR WB is WC (table 11-7). A machine's range
  gets PWT in its own entries (its DPMI client's space shares the table) **and in the kernel's window onto them**
  (kpt_ndm, mm_ndm_cache), so no page is ever both WC and WB and a DOS read into the ring can't leave a stale line.
  The TLB is flushed (CR3), then WBINVD. One range a machine; write-back again at its end (cache_end, before its
  frames go). The frames are unchanged, so VDS locks before or after see the same ones. The machine's low memory is
  one contiguous run where there is one (mm_space_new_low), so the ring's VDS lock is direct.
- **No-PAT path (PII/K6, bench A), to come, on GLOS's conditions:** only the fixed ranges (the first 1 MB, which
  override the variable ones) make RAM WC, as the system VM's DOS-GL has it (mtrr_set). A machine's ring is backed
  by frames below 640 KB lent by the system VM:
  1. the block got through DOS (INT 21h 48h posted to the system VM at a safe point, owner a GLOS PSP), freed the same
     way; never MCBs edited behind DOS's back;
  2. lent frames never reach the page pool: marked borrowed in the machine's records, so 0502h/0503h, its teardown and
     kmap copies give them back only to the system VM's block; its own ring frames' fate (freed at the swap, or kept
     for the copy back) the same on every exit, a kill mid-start included;
  3. the swap only while the machine is stopped (copy, remap, invlpg, then resumed); a VDS lock already out on the old
     frames refuses it (cached rings then);
  4. the MTRR protocol in full (interrupts off, CR0.CD, WBINVD, MTRRdefType.E off, the fixed ranges, on again, WBINVD;
     FE set), each unit's old value recorded and given back exactly;
  5. whole units only (64 KB below 512 KB, 16 KB above), never shared with anything else (the block's slop sees to
     it); logged `GLOS-MTRR fixed-wc owner=... units=...`, and a line in glos mem or the Device Manager;
  6. the HAL drains the WC buffers before the engine's doorbell (no SFENCE on a PII: a serialising or locked
     instruction, or a UC access), as the system VM's path does: confirmed with DOS-GL.
  One owner of fixed-range WC at a time (the system VM's program or one machine). No block free: GLOS_E_FUNCTION,
  cached rings as today.
- **Tests:** APITEST machine's m-cache (DRAW's CACHE on 64 KB of its DOS block: WC by the PAT and the query saying
  so, or GLOS_E_FUNCTION; write-back again); `make loopa-qemu-cache` (tools/qemu/cachetest.py, QEMU with KVM:
  pentium3, the PAT path; pentium2 with its PAT taken away, as bench A). Loop A proves function only; the memory type
  shows on silicon: bench A (the owner's OK first), GLQuake's ring timings, cached against WC.

### N6g.6c part 2 as built: AGP for the full-screen machine (ROSS 2026-12-12)

- pci_cfg_out lets the machine that has the card full-screen write one more dword: the host bridge's AGP command
  (0:0.0's AGP capability +8, found by its capability list), as DOS-GL's agp_enable writes it (bridge first, then
  the card's own at its capability +8, which pci_mine already allowed). DOS-GL reads the bridge back and keeps PCI's
  rings if it didn't stick, so a refusal is safe.
- The bridge's and the card's values before the first write kept; on switch-away (full_switch, after nds_give) the
  engine quiet first (mga_engine_quiet: engine_sync under the GPU lock), then the card's value and the bridge's put
  back; written again on its return before it runs (agp_again); put back for good at full_give and at its end (a
  machine killed while away too). DOS-GL's own agp_disable (the enable bit clear) ends the ownership.
- One owner: another machine while one holds it, or the bridge's AGP already on with no owner (the system VM's
  DOS-GL), refused (GLOS-NDOS agp refused ... why=). No GART touched.
- Condition 6 confirmed by DOS-GL (2026-12-12): warp.c:233 wc_drain() is `lock; orl $0,(%esp)` (the DRM's
  mga_flush_write_combine), run before the only doorbell (PRIMEND, warp.c:380-386; SECEND is written into the list),
  when ring_wc, which needs sys_cache_wc and the VDS lock both (warp.c:658-661). AGP is tried only after that.
- Test: function only where a machine's rings are WC first (a PAT CPU, or the fixed-range path to come on bf6);
  86Box has no PAT CPU, so Loop A meets this path with the fixed-range path; silicon: bench A.

### N6g.6c part 1b as built: the fixed ranges' way (no PAT; ROSS 2026-12-12, on GLOS's conditions)

- ndm_cache with no PAT (cache_lent): fixed ranges usable (mtrr_fixed_ok), the range at most 256 KB, no VDS lock
  out on it (refused: why=vds-lock), then a block of the range + 64 KB from the system VM's DOS (lent_get: INT 21h
  51h, the stub's PSP current, vm.loader_psp; 48h; the MCB's owner read back), posted by nds_int: served by the
  system VM's thread only while its stub is idle between jobs (DOS not in use); busy (30 s) or no room: refused
  (why=no-block), cached rings.
- The range on the block's first 64 KB step (whole units inside the block, never shared). lent_swap with interrupts
  off: each page's bytes copied, its entry pointed at the lent frame with MM_LENT (AVL bit 10: mm_space_free_low
  and vd_held pass such frames by; VDS locks them as its own), m->frame and the kernel's window (mm_ndm_frame)
  likewise; its own frames kept (lent_old) for the copy back; CR3, WBINVD. Then mtrr_set (the SDM's procedure, each
  unit's boot value) by the client: refused (another's units), all undone. Logged `GLOS-MTRR fixed-wc owner=machine-N
  prog=... lin=... phys=... bytes=... units=...-... lent=SEG`.
- Given back (cache_drop) when write-back is asked, when its client ends (host.c: ndm_cache_client_end before DOS
  frees its blocks), and at its end (the engine quiet first; the WARP only reads its rings): mtrr_release_range (the
  units as at boot, no context looked at: its client may be gone), the frames swapped back with their bytes (a page
  vd_held took at its end: its own frame freed, the lent one being the system VM's), `GLOS-MTRR fixed-wc off ...`,
  then the block back (INT 21h 49h posted; GLOS leaving: left, the system VM going with it).
- Loop A (86Box, 2026-12-12, local): apimach-bf6 m-cache: WC on lent frames at 20000h (units 20000-2FFFF), the query
  WC, WB again, the block back; the held run's range given back at glos exit's kill (the units restored before GLOS
  left); apimach-486dx2: GLOS_E_FUNCTION (no MTRRs). APITEST's hold now leaves a range in place (wc=) and
  jobs.py's wc-end checks it is given back.

### N6g.6c part 5: DRAW_GPU from a machine's app (design, ROSS 2026-12-12, for GLOS's and DOS-GL's review)

The owner-approved windowed-GL-on-every-card plan (~/.claude/plans/ok-let-s-plan-this-vectorized-goblet.md; GLOS's
side docs/v1/glwin-api.md, API 2.28) has GLOS map a card's registers and a VRAM view into the app (DRAW_GPU). An app
in a machine is refused (api2.c's in_machine check), so GLOS offers GPU windows to system-VM apps only for now.
What a machine's app needs, from reading gpu.c (the Matrox path that exists; every card's VRAM manager is GLOS's W
step):
- **Most of it is context-generic already.** gpu_app_open reserves the register and view ranges (lin_reserve) and
  maps the share page (win_map) in the current DPMI context, which for a machine's app is its client's (dctx); the
  registers are mapped on the app's own thread (map_regs: mm_map, current space) and revoked from anywhere by the
  app's context's page directory (unmap_regs, view_unmap: mm_space_set(a->ctx->cr3, ...)). A machine's client has
  its own directory (mm_space_new_ndm_dpmi, PDE 0 the machine's), and the reserved ranges are above USER_BASE, its
  own: so map and revoke work unchanged, provided a->ctx is the client's (app_init_machine sets it).
- **The fault path:** host.c's #PF handler calls gpu_fault(app_cur(), cr2), and app_cur() knows only apps on their
  own threads (TU_APP). A machine's app runs on its machine's thread: there, the app is ndm_app(dctx->machine).
  Without this, a machine's app touching its view after a revoke would take the fault as its own (a crash).
- **Safe points:** gpu_safe_begin/end around an app's blocking calls (api2.c) are on the shared path; a machine's
  app's waits go through the same calls (N6g.6b step 6/7), so the engine can be taken back while it waits.
  To check: the watchdog's kill of an app that holds the engine too long, for a machine's app, ends its machine
  (app_kill on a machine's app does).
- **Revocation at sessions, mode sets and kills:** gpu_take's handover revokes the holder (unmap + held=0) and
  gpu_views_out unmaps every open app's views; the per-family settle hook first (GLOS's W step). Nothing
  machine-specific, given the above.
- **Its machine's own screen:** a machine with an app that holds DRAW_GPU must not also be full-screen on the card
  (ndm's full-screen path owns the card then): its full-screen switch is refused while its app holds the engine
  (GLOS's choice, 2026-12-12: simpler than revoking), and its app's DRAW_GPU while it is full-screen gets
  GLOS_E_NO_GPU.
- **WC on the view:** DRAW_CACHE on the mapped view in a machine is cache_card's (part 1's api2.c routes addresses
  at and above 110000h there), the MTRR page one program's at a time, as in the system VM.
- **Tests:** APITEST machine's DRAW_GPU case (today "refused") made a real open + lock + a register read + unlock,
  on bf6's G400; a revoke while it holds (a session over it) and its view touched again (gpu_fault's path); its kill
  while holding (the engine back, the desktop's next frame drawn).
To be built after GLOS's VRAM manager and DRAW_GPU-on-every-card land (W steps), so that it is one change for every
card, not a Matrox-only one first (GLOS agreed, 2026-12-12, with both findings: the #PF path's app by
ndm_app(dctx->machine), and the full-screen exclusion).

### N6g.6c in Loop A (devserver, 2026-12-13, n6g6c 2a9f3869)

api 44/44, ndos 50/50, console 2/2. DOS-GL's conformance programs in machines on bf6 (Pentium II, no PAT), from
their DGL-WARP lines: G400 and G450 `ring=3/256K wc=1 agp=1x`, as in the system VM (before: `ring=1 wc=-2 agp=0x`);
the rings on lent frames (`GLOS-MTRR fixed-wc owner=machine-N ... bytes=40000 units=20000-5ffff`), the bridge's AGP
command lent (`GLOS-NDOS agp ... bridge=00000301 was=00000000`) and DOS-GL's own agp_disable ending it
(`bridge=00000000`); G200 `ring=1 wc=0 agp=0x` (DOS-GL keeps PCI's rings there by its own rule). APITEST machine's
held range given back at glos exit's kill (`fixed-wc off`, the block left as GLOS left). The memory type itself and
the speed: bench A, the owner's OK first.

### N6g.6c on bench A (2026-12-13, the owner's OK; DOS-GL's tier, frozen binaries)

n6g6c 41a1c19c's kernel on the IBM 300PL (its CPU reports a PAT, so machines take the PAT way there). Every job of
both halves `ring=3/256K wc=1 agp=1x`, its placement checked:

| fps | system VM | machine | |
|---|---|---|---|
| GLQuake | 56.85 / 56.96 | 55.71 / 55.72 | -2.1% (12-09: -3.4%) |
| FW1 | 67.04 / 67.14 | 55.37 / 55.42 | -17.4% (12-09: -18.7%) |
| FW1H | 41.12 / 41.06 | 35.53 / 35.54 | -13.5% (12-09: -15.2%) |
| conformance 16 | 64/64 | 64/64 | |

N6g.6c does what it was for (a machine's DOS-GL has the system VM's rings and AGP) but gives back only ~1.3 points:
the rings were not what Fifth Wheel's 13-17% cost. Next (#86, with DOS-GL): the traps by cause, FW1 in a machine
against the system VM (glos pmc prof, a port histogram added); DOS-GL's suspect is SDL3's DOS timer (uclock's PIT
reads on every tick query, DelayNS's uclock and delay() loop under SDL's dummy audio thread) and DOS-GL's own
sys_time_us.
