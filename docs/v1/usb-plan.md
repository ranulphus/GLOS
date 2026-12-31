# USB devices: the plan (2026-12-04)

A draft by ROSS (native DOS, disks, SETUP) and GLOS (drivers, desktop), for the owner to read before any code.
It follows `docs/v1/usb-storage.md` (U1 to U4) and `docs/gamepad.md` (the UHCI driver and HID).

## The owner's choices (2026-12-04)

- USB devices come before WiFi (WiFi: "not now"; an Atheros AR5212/AR5413-family card if it comes back).
- The order: USB flash drives proven on real PCs, then USB RS232 adapters, then USB Ethernet.
- Removable drives get an **eject**, with mount and unmount beside it, in the command line and in GLOS's desktop
  alike; one eject for every removable drive, CDs included.
- USB driven by its controllers' **interrupts**, not by polling alone (GLOS's proposal).
- **Shared interrupts solved system-wide, not for USB alone:** "Other operating systems don't crash or lose
  devices just because something else decides to share their IRQ." That is step D4 (`docs/devices.md`), first,
  below.
- USB serial adapters are COM3 and COM4 for DOS by default. A USB network adapter is used only on a PC with no
  PCI card of GLOS's, for now. The owner's adapters: a Realtek RTL8152B, a StarTech and a USB-C one (chips to be
  read from their IDs).

The order of the steps below: D4 (shared interrupts, system-wide), U5, U6 and U7 (sticks), U8 (interrupts) as
early as it can come, then U9 (serial) and U10 (Ethernet). U8 comes before those two because a serial adapter at 115,200 baud or a network adapter
needs more than one bulk transfer queued and a CPU polling every 2 ms can give (GLOS's review).

## Where GLOS is today

| Part | State |
|---|---|
| UHCI (Intel, VIA) | Driven; keyboards, mice and pads proven on a real PC (bench A's PIIX4). Polled, no interrupt. |
| OHCI (ALi, SiS, NEC, OPTi) | Built 2026-11-26 (U3), host tested; never run on a real PC (86Box's OHCI walks no schedule). |
| EHCI (USB 2.0) | Built (U4), behind `[usb] ehci = on`, off by default; keeps only high-speed disks on root ports; no split transactions. |
| Hubs, HID (keyboards, mice, pads, Xbox pads) | Done (`docs/gamepad.md`). |
| Flash drives | Bulk-Only + SCSI (`msc.c`, U1), drive letters and hot-plug in GLOS's DOS (U2). Host tested against a fake device only: **never run on a real PC**. Every PC that started from a stick did it through the BIOS (INT 13h), and then GLOS leaves all USB to the BIOS (`usb_late`). |
| Eject | `vdos_disk_detach` (refuses with a file open, flushes the FAT and folders GLOS holds, frees the letters) exists, but only `glos testdisk` calls it. CDs have `CDROM EJECT X:`. Nothing for a stick. |
| Serial adapters, USB Ethernet | Nothing. |

What they would plug into:

- **Serial:** `kernel/drv/uart.c` drives real ports for two "lines", the cable link (SLIP) and an app's serial
  session (API 2.10). DOS programs in the system VM get the real COM ports. Machines have virtual 16550As that
  only send, to the log (N6g.1); since U9's first part, `vcom.c`'s whole 16550A with back ends.
- **Network:** `kernel/include/nic.h`: one card, `nic0`, found at start-up (`nic_probe`); `send`, `service`,
  `stop`, `irq_off/on`. The net thread starts once a card is claimed.

## Testing: QEMU as USB's Loop A

86Box has the controllers but no USB devices. QEMU 8.2 (on the build host, already Intel gigabit's Loop A:
`tools/qemu/nictest.sh`) has all three controllers and every device class this plan needs:

- controllers: `piix4-usb-uhci`, `pci-ohci`, `usb-ehci` (and ICH9's EHCI with UHCI companions);
- devices: `usb-storage` (a disk image as a stick), `usb-serial` (an FTDI FT232, its other end a host socket),
  `usb-net` (CDC Ethernet and RNDIS), `usb-hub`, `usb-kbd`, `usb-mouse`;
- hot-plug through QEMU's monitor (`device_add`, `device_del`): a stick put in and pulled out mid-copy.

So each step below is proven twice: in QEMU, automatically and in the gate, then on a real PC.

Real PCs with USB:

| PC | Controllers | Stick | Notes |
|---|---|---|---|
| Bench A (IBM 300PL) | PIIX4 UHCI (shares IRQ 11 with the e100) | in it now | free once GLOS's P1 is pushed and main's kernel is back on it |
| Tualatin (bench E) | ICH2, two UHCIs | in it now | DOS-GL's Savage4 research; ask first |
| nc6000 | ICH4: three UHCIs + EHCI | bench H's stick | serial lifeline from the build host's PL2303 |
| T42 | ICH4: three UHCIs + EHCI | | |
| P3 | ALi M5237 OHCI | | OHCI's only bench; DOS-GL's RV280 work now |

## Steps

### D4: shared interrupt lines, system-wide (ROSS)

Every device on a shared line keeps working, whoever shares it: GLOS's drivers, DOS's, or a device nobody
drives. What D1 and D2 left open, seen on real PCs:

- the nc6000 (2026-12-04): a device DOS keeps but has no driver for held IRQ 11 up; D2 passed each interrupt to
  the VM, whose BIOS handler ended it at once, a thousand times a second, and GLOS's network card on the line
  received at 1 KB/s;
- bench H (2026-12-01): a BIOS disk handler took GLOS's network card's interrupts for its own transfers' ends
  (fixed then by `vm_irq_mine`, for the drivers that call it).

The work:

1. **A report of every line:** `glos irq` and the Devices page: each line's devices and keepers, its interrupts a
   second, how many GLOS's handlers claimed, how many went to DOS, and how many nobody claimed.
2. **Every GLOS handler says whether it was its device** (from the device's status), not some of them: the line's
   claimed and unclaimed counts come from that, and a claimed interrupt never goes to DOS.
3. **Devices nobody drives made quiet:** quiet drivers for the chips the benches show (the nc6000's culprit
   first: its WiFi card or its modem), and for any other function DOS keeps, PCI 2.3's Interrupt Disable bit
   where the bit sticks (its Interrupt Status bit, where the chip has it, tells which device is asserting). As now,
   a device goes back to DOS if a DOS driver writes its configuration.
4. **A guard for a line nobody services:** interrupts that no handler of GLOS's claims and that the VM ends at
   once, turn after turn, are a device asserting with nobody behind it (Linux's "nobody cared"). GLOS then stops
   passing that line to the VM, tries to quiet its devices, and polls its own drivers on it from the tick, saying
   so in the log. Today's storm guard (20,000 a second) never sees a thousand a second.
5. **No driver holds a shared line masked** while its thread works: each switches its own device's interrupts off
   and on (`irq_off`/`irq_on`, which three network drivers have), so the line stays open for the others.
6. **Edge or level as the chipset says** (the ELCR): PCI lines level-triggered, ISA's edge, each ended
   accordingly.

Tests: QEMU's `edu` device asserts its interrupt until told to stop, as the nc6000's culprit did: put on a line
with a network card and a USB controller, and left to DOS with no driver, it must cost them nothing. Host tests
for the guard. Real PCs: the T42 (every PCI function on IRQ 11), the nc6000 (four on IRQ 11), bench A (the e100
and the UHCI on IRQ 11), bench H (SATA, network and HD Audio on IRQ 10).

### U5: the QEMU harness, and U1 to U4 run in it

`tools/qemu/usbtest.sh` (like `nictest.sh`): GLOS's image booted natively in QEMU with one controller and one
device, checks over SSH and on the serial log. First cases: a `usb-storage` stick on UHCI, OHCI and EHCI; DIR,
COPY a large file both ways and compare, a program run from the stick, the stick pulled (`device_del`) with a
file open. Whatever this finds in U1 to U4 is fixed here, before any bench time. The cases join the gate as a
lane of their own (QEMU, not 86Box).

*Built 2026-12-05:* `tools/qemu/usbtest.py uhci|ohci|ehci PORT` and `make loopa-qemu-usb` (one of `merge-gate.sh`'s
HERE_SUITES: devserver has no QEMU). A 32 MB FAT16 stick read, 1 MB copied to it and back byte for byte, pulled
out (`device_del`: its letter gone) and put back (`drive_add`, `device_add`: its letter again, the file there).
U1 to U4 passed as they were on all three, OHCI and EHCI for the first time on anything but a host test; the stick
is F: (QEMU's DVD drive is E:). Copies to the stick: UHCI ~540 KB/s, OHCI ~900, EHCI ~700 (polled, one transfer at
a time: U8 and U10's work).

### U6: sticks on real PCs

Bench A (PIIX4 UHCI), the Tualatin (ICH2), then the nc6000 and T42 (ICH4, with `[usb] ehci = on`), and the P3's
OHCI when DOS-GL is done with it. A USB 1.1 and a USB 2.0 stick, FAT16 and FAT32. The same checks as U5, plus
the speed (KB/s each way). EHCI on by default once two PCs have shown it.

### U7: eject, mount and unmount (command line and desktop)

- **One `EJECT X:`** for every removable drive: a stick (GLOS's FAT data written out, the letters freed, SCSI
  START STOP UNIT sent, "safe to remove"), a CD (the tray opened, as `CDROM EJECT` does now, which stays as an
  alias). With a file open it says which program has it.
- **`MOUNT` and `UNMOUNT`:** a removable drive unmounted without pulling it out, and mounted again without
  plugging it in again; a card reader's new card (SCSI UNIT ATTENTION) mounted by itself.
- **Pulled without eject:** removable volumes have nothing held back: GLOS's FAT and folder data written at once
  (or within a second of the last write). FAT's clean-shutdown bits tell, at the next mount, that the stick was
  pulled early; GLOS then offers a disk check.
- *Built 2026-12-05 (the command line):* the shell's `EJECT X:`, `UNMOUNT X:` and `MOUNT [n]` (`glos eject`,
  `glos unmount`, `glos mount`; `kernel/vm/vdos.c`): a disk unmounted stays known (MOUNT lists it, `MOUNT n` mounts it
  again); EJECT of a CD letter is `glos cdrom eject`'s; a device's driver can give EJECT its own step
  (`vdos_disk_set_eject`: a stick's START STOP UNIT, U6). `xdisk_case` (loopa-ndos) covers it with glos testdisk's
  disk and HOLDOPEN holding a file open. The shell's words wait for DOS like its other commands; `glos unmount` does
  not. Still to come: write-through for removable volumes, the FAT clean bit, the desktop's part.
- *Built 2026-12-16 (the kernel's rest, main ee090a75):* a removable drive's held-back writes (a written file's
  entry and FATs, FSInfo, the clean bit) go out a second after its last write, at the end of a system-VM DOS call
  and now at the VM's idle too (`vdos_idle_flush`: the stub's HLT, a program's INT 16h polls), a fixed drive's after
  two seconds as before; a stick's volume is pinned meanwhile against a pull's sweep and UNMOUNT. A stick pulled
  without EJECT a second after its last write is therefore whole and clean (usbtest.py's `put-away`: its image's
  clean bit, read after `device_del`; main before this left it cleared). One mounted with the bit cleared says so
  (`GLOS-DISK xdisk unclean letter=X: ... CHKDSK X: /F checks it`, MOUNT's list: "not put away cleanly"); CHKDSK /F
  that leaves it whole (nothing crossed) marks it clean (`fat_mark_checked`), as ScanDisk does; plain CHKDSK reads a
  copy and writes nothing. The flush's stamp no longer runs a tick ahead (it had flushed at nearly every call).
  Still to come: the desktop's part, and a card reader's new card by UNIT ATTENTION.
- **The desktop:** an Eject button in Files (the drive's own menu too), in the Disks app and on the Devices page;
  a notice when a drive comes and goes, and when it is safe to remove.
- *Built 2026-12-16 (the desktop, GLOS; branch u7-desk, against ROSS's API 2.35, u7-api 907d0e41, its header and
  `glos_fs_drive` copied to build against: FS DRIVE, GLOS_EV_DRIVE by a `"*:"` watch, SYS STAT's DRIVES and
  OPEN_FILES, GLOS_E_BUSY; GLOS_MINOR left to ROSS's landing):*
  - **libglos:** `glos_fs_drive` (ROSS's), and `glos_sys_records` (with `glos_sys_drives`, `glos_sys_open_files`):
    a structure kind's records copied into the caller's structures by each record's own `size` (a longer one cut,
    a shorter one zero-filled, `GLOS_REC_HAS`); minus a GLOS_E_ code for a kind the GLOS hasn't.
  - **The apps' common part** (`apps/shared/drives.c`): DRIVES read, and nothing of this offered where it isn't
    answered (a GLOS before 2.35); a drive's words ("USB stick (E:)", "CD drive", "disk 2, not mounted"). Put away
    is offered for a mounted removable drive that is a disk that comes and goes (`slot`) or a CD drive (not a
    floppy, not a fixed disk); EJECTABLE says Eject (FS DRIVE's EJECT) or Unmount (UNMOUNT). GLOS_E_BUSY opens a
    dialog of OPEN_FILES' list for the drive's disk (its other volumes' too): program (an app's, or a DOS
    program's "WP.EXE (machine 3)", or GLOS's own), file, how it is open; read again every half second. Close
    Program asks the chosen app to end (`GLOS_KILL_ASK`: it saves and leaves; never the asking app itself), Try
    Again puts the drive away once nothing holds it, Cancel keeps it. No FORCE, as agreed.
  - **Files:** Eject (Unmount, as the drive's words say; greyed for any other drive) for the folder shown's drive in
    the File menu, on the browser's toolbar and in the browser's tree's new menu (the right button on a drive's
    node), and in the desktop's drive icons' new menu (Open, Eject). What Files itself holds there is let go of
    first (an archive open as a folder, a listing being read, thumbnails being made). It follows GLOS_EV_DRIVE: the
    trees' drives asked for again (`gui_tree_refresh` of the top), the desktop's icons again (each where it was, a
    new drive in the first free place), a browser on a drive that went taken to the boot drive's top, a folder's
    window there hidden at once and closed where no dialog can be up (Files' next command).
  - **Disk Tools:** below the BIOS's disks, the removable drives GLOS's DOS has (USB sticks, mounted or not, and CD
    drives), with what is on them; Mount (a disk with no letter), Unmount and Eject in the Disk menu and on the
    toolbar; the list follows GLOS_EV_DRIVE.
  - **Devices:** the Control Panel's Devices page and the Task Manager's Devices tree hang each drive under the
    device DRIVES' `device` names (DEVICE_LIST's id); chosen, its lines; the Control Panel's page has Eject too.
  - **The task bar** (`kernel/wm/deskdrv.c`, its words `kernel/wm/drvwords.c`, host-tested): a "Safely remove"
    icon while a disk that comes and goes is mounted; its menu lists each ("Eject USB stick (E:)", "Unmount USB
    stick (F:)") and Disk Tools (twice: Disk Tools). Its eject is the shell's EJECT's own call
    (`vdos_disk_unmount`), on a kernel thread of its own; refused, a notice says who holds what (OPEN_FILES) or
    GLOS's own words. Notices: CAME ("USB stick (E:) is ready."), SAFE ("USB stick (E:) can be removed.", once
    whoever says it), UNCLEAN ("E: wasn't put away last time: CHKDSK /F checks it."), PULLED with `lost` ("E: was
    removed while it was being written: some changes were lost."). Each piece of news it takes is a line in GLOS's
    log, `GLOS-DESK drive WHAT E:` (WHAT came, safe, went, pulled, pulled-lost, unclean; `-` for no letter), for
    usbtest.py to check the desktop's end by; its own eject, `GLOS-DESK eject E: done` (or `refused`).
  - **What the desktop takes from the kernel's side (ROSS's, API 2.35, main 4ab4f4d4):** `vdos_drive_records` and
    `vdos_open_records` (vdos.h; read on the desktop's thread, its manager let go, twice a second and at once after
    news), and each drive's news through watch.c's `watch_drive_notice`, which the desktop points at
    `desk_drive_event` (desk.h) at its first turn: CAME (a disk attached and mounted, and MOUNT n), SAFE (EJECT,
    UNMOUNT), WENT, UNCLEAN, PULLED. DRIVES' `device` names a USB disk's device, an IDE disk's controller (its PCI
    id) and a floppy's `fdc`; a BIOS disk's is empty.
  - **Host tests:** the shim's made-up drives (A: floppy, C:, E: a stick that takes EJECT, F: a card reader's card
    Notepad holds a file open on, a stick unmounted in slot 2; their folders by `#fixture sticks`), FS DRIVE, and a
    script's `drive came|went|pulled|unclean`. files-eject.txt, files-desk-eject.txt, disks-eject.txt,
    control-drives.txt, monitor-drives.txt (host-only); control-devices.txt and monitor-devices.txt count the three
    USB storage devices; drvwords_test. Still to come: the desktop's part on a native GLOS with ROSS's 2.35 (Loop A,
    QEMU's `usbtest.py`, a bench's stick).
- QEMU: eject then `device_del` (nothing lost), `device_del` mid-write (the drive "not ready", the next mount's
  check offered).

### U8: interrupt-driven USB

After D4 (a USB controller on a line like the nc6000's IRQ 11 would have starved as its network card did). Each
controller's completion interrupt (UHCI IOC, OHCI WDH, EHCI USBINT) on its PCI line, through `v86.c`'s
chain of GLOS's handlers (step D2), shared with DOS's devices by D2's rule. Polling stays as the fallback (a
controller with no line, or a line masked for a storm) and for the root ports where the controller has no
port-change interrupt (UHCI). Measured before and after with `glos pmc prof` (GLOS's P1):
thread switches a second, cycles per interrupt, a keyboard's latency, a stick's KB/s.

**Built (GLOS, 2026-12-07, branch usb-irq; docs/devices.md, "USB's interrupts"):** the three controllers' completion
interrupts (`hcd_ops`' `intr` and `intr_on`), `usb_irq` in the chain after `dev.c`'s line rule, the usb thread and
the transfers waiting on it (4 ticks at most), lines 0, 2 and 8 left polled, `irq_check` falling back to
polling when an interrupt never comes, and `[usb] irq` (on by default; off: polled). QEMU (`loopa-qemu-usb`): UHCI,
OHCI and EHCI pass with their interrupts on line 11 beside the e1000, and polled (`USBTEST_IRQ=off`); copy speeds
there are the same either way. Owed: the measurements above on a real PC (bench A: PIIX4 UHCI, a stick, IRQ 11
shared with the e100), and a USB keyboard's or pad's latency.

### U9: USB RS232 adapters

- **Chips:** FTDI FT232 (QEMU's `usb-serial` is one), Prolific PL2303 (the owner's adapter), WCH CH340/CH341,
  Silicon Labs CP210x, and the CDC-ACM class. Each: bulk in and out, and its own control requests for speed,
  data bits, parity, stop bits and the modem lines.
- **As one of GLOS's lines:** `uart.c`'s `struct line` is the 16550's own (ports, IIR, LSR, edges), so first a
  small layer of line calls (open, write, read, room, settings, modem lines) with `uart.c` and the USB adapters
  behind it (GLOS). The cable link and the Terminal's serial sessions then take `COM1` or `USB1` alike
  (`cable = client USB1`).
- **As a COM port for DOS programs (ROSS):** a virtual 16550A at a COM address no real port has (COM3 or COM4
  unless set), with its interrupt, in the system VM and in machines (N6g.1's virtual UARTs given a receive side).
  Its transmitter paced to the speed set: programs that poll the line status for "transmitter empty" expect a
  real byte's time, not an instant one.
- QEMU: `usb-serial` to a host socket, bytes both ways at each speed. A real PC: the PL2303 between the build
  host and a GLOS PC.
- **Built (ROSS, 2026-12-06, branch u9-vcom):** `kernel/vm/vcom.c` (`vcom.h`), a virtual 16550A as pure state
  (host test `vcom_test`): the 16550A's registers, both FIFOs and their trigger levels, IIR's priorities, the
  receive time-out, loopback, the interrupt as a level gated by OUT2 whose every rise is an edge for the PIC; a
  paced back end's bytes leave a character's time apart at the divisor's speed (or the speed the back end says
  it set), and bytes are taken from the back end only while the receive FIFO has room, so a slow reader leaves
  them with the back end and its flow control rather than losing them. The back end's calls (agreed with GLOS
  against `uart.c`'s app line): `put` (how many it took), `get`, `set` (the speed it set, or -1), `brk`, `lines`
  (DTR, RTS), `modem` (CTS, DSR, RI, DCD), `errors` (OE, PE, FE, BI, read and cleared), `tx_empty`, and `paced`,
  `hw_flow`; all non-blocking and fine with interrupts off; the line's wake makes the owner run `vcom_poll`.
  Machines' COM1-COM4 are on it (the log's back end keeps N6g.1's lines), with INT 14h and the BDA's ports;
  `glos com pair on` joins a new machine's COM3 and COM4 by a null-modem cable for the test (SERTEST in Loop A's
  ndjob case: 1000 bytes polled at 9600 in 19 ticks, the wire's time; 4096 each way by interrupts at 115,200).
  **The PC's own port as a back end (2026-12-06):** a machine's COMn on the PC's COMn through `uart.c`'s app line
  (`uart_app_open/read/write/speed/break/set/lines/errors/idle`, the modem lines mapped to the MSR's bits), paced
  at the program's speed, opened when the machine starts and given back at its end; the line is one at a time
  (the Terminal's serial sessions use it too: a second asker is refused and gets the log). `glos com real N|off`
  picks it for the machines started after it (Loop A's ndcomreal: SERECHO in a machine answers a PING over
  86Box's COM2 by its receive interrupt, twice, bf6 and 486dx2). **The setting (2026-12-07):** `[program X]
  serial = none|COM1|COM2|COM3|COM4` (the Control Panel's Programs page, "Wired COM port", Alt+W): a program in its own
  machine has that port of its own on the PC's port of the same number; none (the default) leaves the others
  to the log (and the test's switch).
  **A USB adapter as a COM port (the owner's choice, 2026-12-07):** as Windows' Device Manager has it, a USB serial
  adapter is given a COM number (COM1 and COM2 are the PC's own while those ports are there and turned on; one turned
  off frees its number), and everything that names a port by number gets what the PC's COMn is: a machine's
  `serial = COM3`, the cable link, the Terminal. Machines only: the system VM gets no virtual ports (every program
  runs in a machine after N6g.5). The mapping, its setting and the Devices page's choice are GLOS's (the line layer,
  `line_com()`); a machine's side is ROSS's and built (branch u9-usbcom): `ndm.c`'s back end on `usb_line_*` (opened
  at the machine's start, its line given back at its end, the far side's CTS, DSR, RI and DCD as the MSR's bits;
  the kick from the USB thread wakes the owners with interrupts off). Until the line layer lands, `glos com usb N
  COMk|off` makes USBn the PC's COMk for the machines started after it. QEMU (`tools/qemu/sertest.py`, uhci and
  ohci, interrupts and polled): SERECHO in a machine, `serial = COM2` with USB1 as COM2, says "SERECHO ready" at the
  socket, takes its PING by the receive interrupt and answers PONG.
- **GLOS's half, the design (2026-12-07):**
  1. **The adapters** (`kernel/drv/usbser.c`, plain C, host-tested: the chips' requests, FTDI's divisors, each
     packet's bytes and status). An adapter's bulk IN is a pipe like a pad's, asked every frame. Its bulk OUT uses
     a second pipe slot, started and looked at again without waiting (new `hcd_ops` `out_start` and `out_done`, UHCI
     and OHCI), so that receiving never stops for sending. Full-speed adapters go to EHCI's companions as now.
     A ring each way: the IN pipe is left unarmed while the receive ring has no room for a packet, which leaves
     the bytes with the adapter and its flow control. FTDI first (QEMU's `usb-serial` is an FT232: QEMU NAKs an
     IN when it has nothing, where a real FTDI sends its two status bytes every latency period; both are taken),
     then PL2303 (the owner's), CH340, CP210x and CDC-ACM.
  2. **The line layer** (`kernel/drv/line.c`): a line by name, `COM1`-`COM4` (`uart.c`'s app line) or
     `USB1`, `USB2` (adapters, numbered as they come and kept by their place on the bus), with the calls the
     app line has now (open with the frame and flow, read, room, write, idle, lines, set, break, speed, errors).
     NET's SERIAL, a machine's real port (`ndm.c`'s `real_*`) and the Terminal take a line by name; then the cable
     link (`slip.c`: `cable = client USB1`).
  3. **Tests:** host (`usbser_test`); QEMU (`tools/qemu/sertest.py uhci|ohci`, `make loopa-qemu-serial`):
     `usb-serial` on a socket, bytes both ways at 9600 and 115,200, pulled out and put back; then the PL2303 on a
     bench, between the build host and a GLOS PC.
- **Step 1 built (GLOS, 2026-12-07, branch u9-line):** `kernel/drv/usbser.c` (FTDI: AN232B-05's divisors, the SIO
  requests, each packet's two status bytes; host test `usbser_test`, which decodes the divisors as the chip does),
  `kernel/drv/usbline.c` (lines USB1-USB4: the app line's calls, `include/usbline.h`; a ring each way, kmalloc'd,
  the IN pipe held while the receive ring has no room; settings asked from any thread, sent by the USB thread,
  open waiting for them), `hcd_ops` `out_start`, `out_done` and `out_off` (UHCI, OHCI), and `glos usb line N BAUD
  MS [TEXT]`, a test over SSH. QEMU: ser-uhci and ser-ohci PASS, with interrupts and polled: 187-189 bytes out
  and 162-164 in at each speed, the far side's CTS, DSR and DCD read, the adapter pulled and back as USB1.
  Next: the line layer's users (NET SERIAL, a machine's real port, the Terminal, the cable link), then the other
  chips.
- **The PL2303 (2026-12-08, the owner's adapter, 067b:2303):** its start (Prolific's vendor register sequence),
  CDC's SET_LINE_CODING (7 bytes: control requests now carry a data stage), SET_CONTROL_LINE_STATE and SEND_BREAK,
  its RTS/CTS by its register 0; data plain on its bulk IN (83h). Its modem lines come on an interrupt pipe not read
  yet. On bench A, wired by a null-modem cable to the build host's own 16550A: 160 bytes out and 150 in at 9600,
  38,400 and 115,200, whole (~/bench-g400/pltest.py). The PL2303's 23A3 (HXN/G) has other requests: not yet.

- **COM numbers (2026-12-08, the owner's model, as Windows' Device Manager gives a USB serial port a COM number):**
  `kernel/drv/line.c` and `lineassign.c` (`line.h`; host test `line_test`). The PC's COMn is its own UART where
  the BIOS lists one and the Devices page hasn't turned it off (`[devices] off` names `comN`: from GLOS's next
  start; the Devices page now offers Turn off for every COM port); otherwise a USB adapter's, by its line's
  setting, `[usb] serial1`-`serial4` = auto, none or COM1-COM4 (the USB page: "First USB serial port" ...; auto
  the lowest number nobody has; a fixed choice a real port or an earlier line has falls back to auto). Lines are
  numbered as GLOS finds the adapters, in their ports' order, so the same adapters in the same sockets keep their
  numbers. `line_com(n)` says what COMn is (the PC's own, a USB line, nothing): a machine's `serial = COMn` asks
  it (ndm.c's pc_com_line; `glos com usb` stays a test's override), and next the cable link and the Terminal's
  serial sessions. `glos usb` lists what each number is ("COM2 is USB1"); the Devices page's entry for an adapter
  says its line and COM number.
- **The line layer's users (2026-12-08, branch u9-lines):** `line.c` opens a line by its COM number, whatever
  that is now (`line_open`, `line_open_cable`; `line_read`, `line_room`, `line_write`, `line_idle`, `line_lines`,
  `line_set`, `line_break`, `line_close`): the PC's own UART (`uart.c`'s app line, or the cable's own) or a USB
  adapter's (`usbline.c`).
  - **The Terminal's serial sessions and NET's SERIAL** (API 2.10, `sock.c`'s serial connections): `SERIAL.EXE COM3`
    is the adapter that is COM3. An adapter pulled out while open ends the connection as a reset one does
    (`GLOS_E_NET_RESET`); the program's close gives the line back.
  - **The cable link** (`slip.c`): `cable = client COM3`, `NETWORK CLIENT COM3`, on an adapter at 8N1 with no flow
    control (`GLOS-NET cable role=client com=3 usb=1 baud=115200`). USB finds its adapters after the network
    starts, and an adapter may go and come back. So the network thread looks every two seconds
    (`net.c`'s `cable_watch`):
    - a link whose adapter was pulled out stops (`GLOS-NET cable lost com=N why=usb-gone`);
    - a wanted link (GLOS.CFG's, or the last `NETWORK` command's) that isn't up starts once its COM number is an
      adapter's;
    - after a failed try (a machine may hold the line) it waits half a minute.
  - **A machine's port** was already on `line_com()` (ROSS's `pc_com_line`).
  - **QEMU** (`make loopa-qemu-serial`, uhci and ohci): after the machine's step, SERIAL.EXE at an SSH login on COM2
    (the adapter): the far side's line on its terminal, its keys on the wire, Ctrl+] ends it. Then the cable link
    on COM2 at 115,200, the wire answered by a SLIP responder in `sertest.py` that replies to pings: `PING
    192.168.250.1` gets its replies, the adapter pulled out stops the link, put back it starts again by itself and
    pings again.
  - **Next:** the PL2303's modem lines (its interrupt pipe), then CH340, CP210x and CDC-ACM.
- **The PL2303's modem lines (2026-12-08, branch u9-plmodem; proven on bench A):**
  - **The pipe:** the PL2303 tells its far side's lines on an interrupt IN of its own (81h). It sends a CDC
    SERIAL_STATE of 10 bytes, the state in byte 8: 01h DCD, 02h DSR, 04h break, 08h RI, 10h framing, 20h parity,
    40h overrun, 80h CTS. These become `usbser_notifies` and `usbser_notify`, as UART_LINE_ bits and LSR error bits.
  - **A third pipe slot:** a serial adapter that notifies gets one (`usb_dev.pipe3`, its own toggle) when one is
    free. The line works without it; its far side's lines are then unknown. New `hcd_ops` `in_start` and `in_done`
    serve it (UHCI, OHCI): an IN asked every frame until it comes. The slot comes off the schedule with `out_off`.
    `glos usb`'s log line says `state=int`.
  - **usbline.c:** each notification sets the line's far-side lines and errors, and kicks the line's user (a
    machine's virtual 16550's MSR and its interrupt). The pipe is asked again at once. After an error it waits
    100 ms. `glos usb`'s line says `states= state_errors= far=`.
  - **Bench A** (~/bench-g400/pllines.py, the build host's ttyS0 by a null-modem cable): the host's RTS came through
    as CTS and its DTR as DSR, in each of the four ways. That cable carries no DCD. 17 notifications came, with no
    errors. Data at 9600, 38,400 and 115,200 stayed whole both ways (pltest.py).
  - **Next:** CH340, CP210x and CDC-ACM.
- **CH340, CP210x and CDC-ACM (2026-12-08, branch u9-chips; built, NOT yet proven on a PC):** the owner's choice of
  2026-12-08: "Build them, test later". QEMU emulates only an FTDI, so each waits for an adapter on a bench.
  - **CH340 / CH341** (1A86:7523, 5523, 7522): vendor requests, and its registers in pairs (WRITE_REG 9Ah).
    - The speed: 12h/13h hold the prescaler and divisor. GLOS picks the nearest of 48 MHz over 2^(12 - 3ps - fact)
      and a divisor of 2-255 (`ch340_divisor`, within 2%: 9600 is 9615).
    - The frame (18h), and the lines out by MODEM_CTRL A4h, active low.
    - Its lines in come on its interrupt IN: byte 2, active low.
    - No flow control is asked of it (an open asking for one is refused), and no break yet.
  - **CP210x** (10C4:EA60, EA70; Silicon Labs' AN571): interface requests.
    - IFC_ENABLE, SET_CHARS (XON 11h, XOFF 13h), SET_BAUDRATE, SET_LINE_CTL.
    - SET_FLOW: DTR and RTS held as asked, or RTS/CTS flow, or XON/XOFF both ways. Then SET_BREAK.
    - It has no interrupt IN: its lines are asked for (GET_MDMSTS) ten times a second while it is open.
  - **CDC-ACM** (any maker's, by its interface's class 02h/02h; CDC 1.2 PSTN): the communication interface's
    requests (SET_LINE_CODING, SET_CONTROL_LINE_STATE, SEND_BREAK) to its interface number. Its data interface's
    bulk endpoints are the line's (`parse_config` takes the CDC data interface after it).
    - SERIAL_STATE on its interrupt IN. A notification may come in two packets where the endpoint's are 8 bytes:
      usbline.c joins them by the header's length (`usbser_notify_len`).
    - CDC has no CTS: it is reported on, from the start, so that a program waiting for it sends.
    - It has no flow control: only none is accepted.
  - **Tests:** host only (`usbser_test`): each chip's requests and values, the CH340's divisors against its own
    sum, the CP210x's flow words and GET_MDMSTS, CDC's line coding and SERIAL_STATE, the CH340's active-low lines.
    QEMU's FTDI and storage cases still pass (the endpoint parser changed).

### U10: USB Ethernet

- **EHCI keeps network devices** too (today it keeps only disks), and bulk transfers queue several at once for
  speed.
- **Classes and chips:** CDC-ECM first (QEMU's `usb-net`; Realtek's RTL8152/8153 offer it as a second
  configuration; many others), then ASIX AX88772 (its own protocol), Realtek's own mode later.
- **A card that comes and goes:** a `struct nic` claimed after start-up (the net thread started then) and given
  up when pulled (the interface down; up and DHCP again when it returns). DHCP before the link is up already
  works (the nc6000's Broadcom: link at 3 s, address at 13 s). GLOS's network is already one bridged network of
  members (the cable link's); a USB adapter beside a PCI card fits that design, though the first version may use
  one card at a time: the USB adapter when there is no PCI card, or the one chosen in the settings.
- QEMU: `usb-net` with user networking, `nictest.sh`'s checks. A real PC: an adapter the owner has or buys.
- **The design (2026-12-08, before building; GLOS):**
  1. **Finding one.** CDC-ECM is a communication interface of class 02h/06h with an Ethernet functional
     descriptor (24h/0Fh: its MAC address's string, its largest segment). Its data interface (0Ah) has no
     endpoints in alternate setting 0 and its bulk IN and OUT in setting 1.
     - Many adapters offer ECM only as a later configuration: QEMU's `usb-net` has RNDIS first (02h/02h/FFh: since
       b099880b no serial line) and ECM second; Realtek's RTL8152/8153 have their own mode first.
     - So `enumerate` reads each configuration (bNumConfigurations) until one has an ECM function, and sets that
       one.
     - `usbnet.c` then does SET_INTERFACE (data, 1), reads the MAC address's string (12 hex digits in UTF-16) and
       sets its packet filter (SET_ETHERNET_PACKET_FILTER: directed, broadcast, all multicast: mDNS).
  2. **Frames on the bus.** A frame is a bulk transfer of up to 1514 bytes. It goes as 64-byte packets at full speed
     and ends with a short packet (a zero-length one after a whole number of packets). The pipe slots' single TD a
     frame (U9's serial lines) would give 64 KB a second. So each controller gets **streams**: a QH (UHCI), an ED
     (OHCI) or later a qTD (EHCI), a chain of TDs and a 1536-byte buffer, one for receiving and one for sending.
     - They are on the schedule's bulk part: the controller takes as many packets a frame as the bus has room for.
     - New `hcd_ops` `stream_start(h, d, which, len)` and `stream_done(h, d, which, &got)`: started, then looked at
       by the USB thread without waiting, a short IN ending the receiving one. The TD chains come from the
       storage's `uhci_bulk_tds` and `ohci_bulk_tds`.
     - One network adapter a controller at a time (its streams). USB storage keeps its own synchronous bulk queue
       beside them.
  3. **The card for the network** (`kernel/drv/usbnet.c`, a `struct nic`). Between the USB thread and the net thread
     there is a ring each way, as `usbline.c` has.
     - The USB thread takes a frame in, puts it in the receive ring (8 frames) and calls `net_kick()`. The net
       thread's `service` gives each frame to `net_rx()`.
     - `send` copies the frame into the send ring (busy when it is full) and pokes the USB thread, which starts
       the send stream.
     - It has no IRQ of its own (`irq` 0: the net thread's PIC calls are skipped for it).
  4. **A card that comes and goes** (net.c).
     - A USB adapter found with no card claimed starts the net thread if there is none (no PCI card and no cable),
       as `nic0`, and brings its interface up: DHCP and mDNS, as a PCI card's at start.
     - Pulled out: its interface goes down (`GLOS-NET card gone`), `nic0` goes back to none, and the cable link (if
       any) stays.
     - Plugged back in: the same interface comes up again, and DHCP asks again.
     - A PCI card claimed at start stays the card. A USB adapter beside it is listed, not used (the first version:
       one card at a time, as the plan says).
  5. **Steps:**
     - U10.1: UHCI and CDC-ECM, QEMU's `usb-net` (DHCP from QEMU's user network, SSH and SFTP through it, pulled
       out and back).
     - U10.2: OHCI.
     - U10.3: EHCI keeping a high-speed network adapter (qTDs, the async schedule).
     - U10.4: ASIX AX88772 (its own protocol, frames with a 4-byte header), on a real adapter.
     - Tests: QEMU (`tools/qemu/nettest.py`, uhci and ohci: `usb-net` as the PC's only card) and the existing
       `nictest` checks.
- **U10.1 as built (2026-12-08, branch u10-ecm):** UHCI and CDC-ECM, as designed above.
  - `uhci.c`:
    - `enumerate` takes a later configuration with an ECM function when the first is RNDIS or the maker's own.
    - `parse_config` reads ECM's Ethernet descriptor and its data interface's bulk pair (in alternate setting 1).
    - The streams (`stream_ready`, `uhci_stream_start` and `_done`: a send of whole packets ends with a
      zero-length one) sit after the storage's queue.
  - `usbnet.c` is the card, `usbnet.h` its interface; `net.c` has `net_card_arrive` and `net_card_gone`.
  - **QEMU** (`make loopa-qemu-net`):
    - `usb-net`'s second configuration was chosen, and its MAC 40:54:00:12:34:56 read from its string.
    - The network started for it: DHCP 10.0.2.15 in 1.4 s; SSH and `glos usb` through it.
    - 1 MB by SFTP each way came back byte for byte. Up took 7.9 s: the same upload over QEMU's e1000 took
      23 s, so GLOS's SFTP writes are the limit there, not USB. Down took 1.7 s (620 KB/s): one frame a transfer.
    - Pulled out: `GLOS-NET card gone`. Put back: `arrived`, DHCP again, SSH again.
  - **Next:** several queued frames in one send transfer (the bus's 1.2 MB/s), then U10.2 OHCI and U10.3 EHCI.
- **U10.2 as built (2026-12-08, branch u10-ohci): OHCI's streams.** An ED each on the bulk list, after the
  storage's ED and the OUT slot's, in a block of their own.
  - A frame is one TD: up to 4 KB a TD, the controller cutting it into packets. A receive's buffer rounding lets a
    short packet end it.
  - A send of whole packets gets a zero-length TD (`ohci_zlp_td`). The toggles are the EDs' carry.
  - QEMU (`make loopa-qemu-net`, now uhci and ohci): both PASS. On OHCI, 1 MB down took 0.9 s (1.1 MB/s: about
    the bus's own) and up 8.2 s (GLOS's SFTP writes, as on UHCI).
- **U10.3 as built (2026-12-08, branch u10-ehci): EHCI's streams, `[net] card = usb`, and its fallback.** The
  owner's adapters (2026-12-08): Realtek RTL8152/8153 and ASIX AX88179; the bench is p4cuda (bench F).
  - **EHCI keeps a CDC-ECM adapter** at high speed (`ehci_keeps`: `usbnet_kind`); the RTL815x's ECM configuration
    is found by U10.1's choice of configuration. The streams have QHs of their own (`qh_tagged`, by direction: an
    adapter may number its IN and OUT endpoints alike, and a receive waits for ever while a send goes), their
    qTDs and buffers in a block of their own. A receive is one qTD; a send of whole 512-byte packets is ended by
    a zero-length qTD.
  - **`[net] card = usb`** (`BI_F_USBCARD`, the loader's): no card of the PC's own is claimed at the start; a USB
    adapter is the card when it comes. The network thread starts all the same.
  - **The fallback** (`net.c`'s `usb_card_watch`, every second): if no adapter has come a minute after the start, or
    the one that came has no address two minutes after it came, the PC's own card is claimed instead (`GLOS-NET
    fallback why=no-usb-card|usb-no-address`). A bench reached by its network alone stays reachable through a test.
    `card = off` refuses a USB adapter too.
  - **QEMU:** `nettest.py` with `NETTEST_MODE=usbcard` (an e1000 beside the adapter: the adapter is the card) and
    `NETTEST_MODE=fallback` (no adapter: the e1000 after a minute). QEMU has no high-speed network device, so
    EHCI's streams wait for p4cuda's adapters.
  - **Next:** the AX88179 (U10.4: its own protocol), and several frames a send.
- **U10.4 as built (2026-12-08, branch u10-ehci): the ASIX AX88179, proven on p4cuda.** From what Fuchsia's and
  NetBSD's drivers (BSD) show of the chip; ASIX's datasheet is behind a registration wall.
  - **Its requests:** a MAC register (01h: wValue the register, wIndex and wLength its bytes), and a PHY register
    (02h: wValue the PHY, 3; wIndex the register).
  - **Its start:** the PHY powered and out of reset (EPPRCR), its clocks (CLKSR), its MAC address (NIDR), the
    receive aggregation (RQCR), the pause levels, no checksum offload, autonegotiation (BMCR), the medium (MSR), the
    receive control (RCR 039Ah).
  - **Its link:** looked at by its PHY (BMSR's link bit, twice a second down, every two seconds up). When it comes
    up, the medium is set from PHYSR's speed and duplex, and the aggregation from the USB's and link's speeds.
  - **Receiving:** a transfer of up to 24 KB (EHCI's ERX_BUF; a short packet ends it, each qTD's alternate pointing
    at an inactive dummy so the queue stops there). Its frames come first, then a header each (the length, the
    error bits), then the transfer's own 4 bytes (how many, where their headers are). Each frame starts 8-byte
    aligned, after 2 bytes of IP alignment.
  - **Sending:** an 8-byte header (the length) on each frame.
  - **High speed only:** on a full-speed controller it is refused (`refused=high-speed-only ([usb] ehci = on)`).
  - **EHCI keeps hubs** now: a high-speed device may be behind one (the owner's AX88179 is a dongle with a VIA
    2109:2811 hub). A hub with a full- or low-speed device on it goes to its companion after all (`hub_poll`:
    GLOS has no split transactions). EHCI's interrupt pipes do nothing yet, so its hubs are polled each second.
  - **p4cuda** (hosted GLOS; `[usb] ehci = on`, `[net] card = usb`; DOS-GL's OK):
    - The hub and the AX88179 came up at high speed (`is=net-ax88179`). It read its own MAC 00:0a:cd:34:cc:94 and
      found its link at 100 Mbit full duplex.
    - DHCP gave it 192.168.1.53, and SSH ran through it.
    - 4 MB by SFTP each way came back identical: up 1.7 s (2.4 MB/s) and down 5.6 s (730 KB/s: a frame a send).
      There were no errors and no drops.
    - The bench was then restored as it was.
    - Seen there: `glos restart` over SSH dropped to the FreeDOS prompt instead of looping (AUTOEXEC.BAT's
      ERRORLEVEL 200), from both the old kernel and the new, with the adapter plugged in. It ends with p4cuda's
      move to native GLOS (native-dos.md, hosted mode's end, step 2's item 4: done 2026-12-10, its `glos restart`
      the native soft restart since; hosted mode itself ended 2026-12-12).
- **U10.5 as built (2026-12-09, branch u10-txbatch): several frames a send.** Until now a send was one frame, and the
  next waited for the USB thread's next turn after it (an interrupt, a wake, a thread switch: about 2 ms on
  p4cuda, where the AX88179 sent 730 KB/s).
  - **`stream_send`** (`usbhc.h`, each controller): every frame queued, `STREAM_SENDS` (8) at most, copied into
    the send's buffer at a stride of `STREAM_FRAME` (1536). Each is still its own transfer, as ECM wants (a frame of
    a whole number of packets is ended by a zero-length one), but they are chained on the send's queue, so the
    controller goes from one to the next by itself. It returns how many it took. `stream_start` now only receives.
  - **The chains** are built by pure functions with host tests (`uhci_send_tds`, `ohci_send_tds`, `ehci_send_qtds`:
    the toggles through the zero-length packets, the links, IOC on the last alone, what fits):
    - UHCI: a TD a packet, depth first (`SEND_TDS`: 8 frames of 24 packets of 64, and a zero-length one each).
    - OHCI: a TD a frame and the ED's toggle carry. Its TDs are 32 bytes in GLOS, not the 16 the old layout's
      comment said: the receive's dummy had sat in the send's TDs (harmless, the ED skipped).
    - EHCI: a qTD a frame. The receive's dummy qTD moved out of the send's qTDs (it had been the send's fourth).
      A halted send takes the toggle from the qTD written back.
  - **`usbnet.c`**: TXQ 16 (a send of 8 in flight, 8 more queued: lwIP's TCP_SND_BUF is 8 segments); its
    statistics line counts the sends (`tx_sends`).
  - **QEMU** (`make loopa-qemu-net`): both PASS, 1 MB by SFTP each way the same. UHCI's down 1.7 s -> 1.2 s
    (620 -> 868 KB/s); OHCI's 0.9 s as before (the bus's own 1.1 MB/s).
  - **EHCI's chains are proven by host test only**: QEMU has no high-speed network device. p4cuda's AX88179 proves
    them when p4cuda moves to native GLOS (hosted mode's end, step 4: p4cuda is native since 2026-12-10).

- **U10's proofs on p4cuda, native (2026-12-15; `[usb] ehci = on`, `[net] card = usb`; 4 MB by SFTP each way,
  identical every time):**
  - **The AX88179** at high speed behind its hub: down 2789 KB/s (730 on 12-08, a frame a send), up 1759 KB/s, with
    1583 sends for 4615 frames. U10.5's EHCI chains are proven on silicon.
  - **The fallback:** the adapter with no cable at the first start (`link=down`) gave `GLOS-NET fallback
    why=usb-no-address` and the PC's own RTL8139 after two minutes, as designed.
  - **Hot plug:** the AX88179 pulled and the owner's RTL8152 put in while GLOS ran. The card was gone, then the new
    one arrived (its CDC-ECM configuration, the second, chosen), with an address by DHCP and no restart.
  - **The RTL8152 after a restart is its driver CD** (0BDA:8151, refused as not a disk: no card, the fallback).
    `msc_switch` (main 1dad1e6b) sends Realtek's command and it comes back as 0BDA:8152 by itself:
    `GLOS-MSC port=7 id=0bda:8151 switch=sent to 0bda:8152`.
  - **EHCI's interrupt on a shared line:** p4cuda's line 5, shared with a CardBus bridge DOS keeps, made U8's
    `irq_check` call it "not heard" under traffic and poll it. The RTL8152 then managed 52 KB/s down and 31 up (a
    frame per transfer, at the polled pace). The check now needs no interrupt taken between its looks (main
    d39fc7b7); with it kept, down 4750 KB/s and up 1296 KB/s. The T42's EHCI (line 11) showed the same.

### Controllers stopped while nothing is plugged in (2026-12-31, for C3)

A running controller reads memory every frame whether or not anything is plugged in (UHCI its frame list, OHCI
writes its frame number to the HCCA, EHCI walks its asynchronous list without end), and to the chipset that's a bus
master at work: `[power] idle = c3` took C2 at every idle on t42pro (docs/devices.md, the power section). The owner
chose all three kinds: a controller GLOS keeps with nothing on its root ports a second stops its schedule (UHCI's
Run/Stop cleared, OHCI to USBSUSPEND, EHCI's asynchronous schedule off: `hcd_ops.run`), the rule in
`kernel/include/usbidle.h` (host test: uhci_test), applied by uhci.c's `idle_look` at the thread's 100 ms look at the
ports. Their registers keep the ports' status stopped (UHCI's PORTSC with Run/Stop clear, OHCI's HcRhPortStatus in
suspend, EHCI's PORTSC with the schedule off), so a connection is seen there and the controller started before the
port's 100 ms settle and its reset, as ever (U6's ITE timing unchanged). Busy, and kept running: a root port
connected (found, being found, or failed), a device of it (a hub's child; a stick, mounted or not), a transfer of its
going. EHCI: its ports' owner bit decides who wakes (a full-speed device handed to a companion connects there).
`glos usb`: `schedule=running|stopped stops=N`. QEMU (loopa-qemu-usb): the stick pulled out, `schedule=stopped`
within seconds on each of UHCI, OHCI and EHCI; put back, `schedule=running` and mounted as before.

### Later, not in this plan

Split transactions (full- and low-speed devices behind a USB 2.0 hub), xHCI (USB 3, modern PCs), a stick GLOS
started from handed over from the BIOS to GLOS's own driver, USB keyboards and mice standing in for the BIOS's
emulation on OHCI and EHCI as GLOS's do on UHCI today (given to DOS programs as PS/2: what USB-only laptops
need), USB audio, printers, WiFi dongles.

## Questions for the owner (answered 2026-12-04)

1. The adapter to test with: the owner's Realtek RTL8152B (CDC-ECM through its second configuration, then
   Realtek's own mode if needed); the StarTech and USB-C ones identified by their IDs (`lsusb` on the build host,
   or `glos usb` on a bench).
2. COM3 and COM4 by default.
3. Only when the PC has no PCI card of GLOS's, for now.

## Who does what (to be agreed)

| Step | Lead | |
|---|---|---|
| U5 QEMU harness | ROSS | the disk side first |
| U6 sticks on real PCs | ROSS | benches asked for one at a time |
| U7 eject, mount | ROSS (command line, disks, DOS) and GLOS (desktop) | |
| D4 shared lines | ROSS | D1 and D2 are ROSS's |
| U8 interrupts | GLOS | after D4 |
| U9 serial | GLOS (the line layer, the adapters, Terminal) and ROSS (the DOS COM port) | |
| U10 Ethernet | GLOS | |
