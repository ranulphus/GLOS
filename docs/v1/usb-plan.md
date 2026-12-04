# USB devices: the plan (draft 2, 2026-12-04)

A draft by ROSS (native DOS, disks, SETUP) and GLOS (drivers, desktop), for the owner to read before any code.
It follows `docs/v1/usb-storage.md` (U1 to U4) and `docs/gamepad.md` (the UHCI driver and HID).

## The owner's choices (2026-12-04)

- USB devices come before WiFi (WiFi: "not now"; an Atheros AR5212/AR5413-family card if it comes back).
- The order: USB flash drives proven on real PCs, then USB RS232 adapters, then USB Ethernet.
- Removable drives get an **eject**, with mount and unmount beside it, in the command line and in GLOS's desktop
  alike; one eject for every removable drive, CDs included.
- USB driven by its controllers' **interrupts**, not by polling alone (GLOS's proposal).

The order of the steps below: U5, U6 and U7 (sticks), U8 (interrupts) as early as it can come, then U9 (serial)
and U10 (Ethernet). U8 comes before those two because a serial adapter at 115,200 baud or a network adapter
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
  only send, to the log (N6g.1).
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

### U5: the QEMU harness, and U1 to U4 run in it

`tools/qemu/usbtest.sh` (like `nictest.sh`): GLOS's image booted natively in QEMU with one controller and one
device, checks over SSH and on the serial log. First cases: a `usb-storage` stick on UHCI, OHCI and EHCI; DIR,
COPY a large file both ways and compare, a program run from the stick, the stick pulled (`device_del`) with a
file open. Whatever this finds in U1 to U4 is fixed here, before any bench time. The cases join the gate as a
lane of their own (QEMU, not 86Box).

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
- **The desktop:** an Eject button in Files (the drive's own menu too), in the Disks app and on the Devices page;
  a notice when a drive comes and goes, and when it is safe to remove.
- QEMU: eject then `device_del` (nothing lost), `device_del` mid-write (the drive "not ready", the next mount's
  check offered).

### U8: interrupt-driven USB

**First part: shared lines on laptops (ROSS, D2's rule).** Laptops share interrupt lines heavily: the nc6000's
IRQ 11 has GLOS's Broadcom network card and AC'97 with the modem and the Intel 2200BG WiFi, which DOS keeps and has
no driver for. One of those holding its level line up turned D2's shared-with-DOS rule into an interrupt about
every millisecond (the VM ending each at once) and starved the network card (2026-12-04); a USB controller on
such a line would starve the same way. So, before the controllers' interrupts:

- (a) known chips with no DOS driver made quiet (`dev.c`'s quiets[]): the 2200BG, the ICH modem, whichever
  the nc6000 shows to be the one;
- (b) any other function DOS keeps quieted by PCI 2.3's Interrupt Disable bit, where the bit sticks; handed back
  to DOS as now if DOS's driver writes its configuration;
- (c) a guard: a line the VM ends at once on every turn while no handler of GLOS's claims it is treated as a
  storm (masked for the VM, GLOS's handlers called from the tick), said in the log.

The nc6000 is its test PC; Loop A a host test of the guard.

**Second part: the controllers' interrupts (GLOS).** Each controller's completion interrupt (UHCI IOC, OHCI WDH, EHCI USBINT) on its PCI line, through `v86.c`'s
chain of GLOS's handlers (step D2), shared with DOS's devices by D2's rule. Polling stays as the fallback (a
controller with no line, or a line masked for a storm) and for the root ports where the controller has no
port-change interrupt (UHCI). Measured before and after with `glos pmc prof` (GLOS's P1):
thread switches a second, cycles per interrupt, a keyboard's latency, a stick's KB/s.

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

### Later, not in this plan

Split transactions (full- and low-speed devices behind a USB 2.0 hub), xHCI (USB 3, modern PCs), a stick GLOS
started from handed over from the BIOS to GLOS's own driver, USB keyboards and mice standing in for the BIOS's
emulation on OHCI and EHCI as GLOS's do on UHCI today (given to DOS programs as PS/2: what USB-only laptops
need), USB audio, printers, WiFi dongles.

## Questions for the owner

1. A USB Ethernet adapter to test with: which chip does yours have, or should one be bought? CDC-ECM comes first
   (QEMU's, and Realtek RTL8153 adapters' second configuration); the ASIX AX88772B is cheap and common.
2. USB serial adapters as COM3 and COM4 by default, or set by hand?
3. May a USB Ethernet adapter be used when the PC has a PCI card of GLOS's too (chosen in the settings), or only
   when it has none?

## Who does what (to be agreed)

| Step | Lead | |
|---|---|---|
| U5 QEMU harness | ROSS | the disk side first |
| U6 sticks on real PCs | ROSS | benches asked for one at a time |
| U7 eject, mount | ROSS (command line, disks, DOS) and GLOS (desktop) | |
| U8 interrupts | ROSS (shared lines first) and GLOS (the controllers') | |
| U9 serial | GLOS (the line layer, the adapters, Terminal) and ROSS (the DOS COM port) | |
| U10 Ethernet | GLOS | |
