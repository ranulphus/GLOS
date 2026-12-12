# Phase B: API 2.0 and the window system, the step plan

(Hosted mode, GLOS started from DOS by `GLOS.EXE`, ended in December 2026: [native-dos.md](native-dos.md).)

**Status (2026-11-09): plan v1, approved.** The owner's answers to its four questions are written in. Their other
changes (period profiles, cable networks, the hardware ceiling) went to phase H.

Phase B of the route (`docs/v1-route.md`) builds API 2.0 as `api-2.md` designs it, in the kernel and in libglos.
It also covers:
- the window system's new behaviour;
- the IDE's needs;
- the move of RetroGPU's GLOS paths (DOS-GL, the SDL3 bridge, the HAL's port) and of GLOS's own apps to 2.0.

Phase C (toolkit 2) runs beside it from step 6.

## Before it starts

- **RetroGPU published,** and GLOS's `retrogpu` branch (the switch, checked 2026-11-09) merged into GLOS main.
  Phase B's branches start from that main.
- **Phase A's documents** are the design: `api-2.md` for every call, `toolkit-2.md` for what the toolkit asks of
  the kernel, `shell.md` for the task bar's side.

## How it is built

- **1.x stays answered until B's last step** (the owner's answer).
  - INIT tells the two apart by the major version it is given (1.x's INIT already checks it). Each app keeps its own
    major, and the dispatcher chooses its table by it.
  - VERSION answers both kinds of caller.
  - Every existing suite stays green at every step, the siblings' too.
  - Step 15 removes 1.x. GLOS v1 still ships 2.0 only, as decided.
- **One step, one branch, one merge.** Each step is developed in a worktree. Its own tests run in the change budget
  (about 10 minutes); the merge gate (about 90 minutes) runs alone on the host before it merges.
- **Tests in three tiers** (the route's):
  - **Host first:** the dispatcher, handles, properties and each area's logic built for Linux, as `make host-test`
    builds kernel code today. The host shim (`tests/host/glosshim.c`) gains each area as it is built, so the
    toolkit and the apps' scripts can use it.
  - **An API conformance suite,** `tests/api/`:
    - a DJGPP program, APITEST, on libglos 2.0, calling every built call (good arguments, bad ones, small
      structures from "older" programs, handles of the wrong kind or another app's);
    - its host build against the shim;
    - in Loop A, `make loopa-api`: one boot, bf6 with a G450, a few minutes.

    Each step adds its area's cases.
  - **The P4,** once it is set up: APITEST and the step's own checks at real speed, before merges.
- **The reference** is `include/glos/api.h`, written as each area is built. `api-2.md` is corrected wherever the
  building teaches something; each correction is listed for the owner at the step's merge.

## The steps

| # | Step | Needs |
|---|---|---|
| 1 | The frame: CORE, the dispatcher, handles, properties, events, libglos 2.0, APITEST | — |
| 2 | WIN and DRAW: window kinds and states, decorations, cursors, the task bar's list, EMBED, SOFT | 1 |
| 3 | INPUT: key state, raw keys, text, mouse capture, double clicks, pads, the game port | 1 |
| 4 | THREAD: an app's own threads, locks, signals, WAIT; the C library's lock | 1 |
| 5 | SETTINGS and IDLE: the schema, change events, themes, the region; idle, AWAKE, the saver, power | 1 |
| 6 | CLIP and DND: formats, the kernel's store, drag and drop | 1, 2 |
| 7 | FS: lists in batches, information, drives, watched files, sectors; long names through DOSLFN | 1, 4 |
| 8 | SHELL: the tray, notifications, Start entries, associations and verbs, OPEN, HELP, POINT, SCHEDULE | 2, 5 |
| 9 | JOB and SYS: streamed output, input, signals, long command lines; statistics, programs, the log | 1, 4 |
| 10 | AUDIO: capture, the mixer, levels, MIDI out (OPL3, MPU-401) and in (MPU-401) | 1, 4 |
| 11 | NET: listening sockets, the network's state | 1 |
| 12 | DEBUG and CAPTURE: a debug channel, a child's pixels and input | 2, 9 |
| 13 | SECRETS, and PKG's "local" source | 1 |
| 14 | RetroGPU's GLOS paths on 2.0: DOS-GL's windowed path, the SDL3 bridge, the HAL's port | 2, 3, 10 |
| 15 | GLOS's apps and toolkit on 2.0; 1.x removed; B's exit | all |

**Order:** 1 to 6 first, in that order. These are what toolkit 2 needs, so phase C can start once 6 is merged.
After that:
- 7 and 8, for Files and Notepad (the route's first apps);
- then the rest in the table's order;
- 14 without waiting for DOS-GL's B1, which now comes after phase B (the owner's answer, 2026-11-09). The windowed
  path moves to 2.0 here, and into B0's back end later. SOFT is tested by APITEST alone until the software
  renderer's B3 uses it.

### 1. The frame (CORE)

- **What:**
  - `include/glos/api.h` 2.0: the calling shape, every area's number range reserved, CORE in full (VERSION with
    FEATURES, INIT, CLOSE, GET, SET, EVENT with its filter, POST, TIMER, TICKS, SLEEP, YIELD, TIME, RANDOM), the
    event header, the general errors;
  - **the dispatcher** (`kernel/app/api2.c`): a table per area; each call's structure read by its size, missing
    fields zero; the transition beside 1.x's `api.c`;
  - **handles** (`kernel/app/handle.c`): a table per app, the kind in the top byte, CLOSE for any kind, all closed
    when the app ends;
  - **properties:** a registry per handle kind (get, set, which are read-only), so later steps only add entries;
  - **events:** the queue holds 2.0's events (a header and a part), with 1.x apps' events made as before; POST
    from any of the app's threads (once 4 has them); TIMER;
  - **libglos 2.0** (`sdk/libglos`): a C function per call, the structures, a version of the shim;
  - **APITEST and `make loopa-api`.**
- **Tests:**
  - host: the dispatcher's size rules, handles' reuse and kinds, the property registry;
  - Loop A: APITEST's CORE cases;
  - every existing suite unchanged (1.x untouched).
- **Exit:** CORE's cases pass on the host and in Loop A, and the full gate is green.

**Step 1 as built (2026-11-09, GLOS main):**
- **Files:**
  - `include/glos/api2.h`, the API's header during phase B (`glos/api.h` once step 15 removes 1.x);
  - `kernel/app/api2.c`: the dispatcher, CORE, events, timers and properties;
  - `kernel/app/handle.c`: the handle tables;
  - libglos 2.0 in `sdk/libglos2` (`glos/glos2.h`);
  - APITEST in `tests/api`, run by `make loopa-api`;
  - `tests/host/handle_test.c`.
- **Where it differs from `api-2.md`** (folded into it 2026-11-10, with steps 2 to 4's):
  1. **Function numbers carry the major version:** 20000h + the area times 256 + the function. `api-2.md` had the
     area times 256 + the function. While 1.x is answered, 2.0's calls never meet 1.x's (0-33), and every call says
     which API it is.
  2. **ECX and EDX are 0 in a call.** GLOS uses them to finish a wait that an interrupt of the app's own cut short,
     as 1.x used ECX, so that the caller's structure is never changed. (Step 4 changed how: the call returns
     `GLOS_E_AGAIN` and the caller makes it again; see "Step 4 as built".)
  3. **INIT takes the app's name, Help page and Start menu group, not its icon:** an icon is a window's (WIN) and a
     Start entry's (SHELL).
  4. **TICKS gives its milliseconds in EAX** (no structure), and VERSION its version there when EBX is 0, so that
     a program can check cheaply.
  5. **Errors:** 1.x's numbers kept where the meaning is the same. 6 is now HANDLE (1.x's WINDOW); 16-19 are new
     (KIND, PROPERTY, ROOM, REFUSED).
  6. **TIME's offset is in seconds,** the clock's own unit.
- **Tests:**
  - **Host:** `handle_test`. The dispatcher's size rules and the property table are tested by APITEST in Loop A
    rather than on the host: they need too much of the kernel around them.
  - **Loop A:** APITEST's 40 cases on bf6 (raw) and the 486 (HIMEMX), all passing.
  - **The 1.x suites the change touches** (`app_init`, `app_sleep`, `app_event`), all green: m1, apps, win, gpu,
    audio, console, config, gui, native, netapp.
- **Left for later steps:**
  - the host shim's 2.0 side, with the toolkit's move (phase C);
  - POST from an app's other threads (step 4);
  - the END event's sender (step 9's kill, step 15's shutdown).

### 2. WIN and DRAW

- **Window kinds:** normal, dialog (owned, optionally modal), tool window, popup, the desktop, full screen.
- **States:** hidden, normal, minimised, maximised, full screen.
- **Decorations** (`kernel/wm/wm.c`):
  - the title bar's minimise, maximise/restore and close;
  - resizing from every edge and corner, with the cursor showing which;
  - double-clicking the title;
  - snapping to half the screen (a setting);
  - a bare window asking GLOS to move or resize it.
- **Properties:**
  - the title and icon;
  - cursors: the standard set, or the app's own picture;
  - the minimum and maximum size, owner and modal, on top;
  - the task bar button (yes, no, grouped), its flash, progress and menu entries;
  - the help page.
- **ENUM, FOCUS's rules, "not answering"** (an app that takes no event for 5 seconds).
- **EMBED:** a window of a program the caller started, shown inside one of the caller's.
- **The task bar's side** (`kernel/wm/desk.c`): buttons from ENUM's list, grouped, flashing, with progress.
  - The tray and notifications are step 8; Alt+Tab is phase D.
- **DRAW:**
  - PIXELS, PRESENT, SCREEN and the modes;
  - the GPU path, unchanged in meaning;
  - SOFT, the window pixels DOS-GL's software renderer draws into (its format agreed with RetroGPU's B3).
- **Tests:**
  - host: `wm_test.c` grows (states, hit-testing every edge, snapping), with goldens of the decorations at 8, 16
    and 32 bits;
  - Loop A: APITEST's WIN cases; a script that minimises, maximises, restores and resizes a test app from each edge
    with `glos mouse`; `loopa-win` and `loopa-apps` unchanged.

**Step 2 as built (2026-11-10):**
- **Files:**
  - the window manager's core, `kernel/wm/wm.c` (states, boxes, edges, families, cursors, icons);
  - the desktop's input, `kernel/wm/deskin.c`, and apps' windows, `kernel/wm/deskapp.c`;
  - `kernel/app/api2win.c` (WIN, DRAW, the desktop's events) and `kernel/app/api2int.h`;
  - `kernel/gfx/convert.c` (BLIT's formats);
  - libglos 2.0's window calls; APITEST's window cases and `APITEST win`.
- **For every app, 1.x's too:** the states, the title bar's boxes, sizing by any edge, snapping, the pointer's
  shapes and the task bar's new buttons are the window manager's, so today's apps have them at once.
- **Where it differs from `api-2.md` and from this plan:**
  1. **The title bar's boxes are at its right** (minimise, maximise or restore, close), and the title at its left
     with the window's icon. Slate's close box was at the left. The focus's close box keeps the orange.
  2. **An edge is caught from 3 pixels outside the frame,** since Slate's border is a pixel wide.
  3. **EMBED moves to step 12,** with CAPTURE: both are for programs the caller started, which 2.0's JOB (step 9)
     says.
  4. **The display's modes (MODES) move to step 5,** with the display's settings.
  5. **F1 is a key like any other.** The kernel sends no "help asked" event: the toolkit opens Help (SHELL's HELP,
     step 8) at the window's HELP property.
  6. **A task-bar button is there or not** (TASKBAR 1 or 0). Grouping one window's button under another's isn't
     built.
  7. **Snapping is on;** its setting (`[desktop] snap`) comes with step 5's settings. The title bar's double click
     follows `[input] double_click`, which exists.
  8. **A window's icon is 16 by 16.** The 32 by 32 one comes with Alt+Tab (phase D).
  9. **"Not answering"** is told by ENUM (`GLOS_WF_HUNG`), the window's title and the pointer. The event to the shell
     comes with SHELL (step 8). It is said only of an app that reads its events at all.
  10. **SOFT is BLIT:** pixels in any format of 8, 16 or 32 bits, with a palette of the app's own for 8, into the
      window. A renderer whose format is the screen's draws straight into PIXELS instead.
  11. **FOCUS by a window's number** (another app's window) is anyone's until step 8, which keeps it to the shell
      and Task Manager.
  12. **Key, mouse and wheel events come already** (they are INPUT's): a window without them can't be tried. Step 3
      adds the rest of INPUT.
- **Tests:**
  - **Host:** `wm_test` (270,000 random operations with states and cursors against a full repaint; places, boxes,
    edges, states, families, modal, on top, every cursor's masks); `gfx_test` (every format into every other).
  - **Loop A:** `loopa-desk` (the demonstration with an icon, a flash and progress, on every card); `loopa-win`
    (1.x's WINTEST through the boxes, a double click, snapping, edges, minimise and the task bar); `loopa-api`
    (APITEST's cases, and `APITEST win` under the mouse and keys: events, states, not answering).

### 3. INPUT

- **KEYS:** the keyboard's state now.
- **Key events:** a flag for raw keys (down and up, no repeat: MIDI Studio's piano), and TEXT events apart from keys.
- **The mouse:**
  - CAPTURE_MOUSE;
  - double clicks marked by GLOS from the settings' time and distance;
  - the wheel as 1.5 has it.
- **PADS:** the USB pads' and the game port's state, connected and gone events.
- **GAMEPORT:** the virtual game port's mapping (the gamepad plan's J6) read and set.
- **Tests:**
  - host: the double-click rules and the raw and text events from `vkbc`'s stream;
  - Loop A: APITEST with `--keys` and the mouse.
  - Pads are host-tested (`hid_test`, `xpad_test`), and checked on bench-g400 by hand at the step's merge.

**Step 3 as built (2026-11-10):**
- **Files:** `kernel/app/api2in.c` (INPUT's calls, the pads' news); the desktop's input (`kernel/wm/deskin.c`:
  repeats told, presses counted, the capture); the game port (`kernel/vm/vjoy.c`: pads readable and told of).
- **The calls:** KEYS, CAPTURE, PADS, GAMEPORT, and MODE (new: how the app takes its keys).
- **The events:** KEY has `repeat`; MOUSE has `clicks`; TEXT and PAD are new.
- **Where it differs from `api-2.md` and from this plan:**
  1. **Raw keys are a mode of the app** (MODE's `GLOS_INPUT_RAW`), not a flag on each event: no repeats and no
     TEXT while it is on.
  2. **TEXT comes for every character typed** (20h and above) unless the app is in raw mode, after the key's KEY
     event, which still carries the character.
  3. **CAPTURE is the mouse without a button held:** a window already has the mouse from a press in it until every
     button is up. CAPTURE gives a window every movement and press wherever the pointer is, until it lets go, for
     menus and drop-down lists. A press elsewhere then changes no focus.
  4. **Presses are counted** (`clicks`: 1, 2, 3) by `[input] double_click`'s time and 4 pixels.
  5. **Pads are as the kernel has them today:** two, each with a left stick (the direction buttons folded into
     it), a right stick where it has one, and up to 16 buttons; axes -127 to 127. Triggers as axes, the direction
     buttons apart and more pads come with the drivers' work (phase H). A pad's coming and going is told to every
     app that asked; its changes to the app with the focus.
  6. **GAMEPORT only reads.** Which pad feeds which joystick is fixed (the gamepad plan's J6); `[joystick] port` and
     `range` are settings, set through SETTINGS (step 5).
  7. **The locks told are Caps and Num.**
- **For tests:** `glos joy pad=N,LX,LY,RX,RY,BUTTONS` (or `pad=N,off`) gives the kernel a pad's state as USB would,
  since Loop A's PCs have no USB pads.
- **Tests:**
  - **Loop A:** APITEST's INPUT cases (the keyboard's state, the mode, pads, the game port, capture and its
    refusals); `APITEST win` under the keys and mouse: a double click, raw keys with no text, the mouse captured
    (a press far outside is the window's and moves no focus), a pad plugged in, changed and taken out.
  - **The suites the change touches,** all green: joy, win, desk, apps, gui, native, console, vnc.
  - **By hand, at the bench:** a real pad's events, with the owner (the kernel's part is as the gamepad plan
    tested it).

### 4. THREAD

- **What:**
  - an app's own threads, each a kernel thread in the app's DPMI context (its LDT, its page tables), with its own
    ring-3 stack;
  - exceptions delivered to the thread that caused them;
  - DOS calls from any thread serialised through the system VM, as an app's calls are today;
  - ending the app ends them all;
  - LOCK, SIGNAL, WAIT (several handles), JOIN, EXIT.
- **The C library's lock** (the owner's choice): libglos 2.0 wraps DJGPP's malloc family, stdio and file I/O in one
  recursive lock (link-time `--wrap`), and documents what is safe.
- **First, a design note in `docs/supervisor.md`:** threads in a context, the virtual IF and interrupts (an app's
  virtual PIC delivers to its first thread), the FPU state per thread, the locked stacks. It is reviewed with the
  owner before code, as the supervisor's other designs were.
- **Tests:**
  - host: the scheduler with several threads per context; the lock's wrapping;
  - Loop A: THRTEST (DJGPP), with threads computing, allocating and doing file I/O at once, a lock contended, the
    app killed mid-run, an exception in a second thread; `loopa-apps` and `hostile` unchanged.
- **The phase's largest risk,** so it comes early.

**Step 4 as built** (2026-11-10; the design and the owner's four answers are `docs/supervisor.md` §12.7):

- **THREAD's calls** (`include/glos/api2.h`): CREATE, EXIT, JOIN, LOCK, TAKE, GIVE, SIGNAL, SET, WAIT, SELF.
  Handles `GLOS_HK_THREAD`, `GLOS_HK_LOCK`, `GLOS_HK_SIGNAL`, with read-only properties (a thread's number,
  whether it has ended, its code, its class, the time it has run; a lock's holder; whether a signal is set).
- **Different from the plan's text:**
  - **An exception in a thread the app made ends the app** with a crash report naming the thread (the owner's
    answer), where the plan said "delivered to the thread that caused them".
  - **TAKE and GIVE, and SET, are calls of their own,** not properties.
  - **CREATE takes the stack's top, not a size:** the stack is the app's own memory (libglos allocates it).
  - **CREATE takes a data selector** for the thread's DS, ES and SS. DJGPP's signals shrink the program's data
    segment for a moment, which a thread sharing the selector feels; libglos passes DJGPP's second selector.
  - **A thread's class can't be changed after CREATE** (the property is read-only).
  - **At most 16 threads beside the first,** counted until each has ended and its handle is closed.
- **A wait cut short returns to the app** (a change to step 1's calling shape, found here). When an interrupt
  of the app's own is due during a wait, the call now returns `GLOS_E_AGAIN` with ECX and EDX set, the handler
  runs on the app's own code, and libglos makes the call again for the rest. Before, the kernel re-entered the
  call straight from the handler. DJGPP's handlers shrink the data segment to raise a signal, and only a touch
  of memory in the program's own code puts it right: re-entered without one, the call could not read the
  stack to return, and repeated for ever. 1.x's calls still restart the old way (they go with 1.x in step 15).
- **A GLOS call whose return address can't be read** is a crash report (`api-return`), not a silent loop.
- **`glos ps` lists an app's threads** when it has made any: where each is in its code, or which GLOS call it
  is in and from where; which holds the DOS lock.
- **The kernel** (`kernel/app/app.c`, `api2thr.c`, `tsync.c`):
  - a record a thread in the app; each a kernel thread in the app's context with its own FPU state;
  - the DOS lock round the one call the VM thread serves an app; the API lock round calls that may wait midway;
  - handlers and another thread's DOS call kept apart; the first thread let in ahead of the next call;
  - the ends: a thread's `exit()` or crash, the first thread's end, a kill, DOS ending the program inside a
    call (the VM thread waits for the other threads to be out of the context).
  - An app that makes no thread takes none of the new paths.
- **libglos 2.0** (`sdk/libglos2/glos2thr.c`, `glos2wrap.c`, `wrap.list`):
  - `glos_thread`, `glos_thread_exit`, `glos_join`, `glos_detach`, `glos_self`, `glos_lock`, `glos_take`,
    `glos_give`, `glos_signal`, `glos_signal_set`, `glos_wait`, `glos_libc_lock`, `glos_libc_unlock`;
  - **the C library's lock:** 68 functions wrapped at link time (`@build/sdk/glos2wrap.opt`); the lock costs no
    call to GLOS unless two threads want it at once; nothing is locked until the program makes a thread;
  - a program that uses `glos_thread` without the linker's options fails to link;
  - **a threaded program's exit ends through GLOS:** DJGPP's last step of exit frees the selector the other
    threads run on, so libglos takes that step over (`__exit`, wrapped too) and ends the program by DOS's
    function at once; GLOS stops the threads and drops the context;
  - what stays unsafe is listed in `include/glos/glos2.h` (the `getc` and `putc` macros, functions with
    memory of their own such as `strtok` and `localtime`, `errno`, the program's own use of `__tb`).
- **Tests:**
  - host: `tsync_test` (locks and signals); `tools/wrapcheck.py` on THRTEST's link map (every wrapped function
    reached only through the lock, from the C library's own files too);
  - Loop A: `make loopa-thr` (THRTEST through the agent, on the bf6 and the 486).

### 5. SETTINGS and IDLE

- **SETTINGS:**
  - GET and SET (1.x's CONFIG);
  - SCHEMA from the kernel's schema (`sdk/config/cfg.c`, shared);
  - WATCH by section;
  - THEME: colours by role and metrics, read by the window manager too;
  - REGION: the date, time and number formats, and the code page and layout.
- **IDLE:** IDLE time; AWAKE handles; SAVER (start, preview through EMBED, its events); POWER (VBE/DPMS where the
  card has it).
- **Tests:** host: themes by role and the region's formats; Loop A: APITEST, and `loopa-config` and `loopa-control`
  unchanged.

**Step 5 as built** (2026-11-10):

- **SETTINGS' calls** (`kernel/app/api2set.c`): GET, SET, SECTIONS, KEYS, SCHEMA, WATCH, THEME, REGION. Events:
  `GLOS_EV_SETTING` (a watched section's setting changed, whoever changed it) and `GLOS_EV_THEME` (to every app).
- **IDLE's calls:** TIME (the idle time), AWAKE (a handle), SAVER (its state, start, end), POWER. Event:
  `GLOS_EV_SAVER`, to every app.
- **DRAW's MODES:** the card's modes with a linear framebuffer at 8, 16 or 32 bits, listed once by the VM thread.
- **New settings** (`sdk/config/cfg.c`; the 1.x Control Panel shows them, since it is built from the schema):
  - `[desktop] snap` (on) and `theme` (slate, dark, contrast);
  - `[region]`: `date`, `clock`, `decimal`, `thousands`, `first_day`, `codepage`, `layout`, `language`;
  - `[saver]`: `wait`, `saver`, `power`.
- **Themes** (`kernel/wm/theme.c`): Slate, dark and high contrast, 32 colours by role each, all in the 8-bit
  palette. The window manager's frames, task bar and desktop follow the theme at once. The sizes are the same
  in all three for now.
- **The region's formats** (`sdk/config/region.c`, shared with the kernel): the task bar's clock follows
  `[region] clock`. Dates and numbers are for toolkit 2 to use.
- **Where it differs from the plan and from `api-2.md`:**
  1. **The saver is GLOS's own black screen for now,** drawn in the desktop's surface in place of the windows:
     no window, focus or app is touched. The DOS-GL savers and how they are run are phase D's (the plan said
     "settled in B": what B settles is that the built-in one is drawn by the desktop itself).
  2. **The saver is off unless `[saver] wait` is set.** A default wait would use up the first key of every
     test that waits, and GLOS has no saver worth looking at until phase D. The default is for phase D.
  3. **The saver's preview comes with EMBED** (step 12).
  4. **The key or movement that ends the saver is used up:** the app with the focus never sees it, nor a
     button's release that follows.
  5. **What keeps the screen on:** an AWAKE handle of any app's, a full-screen window with the focus, and a
     session having the screen. An app holding the GPU does not, by itself: DOS-GL takes an AWAKE handle when
     it moves to 2.0 (step 14).
  6. **POWER is VBE/PM** (INT 10h 4F10h), asked of the card the first time. A card without it answers with no
     states, and a set is refused.
  7. **The code page setting is `dos` by default** (what DOS says). A named page reaches GLOS's programs as
     GLOSCP in their environment.
  8. **One keyboard layout (`us`) and one language (`en`)** are in the schema. More layouts need a keymap each
     (`kernel/include/keymap.h`); they come with the Control Panel's keyboard page (phase E).
  9. **The region's defaults** are ISO dates (2026-11-10), a 24-hour clock, 1,234.5 and Monday first: for the
     owner to change if GLOS's defaults should be another region's.
  10. **Texts are passed by address** (a section, a key, a value), not in fixed fields.
  11. **A theme's sizes can't differ yet:** a theme with a wider border needs every window laid out again,
      which comes with toolkit 2.
- **For tests:** `glos idle` (the idle time, the saver, the screen), `glos idle +SECONDS` (as if nobody had
  touched anything for so long more), `glos idle saver` and `glos idle wake`.
- **Tests:**
  - **Host:** `region_test` (every date pattern, both clocks, the marks, room), `theme_test` (every colour in
    the palette; text readable on its ground: 3 to 1 at least, 7 to 1 for high contrast), `cfg_test`.
  - **Loop A:** APITEST's settings, modes and idle cases; `APITEST set` under the agent (the app's own sets;
    a watched change told and an unwatched one not; the theme to dark and back; the region; the saver after
    its wait, ended by a key nobody sees, held off by AWAKE, by hand; the screen's power); `loopa-config` and
    `loopa-control` with the new settings.

### 6. CLIP and DND

- **CLIP:**
  - the kernel's store (outside any app, kept when the app ends);
  - transactions, FORMATS, private formats by name;
  - text, an image, a list of files, rich text;
  - the change event;
  - no limit but memory.
- **DND:**
  - DRAG with formats, effects and a picture;
  - TARGET and ANSWER;
  - enter, over, leave and drop events;
  - the data passed through the kernel at the drop;
  - the desktop as a target (files dropped on it go to the shell app).
- **Tests:** host: the store and the drag's states; Loop A: two APITESTs dragging and dropping between them by
  `glos mouse`, the clipboard across an app's end.
- **Phase C starts** once this is merged.

**Step 6 as built** (2026-11-10):

- **CLIP's calls** (`kernel/app/api2clip.c`, over `clip.c` and `clipstore.c`): OPEN, PUT, GET, FORMATS, FORMAT.
  A transaction is a handle (`GLOS_HK_CLIP`); CLOSE of a writing one makes what was put the clipboard, all at
  once. Event: `GLOS_EV_CLIP`, to every app.
- **DND's calls:** DRAG, TARGET, ANSWER. Events: `GLOS_EV_DND_ENTER`, `OVER`, `LEAVE` and `DROP` for the target,
  `DONE` for the source.
- **The store:** a content is data in up to 8 formats, counted by who holds it. The clipboard, every reading
  transaction and a drag each hold one, so a reader sees the clipboard whole as it was at its OPEN. Small data
  is the kernel heap's, data over a page the windows' region's.
- **1.x and the agent** (`GLOS_FN_CLIP`, `glos clip`) read and write the same clipboard's text.
- **Where it differs from the plan and from `api-2.md`:**
  1. **PUT replaces at CLOSE,** not at the transaction's first PUT: the clipboard is never seen half written.
     A transaction with no PUT, or with its COMMIT property set to 0, changes nothing.
  2. **A drag's data is a writing transaction** given to DRAG, which takes it: no second way to say what is
     offered. Its data is given when the drag starts. A promise to give it at the drop isn't built.
  3. **GET reads from an offset,** so large data can be read a piece at a time.
  4. **One format's data is 16 MB at most,** and all of it together what the windows' region has (32 MB of
     addresses, shared with the windows' pixels). "No limit but memory" otherwise.
  5. **A target is a whole window,** not a part of one: the app answers by where the pointer is (ANSWER).
  6. **The picture is opaque,** on a plain ground with a line round it, beside the pointer rather than under it,
     and 64 by 64 at most. The pointer itself says what a drop would do (copy, move, link, or nothing).
  7. **The source gets no mouse events during its drag,** nor the release that ends it: DONE says it is over.
  8. **The bare desktop's drops** go to whichever app asked for them (TARGET with window 0). Until SHELL (step
     8) keeps that to the shell, any app may ask.
  9. **Esc gives a drag up;** so does a session taking the keyboard.
  10. **1.x apps take no part in drags.**
- **Tests:**
  - **Host:** `clip_test` (contents, readers, formats, memory given back), `dnd_test` (every state: targets
    entered and left, answers, drops taken and refused, give-ups, apps and windows going).
  - **Loop A:** APITEST's clipboard cases and DND's refusals; `APITEST dnd` twice under the agent
    (`api_dnd_case`): a drag from one to the other dropped as a move, one dropped on the bare desktop, one given
    up with Esc, the clipboard across an app's end, and the agent's `glos clip` on the same clipboard.
- **Phase C may start** once this is merged.

### 7. FS

- **LIST:**
  - a folder's entries in batches, from where the last call stopped, made by the VM thread in one go;
  - FindFirst/FindNext, or 714Eh/714Fh when DOSLFN is loaded.
- **INFO:** several files at once.
- **DRIVES:** kinds (floppy, hard disk, CD through MSCDEX, network, RAM), labels, sizes, a changed floppy.
- **WATCH:** files too (`kernel/dos/watch.c`).
- **SECTORS:** INT 13h through the VM thread, with the disk cache told.
- **Long names:**
  - passed through, with FEATURES saying whether DOSLFN is there;
  - Loop A's golden images load FreeDOS's DOSLFN, a boot variant in RetroGPU's harness (with its regression
    first, D27);
  - the distribution image (phase G) loads it by default.
- **Tests:**
  - host: the batching;
  - Loop A: APITEST over a folder of 2,000 files (first batch time, all names), long names with and without
    DOSLFN, a watched file changed, sectors read on a scratch disk;
  - `loopa-console` unchanged.

**Step 7 as built** (2026-11-10):

- **FS's calls** (`kernel/app/api2fs.c`): LIST, INFO, DRIVES, WATCH, SECTORS. Handles: a listing
  (`GLOS_HK_LIST`, new) and a watch (`GLOS_HK_WATCH`). Event: `GLOS_EV_FS`.
- **A batch** (`app_batch`, `kernel/app/app.c`): the VM thread makes all of a call's DOS and BIOS calls in one
  turn, in the app's own DOS context. A batch borrows 1 KB of DOS's memory for as long.
- **LIST** gives entries one after another in the app's buffer (a record each: attributes, size, date and time,
  the 8.3 name, the name), 512 a batch at most. A listing is gone at the folder's last batch.
- **Names are UTF-8** through the region's code page (`sdk/config/cp.c`, now the kernel's too).
- **Long names** where INT 21h 71A0h answers for the drive: LIST and INFO use DOS's long-name finds and give
  both names. GLOS answers none of those calls itself.
- **WATCH** takes a file too; changes made through DOS's long-name calls are seen (they mark every watch on
  the drive: the path may name the folder another way than the watcher did).
- **SECTORS** goes through INT 13h on the VM thread, where the disk cache sees every call. One sector a call
  to the BIOS, 32 a call to GLOS.
- **Where it differs from the plan and from `api-2.md`:**
  1. **DOSLFN is loaded by the test itself** (`C:\TEST\DOSLFN.COM` before GLOS, as a user's own boot would
     have it), from FreeDOS 1.3's package, pinned in `tools/setup/versions.mk`. No boot variant in RetroGPU's
     harness was needed, so nothing changes there.
  2. **FEATURES doesn't say whether long names are there:** a drive does (`GLOS_DRIVE_LONG`), since a driver
     answers a drive at a time, and LIST says of each listing.
  3. **A missing folder** is `GLOS_E_ARGUMENT`; an empty one is no entries.
  4. **Dates are DOS's own** (a packed date and time, local), not seconds.
  5. **DRIVES asks a floppy or a CD for nothing** unless that drive is asked for by its letter: listing the
     drives never spins one. A changed floppy is told by its serial number, which the app compares.
  6. **A RAM disk is known by its label** (MS-RAMDRIVE, RAMDISK, RDV, XMSDSK, VDISK, SRDISK): DOS has no
     better way to say.
  7. **Writes to GLOS's own disk are refused:** the first hard disk, and the floppy GLOS was started from.
     Which BIOS disk a DOS drive is on is not worked out more finely than that.
  8. **INFO takes 64 paths at most.**
- **Tests:**
  - **Host:** `fslist_test` (both of DOS's find records, the packing into batches, names through the code
    pages).
  - **Loop A:** APITEST's FS cases (a folder of 2,000 files made and listed in small and in large batches;
    a listing closed early; several files' details; the drives; a folder's and a file's watch; sectors read
    from the first disk, refused for writing there, written and read back on a scratch disk); `APITEST lfn`
    with DOSLFN loaded (`api_lfn_case`).

### 8. SHELL

- **The tray and notifications:**
  - TRAY: icons, tooltips, click, double-click and menu events;
  - NOTIFY: drawn by the kernel (`kernel/wm/desk.c`), never over full-screen programs; actions and dismissal.
- **The Start menu's data:** ENTRY (entries and jump lists), RECENT.
- **Files:** ASSOC with verbs (`[open]` grown), OPEN (a file or a link, or "open with").
- **The rest:**
  - HELP;
  - POINT (where the task bar's parts are);
  - SCHEDULE, kept and run by the kernel, so scheduled commands run even when Files isn't running (the owner's
    answer);
  - DESKTOP (1.x's SHELL).
- **Tests:**
  - host: notifications' layout and lifetimes, ASSOC's rules;
  - Loop A: APITEST, and a scheduled command run at its time (the clock moved in 86Box).

**Step 8, first part, as built** (2026-11-10):

- **SHELL's calls** (`kernel/app/api2shell.c`): DESKTOP, TRAY, NOTIFY, POINT, HELP, OPEN, ASSOC. Handles: a tray
  icon (`GLOS_HK_TRAY`) and a notification (`GLOS_HK_NOTIFY`). Events: `GLOS_EV_TRAY`, `GLOS_EV_NOTIFY`,
  `GLOS_EV_SHELL`. A new error, `GLOS_E_NOT_FOUND` (21).
- **GLOS's own programs:** a program whose file is in the folder GLOS.EXE is in (`app_own`, found at INIT from
  the program's path). Only such a program may:
  - be the shell (DESKTOP; one at a time; it gets `GLOS_EV_SHELL`: the launcher, the task list, another app's
    window not answering and answering again);
  - give the keyboard to another app's window (WIN's FOCUS by a window's number).

  Only the shell may take the bare desktop's drops (DND's TARGET with window 0). The owner's answer
  (2026-11-10): GLOS's own folder is the rule.
- **The tray** (`kernel/wm/wm.c`, `kernel/wm/deskshell.c`): up to 12 icons of 16 by 16 pixels left of the clock,
  drawn by the desktop. A press of the left button is CLICK, a second within the double-click time
  (`[input] double_click`) DOUBLE, the right button MENU; each event has the icon's place on the screen. The
  tooltip is a small window of the desktop's own above the icon, shown once the pointer has rested there 0.6 s.
- **Notifications** (`kernel/wm/notes.c`, drawn by `deskshell.c` from the theme): one shown at a time above the
  task bar's right end, up to 8 shown and waiting. A title, up to three lines of text, an icon, up to two
  actions. Shown 6 s unless it says (2 to 60); it stays while the pointer is on it; it is hidden, its time
  stopped, while a full-screen program has the screen. Its app is told ACTION1, ACTION2, CLOSED or TIMEOUT.
  CLOSE takes it away, shown or waiting.
- **POINT:** the Start button, the task bar, the tray, the clock, the work area.
- **ASSOC:** GET and SET are `[open]`; verbs are kept in each program's profile (`[program NAME] verbs`, a new
  setting: `.KIND:Label=ARGUMENTS;...`). VERBS lists every program's verbs for a kind; VERB sets or takes away
  one of the calling program's own. The rules are `sdk/config/assoc.c`'s.
- **OPEN:** a program is run itself; a file by its kind's program, by a program named ("open with"), or by a
  verb of a program's; a link (`http://`, `https://`) is the kind `.URL`. A file must be there (one batch asks
  DOS). The program is started as a job of nobody's: it runs on when the app that opened it ends. The job's
  number is given back; JOB's calls for it come with step 9.
- **HELP** runs HELP.EXE in GLOS's folder with the page, and is refused (`GLOS_E_NOT_FOUND`) until Help is
  there (phase E).
- **Not done here:** a folder has no kind, so OPEN of a folder needs a program named (Files registers itself in
  phase D). With no desktop a notification waits for one.
- **Fixed on the way:** FS's INFO kept its paths in one buffer for every app, across a wait for the VM thread;
  two apps asking at once could read each other's. Each call has its own now.
- **Tests:** host `notes_test` (lifetimes, the queue, the layout) and `assoc_test`; APITEST's SHELL cases (13)
  in `loopa-api`'s default run; `api_shell_case` under the agent (the tray's presses and tooltip, four
  notifications, the shell's events, a program from another folder refused).

**Step 8, second part, as built** (2026-11-10):

- **ENTRY, RECENT, SCHEDULE** (`kernel/app/api2start.c`). The shell is told of changes by `GLOS_EV_SHELL`
  (ENTRIES, RECENTS).
- **Where each is kept** (the owner's answer, 2026-11-10):
  - a Start menu entry is the program's profile in GLOS.CFG (`[program NAME.EXE]`: `menu`, `title`, `icon`, `args`,
    and the new `group`, `path` and `tasks`), so the Control Panel's Programs page shows and edits it;
  - the recent documents and the schedule are records in **GLOS.DAT**, a text file beside GLOS.CFG
    (`kernel/core/kdata.c`): up to 64 lines, written by the settings' writer thread through the DOS server.
    Agent mode only, as GLOS.CFG is.
- **ENTRY:** SET puts the calling program in the menu (its folder is found at INIT; its group is INIT's unless
  given); REMOVE; TASK sets or takes away a task of its jump list; LIST gives every entry, a line each. An
  entry's icon is one of GLOS's named kinds until the toolkit has icon resources (phase C).
- **RECENT:** up to 32, the newest first, each path once (letters in either case), each with the program that
  opened it. OPEN adds the files it opens; a program adds its own. LIST by program or all; CLEAR one or all.
- **SCHEDULE:** up to 16 named commands, each `start`, `daily HH:MM` or `weekly DAY HH:MM` in local time
  (`sdk/config/sched.c` has the rules). The runner (`kernel/core/schedule.c`) is a kernel thread that looks
  every 15 seconds and starts what is due as a program of nobody's, through the agent's queue.
  - A time missed while GLOS was not running (or passed over by the clock being set) is made up for by one
    run, however many were missed (the owner's answer, 2026-11-10).
  - A command's times count from when it was set: one set at 14:00 for 03:00 first runs the next night.
- **glos exit waits** (up to 5 s) for GLOS.CFG and GLOS.DAT to be written: a setting made just before it was
  lost before.
- **Under GLOS /RUN** (no agent) no setting is kept and nothing can be started: OPEN, HELP and SCHEDULE's SET
  are refused, ASSOC's and ENTRY's sets fail with `GLOS_E_SETTING`.
- **Tests:** host `sched_test` and `kdata_test`; APITEST's store mode (20 cases: kinds, verbs, OPEN, recents,
  entries, the schedule's calls) run by `api_shell_case`; `api_sched_case` (two starts of GLOS: a command at
  start, a daily one at its time, missed times made up for once, the clock set by `glos time set`).

### 9. JOB and SYS

- **RUN:**
  - the working folder and environment;
  - stdin, stdout and stderr as pipes to the caller, files or the console, through the DOS server's handles (the
    agent's output capture, grown);
  - how it runs; long command lines (`CMDLINE`, response files).
- **The job's own calls:** READ and WRITE as the data comes; SIGNAL (Ctrl+C, Ctrl+Break, end); STATUS.
- **SYS:** STAT's kinds as sized structures (devices added), PROGRAMS with who started each, LOG as a stream, KILL.
- **Tests:**
  - Loop A: a DJGPP compiler-like job streaming output and reading stdin, cancelled half way; DJGPP's own GCC
    building a small program as a job (the IDE's case);
  - `loopa-console` unchanged.

**Step 9, first part, as built** (2026-11-11):

- **JOB's calls** (`kernel/app/api2job.c`, over the agent, `kernel/dos/agent.c`): RUN, READ, WRITE, SIGNAL,
  STATUS. A job is a handle (`GLOS_HK_JOB`) until CLOSE; `GLOS_EV_JOB` says when it moves on and when it writes
  where it had written nothing. No call waits: an app reads when it is told.
- **How a job runs** (RUN's `how`):
  - HIDDEN: beside the desktop, as a console job with no window. The desktop keeps the screen and the app keeps
    running. If the program wants the screen it becomes a full-screen session, as a window's job does.
  - WINDOW and FULL: 1.x's console job (the Terminal's): what it writes to the screen is READ, its keys are
    WRITE's.
  - EXCLUSIVE and APP: as `glos run --exclusive` and `--app`.
  - Flags: DETACH (nobody's: no handle), STDIN, DIRECT; a profile by name.
- **The two outputs** are kept apart, 16 KB each, from the program's DOS calls on handles that are the console
  (as the agent always did for SSH). A full one makes the program wait for the app.
- **The standard input** (STDIN, hidden jobs only): DOS's console input calls on a console handle (3Fh, 01h,
  06h, 07h, 08h, 0Ah, 0Bh, 0Ch) are answered by the kernel from what the app wrote, a line at a time for 3Fh, and
  never reach DOS. While the program waits, apps' own DOS calls are made (as at a console job's wait for a key).
  A protected-mode program's calls come through the DPMI host's real-mode call (`kernel/dpmi/rmcall.c`): the
  wait there makes a BIOS call each turn, so that the program's interrupts are taken. WRITE of no bytes is the
  input's end.
- **SIGNAL:** Ctrl+C and Ctrl+Break are keys put into the VM's virtual keyboard (`vkbc_vm_key`), whatever has
  the real one: the BIOS, DOS and a DJGPP program's own handlers see them as from the keyboard. END is the
  agent's kill (exit code 255).
- **A program that isn't there** ends the job with code 126; COMMAND.COM is not asked to say so.
- **CLOSE** of a running job's handle lets it run on, nobody's.
- **Only under the agent:** GLOS /RUN refuses RUN.
- **Tests:** `tests/api/jobtool.c` (a plain DOS program) and APITEST's job mode (15 cases) in `api_job_case`.

**Step 9, second part, as built** (2026-11-11):

- **Files for a job's streams** (RUN's `in`, `out`, `err`; `kernel/dos/agent.c`): each is opened by a DOS call
  the stub makes before the job's EXEC, and the stub's handle 0, 1 or 2 is pointed at it (its PSP's handle
  table), so the program inherits the file. After the job the handles are put back and the files closed. Output
  can be added to (APPEND flags); the same file for output and error is opened once. What goes to a file is not
  kept for READ. A file that can't be opened ends the job with code 126. COMMAND.COM's redirection is not used:
  MS-DOS's loses the exit code.
- **Long command lines:** a command of up to 1,023 bytes. Past the 126 that DOS passes, the tail's length byte
  says 127 and the whole line is in the program's environment as `CMDLINE` (Windows 9x's way, which DJGPP's
  start-up code reads; checked in its source, `src/libc/crt0/c1args.c`). A line for COMMAND.COM stays 126.
- **Response files** are the app's to write: DJGPP's programs expand `@file` themselves, so the kernel has no
  call for it (the plan had one).
- **SYS** (`kernel/app/api2sys.c`): STAT, KILL, LOG, PROGRAMS.
  - STAT's structures: SYSTEM, MEMORY, PCI (each function with its keeper). Its other kinds are text, the lines
    GLOS's own commands print (NET, AUDIO, USB, DISPLAY, CACHE, THREADS). Structures for those wait for System
    Monitor (phase E) to say what it needs; the plan had them all as structures.
  - PROGRAMS: apps and jobs, each with the app that started it and, for an app, the job it began as.
  - LOG: the log from a place on; with `follow`, `GLOS_EV_LOG` once when it has more.
  - KILL: an app, a job, the session in front: for GLOS's own programs (the trust rule of step 8). ASK is
    anybody's: the app gets `GLOS_EV_END`.
- **GLOS_EV_END** is sent now: at `glos exit` and `glos restart` API 2.0's apps are asked to end and given five
  seconds; those left are then ended (1.x's apps at once, as before).
- **Tests:** APITEST's SYS cases (7, in the default run), `sys-kill-job`, `job-files`, `job-files-none` and
  `job-long` in the job mode; `api_shell_case` expects the apps left at `glos exit` to end by themselves.
- **Not done:** DJGPP's own GCC run as a job (the plan's IDE case) needs the DOS compiler in the test image; it
  goes with the IDE (phase E), where the long line and the streams it needs are these.

**Step 9 on MS-DOS 7.1** (bench-g400, 2026-11-11; Loop A's DOS is FreeDOS, which showed none of this):

- **A console job's INT 10h vector is GLOS's while it runs** (`vm_int10_hook`, `kernel/vm/v86.c`). MS-DOS 7.1's
  console driver, once a DJGPP program's terminal layer has put the console in raw mode (at its first read),
  writes each character with PUSHF and a far call through the vector at 0040h. No INT trap sees that: the
  character went to the G400's BIOS, which in the desktop's VESA mode reads a sequencer register for the
  teletype, and the port access made the job full-screen (its app paused, its input never written). The vector
  now points at `INT 10h`, `IRET` in the stub's segment; the INT traps and is answered as any console job's.
  This holds for a window's job (the Terminal's) as for a hidden one.
- **The wait for input runs no BIOS code:** STI, HLT, RETF in the stub's segment, where the program's
  interrupts are taken.
- **A hidden job's output is kept once:** MS-DOS's console driver also writes through the BIOS's teletype,
  which was kept a second time.
- **The log says why a job wanted the screen:** `GLOS-SESSION wants-screen int10=`, `vga=` or `port=` with the
  instruction's address.
- On bench-g400: APITEST's job mode 19 of 19 (Ctrl+C through the real 8042 in 48 ms).
- **Not done:** `glos kill` of a program that waits in DOS for a key only completes when a key comes (seen
  while this was being found; as before step 9).

### 10. AUDIO

- **OUT** grown: position, pause, volume, balance and mute.
- **IN:** capture through the Crystal chip's and the SB16's DMA, the input chosen.
- **MIXER:** the master, every stream, and the chip's channels behind one description (the SB16's mixer, Crystal's
  codec).
- **LEVELS, DEVICES.**
- **MIDI_OUT:**
  - the OPL3 through GLOS's own FM driver, with Freedoom's GENMIDI bank as its General MIDI instruments (the
    owner's answer; Freedoom is BSD-3-Clause, and the bank's licence is checked at import);
  - an MPU-401;
  - messages with times, played on the kernel's tick.
- **MIDI_IN** from an MPU-401's UART.
  - USB MIDI is phase F's, with MIDI Studio and the owner's keyboard's descriptors (the owner's answer).
- **Tests:**
  - host: the mixer's levels, MIDI timing against the tick;
  - Loop A: recorded output with `wavcheck` (as `loopa-audio`), capture from 86Box's input where it allows, the
    OPL3's notes recorded;
  - `loopa-audio` and `loopa-sdlwin`'s sound unchanged.

**Step 10, first part, as built** (2026-11-11; IN and MIDI are its later parts):

- **AUDIO's calls** (`kernel/app/api2audio.c`, over the mixer, `kernel/drv/mixer.c`): OUT, MIXER, LEVELS,
  DEVICES. A stream out is a handle (`GLOS_HK_STREAM`).
- **A stream** is 1.x's: a ring of signed 16-bit samples in pages the app and the mixer share
  (`struct glos_audio_ring`); the app writes and moves `write`, the mixer plays and moves `read`. No call is made
  to play a block.
- **Its properties:** volume (0 to 256), balance (the far side is turned down, the near side not turned up),
  mute (silent, and still used up), paused (it stands still and what it has waits), position (frames played),
  queued, and NOTIFY: a number of bytes below which the app gets `GLOS_EV_AUDIO`, once each time it falls there
  ("a block wanted").
- **The master** is the mixer's own, in software: a volume in percent and a mute over the sum, before the clip.
  It is kept in GLOS.CFG (`[sound] volume`, `mute`, new), so the Control Panel has it and watchers are told.
- **MIXER:** the master read and set; every app's streams listed (with their levels) and set; the chip's own
  channels behind one description (Master, Wave, FM, CD, Line, Mic: the SB16's mixer chip; the Crystal codec's
  DAC, AUX1, AUX2 and line registers, which have no master and no microphone level); the input recorded.
  Reading is anybody's; setting is for GLOS's own programs (step 8's rule).
- **LEVELS:** the peaks of the period played last, of a stream as it went into the sum and of the output after
  the master: 0 to 32767.
- **DEVICES:** the card the mixer plays.
- **The arithmetic** is `kernel/drv/mixgain.c`, tested on the host.
- **Not done here:** an event when a stream starts or ends (the Mixer app asks on its timer); recordings of the
  output checked with `wavcheck` are `loopa-audio`'s still, unchanged.
- **Tests:** host `mixgain_test`; APITEST's audio mode (11 cases: a tone of a known peak, so levels are checked
  as numbers) in `api_audio_case`, with an SB16 on both PCs and a Crystal CS4236B.

**Step 10, second part, as built** (2026-11-11): IN, recording.

- **A stream in is a stream out the other way round:** IN takes OUT's structure; the mixer writes the ring
  and moves `write`, the app reads and moves `read`. Of the properties it has POSITION (frames recorded),
  QUEUED (bytes waiting), NOTIFY ("a block filled": `GLOS_EV_AUDIO` when that many bytes wait) and ID.
- **The card records at the rate it plays at,** while a stream in is open and the mixer plays: each half
  recorded goes, in the card's interrupt, into every stream in at its own rate and channels. A stream whose
  ring is full loses what came, counted in its header.
- **The SB16:** 8-bit stereo input on the low DMA channel (BLASTER's D) beside the 16-bit output on the high
  one; the card's one interrupt is told apart by its mixer's register 82h.
- **The Crystal codec:** its capture side on its own DMA channel (`cap`), 16-bit; its interrupt told apart
  by I24.
- **Refused** (`GLOS_E_NO_AUDIO`) where the card can't record beside playing: no 8-bit channel in BLASTER,
  no capture channel.
- **MIXER's input** chooses what is recorded; LEVELS gives the input's peaks; DEVICES lists the recording
  side.
- **Tests:** APITEST's audio mode: `audio-in` (frames at the stream's rate, the event, what was read) and
  `audio-in-lost`. 86Box records silence, so the samples themselves are checked on bench-g400 by hand:
  `APITEST audio loop` records the codec's own output (input MIX) and wants the tone it plays.

**Step 10, third part, as built** (2026-11-11): MIDI.

- **MIDI_OUT and MIDI_IN** (`kernel/app/api2audio.c`, over `kernel/drv/midi.c`): one structure, `what` saying
  OPEN, SEND, FLUSH or RAW. A port is a handle (`GLOS_HK_MIDI`); one app has a port at a time.
- **The ports:** FM (the card's OPL3 or OPL2) and MPU (an MPU-401's UART). DEVICES lists them, with the chip's
  name.
- **The FM chip** is found by its timer at 388h (or where a Crystal chip has it), an OPL3 by its status. GLOS's
  own driver plays it (`kernel/drv/fm.c`): 18 two-operator voices on an OPL3 (9 on an OPL2); notes, velocity,
  programs, the channel's volume, expression, pan (left, both, right), the pedal, the bend and its range, all
  notes off; percussion on channel 10. A voice free the longest is taken first; with none free, the oldest
  note's.
- **The instruments** were Freedoom's GENMIDI lump until 2026-11-26 (now Fifth Wheel's, extended: `tools/mkfmbank.py`), kept as a generated table
  (`kernel/drv/fmbank.c`, `make fmbank`, the release pinned in `tools/setup/versions.mk`). The driver was written
  from the format's documentation and the chips' data sheets; no player's code was read into it.
- **The MPU-401:** its port is BLASTER's `P` (the loader passes it on: boot contract version 7), or the Crystal
  chip's own MPU-401, which GLOS now sets up at 330h when nothing answers there (`[sound] crystal`'s `mpu=`;
  programs get `P330` in BLASTER). It is in UART mode only while an app has it. It is not probed at 330h
  unasked: other cards live there.
- **Times:** a message's time is in milliseconds on GLOS's clock (CORE TICKS). The queue (512 messages,
  `kernel/drv/midiq.c`) is kept in time's order; the kernel's tick (1024 a second) plays what is due, in the
  interrupt, whatever the app is doing. At most 8 messages a port a tick; an MPU-401's bytes go as fast as its
  UART takes them (with the running status).
- **MIDI_IN:** the MPU-401's bytes are read on the tick (and in the SB16's interrupt, which it shares: the
  card's mixer register 82h says whose it is), parsed, and given as `GLOS_EV_MIDI` events with the time they
  came. System messages are dropped.
- **Sessions:** while one has the machine the chips are its programs': what waited is dropped, the notes end,
  the FM chip is an OPL2 again and the MPU-401 back in its first mode. The handles stay good and play again
  after.
- **Not done:** system exclusive messages in; MIDI clock and the other real-time messages; an event when a
  queue runs low (a player sends ahead on a timer); USB MIDI (phase F). MIDI_IN has no test with bytes coming
  in: 86Box gives the MPU-401 none, and nothing is plugged into the bench's.
- **Tests:** host `fm_test` (register values for notes, levels, pan, bend, the pedal, two-voice patches,
  percussion, voices taken) and `midiq_test` (the queue against a clock, the parser); APITEST's midi mode in
  `api_midi_case` (an SB16 on both PCs, a Crystal CS4236B): the notes found in 86Box's recording by frequency,
  none late, the MPU-401's ports, and a session's program playing the FM chip in the middle.

### 11. NET

- **LISTEN and ACCEPT.**
- **STATE:** every interface (a network card, and phase H's serial and parallel cables), each with its link, its
  address, the DHCP lease, DNS, the gateway and its counters, and a change event.
- **Tests:** Loop A: an APITEST server reached from the host through SLiRP's forwarding; `loopa-netapp` unchanged.

**Step 11 as built** (2026-11-11):

- **NET's calls** (`kernel/app/api2net.c`): RESOLVE, CONNECT, SEND, RECEIVE, LISTEN, ACCEPT, STATE. A connection,
  and a port listened on, is a handle (`GLOS_HK_CONNECTION`); CLOSE sends what is left first, unless its RESET
  property is set.
- **One socket layer for both APIs:** `kernel/net/sock.c`'s calls now take plain arguments (`sock_connect`,
  `sock_send`, ...); 1.x's `GLOS_FN_NET` is a thin front on them, unchanged for its apps (8 connections an app);
  a 2.0 app has 16.
- **They don't hold the app's lock:** NET's calls wait for the network, so they are made beside the app's other
  threads' calls. One thread reads a connection at a time, and one writes it.
- **Listening:** lwIP's listening pcb in a slot with no rings. A connection that comes in gets its slot and
  rings in the net thread and waits, with what the other end sends, until ACCEPT takes it: the one that came
  first. At most `backlog` (1 to 8) wait; more are refused. Closing the port resets those nobody took. A port
  may be listened on again while its old connections wind down (lwIP's address reuse, for these ports only); a
  port something listens on is refused (`GLOS_E_NET_REFUSED`): GLOS's own (22), or another app's.
- **Properties:** STATE, WAITING (bytes to read; a port: connections waiting), ROOM, ADDRESS, PORT, RESET.
- **Events:** `GLOS_EV_NET` (the connection's state, bytes waiting, room; a port: a connection came in), for
  connections opened with `GLOS_NETF_EVENTS`; `GLOS_EV_NETWORK` to every 2.0 app when the interface's address
  comes or goes.
- **STATE:** one interface: the card's driver, the MAC, the address, mask, gateway, name servers, DHCP's lease
  and what is left of it, frames each way, errors, the connections open, GLOS's name.
- **Not done:** the link (no card's driver reads it yet: `GLOS_NETIF_LINK_KNOWN` is never set; phase H's
  hardware work); bytes counted (the drivers count frames); UDP; `GLOS_EV_NETWORK` has no test (nothing in
  Loop A takes the address away); BSD sockets on 2.0 (`glos/net.h` is 1.x's until step 15).
- **Tests:** APITEST's net mode in `api_net_case` (both PCs): the client side against an echo server on the
  host, and the server side reached from the host through SLiRP's forwarding.

### 12. DEBUG and CAPTURE

- **DEBUG:** ATTACH gives a handle carrying gdb's remote protocol to a program the caller started, served by
  `kernel/dbg`'s stub (COM2's and `glos gdb`'s today), one program at a time.
- **CAPTURE:** a child's window as RGBA or PNG; keys and the mouse into it.
- **Who may use them:** only on programs the caller started (the job's owner).
- **Tests:**
  - Loop A: a test debugger app starts a child, breaks at `main`, steps, reads registers, and resumes;
  - CAPTURE's PNG compared with `glos shot`'s;
  - a refusal for another app's program.

**Step 12 as built** (2026-11-11): CAPTURE, EMBED, DEBUG.

- **Who may** (all three): the program is one the caller started with JOB's RUN and still has the handle of
  (the agent keeps a job's owner until then; SYS's PROGRAMS says which app a job became), or, for CAPTURE and
  EMBED, a window of the caller's own. Anyone else's is `GLOS_E_REFUSED`.
- **CAPTURE** (`kernel/app/api2cap.c`): PIXELS gives a window's client area as RGBA or as a PNG file (24-bit,
  not compressed), read through the desktop a few rows at a time (`desk_win_rows`: a window in the card's
  memory too); KEYS and MOUSE put events into the window's app as the desktop would (`desk_win_key`,
  `desk_win_mouse`), whatever has the focus. A window is named by its number.
- **EMBED** (WIN's fifth call; `wm_embed` in `kernel/wm/wm.c`, `desk_win_embed` and `deskapp_embeds` in
  `kernel/wm/deskapp.c`): the embedded window becomes a bare window that belongs to its host: in front of it,
  minimised and hidden with it, with no button and not in Alt-Tab's round, made the size of its rectangle
  (what of it lies in the host's client area; its app gets the size event). Each turn of the desktop puts it
  where its host is now. The mouse over it is its app's as for any window, and a press there gives it the
  keyboard; the host's title bar stays the focus's meanwhile. Let go, or its host closed, it is as it was.
- **DEBUG** (`kernel/app/api2dbg.c` over `kernel/dbg/gdbprog.c`): ATTACH, READ, WRITE: gdb's remote protocol
  over a handle, to the stub `glos gdb` uses. One program at a time, GLOS-wide.
  - JOB's RUN has `GLOS_RUNF_DEBUG`: the program stops at its first 32-bit code and waits for its debugger.
  - The stub's stops are now a named program's: a job's on the VM thread, or the app it became, on the app's
    first thread (the stub follows it there; an app's other threads run on).
  - While a program is stopped on the VM thread, the apps' DOS and BIOS calls are made as they are while a
    console job waits for a key: the debugger reads its files with its program stopped. (Before, nothing of
    DOS's moved until the program went on.)
  - The channel tells a stop (`GLOS_EV_DEBUG`; S05, S02) and the program's end with its exit code (Wxx).
- **Not done:** the screensaver's preview (the saver is the desktop's own black fill until phase D's saver
  programs: nothing to show in a window yet); a console job's window can't be captured or embedded (it is the
  desktop's own, not an app's); stopping every thread of an app, and gdb's thread packets; watchpoints and
  the FPU's registers in the stub; a PNG with an alpha channel (RGBA is the raw format).
- **Tests:** host `wm_test` (embedding); APITEST's cap mode in `api_cap_case` (a child's window seen, typed
  and clicked into, embedded and let go; its PNG against `glos shot`'s picture of the screen; another app's
  window refused) and its dbg mode in `api_dbg_case` (a small debugger: GDBME stopped at its start, files
  read meanwhile, a breakpoint at main, a step, its counter set, its end; then a program that becomes an app,
  interrupted as one), both PCs; `loopa-gdbprog` unchanged.

### 13. SECRETS, and PKG's "local" source

- **SECRETS:**
  - the store's file, scrambled;
  - the optional master password: ChaCha20-Poly1305 (TinySSH's) under a key derived from it, asked for in a
    kernel dialog at the first GET after each start;
  - the Control Panel's page is phase D's.
- **PKG:** a "local" source for packages built on this PC, installed from a file and said so (D66 grown).
- **Tests:**
  - host: the store's format, the derivation's known answers;
  - Loop A: secrets kept across a restart; the password dialog by keys; a local package installed and removed;
    `loopa-pkg` unchanged.

**Step 13 as built** (2026-11-11):

- **SECRETS' calls** (`kernel/app/api2sec.c`): PUT, GET, REMOVE. A secret is a name (63 bytes) and a value (1024
  bytes); an app's are kept under its program's file name; a shared one (`GLOS_SECRET_SHARED`) is for GLOS's own
  programs and those the user allowed that name.
- **The store** (`kernel/core/secrets.c`, `secstore.c`): `SECRETS.DAT` beside GLOS.CFG, 16 KB of records at
  most, read and written on the config thread (so in agent mode only). The file is always ChaCha20 with a
  Poly1305 tag over its header and contents (TinySSH's, used as OpenSSH uses them for a packet), a new nonce
  each writing; a writing goes to `SECRETS.NEW` first, which then takes the file's place.
- **Its key by default** is the PC's: 32 random bytes in `KEYS\SECRETS.KEY`, made with the first secret
  (nothing wrote the KEYS folder before). That is the "scrambled": whoever has the disk has the key.
- **With a master password** the key is PBKDF2-HMAC-SHA-256 of it (built here on TinySSH's SHA-256; a salt of
  16 random bytes; as many rounds as this PC does in about half a second when the password is set, 4096 at
  least, kept in the file's header). The store is then locked at each start.
- **The dialog** (`kernel/wm/deskpass.c`): the first call that needs a locked store puts up a window of the
  desktop's own and waits; its keys go to the kernel, never to an app; Enter tries the password (wrong: it asks
  again), Esc refuses the call. With no desktop on the screen the call is refused at once. SECRETS' calls are
  made without the app's lock.
- **`glos secrets`** (SSH): the store's state; `unlock PASSWORD`; `password OLD NEW` (`-` for none) sets,
  changes or removes the master password; `allow` and `deny PROGRAM NAME` for a shared secret. Its words are
  kept out of the log.
- **PKG's local source** (`apps/pkg/pkg.c`): `PKG INSTALL C:\PATH\X.ZIP` installs from a file on this PC
  (its name and version from its GLOSPKG.INI), with no index and no signature. Its list says `source local
  PATH`; PKG says "local" when it installs and in `LIST -I`; `UPGRADE` leaves a local package alone.
- **Not done:** the Control Panel's page (phase D): until then the master password and the shared names are
  set with `glos secrets`; a consent dialog when a program first asks for a shared secret; a local package
  that no source has is not in PKG's window (only in `LIST -I`); the store's size is fixed (16 KB).
- **Tests:** host `secstore_test` (HMAC's and PBKDF2's known answers, the records, the file sealed, opened
  and refused when changed); `api_sec_case` (three starts of GLOS: kept across a restart, nothing in the clear
  in the file, a program outside GLOS's folder and the shared secret, the password's dialog by keys);
  `loopa-pkg` with a local package installed, kept at an upgrade, and removed.

### 14. RetroGPU's GLOS paths on 2.0

- **DOS-GL's windowed path** (`gl/src/dgl/glos.c`): DRAW's calls, the lock, and SOFT for the software renderer
  (RetroGPU's B3).
- **The SDL3 bridge** (`gl/tools/sdl`'s patches 0008 and 0009): WIN, EVENT, AUDIO's OUT, CLIP.
- **The HAL's port** (`hal/port/glos.c`): the lock and the cache call.
- **Tests and approval:**
  - RetroGPU's regression, and GLOS's `loopa-glwin`, `loopa-sdlwin` and `loopa-games` on 2.0;
  - merged in RetroGPU with the owner's approval.

**Step 14 as built** (2026-11-12):

- **What 2.0 lacked for it** (GLOS's side, merged first):
  - DRAW's CACHE (`struct glos_cache`): 1.4's write-combining call, for any program, app or not (a Glide game
    under DOS/4GW, a full-screen DOS-GL program). The same code as 1.x's (`glos_cache_range`).
  - SYS's STAT answers any program (GLOSLOG's use of 1.x's).
  - CORE's EVENT, SLEEP and YIELD and THREAD's waits are points where the first thread's turn with the engine
    may end, as every 1.x call was: a DOS-GL program waiting for an event doesn't hold the desktop's engine.
- **DOS-GL's windowed path** (RetroGPU `gl/src/dgl/glos.c`): CORE's VERSION, INIT and CLOSE, WIN's CREATE and
  SHOW, DRAW's GPU, GPU_LOCK, GPU_UNLOCK, VRAM, WINVRAM and SCREEN, by 2.0's numbers and structures
  (`<glos/api2.h>`; the calls are made there, not through libglos). The window is a handle
  (`dglGetGlosWindow` returns it); the sizes a window can have come from the work area.
- **The SDL bridge** (patches 0008 and 0009): its own copy of the part of 2.0 it uses (`SDL_glos.h`); WIN's
  CREATE, SHOW, PLACE and FOCUS, the title as a property, DRAW's PIXELS, PRESENT and SCREEN, CORE's EVENT
  (KEY, TEXT apart from the key, MOUSE, WHEEL, FOCUS, SIZE, CLOSE, and END as a quit), AUDIO's OUT (a stream is
  a handle). No clipboard yet: it had none on 1.x either.
- **The HAL** (`hal/port/djgpp.c`, `ow_dos4g.c`): `sys_cache_wc` calls DRAW's CACHE. (The plan named the HAL's
  port for GLOS, `hal/port/glos.c`, and a lock: that file is the kernel's own port and makes no call; the lock
  is DOS-GL's, above.)
- **A program is all 1.x or all 2.0:** DOS-GL's library and SDL moved together; programs linked against both
  are rebuilt (the SDL examples, PrBoom; Fifth Wheel when RetroGPU's main has this).
- **SOFT** (DRAW's BLIT for a software renderer) has no user yet: RetroGPU's B2 and B3.
- **Tests:** GLOS's `loopa-glwin` (3), `loopa-sdlwin` (2) and `loopa-games` (2) with the converted programs;
  WARPTRI under GLOS on the G400 (the rings write-combining through the 2.0 call); RetroGPU's regression
  (`tools/regress.sh merge`); APITEST's `cache-any` and `stat-any`.

### 15. GLOS's apps on 2.0, 1.x removed, B's exit

- **GLOS's apps move to 2.0:** the toolkit (its 1.x calls; toolkit 2 itself is phase C's) and the apps' own calls.
  The goldens' pictures are unchanged.
- **1.x is removed:** `api.c`'s 1.x table goes, INIT refuses major 1, and VERSION answers 2.0 only.
- **B's exit:**
  - every suite green on 2.0: the full gate, `loopa-m8`, `loopa-m9`, `loopa-m10`, `loopa-api` with every area;
  - RetroGPU's suites on 2.0;
  - APITEST on bench-g400 and the P4.

**Step 15 as built** (2026-11-12):

- **The toolkit** (`sdk/gui`): its windows are handles, made with WIN's CREATE (a pop-up and the desktop by
  kind, the rest by flags) and found again with DRAW's PIXELS; the title is a property; its loop takes CORE's
  events and makes of each a record of its own for its widgets (a key with its character, the mouse, the wheel,
  focus, size, close). Events that are no window's (a job's, a watched folder's, the shell's, a connection's)
  go to the app as 2.0 gives them: `gui_on_event()` takes a `struct glos_ev`. END ends the loop. The toolkit's
  own double-click timing stays (toolkit 2 is phase C's).
- **The apps:** Files (SETTINGS, JOB's detached run, FS's WATCH, SHELL's events), the Terminal (JOB: a window
  job's output, keys and end; NET for its ssh), the Monitor (SYS: STAT's system and memory, PROGRAMS, KILL, LOG
  read to its end), the Control Panel (SETTINGS), PKG and FETCH (INIT, SETTINGS, NET through `sdk/http` and
  `sdk/tls`).
- **The goldens are the same:** the 357 files `make gui-goldens` writes on the host are byte for byte what
  1.x's toolkit and apps drew. `tests/host/glosshim.c` gives the host libglos's 2.0 functions.
- **What 2.0 lacked for them:**
  - JOB's READ with `GLOS_JOB_KEYS`: the keys typed to a window job that ended without reading them (the
    Terminal's typing ahead; 1.x's `glos_job_keys`).
  - SYS's LOG for any program, as STAT is (GLOSLOG; following the log stays an app's).
  - libglos: `glos_why()`, the GPU's calls (`glos_gpu`, `glos_gpu_lock`, `glos_vram`, `glos_winvram`),
    `glos_net_close()`.
- **One library:** `libglos.a` (`sdk/libglos`, `glos/glos.h`) has the API's functions, the threads' C-library
  lock, the 2D library, the settings' schema, time zones and code pages, and the BSD sockets (`glos/net.h`, now
  on NET; still no listening through them). 1.x's library is deleted.
- **The names:** the API's header is `glos/api.h` and the library's `glos/glos.h` (they were `api2.h` and
  `glos2.h` while 1.x stood beside them). `glos/api2.h` remains as one line that includes `api.h`, for RetroGPU's
  DOS-GL until it asks for the new name.
- **The test programs** that were 1.x's (APPTEST, WINTEST, GPUTEST, AUDTEST, JOYTEST, NETTEST, RUNTEST, CACHEWC,
  GLOSLOG) call 2.0; their suites are as they were, but for what 2.0 changed: an app has 16 connections (NETTEST
  opens 16 and is refused a 17th), and a refused INIT gives its reason in the structure.
- **1.x is removed from the kernel:** a call whose number has no major 2 is refused with `GLOS_E_VERSION`
  (`kernel/app/api.c`): a program built for 1.x finds no API it knows and carries on as on plain DOS. Gone:
  1.x's table, its queue of events in every app, its front for sockets, its figures. What the kernel had taken
  from 1.x's header for its own use (the desktop's events, a window as the desktop describes it, the agent's run
  flags) has names of its own in `kernel/include/kapi.h` (`KEV_`, `struct kevent`, `KWIN_`, `KRUN_`); no program
  sees them, and `include/glos/api.h` is the API alone.
- **A program made an app without asking** (`glos run --app`, a profile's `app = 1`) has no API state at all:
  it makes no calls and is given no events, only its keyboard and mouse as a DOS program reads them.
- **Injected keys wait for a slow app** (`glos key`, `glos type`): by how full the app's 2.0 queue is (they
  looked at 1.x's queue, which a 2.0 app never used).
- **The gate** (2026-11-12, 33 suites, 150 minutes alone on the build host): 31 passed as run. The games suite
  wanted Fifth Wheel built again for 2.0. The network apps' suite failed on the emulated Pentium II, and not by
  GLOS's doing: NETTEST's 16 connections at once overran 86Box's SLiRP poll set (16 entries allocated, 128
  allowed), which left the guest's frames undelivered. RetroGPU's 86Box patch 0127 (main 1c0081b; 86Box's
  master has the same fix) mends it; both suites pass with it.

## Risks

| Risk | What is done about it |
|---|---|
| Threads inside a DPMI context (step 4) break assumptions in the DPMI host | The design note reviewed first; step 4 early; THRTEST and the hostile suite |
| The transition dispatcher lets a 1.x bug into 2.0, or the reverse | Separate tables; APITEST covers 2.0, the existing suites 1.x; step 15 deletes 1.x whole |
| The C library's lock is missed somewhere (a stdio call without it) | Link-time wrapping, checked by a map-file test that every wrapped symbol goes through libglos |
| Phase B is long, and phase C waits on it | Steps 1-6 first; phase C starts after 6 |
| 86Box can't test capture or USB MIDI | Capture checked on bench-g400 by hand; USB MIDI in phase F with the owner's keyboard |

## The owner's answers (2026-11-09)

1. **The transition:** 1.x answered beside 2.0 until step 15, which removes it. v1 ships 2.0 only.
2. **USB MIDI input:** phase F's, with MIDI Studio.
3. **The OPL3's General MIDI bank:** Freedoom's GENMIDI, its licence checked at import.
4. **SCHEDULE:** kept and run by the kernel.
