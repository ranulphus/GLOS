# Task Manager (Monitor, grown): plan (GLOS v1, phase A)

**Today: Monitor.** From GLOS_FN_STAT, every second:
- programs (apps, jobs, the session in front) with their time, memory and windows, and End;
- performance (the processor over a minute, memory, network frames);
- the system; the log.

It is also Ctrl+Alt+Del's task list.

**In v1:** a task manager after Windows 10's, which still runs on a 486: more detail, more history, and the
devices.

## What it does

- **Programs:**
  - **The list:** apps, jobs, sessions and GLOS's own threads (a setting), with processor and memory use, windows,
    state (running, waiting, not answering).
  - **Actions:** sorted by any column; End a program, switch to one, bring its window in front.
  - **A program that is not answering:** its window greyed and "(Not answering)" in its title (WIN's state), and
    offered an end.
- **Performance:** graphs over a minute and an hour of:
  - the processor;
  - memory (GLOS's, DOS's, the disk cache's);
  - the disk (DOS's reads and writes, the cache's hits);
  - the network (frames, bytes);
  - sound (the mixer's streams);
  - the GPU's use (the lock's holds, where a Matrox card is driven).
- **Startup:** the programs and apps that start with GLOS (`[desktop] start`), each to enable or disable.
- **Devices:**
  - the PCI functions and their keepers (D70: GLOS, quiet, DOS);
  - USB controllers and their devices (`glos usb`'s tree);
  - the sound chip;
  - the network card and its address;
  - the game port and its source.
- **The log:** GLOS's log, filtered by kind (WARN, a driver's lines), searchable, copied out.
- **Ctrl+Alt+Del:** the task list as today, and from it this window.

## From toolkit 2

- **Tabs.**
- **Lists:** the detail view with columns that sort.
- **A graph widget:** lines over time, a few series, scaled.
- **A tree:** the devices.
- **The context menu:** a program's End, Switch to, Details.

## From API 2.0

- **SYS:**
  - the programs with their figures;
  - the devices (PCI with keepers, USB, sound, network, the game port);
  - memory in its parts;
  - the disk's and the network's counters;
  - the GPU lock's figures;
  - the log, as a stream to follow rather than polled;
  - every figure a structure with a size (D14).
- **WIN:** another app's windows to bring forward; a window's "not answering" state.
- **JOB, and the kill call:** ending a program.
- **SETTINGS:** `[desktop] start` for the Startup page.

## Libraries

None.

## CPU floor

A 486DX2: it updates once a second, and its graphs draw only what changed.

## Tests

- **Host:** GUI scripts of each page against recorded GLOS_FN_STAT answers.
- **Loop A smoke:** a busy-looping app shows near 100% of the processor and ends from the list; the devices page
  lists 86Box's PCI functions and the bf6's UHCI.
- **The P4:** its real devices listed.

## As built (2026-12-14)

Monitor (apps/monitor: monitor.c, and a file for each of the Log, Startup and Devices pages) keeps its name and
its title ("Monitor"; Ctrl+Alt+Del's MONITOR -tasks), and has eight pages, built on what the API's structures give
today. The window is 560 by 360 (500 by 330 before): eight titles in one row of tabs.

- **Programs:** the columns sort by a head pressed (again: the other way), by the toolkit's own sorting of a list
  (gui_list_sort, with Monitor's comparison of the figures); GLOS's order until a head is pressed, and the program
  chosen stays chosen as the list is filled again each second. A row's context menu (the right button, the Menu
  key, Shift+F10): Switch To (an app's), End Program, Details. Enter, or a double click: Switch To. Details: a
  dialog of the program's figures (what it is, its id or job, who started it, the job it began as, its state, the
  processor's time it has had and its share now, its memory, its windows and their titles).
- **Performance:** the processor's use, and the network's frames a second in and out (net_rx and net_tx: two
  series), over the last minute (a point a second) or the last hour (360 points, each the average of ten
  seconds): Show chooses. Memory in its parts from struct glos_sys_memory: the kernel's image, its heap, the
  programs' (the rest of what is used), the disk cache's (of what is free: it gives its own back) and free; a bar of
  them, and each named with its size under it.
- **Log:** followed while the page shows (LOG with follow 1; GLOS_EV_LOG through gui_on_event): a line GLOS writes
  is shown at once, the view keeping to the end unless its caret was moved away. While another page shows, what
  comes is read once and the following stopped until the page is back. The last 16 KB are kept. Show: all lines, or
  the warnings (the lines with WARN); Lines with: only the lines with a word (a driver's name), any case. Find: the
  toolkit's Find dialog over the code editor's finding (gui_code_find_ex: case, whole words, expressions; round the
  end once), as Notepad's. Copy: the lines shown, to the clipboard. (Refresh went: following makes it needless.)
- **Startup:** [desktop] start, the programs started with the desktop, and [desktop] start_off, those kept there
  switched off, as one list (apps/shared/startup.c, which the Control Panel's Startup... dialog shares), each
  program with a tickbox. One unticked moves from start to start_off at once (SETTINGS' SET, as the Control Panel
  writes them; a key taken out of the file when nothing is left in it); ticked again, it goes back to start in its
  place. The key that gains the program is written first, so that a write that fails leaves it in both, where start
  wins. It takes effect when the desktop next starts.
- **Devices:** a tree of the PCI functions (STAT PCI) under their kinds, named from a small table of classes in the
  app (Display, Network, Sound and video, USB and other buses, Storage, Communication, Input, System, Bridges,
  Other; no list of vendors), each "its class, vendor:device, its IRQ: GLOS, DOS or quiet"; and the parallel ports
  (STAT PRINTERS), each with its printer's state in the toolkit's words (gui_printer_state, the Print dialog's) and
  whether a program is printing on it. Under the tree, the one chosen in words: a function's place, class,
  subclass and interface, and who keeps it; a kind's count by keeper; a port's registers, status and holder. Read
  every two seconds while the page shows; the tree made again only when something in it changed.
- System, Services and Windows are as they were.

**Waiting for SYS's structured kinds** (another session is adding them; Monitor parses no more text lines):

- Devices: USB's controllers and devices (`glos usb`'s tree), the sound chip, the network card and its address, the
  game port and its source.
- Performance: the disk (DOS's reads and writes, the cache's hits), the network's bytes, sound (the mixer's
  streams), the GPU lock's holds.
- Services: the background apps are still read from glos services' lines (as before this work).
- Programs: GLOS's own threads as rows, and "not answering" (WIN's state) with its offer of an end.
- Log: kinds of line beyond WARN; a driver's lines are found by the word for now.

**[desktop] start_off (GLOS approved the proposal, 2026-12-14).** [desktop] start alone could not keep a program
that is off. start_off is a key of the same form (names with spaces between them, at most 120 characters): the
programs the Startup lists keep switched off. GLOS never starts them; the kernel reads only start. A name in both is
started (start wins), and the Task Manager and the Control Panel take it out of start_off when they see it: the
Startup page as it is shown (written at once), the Control Panel as its Desktop page is read (written by Apply) and
in its Startup... dialog. Both lists are one list in each app (apps/shared/startup.c): start's programs in their
order, then start_off's; the Task Manager keeps its page's order as the settings are read again. The Control
Panel's Desktop page has the key as a row of its own ("Kept, switched off", Alt+F), and the page now scrolls: its
rows were more than a 640 by 480 window shows (the wallpaper's three were already out of sight). Its Startup...
dialog lists both fields' programs, each "started" or "switched off": Switch off (or on), Add..., Remove; OK writes
both fields.

**A toolkit change:** gui_printer_state and the two helpers it shares with the Print dialog moved from
sdk/gui/print.c to sdk/gui/prtstate.c (the helpers declared in guiint.h), so that an app that shows the ports'
state isn't linked with the Print dialog, the file dialog and the job's worker thread (which wants the C library's
lock, @gloswrap.opt). No function or structure changed.

**Size:** MONITOR.EXE 559,993 bytes before, 630,049 after: most of it the code editor, its expressions and the
Find dialog (the Log page's Find), which the shared toolkit (GUI.SHL) will take out of every app.

**Tests:** host GUI scripts monitor-programs, monitor-perf, monitor-log and monitor-devices (host-only: the shim's
made-up figures shown whole) and monitor-startup (the host and Loop A: the script sets [desktop] start and
start_off);
monitor.txt walks the eight pages (the Devices page shot with the tree masked). The host shim answers STAT PCI
(nine functions: bench-g400's, and a sound card nobody drives), memory in its parts, frames that vary, and a log
that grows by a script's `log TEXT` (host-only), GLOS_EV_LOG told to an app that follows it as the kernel tells it.
Not run yet: Loop A's smoke (a busy app near 100% ended from the list; 86Box's PCI functions and the bf6's UHCI on
the Devices page) and the P4's real devices.
