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

## As built (2026-12-14, and the second batch 2026-12-15)

Monitor (apps/monitor: monitor.c, and a file for each of the Performance, Log, Startup and Devices pages; monrec.c
the records and words they share) keeps its name and its title ("Monitor"; Ctrl+Alt+Del's MONITOR -tasks), and has
eight pages. The window is 560 by 360 (500 by 330 before): eight titles in one row of tabs. Since the second batch
every figure is read from SYS's structured kinds (API 2.33: STAT SERVICE_LIST, NETIFS, DEVICE_LIST; MEMORY's and
PROGRAMS' grown records); Monitor parses no text lines.

**GLOS's records (monrec.c):** each kind's records are read as 2.33's rule says: one after another, each stepped
over by its own `size` and copied into Monitor's structure, cut to it or its end left 0 (a later GLOS's longer
records, an older one's shorter: a field a record hasn't is 0, and MON_HAS says whether it has it where 0 means
something, as PROGRAMS' `answering` does); as many as fit (GLOS_E_ROOM: those read). SYSTEM, MEMORY and PROGRAMS are
read so too. An enumeration's value Monitor doesn't know is "Other" (a kind of device, a service's state, a
program's or a job's).

- **Programs:** the columns: the program, its id with its kind ("App 2", "Job 1"), its share of the processor now,
  its memory, its windows, its threads, the machine it runs in ("System": the system VM; else the native machine's
  number, glos ps's) and its state. The processor's time each has had left the list for Details (the list has
  eight columns at most: GUI_VCOLS). An app that isn't answering (PROGRAMS' `answering` 0: its windows marked so)
  has "Not answering" in State and its row dimmed (the toolkit's new gui_list_dim, below); End Program's question
  says it isn't answering. Sorted by a head pressed (again: the other way), by the toolkit's sorting with Monitor's
  comparison; GLOS's order until a head is pressed; the program chosen stays chosen as the list is filled again
  each second. A row's context menu (the right button, the Menu key, Shift+F10): Switch To (an app's), End
  Program, Details. Enter, or a double click: Switch To. Details: what it is, its id or job, who started it, the job
  it began as, its state, the processor's time it has had and its share now, its memory, its windows (and their
  titles), its threads, where it runs.
- **Performance:** its parts in a list down the left, as Windows 10's Task Manager has them, each with its figure
  now: each part in two lines, its name and its figure under it, beside a level meter of its share (the processor's
  use, the memory used, the share of the cache's reads found in it; an interface has none), drawn by Monitor
  (`gui_owner_draw`, the parity plan's S5; the rows' texts are still the list's, for typing's search); the one chosen beside it with its graph over the last minute (a point a second) or the last hour (360 points,
  each the average of ten seconds: Show chooses) and its figures. Every graph is fed each second whichever part
  shows.
  - Processor: its use (a series, 0 to 100%); its use now, its name and clock (SYSTEM's cpu_name, cpu_mhz).
  - Memory: four series, GLOS's own (its image, heap and other), the apps', DOS programs' and the disk cache's,
    against all the memory; "23 MB of 64 MB used"; a bar of seven parts, each named with its size under it: the
    kernel's image, its heap, the apps' (apps_kb: their own memory and their windows' pixels), DOS programs'
    (dos_kb: the machines' and the system VM's DPMI, XMS and EMS), GLOS's other (the rest of what is used), the disk
    cache's (of what is free: it gives its own back) and free. Each part is no more than what is left after those
    before it.
  - Disk cache: its reads a second, found in it and read from the disk (MEMORY's cache_hits, cache_misses); its
    size; the share found since GLOS started and over the last minute. The list's figure: the last minute's share.
  - A part for each network interface (STAT NETIFS, by its name: the card's driver, "cable"), its figure the bytes
    a second in and out: its graph of bytes a second in and out; what it is and its MAC; its address (with the
    mask's bits, "10.0.2.15/24"), gateway and DNS; its link (up or down, the speed and duplex where its driver knows
    them); what it received (bytes, frames, errors, frames dropped) and sent; its ports and line ("polled" with
    none). Up to four interfaces are kept, each with its graphs by its name and kind: the cable's link, its own
    record only while it is up, keeps its graphs while away (a line at 0) and its part comes back with it.
  The network's frames a second (SYSTEM's net_rx, net_tx), the old page's second graph, are now each interface's
  frames in its figures.
- **Log:** followed while the page shows (LOG with follow 1; GLOS_EV_LOG through gui_on_event): a line GLOS writes
  is shown at once, the view keeping to the end unless its caret was moved away. While another page shows, what
  comes is read once and the following stopped until the page is back. The last 16 KB are kept. Show: all lines, or
  the warnings (the lines with WARN); Lines with: only the lines with a word (a driver's name), any case. Find: the
  toolkit's Find dialog over the code editor's finding (gui_code_find_ex: case, whole words, expressions; round the
  end once), as Notepad's. Copy: the lines shown, to the clipboard. (Refresh went: following makes it needless.)
- **Services:** STAT SERVICE_LIST's records: each background app's name, its state (Running, Waiting to start,
  Stopped, Refused), its job's number while it runs, how often GLOS started it again, its last exit code (once it
  has ended) and its command. The one chosen stays chosen, by its name, as the list is read again each second.
  Stop and Start run the shell's SERVICES for it, as before.
- **Startup:** [desktop] start, the programs started with the desktop, and [desktop] start_off, those kept there
  switched off, as one list (apps/shared/startup.c, which the Control Panel's Startup... dialog shares), each
  program with a tickbox. One unticked moves from start to start_off at once (SETTINGS' SET, as the Control Panel
  writes them; a key taken out of the file when nothing is left in it); ticked again, it goes back to start in its
  place. The key that gains the program is written first, so that a write that fails leaves it in both, where start
  wins. It takes effect when the desktop next starts.
- **Devices:** a tree of every device STAT DEVICE_LIST gives (what glos devices lists) under its kind: Display,
  Network, Sound, Storage, Input, USB, Game ports, Serial ports, Parallel ports, Bridges, System and other (where any
  kind this Monitor doesn't know goes too). Each device: its name, who serves it ("GLOS's mga", "DOS", "no driver,
  kept quiet", "sb16 failed", "turned off"), its interrupt and first port; each has its kind's icon, and one with a
  problem a mark on it, at its foot on the right: GLOS's warning for no driver, its error for one that failed, an
  arrow down for one turned off (the toolkit's checks and marks, parity plan V3, aren't built yet; the icons are
  made in the app from GLOS's own). A name GLOS gives is used ("Keyboard controller"; COM1 and LPT1 as "Serial port
  (COM1)", "Printer port (LPT1)"); a PCI function's (its name "") is found as the Control Panel finds it: its
  vendor's and device's numbers from STAT PCI at its place (`pci`), looked up in PCIIDS.DAT beside the program, else
  its class in words and its numbers; an ISA card's and a USB device's are the Control Panel's words for them; else
  its id. The parallel ports are DEVICE_LIST's, each with its printer's state from STAT PRINTERS (the toolkit's
  words, gui_printer_state) and whether a program is printing on it; a port PRINTERS has that DEVICE_LIST hasn't is
  listed too. Under the tree, the one chosen in words: where it is (its PCI place or id), its kind and name; who
  serves it (GLOS's driver in words and its word; left to DOS; no driver, its interrupts kept off; refused by its
  driver; turned off by [devices] off); its interrupt, first port and (a PCI function) its numbers and class. A
  kind: its count by keeper and how many have a problem; a port: its registers, status and holder. Read every two
  seconds while the page shows; the tree made again only when something in it changed, the one chosen kept (a
  device by its id). PCIIDS.DAT is read once for the functions seen, and again only for one not seen before.
- System and Windows are as they were.

**Shared with the Control Panel (apps/shared):** pciids_label (pciids.c: a PCI device's name from the list's, its
vendor's short name before it, else what it is and its numbers; pciids_test checks it) and devname.c (an ISA card's
name by its id, a USB device's by its driver, GLOS's drivers in words), taken out of apps/control/devices.c, which
now calls them; its pictures are as they were. MONITOR.EXE links pciids.c, devname.c and loader/inflate.c, and has
PCIIDS.DAT beside it where GLOS is installed (install.py's list had it for the Control Panel).

**A toolkit change (shared toolkit rules, plan 5.4):** gui_list_dim(w, row, on), a new function (exports.list's
1.0 entries end with it), and gui_vrow's new `dim` at its end (filled by the model, cleared by the toolkit first:
abi.txt's gui_vrow is 60 bytes): a row's text, and a one-colour icon, drawn in GUI_DIM, as a disabled list draws;
it stays with the row as the list is sorted. Every other list draws as before.

**Not in SYS's kinds yet** (the plan's, for GLOS):

- Performance: the disk's own reads and writes (DOS's, by drive: counts and bytes), and the cache's writes; the
  GPU lock's holds; sound's streams one by one (whose, their rates and levels). A Sound part from SYSTEM's
  mixer_rate, streams and underruns needs no new kind: not built yet.
- Devices: a USB device's controller (its parent) and its vendor's and product's numbers (so no USBIDS.DAT name,
  and no tree under each controller: the Control Panel has both from the text lines); why a device failed or is
  off (`why=`: the record says to look in GLOS's log); whether [devices] off can name it (`can=`); a device's
  other ports, memory and DMA; the game port's source.
- Programs: GLOS's own threads as rows (a kind of record of their own).
- Network: send errors apart (tx_errors is 0 until the drivers count them), the link's state where the card can
  tell it.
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

**A toolkit change (12-14):** gui_printer_state and the two helpers it shares with the Print dialog moved from
sdk/gui/print.c to sdk/gui/prtstate.c (the helpers declared in guiint.h), so that an app that shows the ports'
state isn't linked with the Print dialog, the file dialog and the job's worker thread (which wants the C library's
lock, @gloswrap.opt). No function or structure changed.

**Size:** MONITOR.EXE 559,993 bytes before the first batch, 630,049 after it: most of it the code editor, its
expressions and the Find dialog (the Log page's Find), which the shared toolkit (GUI.SHL) will take out of every app.
The second batch: 648,319 on its base (2.33's), 654,775 after (+6,456: the Performance page's parts, the Devices
page's records and marks, PCIIDS.DAT's reader and names: pciids.c, devname.c, loader/inflate.c).

**Tests:** host GUI scripts monitor-programs (the new columns, Notepad not answering: the shim's `hung 2`, its row
dimmed, Details and End Program's question), monitor-perf (the processor, memory's and the disk cache's parts, the
hour, the large text), monitor-network (the card's and the cable's parts, a minute and an hour), monitor-services
(none, then `services 4`: one in each state, the one chosen kept), monitor-log and monitor-devices (every kind,
the marks: one turned off, the quiet card, the refused Sound Blaster, a kind Monitor doesn't know; a port), all
host-only (the shim's made-up figures shown whole); and monitor-startup (the host and Loop A: the script sets
[desktop] start and start_off). monitor.txt walks the eight pages: the Performance page masked below its Show (its
parts' figures and interfaces are the PC's), the Devices page's tree masked. The host shim answers STAT PCI (nine
functions: bench-g400's, and a sound card nobody drives), DEVICE_LIST (those, DEVICES' other devices, a refused
Sound Blaster, a NE2000 turned off, a kind of 2.34's or later, the ports), NETIFS (a card, a cable), SERVICE_LIST
(none, or `services N`), memory in its parts with the apps', DOS's and the cache's reads, programs with threads and
machines, frames and bytes that vary, and a log that grows by a script's `log TEXT` (host-only), GLOS_EV_LOG told
to an app that follows it as the kernel tells it. The second batch changed monitor.txt's pictures of Programs (the
columns), Performance (its mask) and Services (the columns), and every picture of monitor-programs, -perf and
-devices; monitor-log's and monitor-startup's are as they were. Not run yet: Loop A (monitor.txt, monitor-startup,
the smoke: a busy app near 100% ended from the list; 86Box's PCI functions and the bf6's UHCI on the Devices page)
and the P4's real devices.
