# GLOS API 2.0: design (GLOS v1, phase A)

**Status:** approved at the owner's review (2026-11-06). Phase B builds it a step at a time
(`docs/v1/phase-b.md`). Areas already built (CORE, WIN, DRAW, INPUT, THREAD as of 2026-11-10) have an
"As built" list below where they differ from the design. The exact structures and numbers are
`include/glos/api.h`, which is the reference from there on.

API 2.0 replaces API 1.x outright: the owner's choice of a clean 2.0, with no 1.x compatibility. It is designed
from phase A's plans:
- the apps (`apps/*.md`);
- the shell (`shell.md`);
- the follow-up IDE (`ide.md`).

It is frozen as GLOS's v1 API when GLOS v1 ships. After that it only grows (D14): nothing changes meaning, nothing is
taken away.

This document fixes the API's shape and every area's calls, objects and events at the level needed to approve the
design. The exact structures and numbers are written in `include/glos/api.h` in phase B, from this.

## What stays from 1.x

- **Finding GLOS:** DPMI function 0A00h with the name "GLOS". The entry comes back in ES:EDI as a far procedure.
  A program under DOS/4GW (Open Watcom's) never gets that far: DOS/4GW answers 0A00h itself, for its own name
  only. It uses INT 2Fh AX=168Ah instead (DPMI 1.0's vendor entry: DS:(E)SI the name, "GLOS"; AL=0 and the same
  entry in ES:(E)DI), which DOS/4GW passes to GLOS. Proven by DOS-GL on bench B, 2026-11-23; RetroGPU's
  `hal/port/ow_dos4g.c` tries 168Ah when 0A00h comes back with the carry set.
  Plain DOS and other DPMI hosts have no such name, so a program that gets no answer runs as a DOS program.
- **Becoming an app:** an app is a DOS program that calls INIT. It then runs on a thread of its own beside the
  other apps, and has the rest of the API.
- **Errors:** the carry flag set, the error's code in EAX.
- **Text:** UTF-8 everywhere.
- **Structures:** each starts with its own size.

## What 2.0 changes in the shape

1. **One structure a call.**
   - Every call takes EAX, the function's number, and EBX, the address of its structure (or 0 for calls with
     nothing to pass). The structure holds the call's arguments and receives its results.
   - New arguments are added at a structure's end. An older program's smaller structure still works: GLOS reads
     the size and treats what is missing as zero.
   - This is the main defence against "API v37". A call grows without a new function or a new version.
2. **Numbers by area.** A function's number is its area's number times 256, plus its number in the area. Each area
   grows at its own end, and none runs into another.
   - **As built:** the number also carries the major version: 20000h + the area times 256 + the function. 2.0's
     calls never meet 1.x's (0-33), and every call says which API it is.
   - **As built:** ECX and EDX are 0 in a call. A call that waits may return `GLOS_E_AGAIN` when an interrupt of
     the program's own is due: its handler runs, and the caller makes the call again with ECX and EDX as they
     came back, for the rest of the wait (libglos does this).
3. **Handles.** Everything an app makes is a handle, a 32-bit number whose top byte says its kind:
   - windows, threads, locks, timers, jobs, streams, connections, watches, tray icons, notifications, debug
     channels, clipboard transactions.

   One call closes any handle. When an app ends, GLOS closes all its handles.
4. **Properties.** Most of what a handle has is a property, read and set with two generic calls by the property's
   number. For example, a window's title, icon, cursor, minimum size and state, or a stream's volume.

   A small addition later is a new property number, not a new function.
5. **Features, not versions.**
   - FEATURES returns, for each area, a bit set of what this GLOS has.
   - Apps test features, not version numbers. The version is 2.0 at GLOS v1, and rises only with GLOS releases that
     add features (2.1, 2.2): one step a release, never one a feature.
6. **One event queue an app.**
   - Every event (input, window, timers, jobs, the network, the shell's icons, other threads' posts) comes through
     one queue, in one structure: a common header, then a part for its kind.
   - Any thread of the app may wait on the queue or post to it.
7. **Who started whom.** GLOS remembers which app started each job and app. Some calls are allowed only on programs
   the caller started: DEBUG, CAPTURE, a job's output and input.

## The areas and their calls

Each area below lists its calls, its handles' properties, and its events. "(new)" marks what 1.x didn't have.

### 00h CORE

| Call | What it does |
|---|---|
| VERSION | The API's version, GLOS's build, and FEATURES' table (for any program, app or not) |
| INIT | Become an app. The program says the version it was built for (major 2), its name, its help page, its icon (a resource) and its Start menu category. Refused for major 1 |
| CLOSE | Close any handle |
| GET, SET | A handle's property, by number (new) |
| EVENT | Wait for the next event: a timeout, and optionally only some kinds (new: the filter) |
| POST | Put an event of the app's own on its queue, from any of its threads (new) |
| TIMER | A timer: one-shot or repeating, its events on the queue (new: today the toolkit times by EVENT's timeout) |
| TICKS, SLEEP, YIELD | As in 1.x |
| TIME | UTC and how it was set, as in 1.x; and the region's offset (new) |
| RANDOM | As in 1.x |

- **As built (step 1):**
  - INIT takes the app's name, Help page and Start menu group, not its icon: an icon is a window's (WIN) and a
    Start entry's (SHELL).
  - TICKS gives its milliseconds in EAX (no structure); VERSION gives its version there when EBX is 0.
  - TIME's offset is in seconds.
  - Errors keep 1.x's numbers where the meaning is the same. 6 is HANDLE; 16 to 20 are new (KIND, PROPERTY,
    ROOM, REFUSED, AGAIN).

### 01h WIN (windows)

| Call | What it does |
|---|---|
| CREATE | A window. Its kind: normal, dialog (owned by another, optionally modal), tool window (no task bar button), popup (menus, drop-downs: as 1.x's GLOS_WIN_POPUP), the shell's desktop, full screen. Its client area's size and place (or "anywhere") |
| SHOW | Its state: hidden, normal, minimised, maximised, full screen (new: minimise, maximise, full screen) |
| PLACE | Its rectangle, for the normal state (move and resize together) |
| FOCUS | The focus, and in front. Another app's window only for the shell app and Task Manager |
| ENUM | The windows of an app, or all (for the shell and Task Manager): handles, titles, icons, states (new) |
| EMBED | A window of a program the caller started placed inside one of the caller's, as a child (new: the screensaver preview, the IDE's form preview) |

- **Properties:**
  - title; icon (a picture in the app's memory, 16x16 and 32x32);
  - cursor (one of the standard ones: arrow, busy, text, hand, crosshair, the resize arrows; or the app's own
    picture);
  - minimum and maximum client size; resizable or not;
  - (2.18) a size in steps: the user sizes it by whole steps over a base and sees the size in them (the
    Terminal's characters, "100x37");
  - owner, modal;
  - on top; task bar button (yes, no, or grouped under another);
  - the task bar button's flash (asking for attention: Chat), progress (a bar across it: copies, downloads) and
    menu entries (Play and Pause for the Audio Player, sent back as events);
  - help page;
  - state (read: normal, minimised, maximised, full screen; "not answering");
  - snapped (read).
- **Events:**
  - a key, the mouse and the wheel (INPUT's);
  - focus gained and lost;
  - resized (new pixels: DRAW);
  - state changed;
  - close asked;
  - not answering (to the shell);
  - help asked (F1);
  - the theme changed (from SETTINGS).
- **The decorations are GLOS's:**
  - the title bar with minimise, maximise/restore and close;
  - borders to resize from every edge and corner;
  - snapping;
  - double-clicking the title.

  An app with a bare window (BARE) draws its own and asks GLOS to move or resize it (a call for "the user is
  dragging my title" and "the user is dragging my edge", as Windows' hit-test does).

- **As built (step 2):**
  - The title bar's boxes are at its right (minimise, maximise or restore, close), the title and the window's
    icon at its left.
  - An edge is caught from 3 pixels outside the frame.
  - EMBED comes with CAPTURE (step 12): both are for programs the caller started.
  - F1 is a key like any other: the toolkit opens Help at the window's HELP property.
  - A task-bar button is there or not; grouping under another window's button isn't built.
  - A window's icon is 16 by 16; the 32 by 32 one comes with Alt+Tab (phase D).
  - "Not answering" is told by ENUM, the window's title and the pointer; the event to the shell comes with
    SHELL (step 8).
  - FOCUS by another app's window number is anyone's until step 8 keeps it to the shell and Task Manager.

### 02h DRAW (pixels, the screen, the GPU)

| Call | What it does |
|---|---|
| PIXELS | Where a window's pixels are, their format and pitch, as in 1.x |
| PRESENT | The rectangles drawn, as in 1.x |
| SCREEN | The screen's size and format; the modes (for the Control Panel) |
| GPU, GPU_LOCK, GPU_UNLOCK, VRAM, WINVRAM | DOS-GL's windowed path on a Matrox card, as in 1.x, unchanged in meaning |
| SOFT | DOS-GL's software renderer's path: a window's pixels in a format DOS-GL draws into, and PRESENT (new: replaces GPU on other cards) |

- **Events:** the pixels moved (after a resize or a mode change, as 1.x's RESIZE).
- **As built (step 2):**
  - SOFT is BLIT: pixels in any format of 8, 16 or 32 bits (a palette of the app's own for 8) into the window.
    A renderer whose format is the screen's draws straight into PIXELS.
  - The display's modes are a call of their own (MODES), built with step 5's display settings.
  - The GPU's calls are the app's first thread's alone (step 4).

### 03h INPUT

| Call | What it does |
|---|---|
| KEYS | The keyboard's state now (which keys are down, the lock keys) |
| CAPTURE_MOUSE | The mouse's events to this window while a button is down, wherever the pointer goes (new) |
| PADS | The pads and joysticks: each one's kind, buttons, axes, and its state now (new) |
| GAMEPORT | The virtual game port's sources and mapping (the gamepad plan's J6), read and set, and the axis range (new) |

- **Events:**
  - **Keys:** the set 1 code, the character, the modifiers. With a flag for raw keys: down and up with no repeat
    (new: MIDI Studio's PC piano).
  - **Text:** a character typed, apart from the key, for later input methods (new).
  - **The mouse:** moved, a button, the wheel's notches (1.5's), double-click marked by GLOS from the settings'
    time.
  - **Pads:** a pad connected or gone; a pad's state changed (new).
- **As built (step 3):**
  - Raw keys are a mode of the app (MODE, a call the design didn't have), not a flag on each event: no repeats
    and no TEXT while it is on.
  - TEXT comes for every character typed (20h and above), after the key's KEY event.
  - CAPTURE is the mouse without a button held (for menus and drop-down lists): a window already has the mouse
    from a press in it until every button is up.
  - Presses are counted (`clicks`: 1, 2, 3) rather than a double click marked.
  - Pads are as the kernel has them today: two, a left stick with the direction buttons folded in, a right
    stick where there is one, up to 16 buttons. More comes with the drivers' work (phase H).
  - GAMEPORT only reads; `[joystick] port` and `range` are settings.

### 04h SHELL

| Call | What it does |
|---|---|
| TRAY | An icon in the notification area: its picture, its tooltip; changed or removed. Its events: click, double-click, the menu asked for (new) |
| NOTIFY | A notification: icon, title, text, up to two actions; its events: an action chosen, dismissed (new) |
| ENTRY | The app's Start menu entry: its name, icon, category, command line; and its jump list (recent items, tasks) (new) |
| RECENT | A document opened, for the jump list and the Start menu's search (new) |
| OPEN | Open a file or a link with its default app, or a named one ("open with"), as the shell would (new) |
| ASSOC | The kinds of file and their apps, read and set; and verbs, other apps' entries for a kind of file in Files' context menu ("Add to ZIP", "Play") (new: today `[open]` through CONFIG) |
| HELP | Open Help at a page (new) |
| POINT | Where a part of the shell is on the screen (the Start button, the task bar, the clock), for the tour (new) |
| SCHEDULE | A command run at times (daily, weekly, at GLOS's start), kept by the shell (new: Disk Tools' backups) |
| DESKTOP | The shell app's desktop window and its launcher events, as 1.x's GLOS_FN_SHELL |

- **Drawing:** the task bar, the notification area, notifications and Alt+Tab are drawn by GLOS (`kernel/wm/desk.c`),
  so they never wait on an app.
- **The Start menu:** drawn by the shell app (Files) from the entries it reads here.
- **Events:**
  - the tray icons';
  - the notifications';
  - for the shell app: launcher asked, task list asked, an entry added.

- **As built (step 8):** all ten calls.
  - The shell is one of GLOS's own programs (its file is in GLOS's folder), one at a time.
  - A tray icon's tooltip is drawn by GLOS; its menu is the app's own window, opened at MENU's event.
  - A notification has no progress bar or input field: a title, text, an icon, two actions.
  - Verbs are kept in the program's profile, not in a section of their own.
  - OPEN gives a job's number; the program runs on when the caller ends.
  - Error 21, NOT_FOUND, is new: no such file, no program for its kind, no such verb, no Help.
  - An entry is the program's profile in GLOS.CFG; its icon is one of GLOS's named kinds until phase C. The jump
    list's recent items are RECENT's, by program; its tasks are ENTRY's TASK.
  - The recent documents and the schedule are kept in GLOS.DAT beside GLOS.CFG.
  - SCHEDULE is kept and run by the kernel, not by the shell: `start`, `daily HH:MM`, `weekly DAY HH:MM`; missed
    times are made up for by one run.

### 05h CLIP (the clipboard)

| Call | What it does |
|---|---|
| OPEN | A clipboard transaction (to read or write consistently) |
| PUT | Data in a format, replacing what was there when the first PUT of the transaction comes |
| GET | Data in a format |
| FORMATS | The formats there now |
| FORMAT | A private format's number by its name ("glos.gui.widgets", the IDE's) |

- **Standard formats:**
  - text (UTF-8);
  - an image (32-bit RGBA with its size);
  - a list of files;
  - rich text (the toolkit's styled runs, for Notepad's highlighted copies).
- **No limit but memory.** The data is held by GLOS, so it stays when the app that put it ends.
- **Events:** the clipboard changed.
- **As built (step 6):**
  - What a transaction put becomes the clipboard at its CLOSE, all at once.
  - GET reads from an offset; one format's data is 16 MB at most.
  - Up to 8 formats at once; up to 64 private formats.

### 06h DND (drag and drop)

| Call | What it does |
|---|---|
| DRAG | Start dragging: the formats offered, the data (or a promise to give it on drop), the effects allowed (copy, move, link), a picture under the pointer |
| TARGET | A window's (or a part's) formats and effects it accepts |
| ANSWER | The effect for the place the pointer is now, during a drag over the app's window |

- **Events:**
  - for the target: enter, over (place), leave, drop (with the data);
  - for the source: the effect done.
- **Who takes part:** apps, and GLOS's own desktop (files dropped on the desktop go to the shell app).
- **As built (step 6):**
  - DRAG takes a writing clipboard transaction as the drag's data; a promise of data at the drop isn't built.
  - A target is a whole window; its app answers by the pointer's place.
  - The drop gives the target a reading transaction on the data.
  - The picture is opaque and goes beside the pointer, whose shape says what a drop would do.

### 07h THREAD

| Call | What it does |
|---|---|
| CREATE | A thread of the app's own: an entry, an argument, a stack size (new) |
| EXIT, JOIN | End this thread; wait for another to end |
| LOCK | A lock (a mutex), and its take and give with a timeout |
| SIGNAL | An event object, set and waited for, with a timeout |
| WAIT | Wait for any of several handles (threads, signals, jobs, streams) or a timeout |

- **The C library:** DJGPP's isn't safe for threads. libglos gives a lock around the C library's calls (malloc,
  stdio, file I/O) and documents which are safe. The toolkit is used from one thread (the window's), with work
  handed to others and results posted back as events.
- **As built (step 4; the design in full is `docs/supervisor.md` §12.7):**
  - The calls are CREATE, EXIT, JOIN, LOCK, TAKE, GIVE, SIGNAL, SET, WAIT, SELF.
  - CREATE takes the top of a stack the app gives (libglos allocates it), a class (normal or background), and a
    selector for the thread's data segments (libglos gives DJGPP's second one, which its signals don't shrink).
  - At most 16 threads beside the first.
  - The first thread alone has the app's interrupts, callbacks and exception handlers, and the GPU. An
    exception in another thread ends the app, with a crash report naming the thread.
  - Every GLOS call may be made from any thread; an app's calls run one at a time, except those that wait.
  - WAIT takes threads, signals and timers today; jobs and connections join it with their steps.
  - A threaded program is linked with libglos's file of linker options (`glos2wrap.opt`), which puts the lock
    round 68 C library functions.

### 08h JOB (running programs)

| Call | What it does |
|---|---|
| RUN | A program or a command line, with the details below |
| READ | Output from its stdout or stderr pipe, as it comes (new: streamed) |
| WRITE | Input to its stdin pipe (new) |
| SIGNAL | Ctrl+C, Ctrl+Break, or end it (new: as a call, beside the kill call) |
| STATUS | Running or ended, its exit code, its time |
| SIZE (2.1) | A shell job's terminal has another size |

- **RUN's details:**
  - its working folder and environment;
  - its stdin, stdout and stderr: pipes to the caller, files, or the console;
  - how it runs: a session, exclusive, windowed (a text window), as an app, with a profile; direct mode; or hidden;
  - long command lines: past DOS's 126 characters, passed in DJGPP's way (the `CMDLINE` variable) and as a response
    file for programs that take one (the IDE's compilers).
- **Events:** output available; ended.
- **2.1: GLOS's shell as a job** (`how = GLOS_RUN_SHELL`; docs/v1/shell.md, step S2c; built 2026-11-13). The job
  is a session of GLOS's shell, not a program: `cols` and `rows` (two fields at the structure's end) are its
  terminal's size; `command` empty is a login, to `EXIT`, else that line is run and the session's end is its.
  READ gives the terminal's bytes (UTF-8, with an xterm's sequences), WRITE's input what is typed there, SIZE a
  change of the terminal's size; STATUS, the event and CLOSE as for a program; SIGNAL's INT and BREAK are Ctrl+C
  typed, END the session's end (code 255). With no terminal (0 by 0) a line's output comes as it is, errors on
  the second stream. `GLOS_MINOR` is 1; a program built for 2.0 sees nothing change.
- **2.1: a program run at a terminal** (INIT's flag `GLOS_INIT_TERMINAL`, SYS's `TERMINAL` call, `GLOS_EV_TERMINAL`;
  built 2026-11-13). An app that says so at INIT and was started by a shell's session at a terminal has that
  terminal while it runs: the shell waits for its end and takes its exit code; `TERMINAL` reads what was typed
  as the terminal sent it, writes bytes to it as they are, and gives its size; the event says more was typed or
  the size changed. Started anywhere else, the call is refused. For the SSH client and its like.
- **Ownership:** a job belongs to the app that ran it. READ, WRITE and SIGNAL are for its owner. Task Manager's
  "end" uses SYS's kill, which is for any program.

- **As built (step 9, first part):** RUN, READ, WRITE, SIGNAL, STATUS.
  - A hidden job runs beside the desktop; its standard input can be the app's (WRITE), its two outputs are read
    apart. A window's job is typed to with WRITE's keys.
  - No call waits: `GLOS_EV_JOB` tells the app when to READ.
  - Files for the three streams (opened by GLOS before the program starts, not by COMMAND.COM); command lines
    up to 1,023 bytes (`CMDLINE`). Response files are the app's own to write.

### 09h FS (files and disks)

| Call | What it does |
|---|---|
| LIST | A folder's entries, many at a time (names, sizes, dates, attributes), from where the last call stopped (new: Files' folders that load as they go, without a DOS call for each file) |
| INFO | Several files' details at once (new) |
| DRIVES | The drives: kind (floppy, hard disk, CD, network, RAM), label, size and free space; a floppy changed (new) |
| WATCH | A folder or a file watched for changes, as 1.x's GLOS_FN_WATCH (new: a file, for Notepad's "changed on disk") |
| SECTORS | A disk's sectors read or written through INT 13h, the disk cache told (new: Disk Tools) |
| DRIVE | (2.35) A removable drive ejected, unmounted or mounted again: the shell's EJECT, UNMOUNT and MOUNT n, for Files' and Disks' buttons |

- **Long file names:** through DOS's LFN API (INT 21h 71xxh), which GLOS passes through. GLOS's boot image loads
  FreeDOS's DOSLFN by default, so every GLOS install has it. GLOS's calls (LIST, INFO, WATCH) and DOS's own take
  long names. Where no driver is loaded (a user's own boot), names are 8.3 and FEATURES says so.
- **Ordinary file I/O:** stays the C library's, through DOS (GLOS's DOS server), as in 1.x.
- **As built (step 7):**
  - LIST gives records in the caller's buffer, a batch a call, through a listing's handle.
  - Names and paths are UTF-8; dates are DOS's packed date and time.
  - A drive says whether it has long names (`GLOS_DRIVE_LONG`); FEATURES doesn't.
  - DRIVES never spins a floppy or a CD unless that drive is asked for.
  - SECTORS refuses writes to the disk GLOS runs from.

### 0Ah AUDIO

| Call | What it does |
|---|---|
| OUT | A stream out: its rate, format and channels, written in blocks, its position, paused or not (1.x's GLOS_FN_AUDIO, grown) |
| IN | A stream in: the input chosen, rate, format, read in blocks as they fill (new: recording) |
| MIXER | The master volume and mute; the streams (every app's) with their volumes; the chip's channels (wave, FM, CD, line, microphone) and the recording input (new) |
| LEVELS | Each stream's and the output's level now, for meters (new) |
| MIDI_OUT | A MIDI port out: the OPL3 (GLOS's FM driver with General MIDI patches) or an MPU-401. Messages with times, played by GLOS on its tick (new) |
| MIDI_IN | A MIDI port in: an MPU-401, or a USB MIDI device. Messages with their times, as events (new) |
| DEVICES | The sound devices and ports (new) |

- **Properties:** a stream's volume, balance and mute.
- **CD audio:** MSCDEX's calls are DOS's, made through DPMI as today; the CD's line is one of MIXER's channels.
- **Screensavers never touch sound,** so music and recordings go on under them.
- **Events:**
  - a stream started or ended (for the Mixer);
  - a block wanted (out) or filled (in);
  - MIDI in;
  - a device came or went.

- **As built (step 10, first part):** OUT, MIXER, LEVELS, DEVICES.
  - OUT keeps 1.x's shared ring: nothing is called to write a block. "A block wanted" is `GLOS_EV_AUDIO` when
    the ring falls below the stream's NOTIFY.
  - A stream's volume, balance, mute and pause are properties; so are its position and what is queued.
  - The master is GLOS's own (software), kept in GLOS.CFG; the chip's master is one of the chip's channels.
  - No event yet for a stream started or ended.
- **As built (step 10, second part):** IN.
  - A stream in is OUT's structure and ring the other way round. "A block filled" is `GLOS_EV_AUDIO` when its
    NOTIFY's bytes wait.
  - The card records what MIXER's input says, at the mixer's rate; GLOS converts to the stream's.
- **As built (step 10, third part):** MIDI_OUT and MIDI_IN.
  - One structure for both, its `what` OPEN, SEND, FLUSH or RAW; a port is a handle.
  - Ports: the FM chip (an OPL3 or OPL2; GLOS's driver, Fifth Wheel's General MIDI instruments) and an MPU-401.
  - A message carries its time on GLOS's clock; GLOS plays it on its tick. The queue holds 512.
  - MIDI in: a `GLOS_EV_MIDI` event for each channel message, with the time it came. No USB MIDI yet (phase F).

### 0Bh NET

| Call | What it does |
|---|---|
| CONNECT, SEND, RECEIVE | TCP, as 1.x's GLOS_FN_NET |
| LISTEN, ACCEPT | A port to accept connections on (new) |
| DATAGRAM, SENDTO, RECVFROM | UDP: a datagram port, one datagram out, the next one in (2.2) |
| SERIAL | A COM port as a connection: its bytes by SEND and RECEIVE (2.10) |
| RESOLVE | A name's address (DNS) |
| STATE | The network: the card, the link, the address, DHCP's lease, DNS, the gateway, the counters (new: the tray's icon and the Network page) |

- **Events:**
  - a connection's state, bytes waiting, room to send (as 1.3's GLOS_EV_NET);
  - the network's state changed (new).

- **As built (step 11):** all of the table.
  - A connection and a listening port are handles; their state, what waits, the room, the other end's address
    and port are properties. CLOSE is CORE's; a RESET property makes it abrupt.
  - ACCEPT takes the connection that came first; up to `backlog` wait, with what they sent.
  - STATE lists interfaces as structures: the card, then the cable link if one is up (2.2: its kind serial or
    parallel, its port as its name, and the address it has, the network's own when the PC is a member there).
    A card's link isn't known yet.
  - NET's calls don't hold up the app's other threads.
- **2.2 (2026-11-15): datagram ports**, asked for by a game's LAN play (Echoes of the Void). 1472 bytes a
  datagram, 64 waiting at most, broadcasts for a port that has its BROADCAST property, the cut-short datagram's
  whole length told. As built: supervisor.md §17.11. On the BSD layer: `SOCK_DGRAM`.
- **2.3 (2026-11-15): NET for a program that is not an app** (the owner: a full-screen program gets the network
  too). NET's calls, and CLOSE, GET and SET for their handles; no events; waits are on the program's one
  thread. As built: supervisor.md §17.11.
- **2.9 (2026-11-20): the PC's own ports, from the PC itself.** Until now nothing a program sent to this PC
  came back to it: there was no 127.0.0.1, and a packet for the PC's own address went out of the card for
  nobody. Now a program connects to what another program, itself or GLOS listens on, at 127.0.0.1 or at the
  PC's own address, and datagrams go the same way (lwIP's loopback: an interface of its own for 127.0.0.1, the
  card's queue for the PC's address; taken in on the network thread's turns). The network must be up all the
  same. A broadcast datagram is also given to the PC's other datagram ports on the port it is sent to (as from
  the PC's address; not to the sender's own port), so a program finds another on its own PC by asking
  everyone, as it finds one on another PC. **`GLOS_NETF_LOCAL`** on LISTEN: the port is listened on at 127.0.0.1 alone, so it is this PC's
  programs' and no other computer's (a packet for 127.x that comes in by a card is dropped). Asked for by
  `ssh -L`: a tunnel's port is local unless it is opened. An older GLOS ignores the flag and listens for
  everyone: a program that relies on it reads VERSION's minor first. Tests: `APITEST net` (`net-own`,
  `net-local`), with the test's host finding nobody at the local port.
- **2.10 (2026-11-20): a serial line**, asked for by the Terminal's serial sessions. SERIAL opens COM1 to
  COM4 as a connection, with a speed (50 to 115200), a frame (5 to 8 bits, no, odd or even parity, 1 or 2 stop
  bits) and flow control (none, RTS and CTS, XON and XOFF). From there it is a connection: SEND, RECEIVE,
  CLOSE, GLOS_EV_NET, the WAITING and ROOM properties. Two properties of its own: LINES (the wires: DTR and
  RTS set, CTS, DSR, DCD and RI read) and BREAK. No network is needed. One at a time for all apps
  (GLOS_E_REFUSED for a second, and for the cable link's port); GLOS_E_NOT_FOUND where no chip answers. As
  built: `docs/v1/phase-f.md`. Tests: the sshc suite's `serial_case`.
- **2.12 (2026-11-21): the devices**, asked for by the owner for the Control Panel's Devices page. SYS's STAT
  has a new text kind, `GLOS_STAT_DEVICES`: every device GLOS finds (PCI functions, USB devices under their
  controllers, ISA cards GLOS's drivers know, the PC's own ports, keyboard controller, floppy controller and
  clocks, GLOS's virtual devices) a line each, `ID kind=... state=... driver=... why=... listed=1 can=1 ...`
  with its resources and numbers, and what its driver says of it on indented lines under it
  (`kernel/drv/devlist.c` says how the lines are written). Some 3 KB on a bench PC; up to 12 KB. A new
  setting goes with it, `[devices] off`: the devices whose GLOS drivers leave them to DOS, read as GLOS
  starts (the loader copies it: bootinfo version 10). The shell's `DEVICES` (`glos devices`) prints the same.
  An older GLOS answers GLOS_E_ARGUMENT for the kind. Tests: APITEST's `sys-devices`; the ssh suite's
  `devices` case.
- **2.13 (2026-11-22): a post to another copy of the program.** CORE's POST has a new field, `to`: another
  app's id (PROGRAMS') that the event goes to, if that app's program is the same file as the caller's (else
  GLOS_E_REFUSED; GLOS_E_NOT_FOUND if there is no such app); 0, or the app's own id, is the app itself, as
  before. It comes as GLOS_EV_POST. Help's first use: a second HELP.EXE (F1 in another program) hands its
  page to the Help already open, and ends (`glos_post_to`). An older GLOS reads the struct without `to`, and
  posts to the caller. Tests: APITEST's `post-to-self`, `post-to-none`; the Help F1 script on Loop A.
- **2.14 (2026-11-23): a floppy's track formatted; a part of the shell shown.** FS's FORMAT (5) formats one
  track of a floppy (drives 0 and 1, never the one GLOS started from) the BIOS's way: the media type for the
  disk's cylinders and sectors a track (INT 13h 18h, its table put at INT 1Eh for the format and DOS's put
  back after; 17h's types on a BIOS without 18h), the track's address fields (05h), and with `verify` the
  track read back, its sectors that can't be read said in `bad_lo`/`bad_hi`. A floppy's errors come and go:
  each step is tried three times, the drive reset between. SECTORS takes a floppy's layout (`cylinders`,
  `heads`, `spt`): a disk smaller than its drive's largest (720 KB in a 1.44 MB drive) is read and written by
  its own tracks; the drive's own when 0 (INT 13h 08h tells the drive, not the disk). SHELL's SHOW (10) tells
  the shell to show a part of itself as a press would: GLOS_SHELL_LAUNCH, the Start menu (GLOS_E_NOT_FOUND:
  no shell). Disk Tools' full format and the tour's Show Me are their first uses. An older GLOS answers
  GLOS_E_FUNCTION for both, and reads SECTORS' struct without the layout (the drive's). The disk cache forgets
  a drive's blocks on 05h already (native-dos's cache drops what a format overwrites). Tests: APITEST's
  `fs-format` (refusals; a floppy read by a layout given); the host's `diskjob_test` (a full format, bad
  clusters marked) and Disk Tools' `disks-format`; Help's `help-showme`.
- **2.16 (2026-11-30): a drive defragmented** (the owner's DEFRAG, [defrag.md](defrag.md), D3; 2.15 is the
  Terminal's JOB FRAME, N6e). FS's DEFRAG (6) runs the shell's DEFRAG's engine for an app, on a thread of
  GLOS's own: with `handle` 0 it begins a run on a drive of GLOS's own DOS (`drive`, `way` LOOK, FILES or FULL,
  GLOS_DEFRAG_HIDDEN) and gives its handle (GLOS_HK_DEFRAG, 17); a hosted start answered GLOS_E_REFUSED, `text`
  saying why, until hosted mode's end. With the handle, the run's state (STARTING while CHKDSK's checker and the
  look run; RUNNING; DONE, STOPPED; REFUSED with errors on the drive; FAILED) and figures as they are now (how far,
  the files in pieces now and at the start, the free space's runs, the moves and KB moved, the seconds, the
  drive's clusters and their size, the way advised, the open files left be, the looks again: the run takes the
  drive's lock a move at a time, others going on between), and with `map` and `cells` the map: a byte a cell for the
  clusters spread evenly over them (GLOS_DEFRAG_C_: free, in use, in pieces, staying, bad, being read, being
  written). GLOS_DEFRAG_STOP stops it after the move under way (the drive whole); GLOS_DEFRAG_NAME puts in
  `text` the path (short names) of the file in cell `cell`. The map and the name are made on a thread of their
  own (a drive's clusters may be millions: an app's call runs with interrupts off). Closing the handle, or the
  app's end, stops a run still going. Disk Tools' Defragment window is its first use. An older GLOS answers
  GLOS_E_FUNCTION. Tests: APITEST's `fs-defrag` (refusals; natively C: looked at, its map and a cell named;
  hosted refused); the native GUI run `dfgui` (tests/gui/disks-defrag.txt).
- **2.17 (2026-12-01): the monitor's EDID, and modes with their refresh and kind** (the owner's custom
  resolutions, [display-modes.md](display-modes.md), M5). DRAW's MONITOR (11) gives the EDID GLOS reads (GET) or
  the monitor's own (OWN), its bytes and where it comes from (none, the monitor, an override), the monitor's maker
  and product and the override's file (EDID\MMMPPPP.BIN in GLOS's folder, as CRU's override is for Windows);
  SET writes bytes as the override and CLEAR takes it away, either reading the EDID again and listing the modes
  again, `changed` saying the desktop's mode was set again (GLOS times it and its timing changed: the caller
  asks whether to keep it, as a new mode is tried for 15 seconds, and SETs the old bytes again if not). Bytes
  that aren't a good EDID: GLOS_E_ARGUMENT; the file not written: GLOS_E_REFUSED. DRAW's MODES gives struct
  glos_mode_info when glos_modes' new `entry` says its size: each mode's refresh (thousandths of a hertz; 0 for
  a BIOS's own) and kind (GLOS_MODE_NATIVE, MONITOR, CUSTOM, STANDARD, QUARTER, BIOS) and whether GLOS times it
  (OWN) and zooms it (ZOOM); a program of 2.16 or before gets struct glos_mode as before. The Control Panel's
  Screen list and Custom Resolutions are the first uses. An older GLOS answers GLOS_E_FUNCTION. Tests: APITEST's
  `modes-info`, `monitor-get`, `monitor-refused`, `monitor-set`, `monitor-clear`; the GUI script
  control-custres.txt.
- **2.11 (2026-11-21): a write-combining page of a video card's own**, asked for by DOS-GL's Rage 128 layer,
  whose command words were each an uncached write. DRAW's CACHE, until now for the program's conventional
  memory alone, also takes memory of a video card's that the program has mapped (DPMI 0800h): 4 to 64 KB, a
  power of two, the physical address a multiple of the size and all of it inside one memory range of a video
  card's by PCI (so never RAM, never another device). `GLOS_CACHE_WC` takes one of the CPU's variable ranges
  for it and maps the program's pages so that the range's type reaches them; the new `GLOS_CACHE_UC` (0) puts
  it back, and so does the program's end. One such range at a time for all programs (GLOS_E_REFUSED for a
  second program; also where the CPU's own ranges don't allow it); GLOS_E_FUNCTION on a CPU without such
  ranges; GLOS_E_ARGUMENT for anything else, which is also what an older GLOS answers for any address above
  the first megabyte, so a program needs no version check: it asks, and carries on uncached if refused. No
  new function. By hand: the `MTRR PAGE base [KB]` command (`MTRR PAGE OFF`; `MTRR OFF` too), for a program
  that maps the page afterwards. Tests: CACHEWC in `make loopa-dpmi` (`HX-CACHE-CARD`), the command in the
  ssh suite's `mtrr` check.
- **2.19 (2026-12-06): whether a card's mapped memory is write-combining**, asked for by DOS-GL, whose Radeon
  transform-engine path writes each draw's vertices into video memory and is only fast where those writes are
  combined (the 9200's Fifth Wheel: 35.7 against 96.2 fps). DRAW's CACHE with `type` GLOS_CACHE_QUERY (100h)
  answers in `type`, for any whole pages of a video card's memory the program has mapped (no 64 KB cap; nothing
  changes): GLOS_CACHE_WC if every page is write-combining as the program's mapping sees it (GLOS's automatic
  range over the framebuffer, the MTRR command's range or page, a DRAW CACHE page), GLOS_CACHE_UC if none is,
  GLOS_CACHE_MIXED (101h) if some are. GLOS_E_ARGUMENT for a range that isn't mapped, isn't the program's or
  isn't a card's, which is also what an older GLOS answers: a program checks the version (2.19), or takes a
  refusal as "not known". No new function. libglos: glos_cache_query(). Tests: CACHEWC (`HX-CACHE-QUERY`).
- **2.20 (2026-12-08): the desktop's DOS programs in a Terminal of their own** (N6g.5 part two, the owner's choice:
  "Terminal window for desktop-launched DOS programs by default, but can be a launcher/shortcut configurable option
  to start it fullscreen. If launched from a fullscreen terminal/app then the DOS program should also start
  fullscreen"; docs/v1/native-dos.md). Natively, JOB's RUN with GLOS_RUN_HIDDEN for a DOS program by its whole
  path that runs in a machine of its own (not a GLOS app; `[dos] machines`, its profile's `machine`) starts
  `TERM.EXE [-in DIR] [-full] -close COMMAND` from GLOS's folder instead. The job is TERM's: its handle, its end
  and its exit code are the program's, and nothing is READ. `-full` applies where the program's profile says
  `screen = full` or the app's focused window is full-screen. GLOS_RUN_WINDOW and GLOS_RUN_FULL are as before.
  New flag GLOS_RUNF_FULL_START (64), with GLOS_RUN_SHELL alone: that session's machines start on the card
  (an older GLOS refuses any flag there: check the version). GLOS_RUN_SHELL with a command and a terminal now
  runs that line and ends with it, as this API always said. Tests: ndos's nddesk case (NDOS_ONLY=desk).
- **2.23 (2026-12-11): EMBED shows a window that is hidden as it is first taken in**, inside the host (or once the
  host is next shown, if it is hidden or minimised then). A saver's preview started by the Control Panel showed its window itself and the
  page's preview surface took it in at its next look, up to 200 ms later, so a bare black window flashed at its
  own place first; now the saver leaves its window hidden (with an API of 2.23 or more; an older GLOS leaves such
  a window hidden, so there it shows it itself) and EMBED shows it in the page. Being shown so doesn't give the
  window the keyboard, and an EMBED that only moves an embedded window doesn't show it again (one its program has
  hidden stays hidden). No new function. Tests: APITEST's cap-embed-shows (API_ONLY=cap), the desk suite's saver
  cases (DESK_ONLY=saver), GUITEST's preview and preview-late.
- **2.24 (2026-12-11): OPEN with GLOS's own apps where [open] sets nothing.** A fresh GLOS has no `[open]` lines,
  so OPEN failed for every kind (GLOS_E_NOT_FOUND) and Files kept a table of its own of which app opens what. Now
  a kind `[open]` says nothing of opens with GLOS's own app for it (`assoc_default`, sdk/config/assoc.c): links
  and .HTM the Web Reader; .TXT, .LOG, .MD, .INI, .CFG and .DIZ Notepad; pictures Images; .PDF the PDF Viewer;
  sounds and playlists the Player. `gemini:` and `gopher:` addresses are links (kind .URL) as `http:` and
  `https:` are. A long name's four-letter extension is a kind too (.HTML, .JPEG, .MIDI: `assoc_kind`, and
  `[open]`'s keys), its letters in either case. An `[open]` line still wins. No new function. Found by the PDF Viewer's web links (the owner's
  "app basics", 2026-12-11), which an app couldn't open on a fresh GLOS. Tests: `assoc_test` (host), the PDF
  Viewer's pdf-links (a web link opens the Web Reader on Loop A).
- **2.25 (2026-12-11): SYS's STAT PRINTERS.** GLOS prints (kernel/drv/lpt.c): DOS's PRN and LPT1-3, in the system
  VM and every machine, and a machine's INT 17h, go to the parallel ports' printers. An app prints as DOS's
  programs do, by writing the port's DOS device, but couldn't know which ports the PC has or why a write failed:
  the device list's text says it, in a layout that may change. New kind `GLOS_STAT_PRINTERS` (3): a
  `struct glos_sys_printer` for each port the BIOS found, LPT1-3 in order: its number, I/O base, the status as
  INT 17h 02h says it, a `GLOS_PRINTER_` state (ready, busy, out of paper or nothing connected, off line, an
  error, held by a network such as PLIP), whether a program is printing on it (it has the port until it closes its
  printer's handle, ends, or 3 s after its last byte: another's writes are refused meanwhile), and who holds the
  port (no status is read while PLIP has it: its lines are the network's). No new
  function. The toolkit's printing (gui.h: `gui_print_dialog`, `gui_print_format`, `gui_print_start`,
  `gui_printer_state`) is built on it; Notepad's Print uses that. Found by Notepad's printing (the owner's "app
  basics", 2026-12-11). Tests: APITEST's sys-printers (none on the default boot; LPT1's with run.py `--lpt1`),
  `prtfmt_test` (host: the page layout), GUI script notepad-print (the host shim's made-up printers).
- **2.26 (2026-12-11): SECRETS's GRANTS and GRANT.** Which programs may use a shared secret was the user's to
  say only over SSH (`glos secrets allow|deny`). GRANTS (SECRETS 4) gives the shared secrets' names ("S\tNAME", never a
  value; an app's own secrets are not listed) and the grants ("G\tPROGRAM\tNAME"), a line each; GRANT (SECRETS 5)
  lets a program use a shared secret's name, or no more. Both are for GLOS's own programs alone, enforced by the
  kernel (another's is refused: GRANTS would show who reads what, GRANT give anyone access); GRANT changes
  nothing until the user has said yes in GLOS's own window (kernel/wm/deskpass.c's question: Enter yes, Esc no;
  no app can answer it; with no desktop, refused), and nothing is asked when it would change nothing. A program is
  a file's name ("CHAT.EXE": no path, taken in capitals), a name 1 to 63 bytes, neither with a control character:
  refused, never cut. Each change is logged (`GLOS-SECRETS grant prog= name= allow= r=`), never a value. A locked
  store is opened by the user first, as GET's is. The Control Panel's Secrets page lists them (Allow a program...,
  Take away). GLOS's review set the rules. Tests: `secstore_test` (the records walked), APITEST's sec-grants,
  sec-grant-bad and sec-grant (API_ONLY=sec: listed for GLOS's own, refused to another's, bad names, no desktop;
  GLOS's window: Esc no, Enter yes, allow then deny, logged), GUI scripts control-grants (host) and
  control-secrets (Loop A: allowed and taken away through GLOS's window).
- **2.29 (2026-12-13): JOB's RUN of a shell takes env.** RUN's `env` (NAME=VALUE strings, a NUL after each and
  one more, 511 bytes at most) was a program's alone; a shell (GLOS_RUN_SHELL) refused it. Now a shell's session
  has them, set after its own (DOS's master environment, TZ, GLOSCP, BLASTER): one of a name it has already in its
  place, the others after; its programs inherit them. Each string must have a name (no '=' in it, not empty) and
  no control character, and the block end within 511 bytes, else GLOS_E_ARGUMENT, nothing started; a lone NUL is
  none. They count as the shell's own changes, so every program it starts has them (a machine's too, when the
  whole environment is too big to give it); one that can't be kept (the shell's 64 variables full) is logged,
  `GLOS-SHELL env-dropped name=`. No new
  function: libglos's `glos_job_shell_env(line, dir, cols, rows, full, env)` fills it. Found by the Terminal's
  SFTP pane (docs/v1/apps/term.md): each tab's secret (GLOS_TERM_KEY) reaches SSH.EXE in that tab's environment,
  never typed or shown, so SSH.EXE's word to the terminal can be signed. GLOS's review set its shape. Tests:
  APITEST's shell-env (a variable and one in PATH's place), shell-env-refused (no '=', an empty name, a control
  character, 512 bytes) and shell-env-empty (a lone NUL).
- **2.34 (2026-12-16): INPUT's GLOS_EV_LEAVE** (the Desktop session's styles S4: a pop-up-look button left raised
  when the pointer went out of its window). The header alone, to the window that had the pointer's last event (its
  client area's, or its capture's) when they next go elsewhere: another window, its own frame, the desktop or the
  task bar, the focus gone, another window's capture, or its own let go with the pointer outside. Once a stay, and
  not when the window closes or hides. kernel/wm/deskin.c's leave_to; APITEST win's `EV leave`, the api suite's win
  case moving the pointer out to the desktop. And SHELL's OPEN starts a new copy of the program in the file's folder
  (a program opened itself: in its own), as ShellExecute does by default, so that its Open dialog starts beside the
  file (the Desktop session's M6: Files' JOB RUN gave it that, its OPEN didn't); a handed-over open is where it is
  already. APITEST's open-folder.
- **2.32 (2026-12-14): MODULES' MAP and INFO, shared libraries** (docs/v1/shared-toolkit-plan.md, the owner's "shared
  library, mapped once", 2026-12-14; supervisor.md §12.8). MAP (12h, 0; `struct glos_mod_map`: the name, the version
  needed, out the version had, `at` and `data_at`) puts GLOS's folder's NAME.SHL in the caller's own memory at its CS
  base plus GLOS_MOD_AT (7F400000h), the code read-only and the same frames in every program that maps the same copy,
  the data 2 MB on, its own; the copy is GLOS's while any program maps it. Any 32-bit program at its own level, an
  app or not yet one (asked before INIT, by the toolkit's stub), in the system VM or a machine. INFO (12h, 1;
  `struct glos_mod_info`) says what MAP would map now (the file's header, else the copy loaded last) with its users
  and copies, for any program. Errors: REFUSED (16-bit, a child, CS and DS unlike, limits short of the window, the
  window taken, a second MAP, inside DOS), VERSION (another major, an older minor), NOT_FOUND, MEMORY. VERSION's
  function bits say MAP and INFO (`GLOS_HAS(&v, GLOS_MOD_MAP)`). The library's code is no buffer for a GLOS call
  (ARGUMENT, never written). Kernel: kernel/dpmi/shlib.c, mem.c's lin_shared; libglos: the toolkit's stub,
  sdk/gui/stub.c. Tests: the shlib suite (SHLTEST, APITEST's mod-* cases).
- **2.33 (2026-12-15): SYS STAT's structure kinds for the Task Manager** (stage one; Desktop's app). Records one
  after another, each GLOS's own size and beginning with it: a caller steps by `size` and reads the fields it
  knows; as many whole records as fit, GLOS_E_ROOM with `length` all of them when they don't (as PCI's).
  `GLOS_STAT_SERVICE_LIST` (4): a `struct glos_sys_service` for each background app ([services] run): name, state
  (waiting, running, stopped, refused), its job's number while it runs, restarts, last exit code, command.
  `GLOS_STAT_NETIFS` (5): a `struct glos_sys_netif` for the card and the cable link, as NET STATE has them, with
  the frames' bytes each way (counted where every frame passes: net.c's net_rx and net_send, slip.c), errors,
  drops (a card's overruns and the sends it refused; a cable's lost packets), its ports and line, and the link's
  speed and duplex where the driver reads them (e1000, igb, rtl8169, bge; the NE2000's 10 Mbit/s), else 0.
  `GLOS_STAT_DEVICE_LIST` (6): a `struct glos_sys_device` for each device `glos devices` lists, read back from
  the same lines (kernel/drv/devlist.c, one walk for both): its id, kind, name, driver, keeper, IRQ, first port,
  PCI place and state (on and dos: ok; quiet and none: no driver; refused: failed; off). `glos_sys_memory` grows
  dos_kb (the machines' memory, the system VM's DPMI client's, XMS's and EMS's), apps_kb (apps' DPMI memory and
  their windows' pixels) and the disk cache's hits and misses; `glos_program` answering (0 while its windows say
  it isn't), threads and machine. No new function. Tests: APITEST's sys-netifs, sys-device-list (against the
  list's text), sys-memory-whose, sys-programs-more, sys-service-list (APITEST's own copy as a service, then
  gone); net mode's net-netifs, net-netifs-bytes, net-device-list; machine mode's m-programs.
- **2.35 (2026-12-16): the removable drives, for U7's desktop half** (docs/v1/usb-plan.md U7; Files' Eject, Disks'
  Mount, Unmount and Eject, the task bar's "Safely remove", the notices; Desktop's apps). `GLOS_STAT_DRIVES` (7): a
  `struct glos_sys_drive` for each letter GLOS's DOS has, and for each removable disk UNMOUNT or EJECT gave up
  (letter 0, its `slot`): kind (FS DRIVES' kinds), bus (the BIOS's calls, GLOS's IDE, GLOS's USB, memory, network),
  flags (removable, mounted, dirty: writes held back and not yet on the disk; unclean: mounted with FAT's clean bit
  cleared, until CHKDSK /F; long names; ejectable: EJECT tells the device), slot, the files open on it, sizes
  (FFFFFFFFh where not known without reading the disk: nothing is read for it, no floppy spun, no stick's FAT
  walked), label, and the device it is on as DEVICE_LIST names it ("usb1:2"). The Task Manager's planned DISKS:
  its counters grow these records at the end. `GLOS_STAT_OPEN_FILES` (8): a `struct glos_sys_open` for each handle
  open on any drive: its drive, the app holding it (or 0 with `holder`: a DOS program's name, or GLOS's own, "SFTP",
  "DOS"), the machine, read or write, and its path as it was opened. FS's **DRIVE** (function 7,
  `struct glos_fs_drive_op`): EJECT and UNMOUNT write out what GLOS holds of the drive (the call waits for it) and
  give its letters up, EJECT telling the device (a stick's SCSI START STOP UNIT, a CD's tray); a file open on it
  refuses both with the new **GLOS_E_BUSY** (22), nothing closed for the caller; MOUNT n brings a disk UNMOUNT gave
  up back (a stick EJECT told is loaded again first) and says its letters. **GLOS_EV_DRIVE** (FS's event 2,
  `struct glos_ev_drive`) to an app with WATCH's "*:": CAME (a stick plugged in and mounted), WENT (taken out after
  it was put away), SAFE (EJECT or UNMOUNT done), UNCLEAN (mounted with the clean bit cleared), PULLED (taken out
  without being put away; `lost` if writes were held back or files open), with its letter, slot and all its
  letters. libglos: `glos_fs_drive(op, letter, slot, &letters)`. Found on the way: KEV_TERM and KEV_FILES were both
  9 in the kernel's event kinds since 2.1, so that GLOS_EV_TERMINAL was taken for a watch's and never reached an
  app; it does now. Tests: APITEST's sys-drive-list, sys-open-files (a file held open listed with its path, gone
  after its close), fs-drive (C: refused, slot 99 none, the "*:" watch); usbtest.py's ejected and mounted-again
  (QEMU's stick answers NOT READY after EJECT until MOUNT loads it); the cdrom suite's xdisk case.
- **2.36 (2026-12-17): SYS STAT's USB_LIST** (stat kinds stage two's first; docs/v1/apps/task-manager.md's gap: a USB
  device's controller and its numbers). `GLOS_STAT_USB_LIST` (9): a `struct glos_sys_usb` for each USB controller
  GLOS drives, then for each device plugged in: kind (controller, device), id (DEVICE_LIST's: a controller's PCI
  address, a device's "usb1:2"), parent (a device's hub, or its controller on a root port), the controller's kind
  (UHCI, OHCI, EHCI), the port, a controller's or hub's ports, the speed, vendor, product and release (a
  controller's: its PCI vendor and device), the device's and its first interface's class, GLOS's word for it (glos
  usb's driver=), state (OK, or NO_DRIVER for "other"), its interrupt pipe's reports and errors, a disk's first
  drive and a serial adapter's COM number. The tree is the caller's to draw from parent and port. Every record fits
  the call's own room (8 controllers and 16 devices at most). Tests: APITEST's sys-usb-list (each record well
  formed, the controllers first, each device's parent in the list, GLOS_E_ROOM with the whole count).
- **2.37 (2026-12-17): USB_LIST's maker and name** (Desktop's ask, for the Task Manager and the Control Panel where
  USBIDS.DAT doesn't know a device: cheap sticks and pads). `struct glos_sys_usb` grows at its end: `maker[32]` and
  `name[48]`, the device's own iManufacturer and iProduct strings (UTF-8, read once as it is enumerated, US English;
  "" where it has none or doesn't answer: nothing retried or reset for them). A composite device's interfaces carry
  its strings too. Tests: APITEST's sys-usb-list (the strings NUL ended); `APITEST usblist` (each record a line on
  COM1) in tools/qemu/usbtest.py, whose usb-list check wants the stick's maker "QEMU" and a name on uhci, ohci and
  ehci.
- **2.38 (2026-12-17): SYS STAT's THREAD_LIST, STREAM_LIST and GPU** (stat kinds stage two; the Task Manager's
  Threads page, Sound page and the Performance page's graphics card). `GLOS_STAT_THREAD_LIST` (10): a `struct
  glos_sys_thread` for each of GLOS's own threads: its id (its own number while it lives; the idle thread's 0), name,
  kind (kernel, the system VM's, an app's, a machine's), scheduling class, state (running, ready, sleeping, waiting),
  CPU in ms, times switched to, its kernel stack and the deepest it has gone in it (stacks are painted as they are
  made), its app's or machine's id, and why it waits in a word: its wait queue's ("keys", "network", "disk",
  "usb", "lock", "app", "machine", "desktop" ...), else the name of the kernel function that waits or sleeps
  ("" for a thread never yet waited, and for a running or ready one).
  `GLOS_STAT_STREAM_LIST` (11): a `struct glos_sys_stream` for each sound stream open: id, app, the machine it is in,
  rate, channels, periods, underruns, volume, its peak in the period played last (0 to 255, a level meter's), the
  mixer's period in the mixer's frames, its sample size, and its frames written but not played yet. `GLOS_STAT_GPU` (12): one `struct glos_sys_gpu`: the card lock's holder (an app, the
  kernel's HAL, nobody) and for how long, who had it last, apps waiting, turns, the watchdog's faults, limit overruns
  and hangs, its limit, how many apps asked for the card, and every holder's time all told (the card's busy share).
  DRIVES' `struct glos_sys_drive` grows at its end (the Task Manager's disk part: DOS's reads and writes by drive):
  `reads` and `writes` (the calls asked of its device, everybody's: DOS programs', apps', GLOS's own), `read_kb` and
  `write_kb` (their sectors), `errors` (the calls that failed), since GLOS started (a USB disk's: since it was mounted);
  asked, not necessarily the device's own work (the disk cache, a stick's read-ahead); 0 for a CD drive and an
  unmounted disk. MEMORY's `struct glos_sys_memory` grows by `cache_writes`, the disk cache's writes (it writes
  through: each goes to the disk at once). NETIFS' `struct glos_sys_netif` grows by `link` (GLOS_LINK_ unknown,
  down, up), where the card's driver reads its PHY (Intel's PRO/1000 and igb, Realtek's 8169, Broadcom's, the
  AX88179; a cable's: up while it carries frames); and its `tx_errors`, 0 until now, counts the frames the card
  refused or failed to send, which `drops` counted before (drops: what came with no room for it). Tests: APITEST's
  sys-stat-k2, sys-drive-counts (C:'s writes and write_kb grown by an 8 KB file's, no new errors) and the NETIFS
  checks (link in range, never down with a speed known or on a card with its address); `APITEST netifs` in
  tools/qemu/usbtest.py, whose netif-link check wants QEMU's e1000 up at 1000 Mbit/s.
- **With 2.38, no new functions (2026-12-18): the DOS ports' net play** (DOS-Ports' QuakeSpasm and Quake III).
  A datagram that comes in is taken up to `GLOS_NET_DATAGRAM_IN_MAX` (16376 bytes), reassembled from IP fragments
  (a Quake server's signon is 2 to 3 KB in one datagram); one that big only while nothing else waits in the port.
  SENDTO's stays 1472 (`GLOS_NET_DATAGRAM_MAX`). A program in a machine that is not an app (no GLOSAPP mark, no
  INIT) gets NET's calls as the system VM's full-screen ones have since 2.3, through a session of its own; AUDIO's
  OUT stays the system VM's. A wait it makes may end with `GLOS_E_AGAIN` for its machine's interrupt, as a
  machine's app's (libglos makes the call again). libglos's BSD layer gains `listen`, `accept`, `ioctl` and
  `ioctlsocket` (FIONBIO, FIONREAD) and `gethostname` (`include/glos/net.h`). As built: supervisor.md §17.11.
- **2.39 (2026-12-18): NET's NEAR_PORT** (DOS-Ports: NFS II's TCP mode asks getsockname of a connected socket).
  `GLOS_PROP_NET_NEAR_PORT` (CONNECTION property 9, read): this end's own port: a connection's near port (lwIP's,
  kept as it opens, outgoing or accepted), a port listened on's and a datagram port's own (as PORT). libglos's
  getsockname of a connected socket says it and the PC's own address, as Linux does (on an older GLOS it falls back
  to PORT, the far end's). Tests: NETTEST bsd-accept (the connecting end's getsockname port the accepted peer's).
  ("May we end?", proposed as 2.39 in docs/v1/end-session.md, becomes 2.40 when its kernel half lands.)
  2.39 is also the first minor whose kernel is sure to settle a Radeon or Rage 128 through RetroGPU's layer when a
  machine is switched away from or ends (radeonhal: away drains its CP before its AGP goes off, an end quiets it;
  landed in 2.38's last build, which 2.38 can't tell apart): DOS-GL gates its Radeon AGP default under GLOS on it.
- **2.40 (2026-12-18): "May we end?"** (docs/v1/end-session.md, agreed with the Desktop session 12-17). GLOS asks
  its apps before it ends: `glos reboot`, `glos restart` and `glos exit` (and so the shell's, the Start menu's Power
  and the update's restart, which run them) first send GLOS_EV_QUERY_END (CORE event 4: `ask`, `why`) to every app
  with a window or at a terminal; each answers with CORE's END (13, `struct glos_end`; libglos `glos_end_reply`):
  YES, NO, or ASKING (its user: YES or NO within 5 minutes). Silence by 5 s is YES unless a window of the app's is
  marked `GLOS_PROP_WIN_MODIFIED` (WIN property 25, set by the toolkit, readable), which makes it ASKING. Any NO:
  nothing ends, every asked app gets GLOS_EV_END_CANCELLED (CORE event 5), and the command says
  `glos exit: refused by NOTEPAD.EXE` and exits 2; a second ending meanwhile is told "already asking" (exit 2);
  Ctrl+C or the command's close drops the asking. `--force` (`glos reboot --force`, `glos restart --force`,
  `glos exit --force`) skips it; `glos reboot --update` asks with why = GLOS_END_UPDATE. END's errors: HANDLE (no
  asking, or another's number), REFUSED (not asked, or a YES or NO given already), ARGUMENT, ROOM. The log:
  `GLOS-SESSION end-ask=N why=W apps=K`, then `may end`, `refused by ...` or `dropped`. Kernel:
  kernel/app/endsess.c (endask.c's state, tests/host/endask_test.c). Tests: APITEST job's end-* cases.

- **2.41 (2026-12-19): DEVICE_LIST's details, LOG_KINDS and LOG's prefixes** (the Task Manager's Devices and Log
  pages: docs/v1/apps/task-manager.md's last "not in SYS's kinds yet"). `struct glos_sys_device` grows at its end by
  what glos devices' lines said and the records left out: `why` (a refusal's or a setting's word), `flags`
  (GLOS_DEVF_LISTED: [devices] off names it now; GLOS_DEVF_CAN_OFF: [devices] off can leave it to DOS), `parent`,
  `io_ranges[4][2]` and `mem_ranges[4][2]` (first and last, inclusive), `dma` (a bit a channel) and `source` (what
  feeds the game port: a USB pad's id, "ssh", "real"). The game port has its record whenever GLOS's virtual port
  answers 201h (state on, driver vjoy), not only when the BIOS's equipment word has one. DEVICE_LIST's room is 128
  records. `GLOS_STAT_LOG_KINDS` (13): a `struct glos_sys_log_kind` for each kind of line the log has had since
  GLOS started: its prefix (a GLOS line's first word, "GLOS-NET"; "other" for the rest, what programs write to
  COM1), its lines, those with WARN, and its last line's time. `struct glos_sys_log` grows by `prefixes[64]`: LOG
  gives only the lines whose first word is one of them (comma-separated; "other" too), a line not yet ended given
  whole by a later call, and a following app's GLOS_EV_LOG comes only for such lines (the kernel looks, so a 486
  following one kind isn't woken for every line). libglos: `glos_sys_log_with()`. Tests: APITEST's sys-device-list
  (the new fields; the keyboard's two port ranges) and sys-log-kinds (the kinds; the busiest GLOS kind's lines alone;
  "other" has none of GLOS's).
- **2.44 (2026-12-21): DRAW_VRAM's op 2 (GLOS_VRAM_OP_SCREEN); windowed GL on the SiS 6326 and the Permedia 2**
  (RetroGPU's windowed-GL plan, W5; the owner's choice of 12-21). `struct glos_vram`'s op gets names:
  GLOS_VRAM_OP_BLOCK (0), GLOS_VRAM_OP_FREE (1), and the new GLOS_VRAM_OP_SCREEN (2): a block the card's 2D engine
  and display reach, for what a present copies from or the screen shows. On the SiS 6326 that is its low 4 MB (its
  2D engine, display and cursor wrap at 22 bits; its 3D reaches all of an 8 MB card: textures as op 0); on every
  other card op 2 is op 0. Before 2.44, op 2 is GLOS_E_ARGUMENT. The GPU lock's card (kernel/gfx/radeon_gpu.c, a
  Radeon's in W2) serves any RetroGPU family now, by vendor: display.c describes a SiS 6326 (its 64 KB register
  window at BAR 1) or a Permedia 2 (region 0) desktop for it (GLOS-DISPLAY w5 line), its memory as RetroGPU measures
  it, else the BIOS's VBE total; GPUWIN on a SiS at 16 bits only (its 3D's), on a Permedia 2 at 16 and 32. Takes at
  BEGIN, END and safe points as on the Radeon.
- **2.43 (2026-12-20): DRAW's PRESENT_RECTS** (Desktop's ask: the toolkit presents each damaged rectangle apart,
  21% fewer pixels for 12% more calls, each a system call, two thread switches and a turn of the desktop's).
  `GLOS_DRAW_PRESENT_RECTS` (DRAW function 14), `struct glos_present_rects { size, handle, count, rect[8] }` with
  `struct glos_rect_xywh` rectangles in the client area: up to `GLOS_PRESENT_RECTS_MAX` (8) presented under one lock
  of the desktop's, so one turn of its for them all. A rectangle with a w or h of 0 is skipped (not the whole area:
  PRESENT with w 0 is for that); count 0 or over 8, a negative w or h, or a size that doesn't cover count
  rectangles: GLOS_E_ARGUMENT, nothing presented; another's handle as PRESENT's. VERSION's DRAW bit 14 says a GLOS has
  it. libglos: `glos_present_rects(w, rects, n)` (tests/host/glosshim.c's too). Kernel: api2win.c's present_rects,
  deskapp.c's desk_win_present_rects. Tests: APITEST's win-present-rects, its version case.
- **2.42 (2026-12-20): MODULES' MAP falls back to NAME.PRV; GLOS_E_DAMAGED** (the owner's choice: an update keeps
  the library it replaced as GUI.PRV, and an app still starts if the new GUI.SHL is missing or damaged). MAP tries
  NAME.SHL and, when it is missing (GLOS_E_NOT_FOUND) or damaged, NAME.PRV in the same folder: if that one is whole
  and of the version asked, it is mapped and `struct glos_mod_map`'s new last field, `flags`, has GLOS_MODF_PREVIOUS
  (4); GLOS's log says `GLOS-SHLIB fallback name=GUI file=GUI.PRV ver= stamp= why=` (NAME.SHL's reason: no-file,
  size, crc, ...). NAME.PRV there but no use either: `GLOS-SHLIB fallback ... refused why=`, and MAP answers NAME.SHL's
  error. A version refused (another major, an older minor), DOS busy or no memory: no second try. The new
  **GLOS_E_DAMAGED** (23) is MAP's answer (and INFO's, with no copy in memory) for a file that is there but not one
  GLOS can use (its header, size, name, or its payload's CRC at the load); before 2.42 that was GLOS_E_NOT_FOUND,
  which now means no file only. A caller whose size ends before `flags` isn't told which file was mapped. The load
  also reads the file through the kernel's own file system on GLOS's volume, with interrupts, threads and the apps'
  waiting DOS calls let in between its 4 KB pieces (Desktop's gate13: a first load held the system VM 178 ms); the
  load line ends with `via=fsv|dos turns=N`. Kernel: kernel/dpmi/shlib.c (try_file). Tests: the shlib suite's
  shlib-prv (bf6, the 486).
- **W2 (2026-12-19), windowed DOS-GL on the Radeons (R300-R500):** DRAW_GPU on a Radeon desktop answers only with the
  gpuwin claim (`gpuwin` 1 asked and granted: the desktop's 2D module is lent for the whole claim, the desktop drawn by
  the CPU), `vram` the card's memory as its family measures it, the reserved ranges (its PCIe GART table, its cursor)
  mapped into the claimant's view alone, `engine` OWNED. GLOS takes the engine from a Radeon claimant only in its
  PRESENT_END while something waits for the engine (inside a present or outside one; DOS-GL's fence comes before
  every END, so its ring is empty there; `quiet` isn't enough, it stays set through most of a frame), for up to a
  second; after that, for a claimant that never calls END, the old rule with a drain and settle. A session, a mode
  set, its release and its end take it that way. **After `lost` moves on a Radeon, the claimant's blocks keep their offsets, their contents undefined**
  (not copied out and back as the Matrox's are): its renew sends its state and textures again, and its window isn't
  drawn from the old front until its next END.

### 0Ch SETTINGS

| Call | What it does |
|---|---|
| GET, SET | A setting, as 1.x's GLOS_FN_CONFIG |
| SCHEMA | The schema's entries: sections, keys, kinds, ranges, labels, descriptions (new: the Control Panel reads it from GLOS rather than its own copy) |
| WATCH | Settings to be told of when they change, by section (new) |
| THEME | The theme now: colours by role, metrics, the UI font's size (new) |
| REGION | The region's formats: dates, times, numbers, the first day of the week, the code page and the keyboard layout (new) |

- **Events:** a setting changed; the theme changed.
- **As built (step 5):**
  - SECTIONS and KEYS list what the file sets, as 1.x's CONFIG did.
  - Built-in themes: Slate, dark, high contrast; 32 colours by role; one set of sizes for now.
  - The region's defaults: ISO dates, a 24-hour clock, 1,234.5, Monday first; one layout (us) and one language
    (en) so far.

### 0Dh IDLE

| Call | What it does |
|---|---|
| IDLE | How long since the last input (new) |
| AWAKE | Keep the screen on while a handle is open (a video, a game) (new) |
| SAVER | The screensaver: start it now, preview it in a window (EMBED), its state (new) |
| POWER | The screen's power (DPMS through VBE where the card has it) (new) |

- **Events:** the saver started or ended.
- **As built (step 5):**
  - The saver is GLOS's own black screen until phase D's savers; it is off unless `[saver] wait` is set.
  - Its preview comes with EMBED (step 12).
  - The input that ends the saver is used up.
  - POWER is VBE/PM where the card answers it.

### 0Eh SYS

| Call | What it does |
|---|---|
| STAT | As 1.x's GLOS_FN_STAT, each kind a structure with its size: programs, memory, the disk cache, the GPU lock, sessions; and devices (PCI functions with keepers, USB's tree, sound, network, the game port) (new kinds) |
| KILL | End a program, a job or the session in front, as 1.x |
| LOG | The log's lines as a stream: from a point, and as they come (new) |
| PROGRAMS | The programs, apps and jobs, with who started each (new) |

- **Events:** a log line (for those following), a device came or went.

- **As built (step 9):** STAT (SYSTEM, MEMORY and PCI as structures; the other kinds as the text GLOS's commands
  print), PROGRAMS, LOG with `GLOS_EV_LOG`, KILL (GLOS's own programs; ASK, which sends `GLOS_EV_END`, is
  anybody's). No "a device came or went" event yet: it comes with the drivers' work (phase H).

### 0Fh DEBUG

| Call | What it does |
|---|---|
| ATTACH | A debug channel to a job or app the caller started: a handle that carries gdb's remote serial protocol, packets written and read (new) |
| READ, WRITE | The channel's bytes |

- **Served by GLOS's gdb stub** (`kernel/dbg`, today on COM2 and `glos gdb`), for one program at a time: stopped
  at its start or attached while running; breakpoints, stepping, registers, memory, the stop's reason; the program's
  modules (DXE3s) and their addresses.
- **Events:** the program stopped (a breakpoint, a step, an exception).

### 10h CAPTURE

| Call | What it does |
|---|---|
| PIXELS | A window of a program the caller started: its pixels now, as raw RGBA or PNG bytes (new) |
| KEYS, MOUSE | Keys and mouse events into that program's windows, as if typed and clicked (new) |

- **Only for programs the caller started,** as DEBUG. Not a way to watch or drive any app.

- **As built (step 12):** DEBUG's ATTACH, READ and WRITE; CAPTURE's PIXELS, KEYS and MOUSE; WIN's EMBED.
  - All three are for programs the caller started and still has the job's handle of (CAPTURE and EMBED: the
    caller's own windows too).
  - A program to be debugged from its start is run with `GLOS_RUNF_DEBUG`. Stops and the program's end come as
    `GLOS_EV_DEBUG`, their replies by READ. The debugger's own DOS calls go on while its program is stopped.
  - CAPTURE names a window by its number; PNG is 24-bit.
  - EMBED makes the window a bare child of the host's client area; no screensaver preview yet (phase D).

### 11h SECRETS

| Call | What it does |
|---|---|
| PUT, GET, REMOVE | A secret by name, for this app (by its program's name), or shared under a name the user allowed (new) |

- **Where:** in their own file, apart from GLOS.CFG and any project.
- **By default, scrambled, and said so:** DOS has no users and no protected storage. The file is scrambled with a
  key on the same disk. That keeps secrets out of files people share and back up, but it doesn't stop someone with
  the disk. The Control Panel says so.
- **With a master password** (set in the Control Panel): secrets are encrypted with ChaCha20-Poly1305 (TinySSH's),
  under a key derived from the password. GLOS asks for it at the first GET after each start, in a dialog of the
  kernel's, so no app sees the password. Forgetting it loses the secrets, and the Control Panel says that too.

- **As built (step 13):** PUT, GET, REMOVE, with a flag for a shared secret.
  - The file is always encrypted and authenticated; "scrambled" means its key is a file on the same disk.
  - The master password is set and the shared names allowed with `glos secrets` until the Control Panel has
    its page (phase D). GLOS's own dialog asks for the password; a call with no desktop to ask on is refused.
  - The key from a password: PBKDF2-HMAC-SHA-256, the rounds measured on the PC.

### 12h MODULES

Shared libraries (2.32; docs/v1/shared-toolkit-plan.md, supervisor.md §12.8). The owner's choice of 2026-12-14
("shared library, mapped once") replaced 2.0's "GLOS doesn't share modules' code between apps in v1": GLOS's toolkit
is one library, `GUI.SHL` in GLOS's folder, mapped into every app linked with its stub (`build/sdk/libguis.a`).

| Call | What it does |
|---|---|
| MAP (0) | `struct glos_mod_map`: the named library (1 to 8 letters, digits or _: "GUI" for GUI.SHL) of the version asked (the same major, that minor or later) into the caller's memory at its CS base plus `GLOS_MOD_AT` (7F400000h): its code read-only, the same frames in every program mapping the same copy, its data 2 MB on, the caller's own (the initialised part copied in, the rest zero and backed when first touched). Out: the version had, `at`, `data_at`, and (2.42) `flags`. Any 32-bit program at its own level, an app or not yet one, in the system VM or a machine; once a program |
| INFO (1) | `struct glos_mod_info`: what MAP would map now, from the file's header (GLOS_MODF_FILE), else the copy in memory loaded last (GLOS_MODF_LOADED alone): its version, stamp, parts' sizes, slots and imports, the programs mapping it and the copies in memory. Any program (PKG asks it before installing a package that needs the library) |

- **Errors:** REFUSED (a 16-bit program, a child inside its parent's memory, CS and DS of different bases, a CS or
  DS limit short of the window's end, the window not free, a library mapped already, DOS busy: a call from inside
  DOS); VERSION (another major or an older minor: `have_*` say which); NOT_FOUND (no such file; before 2.42 a
  damaged one too); (2.42) DAMAGED, 23 (a file that is there but not one GLOS can use: its header, size, name or
  CRC; INFO's too, with no copy in memory); MEMORY.
- **(2.42) The previous library:** an update keeps the library it replaces as NAME.PRV. NAME.SHL missing or damaged,
  MAP maps NAME.PRV if it is whole and of the version asked, and `flags` has GLOS_MODF_PREVIOUS (4); both bad, MAP
  answers NAME.SHL's error. A version refused, DOS busy or no memory: no second try. A caller whose structure ends
  before `flags` isn't told which file it got.
- **The library's code is no buffer:** a GLOS call given one there fails (ARGUMENT) and writes nothing.
- **GLOS's log** says each load (`GLOS-SHLIB load ... via=fsv|dos`), map, refusal, fallback and free; `glos stat`
  each copy and each app's part of it.
- **DXE3 modules** a program loads for itself (DJGPP's `dlopen`: plug-ins, codecs) are unchanged: each program's
  own, no call of GLOS's.

## Events

- **The header:** size, kind, handle (the window, stream, connection and so on), time.
- **Then a part for the kind:**
  - the key's code and character;
  - the mouse's place, buttons and wheel;
  - the job's bytes waiting;
  - the tray icon's click;
  - and so on.

  Each part has its size, so later fields come at its end.
- **Kinds are numbered by area,** as functions are.

## Errors

- **The general ones as 1.x's:** no such function, not an app, a bad argument, the wrong version, refused, no such
  handle, no memory. (2.35) Busy (GLOS_E_BUSY, 22): a drive EJECT or UNMOUNT finds a file open on.
- **Each area's own** in its range (the network's as 1.x's NET errors).
- **A call that fails with a reason** (a setting refused by the schema) puts the reason's text in its structure.

## libglos and the SDK

- **The C side:** libglos gives a C function for each call, with the structures, in `include/glos/`.
- **The toolkit** (`toolkit-2.md`) builds on libglos.
- **Libraries, not calls:** what apps share as code rather than as GLOS's calls, in the SDK beside libglos:
  - TLS (BearSSL);
  - SSH and SFTP (Term's client, made a library for Disk Tools' backups);
  - archives (miniz and the readers of `files.md`);
  - pictures (stb_image), fonts (the toolkit's).
- **TLS's place:** `sdk/tls/` already (BearSSL, Fetch's and PKG's); it moves into the SDK's libraries unchanged.
- **Packages:** not an area. PKG's sources today are the owner's signed index and FreeDOS's unsigned ones (D66). A
  third, "local" (a package built on this PC, installed from a file, and said so), covers the IDE's "try it here"
  without a call.
- **The SDK on GLOS** (the IDE's, D14) packages the headers, libglos, the libraries, the toolkit and the reference.

## Moving to 2.0 (phase B)

- **GLOS's own apps:** they move with the kernel.
- **DOS-GL's windowed path:** RetroGPU's `gl/src/dgl/glos.c`; GPU, VRAM, WINVRAM, the lock and PIXELS move to DRAW. Its software
  renderer uses SOFT.
- **The SDL3 bridge** (Fifth Wheel, PrBoom-plus, Half-Life): windows, events, sound streams and the clipboard move to
  WIN, CORE's EVENT, AUDIO's OUT and CLIP.
- **The HAL's GLOS port:** RetroGPU's `hal/port/glos.c`, the GPU lock and the cache call (1.4's GLOS_FN_CACHE, kept in DRAW or
  CORE).
- **Approvals:** GLOS's side and RetroGPU's side (DOS-GL, the SDL3 bridge, the HAL's port) each merged with the
  owner's approval, after each repository's regression. Fifth Wheel and the ports rebuild against RetroGPU.

## Settled at the owner's review (2026-11-06)

1. **Long file names:** GLOS passes DOS's LFN API through, and GLOS's boot image loads FreeDOS's DOSLFN by default,
   so every GLOS install has long names. GLOS doesn't answer the LFN API itself. Without a driver, programs fall
   back to 8.3.
2. **Shared modules:** per app in v1. Each app loads its own DXE3s; the toolkit stays a static library.
3. **The secrets store:** scrambled by default, and said so, with an optional master password. With a password set,
   secrets are encrypted, and GLOS asks for the password at the first use after each start.
4. **Threads and the C library:** a lock in libglos around DJGPP's C library.
5. **Notifications, the task bar, the tray and Alt+Tab:** drawn by the kernel, as today's task bar.
