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
  use, the memory used, the share of the cache's reads found in it, the graphics card's busy share; a drive and an
  interface have none), drawn by Monitor (`gui_owner_draw`, the parity plan's S5; the rows' texts are still the list's,
  for typing's search); the one chosen beside it with its graph over the last minute (a point a second) or the last hour
  (360 points, each the average of ten seconds: Show chooses) and its figures. Every graph is fed each second whichever
  part shows.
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

**Not in SYS's kinds yet:** nothing the plan wanted (stage two's kinds, 2026-12-17, brought the GPU lock, the
streams, the USB tree, the threads, the drives' counts and the card's link and send errors: "As built: stage two"
below; the last round, 2026-12-18, the devices' details and the log's kinds: "As built: the last stat round").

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

## As built: stage two (2026-12-17)

On SYS STAT's stage-two kinds: USB_LIST (API 2.36, on main; its records' maker and name, 2.37) and THREAD_LIST,
STREAM_LIST and GPU (2.38), and 2.38's counters in DRIVES and MEMORY. 2.37 and 2.38 were ROSS's branch statk2 when
this was built (31a6bb25, whose 2.38 grew the streams' bits and queued frames and the card's held_total_ms at the
pages' asking; then fa3bdc19, DRIVES' reads, writes, read_kb, write_kb and errors and MEMORY's cache_writes; then
bf4a1fc5, NETIFS' link and tx_errors): include/glos/api.h's additions were copied to build against (GLOS_MINOR left at
2.36's; the copy goes when statk2 lands). Each record is read as the stat kinds' rule says (monrec.c's mon_records,
libglos's glos_sys_records): a field an older GLOS's record hasn't is 0. Monitor has ten pages: Threads and Sound come
between Windows and Startup (the pages before them keep their places and keys, Startup and Devices are still the last
two), and the window is 620 by 360 (560 before) so that ten titles stay in one row of tabs at 640 by 480. A page that
isn't shown reads none of its kinds (a 486's time matters): THREAD_LIST, STREAM_LIST and USB_LIST only while their
pages show, GPU only while the Performance page shows; SYSTEM and MEMORY are read each second as before (the status
bar, the graphs). A page shown again within half a second of its last look shows that look again.

- **Threads** (monthr.c): GLOS's own threads in the toolkit's grid (gui_grid): Thread (its name), Kind (Kernel,
  System VM, "App: NOTEPAD.EXE", "Machine 3: WP.EXE": the app's or the machine's program from PROGRAMS, else its
  number), Class (Urgent, Normal, Bulk, Idle), State (Running, Ready, Sleeping, Waiting), CPU (its share of the
  processor since the look before: its `ms` difference over the time between the looks), Switches/s, Stack (the
  deepest it has gone, of its size: "3 of 16 KB"; three quarters or more in the theme's error colour, the shell
  threads' 16 KB overflow's warning) and Waits on (GLOS's word for a waiting or sleeping thread, statk2 01eb60a1: its
  wait queue's, "keys", "network", "timer", "settings", else the kernel function waiting, cut to 11 characters; blank
  for a running or ready thread). Any head sorts by it (again: the other way; rows the same by it keep GLOS's
  order); the row chosen stays chosen by the thread's id as the grid is read each second (the grid's ids: the
  thread's plus 1, the idle thread's being 0). The id isn't a column: nine columns didn't fit 576 pixels with their
  longest words and a sort's mark. Under the grid: "13 threads: 4 running or ready, 3 sleeping, 6 waiting."; on a
  GLOS without THREAD_LIST: "This GLOS doesn't list its threads (GLOS's API 2.38 does)."
- **Sound** (monsnd.c): each stream open in a grid: Stream (its level in the period played last as a small meter, an
  icon made in the app: fourteen columns lit to the peak, green, yellow past 70%, red past 90%, as the toolkit's
  meters; then whose it is: its app's name, or the DOS program in its machine, "WP.EXE, in machine 3", as drives.c
  names a file's holder), Format ("44100 Hz, 16-bit, stereo"; without `bits`, an older record's, "22050 Hz, mono"),
  Latency (what it has written and not yet played, queued_frames at its own rate, and the mixer's period,
  period_frames at the mixer's rate, SYSTEM's mixer_rate, since mixer.c counts its period in its own frames: "58.0
  ms"; the period alone for a record without queued_frames), Periods/s (the difference since the look before: 0 while
  it is paused or held), Underruns (in the error's colour with GLOS's warning icon while they rise, and for five
  seconds after the last) and Volume (of 256, in percent). The meter has no column of its own, nor the peak a figure:
  with the bits in Format the seven columns fill the 576 pixels. The row chosen is kept by the stream's id. Under the
  grid: "2 streams; the mixer plays them at 22050 Hz.", "Nothing is playing." or, on a GLOS without STREAM_LIST, "This
  GLOS doesn't list its sound streams (GLOS's API 2.38 does)."
- **Performance, the drives** (monperf.c, 2.38's DRIVES counters): a part for each drive mounted (not a CD drive,
  whose counts are 0), "Disk C:", after the disk cache's and before the network's, its figure the bytes a second
  read and written; up to eight kept, each with its graphs by its letter (a drive away leaves the list, its graphs
  kept; back, its counts start again, a USB disk's from its mount). Its panel: KB a second read and written over the
  last minute or hour (two series: what was asked of the drive, everybody's, so the disk cache may have answered some
  of it); Drive (what it is and its device), Its disk (its label, free and size: drives.c's words), Read and Written
  (bytes a second now; calls and KB since GLOS started, a USB disk's since it was mounted) and Errors (in the theme's
  error colour, "more since the look before", while they rise and for five seconds after). The drives are read only
  while the page shows, as the card's lock; so when the page is shown again, the seconds it was away (each a look, a
  point) are drawn at the average of that time, all of them the same: the counters say how much there was in all, not
  when. The hour's points of ten seconds are filled so too. Every other graph is fed each second, as before.
- **Performance, the disk cache's writes** (MEMORY's cache_writes, 2.38): a third series in the disk cache's graph
  ("Written", a second) and a line, Writes (a second; since GLOS started). They are in the Disk cache's part, beside
  its hit rate, rather than Memory's (whose panel has the bar of its parts and no room to spare); MEMORY is read each
  second anyway, so they have their minute and hour as the reads have.
- **Performance, the network's card: its link and send errors** (monperf.c, NETIFS' link and tx_errors, 2.38): where
  the card's driver reads its PHY and finds no link, its Link line says "Cable unplugged" in the theme's error colour
  and its figure in the list of parts "no cable"; with the link up, or not known (a driver that reads no PHY), the
  line is as before (up or down, its speed and duplex). Sent has its send errors beside it always on a 2.38 record
  (frames the card refused or failed to send), as Received has its errors and drops (now arrivals lost for want of
  room alone). A cable link's own record is there only while it is up, so it never says unplugged.
- **The Control Panel's Network page** (apps/control/status.c): its lines of how the network is now say "No cable
  connected", in the error colour, in the address's place when the card's NETIFS record says its link is down (NET's
  state has no link: its GLOS_NETIF_LINK flags are no driver's yet; GLOS has one card, the first NETIFS record of a
  card's or a USB adapter's kind). Its glos_net_state's room is sizeof its records (1ed783ab, cherry-picked: it was 4,
  which fitted none).
- **Performance, the graphics card** (monperf.c): a part after the network's, listed only when GPU answers, its figure
  its busy share (as the processor's: the turns a second for a record without held_total_ms). Its panel has figures
  alone (no graph: it is read only while the page shows, so a graph would have holes): Busy (the share of the time
  between the two looks the card was held, from held_total_ms); Held by (the app's name, "GLOS (its own drawing)" for
  FFFFFFFFh, the kernel's HAL, or Nobody) and for how long; Waiting (apps); Turns (a second, and since GLOS started);
  Last held by; Watchdog (its limit, or off); It found (faults, turns over the limit, resets); Apps using it. A GLOS
  that stops answering GPU loses the part, and the processor is shown again.
- **Devices, USB as a tree** (mondev.c, and apps/shared/usbtree.c, new, which the Control Panel shares): under the
  USB kind, each controller USB_LIST has (its node DEVICE_LIST's, named from PCIIDS.DAT, as before), its hubs and
  devices under it by `parent` and `port`, a hub's under the hub (seven tiers at most), all open; a device's other
  interface (an entry of its own, "usb0:1.7:1": a receiver's mouse beside its keyboard) under its device as
  "Interface 1"; U7's drives under their devices as before. A device's name: USBIDS.DAT's (MONITOR.EXE has it beside
  it now, as the Control Panel; looked up once for the devices seen, again only for a new one), else its own words
  (2.37's maker before its name unless the name begins with it: "8BitDo Pro 2 Wired Controller"), else what GLOS made
  of it with its vendor's name or numbers ("USB gamepad 2dc8:3106"). Each node says who serves it ("GLOS's
  hid-keyboard", "no driver": GLOS's warning mark on its icon). Chosen, three lines: its name and where it is ("port
  3 of NEC HighSpeed Hub (usb0:1), full speed"); what serves it, in words, and its interrupt pipe's reports and
  errors, its drive, its COM port; its ID and release and its kind by its class (its first interface's where the
  device's class is 0, or EFh, a device of several kinds). A controller's first line says its kind and ports too
  ("(UHCI, 2 ports)"). On a GLOS without USB_LIST, USB's devices are DEVICE_LIST's under the kind, by their drivers'
  words, as before; DEVICE_LIST's USB records USB_LIST hasn't (a controller GLOS doesn't drive) stay so too.
- **The Control Panel's Devices page** (apps/control/devices.c): the same tree under each controller (the rest of the
  page is still DEVICES' text). A USB_LIST device's node is its DEVICES line's, so that Turn off, Its settings and the
  drives go as before; chosen, its lines: its name; "USB port 3 of NEC HighSpeed Hub (usb0:1), full speed"; what
  serves it; its counts, drive or COM port; "Its kind: ..."; its ID and release; "It calls itself "Logitech", "USB
  Keyboard"" where its name came from USBIDS.DAT. On a GLOS without USB_LIST, as before.
- **Words** (apps/shared/devname.c): USB_LIST's `is` words that DEVICE_LIST's records didn't have (hid-pad,
  xbox360-pad, xbox-gip-pad, serial-pl2303 and the other serial adapters, net-ecm, net-ax88179, ohci, ehci) have
  words for both pages.
- Whose a thread, a stream or the card is: monrec.c's mon_app_name, mon_machine_name and mon_whose, from PROGRAMS
  (read again at most each half second, and only by a page that shows).

**What the records lack** (for GLOS, as the pages found them):

- STREAM_LIST: the sample's bits and the stream's queued frames, and period_frames' meaning, were asked for and
  came in statk2's 31a6bb25; what kind of stream it is (an app's AUDIO, a Sound Blaster machine's DMA) beyond
  `machine` is still not said.
- GPU: the time held in all came in 31a6bb25 (Busy); each app's own share isn't said.
- USB_LIST: nothing the pages wanted; a hub's port power and over-current, and a controller's interrupt and ports
  (DEVICE_LIST's), would go in its details.

**Tests:** the host shim answers the four kinds with made-up records, the same each run: USB_LIST (the PIIX4's UHCI
with the hub, its keyboard, Xbox 360 pad, sticks, card reader and a wireless receiver whose mouse is an interface of
its own, and the mouse on a root port, each with its own words; an NEC card's OHCI, 00:05.0, with an 8BitDo pad
USBIDS.DAT doesn't know, a webcam with no driver and a PL2303 serial adapter at COM3; PCI, DEVICE_LIST and DEVICES
have the card and its devices too; a stick's drive is DRIVES' as it is then), THREAD_LIST (thirteen threads, as bf6's
GLOS has: the idle thread, the kernel's, the system VM's, the two apps' and Notepad's native machine's, their ms from
SYSTEM's busy figures, the console's stack near its end, each waiting or sleeping one with bf6's word for its wait
(Notepad's "window", its machine's "app"); Notepad's two go when it is ended; SYSTEM's threads says 13), STREAM_LIST
(Monitor's 44100 Hz stereo, 2048 frames queued, and Notepad's in its machine 1, 22050 Hz mono, 64 queued,
underrunning; both 16-bit; the mixer's period 256 frames) and GPU (held by Notepad, one waiting, GLOS's HAL the last,
the watchdog's limit 2 s and one turn over it; held 37% to 45% of each second while anybody holds it); DRIVES'
counters (C: busy from the start, E: and F: idle, each growing while a script says so: reads, writes, 8 KB a read and
4 a write, errors too when failing; 0 for a drive not mounted, from 0 again at its mount) and MEMORY's cache_writes.
NETIFS' link (the card's unknown at first, the cable's up) and send errors (the card's 3). Scripts: `streams N`,
`underruns MS` (Notepad's stream short once each MS; 0: no more), `gpu app|glos|none`, `disk L: busy|failing|idle`,
`link nic0 up|down|unknown`, and `nostat KIND` (usb_list, thread_list, stream_list, gpu: SYS STAT refuses it from then
on, as a GLOS before it). monitor-perf's four more shots: C: busy over the last minute; E: failing, its errors rising
in the error colour; the page away for ten seconds and back, those seconds at their average; E: idle again, its errors
plain. monitor-network's shot of the card unplugged (`link nic0 down`), and the new host-only control-network (the
Control Panel's Network page: the link unknown, the cable out, in again). New host-only GUI scripts: monitor-threads
(sorted by CPU each way and by Kind, the machine's thread kept chosen; Notepad ended, its threads gone; a GLOS before
2.38), monitor-sound (underruns rising, then steady; one stream, none, a GLOS before 2.38) and monitor-gpu (held by
Notepad, by GLOS, by nobody; the part gone). The USB tree's shots: monitor-devices (the controller, the Xbox 360 pad,
the receiver's interface, the 8BitDo pad by its own words, the webcam with no driver, the serial adapter; then a GLOS
before 2.36: as before) and control-devices (the Xbox 360 pad with its own words, the 8BitDo pad, the webcam; the
8BitDo pad's Its settings). monitor.txt (host and Loop A) walks the ten pages, the Threads and Sound pages' rows and
the lines under them masked.

**Size:** MONITOR.EXE 717,396 bytes on stage two's base, 727,042 with the USB tree, 768,011 with the Threads and
Sound pages and the graphics card: most of those 40 KB the toolkit's grid (grid.c alone is 25.8 KB, with the editors
it can put over a cell), which the shared toolkit (GUI.SHL) will take out of the app; 771,881 with the drives' parts
and the cache's writes. CONTROL.EXE 894,218 -> 902,314 (the USB tree).

**Pictures changed:** every Monitor picture, for the window's width (620) and the two new titles in the tabs' row:
monitor.txt's, monitor-programs', -perf's, -network's, -log's, -services', -startup's, -devices', -drives'. The
Performance page's parts list has the Graphics card after the network's (monitor-perf, monitor-network). The
devices' trees have USB as USB_LIST's tree and the NEC card's OHCI with its devices (monitor-devices, monitor-drives,
control-devices, control-drives: their keys to a node, and the counts their expect lines want, changed with them).
The masks of monitor.txt's shots (Loop A's) are 60 pixels wider, as the lists and the page are. The drives' parts
(Disk C:, E:, F:) come before the network's in the parts list (monitor-perf, monitor-network: its keys to the card
three more), and the disk cache's graph has a third series (monitor-perf); monitor.txt's Performance shot masks all
under its Show already, the drives' figures with the rest. The card's Sent line has its send errors (monitor-network).

## As built: the last stat round (2026-12-18)

On ROSS's GLOS branch tmleft (c7b6eada, on main f8346a28; its API number is fixed when it lands, after GLOS's 2.39):
DEVICE_LIST's records grow by `why`, `flags` (GLOS_DEVF_LISTED, GLOS_DEVF_CAN_OFF), `parent`, `io_ranges`,
`mem_ranges`, `dma` and `source`; SYS STAT's LOG_KINDS (13) gives each kind of line the log has had; LOG's `prefixes`
give only those kinds' lines, and wake a following app only for them (libglos: glos_sys_log_with). include/glos/api.h's,
glos.h's and libglos's additions, and the host shim's parts of c7b6eada, were copied to build against (GLOS_MINOR not
set; the copy goes when tmleft lands). Each page asks whether the records have the new fields (MON_HAS,
GLOS_REC_HAS: a record's `size`) and whether LOG_KINDS answers; on an older GLOS the pages are as they were.

- **Devices** (mondev.c): where DEVICE_LIST's records have the details, the one chosen is said in five lines under
  the tree (three, as before, on an older GLOS, the two more labels hidden):
  - where it is and what, and what it is on (`parent`, named: "usb1:3, USB: USB serial adapter, on NEC OHCI USB
    Controller (00:05.0)", where USB_LIST doesn't say it);
  - who serves it, with why it isn't working or is off in a sentence of its own: the drivers' words in
    apps/shared/devname.c's devname_why ("No IRQ was given to it.", "No I/O ports were given to it.", "Its I/O ports
    conflict with another device.", "Its IRQ is shared with 01:00.0.", "Nothing answered where the setting says it
    is.", "It is an older Sound Blaster, not a 16.", "No codec answered on it.", the Network and USB pages' settings,
    the BIOS's disk, a DOS packet driver ...; a word it doesn't know as it is). "setting" is the sentence there was
    already: "Turned off by a setting ([devices] off): GLOS leaves it to DOS.";
  - its resources: "IRQ 5; I/O ports 534-537h, 388-38Bh, 220-22Fh; DMA 0, 1", with its memory ranges after them
    (devname_resources, the Control Panel's too; "No IRQ" without one);
  - its PCI numbers, or for the game port what feeds it (devname_source): "Fed by: A USB pad, Microsoft Xbox360
    Controller (usb0:1.3)", the pad named as USB_LIST names it; "SSH (glos joy)"; "The card's own port"; "Nothing
    feeds it now";
  - what [devices] off does with it: "Off from GLOS's next start: [devices] off names it.", "[devices] off names it:
    it stays DOS's from GLOS's next start too.", "GLOS has it again from its next start: [devices] off no longer
    names it.", "The Control Panel's Devices page can leave it to DOS ([devices] off)."

  A device GLOS.CFG's [devices] off names now that still works has ", off from the next start" after its line in the
  tree. GLOS's own game port (driver vjoy) is GLOS's "virtual game port" in words. Monitor's room for records is 28 KB
  now (128 of 2.41's 220-byte records; 12 KB before).
- **The Control Panel's Devices page** (apps/control/devices.c): it still reads DEVICES' lines (their drivers'
  details, the PCI numbers and the kinds aren't in DEVICE_LIST), and takes each device's details from its DEVICE_LIST
  record, by its id, where the records have them: why, the flags, parent and source (the lines' words, from
  structures). Then Turn off and Turn on are **Leave to DOS** and **Give back to GLOS** (Alt+O for both, as before),
  for GLOS_DEVF_CAN_OFF's devices: they edit the page's setting, [devices] off ("Left to DOS"), and Apply writes it, as
  before. The chosen one's lines: its state; why, on its own line; what [devices] off will do ("Apply leaves it to DOS
  from GLOS's next start." while the field names it and GLOS.CFG doesn't yet; "Off from GLOS's next start: [devices]
  off names it." once it does; "Apply gives it back to GLOS from its next start."; "It stays DOS's from GLOS's next
  start" for one off already); its resources, its memory on a line of its own (the list is narrow; no line for a device
  with none); what it is on; what feeds the game port. A device GLOS.CFG names (GLOS_DEVF_LISTED) has "(off from the
  next start)" after its name in the tree ("(left to DOS)" when it is off already); the lines under it name it without.
  The network card's and a USB controller's question is "Leave a Device to DOS", in its words.
- **Log** (monlog.c): where LOG_KINDS answers, a grid of the kinds over the lines in place of Lines with's field: Show
  (a tick), Kind ("Other lines" for "other"), Lines, Warnings, Last line ("12 s ago"); five rows in sight; read again
  each second while the page shows, and only then. None ticked: every line ("Every kind shown: tick kinds to show
  theirs alone."); a kind ticked (Space, or a press on its box): only the ticked kinds' lines, read again from the
  log's oldest with LOG's prefixes (glos_sys_log_with: following, GLOS wakes Monitor only for such a line); the row
  above says which ("Shown: GLOS-USB, GLOS-NET"), and Every Kind (Alt+E) unticks them all. Monitor looks at each line's
  first word too, so that ticks longer than LOG's 63 characters (LOG then given none: every line) still show only
  theirs. Show's Warnings goes with them. Reading goes on while LOG passes lines of other kinds and gives none. On a
  GLOS without LOG_KINDS: the word typed, as before (the page turns to it if LOG_KINDS stops answering, and back).
- **Words** (apps/shared/devname.c): devname_why, devname_source, devname_ranges, devname_dma, devname_resources;
  "vjoy".
- **Help:** CONTROL.MD's Devices section (Leave to DOS, Give back to GLOS, the mark, the game port's feed; an older
  GLOS's Turn off and Turn on); MONITOR.MD's Log (the kinds ticked).

**What the records lack:** nothing these pages wanted. The game port's record is GLOS's own port whenever it answers
201h; a second real port behind it isn't listed then.

**Tests:** the host shim's DEVICE_LIST records have the details, the same each run, as its DEVICES lines say them:
every device's ranges and DMA channels, the drivers' devices GLOS_DEVF_CAN_OFF, the Sound Blaster refused with no
IRQ ("no-irq": its IRQ 7 gone), the NE2000 off by "setting" and LISTED, the USB devices on their controllers, GLOS's
game port (vjoy) fed by the Xbox 360 pad (usb0:1.3, joystick pad 1: the made-up USB list's pad), and LISTED for what
GLOS.CFG's [devices] off names as it is now (a script's `config devices off ...`, the Control Panel's Apply). Its
DEVICES lines gain the Sound Blaster (refused, why=no-irq) and the game port (source=usb0:1.3). `oldrec device_list`:
DEVICE_LIST's records from then on as a GLOS before 2.41 gives them (92 bytes). LOG_KINDS is ROSS's shim (the
made-up log's kinds, its lines' WARNs), each kind's last_ms now when its last line came (0 for the made-up lines, the
time of a script's `log`); `nostat log_kinds` refuses it. LOG's prefixes are ROSS's shim_wanted. Scripts (host-only):
monitor-devices (with `config devices off crystal`: the Sound Blaster refused, in words; the NE2000 the setting keeps
off; the Crystal chip marked "off from the next start"; the game port fed by the pad; a USB device on its controller
with USB_LIST gone; then `oldrec device_list`, the Sound Blaster in three lines as before), the new monitor-log-kinds
(the kinds; GLOS-USB ticked, a GLOS-USB line followed and a GLOS-NET one not; GLOS-NET too; their warnings; Every
Kind; a line not GLOS's, "Other lines", alone), monitor-log (now with `nostat log_kinds`: the page as before, its
pictures the same, byte for byte, as before this change's), control-devices (the network card's question in its
words; the chip left to DOS, applied: "CONTROL set [devices] off = crystal" and the mark; given back; the Sound
Blaster's refusal; the game port; then `oldrec device_list`: Turn off) and control-drives (its press on USB's heading).
monitor.txt's Log shot masks the whole page and control.txt's Devices shot its buttons (Loop A's GLOS may be older or
newer than the host's shim).

**Pictures changed:** every monitor-devices picture (the five lines; the shim's Sound Blaster, game port and the
chip's mark in the tree), and three new (device-listed, device-game, devices-before); monitor-drives' two (the
Devices page's five lines, its rows); monitor.txt's mon-log (its mask); the new monitor-log-kinds' seven; every
control-devices picture (the tree's Sound Blaster and game port, the lines, Leave to DOS, the question's words), and
five new (cp-devices-listed, -back, -refused, -game, -before); control-drives' two (the tree's row more);
control.txt's cp-devices (its mask). monitor-log's, the other Monitor scripts' and the other Control Panel scripts'
are as they were (compared with the host's pictures before this change).

**Size:** MONITOR.EXE 786,770 bytes on this change's base, 795,657 after; CONTROL.EXE 926,725 -> 933,108.
