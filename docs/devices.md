# GLOS's devices: who keeps each one, and shared interrupt lines

Design note, 2026-10-26, after the first bench PC (an IBM PC 300PL: Pentium II, 440BX) refused its network card.
That card's PCI interrupt line, IRQ 11, was shared with the chipset's USB controller, and GLOS refused any card on
a shared line (supervisor.md §10).

## Why sharing is harder for GLOS than for Windows

PCI interrupt lines are meant to be shared. Windows 98 and Linux own a driver for every device on a line. When
the line fires, each driver reads its own device's status and claims the interrupt if it was its own.

GLOS shares the machine with DOS. It drives a few devices itself (a network card, the Matrox engine, the SB16
mixer). The rest are DOS's, run by DOS's drivers in the V86 machine, which GLOS can't ask "was it yours?". Worse,
PCI interrupts are level-triggered. A device that asserts its line while nothing services it holds the line high
for ever. Windows never meets that case; GLOS must.

GLOS also doesn't want to own everything. DOS's compatibility rests on programs reaching hardware themselves (the
Sound Blaster, timers, joysticks), on DOS drivers the user installs, and on direct-mode sessions.

## Three keepers

Every device has one keeper (`pci_dev.keeper`; for ISA PnP devices too, later):

| Keeper | What it means | Its interrupts |
|---|---|---|
| **GLOS** | One of GLOS's own drivers serves it (network cards, display, SB16). | GLOS's driver. Its PCI function reads as absent to DOS (as now). |
| **quiet** | Nobody drives it: GLOS turned its interrupts off at boot. Example: a USB controller with no DOS USB driver. | Off. Still visible to DOS, so a DOS driver can find it and take it back. |
| **DOS** | Left as the BIOS set it up, for DOS's drivers and programs. | DOS's, through the virtual PIC. |

The drivers that make a device "quiet" are a few lines per device class. They are not drivers: they only know how
to switch a device's interrupts off, and (from D2) whether it is asserting.

## The steps

- **D1 (2026-10-26).** Quiet drivers at boot, and a line rule.
  - Quiet drivers run at boot, before GLOS's own drivers probe.
  - GLOS may take a PCI line if every other function on it is GLOS's (with its interrupts unused) or quiet.
    Functions whose interrupt pin is 0 use no line, whatever their line register says.
  - If a DOS program later writes the configuration space of a quiet device (GLOS traps CF8h-CFFh), GLOS logs it
    (`GLOS-DEV given-back`) and the device's keeper becomes DOS. Before D2, a line GLOS shares with it is then
    at risk, and the log says so.
  - First quiet driver: **UHCI USB.** On Intel's (PIIX3/4, ICH), clear `USBPIRQDEN` (legacy support register, config
    C0h, bit 13). The controller then never drives its PCI line, while the BIOS's USB-keyboard emulation (SMI)
    goes on. On other makers' UHCI, interrupts are switched off (`USBINTR`) only while the controller isn't
    running; otherwise it stays DOS's.
  - Second: **OHCI USB** (2026-11-14, for the Pentium III bench: the ALi board's OHCI shares IRQ 9 with the
    network card). Its registers are in memory (BAR 0).
    - With `HcControl`'s InterruptRouting set, its interrupts are SMIs for the BIOS's keyboard emulation and never
      reach the PCI line: it is quiet as it is, and nothing is written (`how=smi`).
    - Otherwise every interrupt is disabled (`HcInterruptDisable`, the master bit with the rest: `how=intr`),
      unless the controller is operational with its master interrupt enable set. Then somebody drives it, and
      it stays DOS's (`why=driven`).
    - A controller whose memory isn't decoded can't interrupt (`how=off`).
- **D2.** Chained handlers and pass-through.
  - Each GLOS driver on a line answers "was it mine?" from its device's status register.
  - What none of them claims goes on to DOS's handler for that IRQ, through the virtual PIC.
  - A storm guard covers a line that keeps firing with nothing claiming it: GLOS logs it, masks the line and gives
    the GLOS drivers on it a polled fallback.
  - With D2, GLOS can share a line with a device a DOS driver uses (a PCI sound card's DOS TSR, say).
- **D3.** ISA PnP, as UNISOUND does for sound cards.
  - A second bus beside PCI: GLOS isolates the cards and reads their resources.
  - It assigns I/O, IRQ and DMA, respecting `BLASTER` and GLOS.CFG's `[sound]`, then activates the logical
    devices.
  - It sets the common chips' Sound Blaster mode and mixer: Crystal CS4232/4236/4237, OPTi 82C93x, ESS
    ES1868/1869, Yamaha OPL3-SAx, Analog Devices AD1816, and Creative's SB16/AWE PnP.
  - Each card is then the SB16 mixer's (keeper GLOS) or DOS's.
- **D4 (2026-12-04, the owner: "other operating systems don't crash or lose devices just because something else
  decides to share their IRQ").** Shared lines system-wide: a report of every line (`glos irq`), every GLOS
  handler saying whether it was its device, devices nobody drives made quiet (PCI 2.3's Interrupt Disable where
  no quiet driver knows the chip), a guard for a line nobody services (D2's pass-through, the VM ending each at
  once: the nc6000's IRQ 11 at a thousand a second), no driver holding a shared line masked, edge or level as the
  ELCR says. Plan: `docs/v1/usb-plan.md`, step D4.
- **Later.** Full GLOS drivers, a class at a time, where GLOS gains something: USB keyboard, mouse and storage
  (OHCI, UHCI, EHCI), IDE, PCI sound. The first is under way: **UHCI** (docs/gamepad.md J2, D74), after which a
  UHCI's keeper is GLOS (its quiet driver only holds it until GLOS.CFG is read). More quiet drivers as bench PCs need them: AC'97, HDA, bus-master IDE,
  SMBus.

## What each step logs

- `GLOS-DEV quiet 00:02.2 id=8086:7112 class=uhci irq=11 how=pirq`: a device made quiet, and how.
- `GLOS-DEV keep 00:02.2 id=8086:7112 class=uhci irq=11 why=running`: a device that couldn't be made quiet stays
  DOS's.
- `GLOS-DEV given-back 00:02.2 id=8086:7112 to=dos`: DOS wrote a quiet device's configuration.
- The card's own lines are as before (`GLOS-PCI claim=`, `GLOS-NET card=`): the `GLOS-DEV quiet` lines before them
  say which functions share its line.
- The refusal stays, with the function in the way: `GLOS-NET refuse card=... reason=shared-irq irq=11
  with=00:02.2`.

## D1 on the bench (2026-10-26)

The IBM PC 300PL, under MS-DOS 7.1 with GLOS in agent mode:

    GLOS-DEV quiet 00:02.2 id=8086:7112 class=uhci irq=11 how=pirq
    GLOS-PCI claim=00:03.0 id=8086:1229 irq=11
    GLOS-NET card=i8255x base=7c60 irq=11 mac=00:06:29:26:d0:1b
    GLOS-NET dhcp ip=192.168.1.33 gw=192.168.1.1 mask=255.255.255.0 ticks=1052

`tests/host/dev_test.c` checks the rule and the UHCI and OHCI drivers against made-up functions, ports and
registers (in `make host-test`). `glos pci` (`PCI` in the shell) lists every function with its line and its keeper, and
`glos pci BUS:DEV.FN` prints one function's configuration space: what a PC's log doesn't say about a card GLOS
has no driver for. Loop A's 86Box machines don't share these lines, so there the ssh suite only shows nothing broke.

## UHCI's keeper becomes GLOS (docs/gamepad.md J2, 2026-11-05)

Once GLOS.CFG is read (`[usb] enabled`, on by default), `kernel/drv/uhci.c` takes each UHCI: its legacy support
register cleared (no SMI, no PCI line), the controller stopped, reset, and run with GLOS's own schedule, which GLOS
polled until U8 (below: since 2026-12-07 its interrupt is on, its handler chained on the line); `pci_claim` and
`vdev_hide` then hide it from DOS. bench-g400:

    GLOS-DEV quiet 00:02.2 id=8086:7112 class=uhci irq=11 how=pirq
    GLOS-PCI claim=00:02.2 id=8086:7112 irq=11
    GLOS-USB uhci 00:02.2 io=ff00 ports=2 legsup=0000

A UHCI whose BIOS is emulating a USB keyboard on it (the legacy register's SMI enable) is taken too: GLOS's own USB
keyboard and mouse drivers (J4) stand in for the emulation while GLOS runs. At `glos exit` the register is put back
as found; whether a BIOS's emulation then picks up again is still to be seen on a PC that has it on (bench-g400's
BIOS doesn't use USB).

## USB's interrupts (U8, 2026-12-07)

GLOS's USB controllers polled what they had queued until U8: the "usb" thread looked at its pipes every 2 ms
while a keyboard, a mouse, a pad or a hub was plugged in (500 thread switches a second), and a transfer's thread
looked at its TDs every tick. Now each controller's completion interrupt is on: UHCI's IOC and short packet (and
its legacy register's routing to the line), OHCI's done queue (WDH; the TD waited for has DI 0) and unrecoverable
error, EHCI's USBINT, USBERRINT and host system error. Once every controller is taken (`irq_start`), the line is
taken by `dev.c`'s rule as a network card's is (a DOS device on it made quiet, or given the line's interrupts too)
and `usb_irq` joins v86.c's chain there (step D2): it clears each controller's causes, says which interrupts were
USB's (`vm_irq_mine`) and wakes the waiters. A pipe's report wakes the thread; a transfer's waiter wakes at its
last TD. Every wait still ends after 4 ticks at most, for what doesn't interrupt (an EHCI transfer that comes in
short before its last qTD), and the root ports are still looked at every 100 ms (UHCI has no interrupt for them).

Polled as before: a controller with no line (0, or above 15); one on a line whose handler is the kernel's own
rather than the chain (2 the cascade, 8 the clock's: `vm_claim_irq` refuses them); every controller with `[usb]
irq = off` (the Control Panel's "USB interrupts"). Lines 1 and 12 are shared with the keyboard controller: a claim
there puts its handler first in the chain (main 8f38a8bc). 86Box's bf6 has its UHCI on IRQ 12, the PS/2 mouse's. And one whose interrupt never comes: its causes still set at three looks of the 100 ms scan
(`irq_check`: the line masked by a storm's guard, or routed nowhere) is polled from then on, its interrupts off so
that it doesn't hold a line others share.

    GLOS-USB irq=11 hc=uhci
    GLOS-USB irq=polled hc=uhci line=12 why=kernel-line
    GLOS-USB irq=off hc=ohci line=11 why=not-heard irqs=0

`glos usb` gives each controller's line and its interrupts so far (`irq=11 irqs=183`), or `irq=polled`. Loop A's
proof is QEMU's (`make loopa-qemu-usb`, U5: UHCI, OHCI and EHCI each with a stick, read, copied to and from, pulled
out and put back; `USBTEST_IRQ=off` runs it polled); 86Box has no USB devices, so its bf6's UHCI, on IRQ 12 beside
the PS/2 mouse, shows only that the mouse is still heard (the input and ndos suites).

## PCI sound cards and the line rule (phase H, 2026-11-24)

GLOS's PCI sound drivers (`cmi8738.c`, `es1371.c`, `ich97.c`, `via686.c`) are found late, by the mixer, after the
network card and the USB controllers have their lines. They took their interrupt line without asking until
2026-11-24. A line has one handler (`vm_claim_irq` sets it), so on a PC whose sound card shares the network
card's line the sound driver would have taken the network's interrupts away. No bench has that sharing: bench
G's VIA sound shares IRQ 12 with a UHCI that is quiet, bench B's CMI8738 has IRQ 10 to itself.

- **Now:** each of them asks first (`mixer_pci_line`, which is `dev_take_line`): with another function on the
  line that isn't quiet, the sound card is refused (`GLOS-CMI refused shared-irq irq=11 with=00:0b.0`, and
  `shared-irq:...` in Devices), and the line stays the other device's. Once found whole, the card is GLOS's
  (`pci_claim`: DOS no longer finds it on the PCI bus while GLOS runs).

## Step D2, its first half: GLOS's own drivers on one line (2026-11-24)

Reading the rule again for the sound drivers showed that it was too strict for them as it stood: a USB
controller of GLOS's own counted as in the way, though GLOS polls it and it uses no line, and sound chips often
share a line with one. So the first half of D2 was built the same morning:

- **A chain of handlers** (`vm_claim_irq`, kernel/vm/v86.c): a second driver's claim of a line adds its handler
  to the first's; each is called at every interrupt of the line and looks at its own device (the sound
  drivers read their status registers; the network's wakes its thread, which finds nothing if the card had
  nothing). Four at most. With one driver on a line its handler is the line's, as before:
  `GLOS-DEV line irq=11 drivers=2` is said when a chain is made.
- **The rule:** another function of GLOS's own on the line is not in the way (`dev_take_line`).
- **Quiet drivers for EHCI controllers and Intel's SMBus controllers** (2026-11-24: bench B's CMI8738 was refused
  for a NEC EHCI on its line, bench F's CT5880 for the ICH6's SMBus): quiet while none of their interrupt enables
  is set (the SMBus's routed to SMI counts as quiet too).
- **Quiet drivers for the sound chips GLOS drives** (CMI8738, ES1371 family, Intel ICH AC'97, VIA AC'97): a
  network card that shares its line with one takes the line if no channel of the chip runs with its
  interrupt enabled (`how=no-intr`, or `how=intr` when an enable had been left on and was cleared); a chip
  that plays by interrupt is a DOS driver's and stays in the way (`why=driven`). The mixer's driver then
  joins the network's on the line.
- **A quiet driver for NVIDIA display cards** (2026-11-26: bench G's TNT2 Pro, in the G550's place, on the Rhine's
  IRQ 11; GLOS 11-24 refused the Rhine): RIVA 128 to GeForce 6 (vendor 10DE, and 12D2 for SGS-Thomson's RIVA
  128s) are quiet while their master control's interrupt enable (`PMC_INTR_EN_0`, 140h in BAR 0) is 0, as a BIOS
  and DOS's VGA and VESA use leave it (`how=no-intr`); nothing is written. Enabled, the card is a driver's
  (`why=driven`). The Matrox cards' was the same since 2026-11-23 (`mga`, IEN at 1E1Ch).
- The second half followed on 2026-11-25 (below).
- **Tests:**
  - host: `dev_test` (the rule; each sound chip's quiet driver idle, with an enable left on, driven, and with
    its I/O not decoded);
  - Loop A: no 86Box board shares a line by itself, so `/SHAREIRQ` (a test's switch on the loader's command line;
    `GLOS.EXE`'s when this was written) leads the first
    sound card's interrupt to the network card's line through the PIIX's routing registers. The audio suite's
    `es1371-share` case then runs whole, over SSH, with both drivers on IRQ 11: `GLOS-PCI shareirq irq=11
    was=12`, `GLOS-DEV quiet ... class=es1371 irq=11 how=no-intr`, `GLOS-DEV line irq=11 drivers=2`, every
    check as without sharing, no watchdog kick.
  - A real PC with a network card and a sound chip on one line has not been tried: none of the benches has
    that.

## Step D2, its second half: a line shared with a DOS driver's device (2026-11-25)

The owner's choice after phase H's tier 2: OPTi first, then this.

- **The rule:** a function on the line that is DOS's and can't be made quiet no longer stands in the way.
  `dev_take_line` says it shares the line (`GLOS-DEV shares ... keeper=dos`), and the line is marked a DOS
  device's (`vm_line_dos`, `GLOS-DEV line irq=N dos=1`). A quiet device that DOS takes back (its configuration
  written: `GLOS-DEV given-back`) marks its line so too.
- **Every interrupt to both** (`kernel/vm/v86.c`, `chained`): GLOS's handlers on the line, then the VM, through
  the virtual PIC, as PCI drivers on a shared line take them (each looks at its own device). The "was it mine?"
  of the first plan was not built: GLOS's network drivers do their card's work on their thread, not in the
  handler, and DOS's drivers for PCI devices look at their own status anyway. The line stays masked until both
  have done: GLOS's handlers have returned (a driver that masks its line while its thread works keeps it so), and
  the VM's program has ended it on the virtual PIC (in flight until then). A VM that has the line masked on its
  PIC (no handler of DOS's) is not given it.
- **Two guards** (`vm_lines_tick`, on the tick): a storm (20,000 interrupts in about a second) masks the line for
  good (`GLOS-WARN irq-storm`), and GLOS's handlers on it are called from the tick instead; while the VM holds the
  line in flight for 64 ticks (its interrupts off, a program stopped), GLOS's handlers are called from the tick
  too.
- **Tests:** host, `dev_test` (every case that was "in the way" now shares the line, `vm_line_dos` told). Loop A,
  the audio suite's `sharedos` case: 86Box's CMI8738 left to DOS (`[devices] off`), `/SHAREIRQ` leading
  its line to the network card's, and `SHAREDOS` (`tests/dos/sharedos.c`) playing silence on it by bus master with
  its interrupt at each half for five seconds, over SSH: its PCI BIOS write gives the card back, its handler gets
  all its interrupts (429 of 431) and is passed two of the network card's, which it ends, and the SSH session on
  the same line goes on. The storm guard has no test of its own yet: no emulated device can be made to hold a
  line up.

## Step D4, its first part: lines nobody serves (2026-12-05)

The owner, 2026-12-04: "Other operating systems don't crash or lose devices just because something else decides
to share their IRQ." The nc6000 that night: IRQ 11 shared by GLOS's network card and AC'97 with the modem and the
Intel 2200BG WiFi card, which DOS keeps and has no driver for. One of those held the line up; D2 passed each
interrupt to the VM, whose BIOS handler ended it at once, about a thousand a second, under the storm guard's
20,000; the network card on the line received at 1 KB/s.

What D2 missed, and what is now done (`kernel/vm/v86.c`, `kernel/drv/dev.c`):

- **A line DOS ends while it stays up.** On a level-triggered line (the chipset's ELCR says which, 4D0h-4D1h; a PC
  with none has edge lines only and nothing changes), GLOS reads the real PIC's request register when DOS's EOI
  ends a passed interrupt. Still up, and the next interrupt claimed by no driver of GLOS's: one more of a row.
  (A DOS driver ends its own device's interrupt before its EOI, so its line is down by then; a driver of GLOS's
  holding the line masked for its thread's work is not counted.) 500 in a row over a second or more is a device
  nobody serves: `GLOS-WARN irq-nobody`.
- **The device found and quieted.** Each function of DOS's on the line, those whose PCI 2.3 status says they
  assert first: PCI 2.3's Interrupt Disable set and the line looked at. The one whose silence brings the line
  down stays quiet (`GLOS-DEV quiet ... how=intx why=nobody`); the rest are put back at once. A DOS program's
  configuration write gives it back to DOS, its Interrupt Disable cleared after the write.
- **None could be quieted** (a chip without Interrupt Disable): the line is masked for DOS, as Linux disables a
  line nobody cared for, and GLOS's drivers on it are called from the tick (`not quieted: masked for DOS`).
- **A line DOS keeps masked.** Before, an interrupt on a line DOS had masked was not passed and the line was not
  masked either: a device holding it up fired without end until the storm guard masked it for good, DOS's
  devices on it lost. Now such a line is *held*: masked until DOS opens it again, GLOS's drivers on it called
  from the tick. Held a second with the line up all along, the device is looked for and quieted as above
  (`GLOS-WARN irq-held`). 86Box's BIOS masks a line at its first unexpected interrupt: this is that case.
- **A storm** (the old guard) tries to quiet the device first, before masking the line.
- The Intel 2200BG/2915ABG's quiet driver (GLOS's diagnostic of that night): its interrupts masked at the chip,
  bus mastering off, Interrupt Disable set, when GLOS takes a line it shares.

Tests (`loopa-audio`): `share_stuck_case` with 86Box's CMI8738 DOS's on the network card's line (`/SHAREIRQ`,
natively now too), SHAREDOS STUCK leaving it playing with nobody serving it: `bios` (86Box's BIOS masks the line:
held, the network at full speed) and `eoi` (a resident handler ending each interrupt a tenth of a millisecond
later, as the nc6000's BIOS did: irq-nobody within a second, masked for DOS, the network at full speed). 2 MB up
and back by SFTP in 5 seconds in both. Without D4 (main's kernel) both end in the storm guard within 90 ms, the
line masked for good (DOS's devices on it lost; the network polled). `share_dos_case` (a DOS driver serving its
own card on the line) unchanged, and with an early EOI (SHAREDOS EARLY: the EOI before the card is answered, as
some packet drivers do) nothing is counted: a line served goes down between its interrupts, and the tick samples
it while a row is being counted (any sample down ends the row), where a line nobody serves never goes down.

Still to do in D4: `glos irq` (each line's devices, keepers and counts), every GLOS handler saying "mine"
(`vm_irq_mine`) and the network drivers' own interrupt off and on (`net.c`), the sound drivers' (GLOS's), the
nc6000 and the T42 on real silicon.

- **A resident DOS driver keeps its line** (2026-12-05). A session's end put DOS's PIC mask back as the session
  found it, closing the line a resident driver loaded in it had opened (`kernel/vm/session.c`). Now a line whose
  vector a resident program still hooks keeps its mask bit as the session left it (the cascade with a slave
  line), by the vectors' own rule; the rest are put back as before, undoing a game that masked lines and left
  (`GLOS-SESSION irq-kept`). `share_resident_case`: SHAREDOS RESIDENT's handler goes on serving its card after the
  session's end (8 lines in 8 seconds; none before, the line held).
- **The keyboard controller's lines and the kernel's own** (2026-12-07, found by GLOS's U8: 86Box's bf6 has its UHCI
  on IRQ 12, bench G its VIA sound and a UHCI). `vkbc_irq` sits on IRQ 1 and 12 straight, not through the chain,
  and a driver's `vm_claim_irq` of either replaced it: the keyboard or the PS/2 mouse lost. Now such a claim puts
  the keyboard controller's handler in the chain first (`kbc_chained`: the interrupt GLOS's when it took the chip's
  bytes, not passed to DOS's handler on a line a DOS device shares as well), and giving the line back gives it
  back to `vkbc_irq`. A claim of 0, 2 or 8 (the timer, the cascade, the RTC's `rtc_irq`) is refused with
  `GLOS-WARN irq=N is the kernel's own`: the driver polls.

## Step D4, its second part: GLOS's network drivers on a shared line (2026-12-05)

- **Each says whether it was its card**, and holds no shared line masked. RTL8139, VIA Rhine, DEC tulip, AMD PCnet
  and Intel e100 gain `irq_off` and `irq_on` (e1000, igb and RTL8169 had them): their interrupts off at the card in
  the IRQ handler and on again after the net thread's service, where `net.c` used to mask the line at the PIC until
  then. `irq_off` says whether the card was asking (a source it had enabled, as it was at entry, set: once its
  interrupts are off its status bits wait for the service, and another device's interrupts on the line must not
  find them again). Asking: `vm_irq_mine` (not the VM's) and the net thread woken. Not asking: its interrupts on
  again at once, the thread not woken (a device of DOS's holding the line up woke it a thousand times a second, and
  it never let go: the scheduler's watch panicked). The NE2000 keeps the PIC mask: every write of its command
  register carries the remote DMA's bits, so changing its register page in an interrupt could restart or abort a
  transfer under way.
- **`glos irq`**: each line taken since the start, edge or level, whose (glos, dos, glos+dos), its interrupts, how
  many GLOS's drivers claimed and how many went to DOS, its state (ok, held, storm, masked), its PCI functions and
  their keepers.
- Tests: `share_stuck_case` and `share_dos_case` with 86Box's RTL8139 and PCnet as well as the NE2000 (the stuck
  device four times on each: no panic), `glos irq` checked there; `tools/qemu/nictest.sh` for tulip, e100 (82557B,
  82559ER), RTL8139, PCnet, NE2000 and e1000 in QEMU (it waits for the host key a new image makes at its first start
  now). The Rhine on the P3, when it is free.


## Temperatures: `glos temp` (CPU power management's first step, 2026-12-13)

The owner's order for power management (docs/v1-route.md) starts with measuring: `glos temp` reads the CPU's and
the board's temperature sensors when asked (no thread polls them), a line a sensor, each saying where its figure
came from; `none (...)` and why when there is nothing to read. `glos stat`'s `temp` has the cheap ones (the CPU's,
a Super-I/O monitor's: no SMBus transfers, which take milliseconds a byte). Found once as GLOS starts
(`kernel/drv/hwmon.c`), logged as `GLOS-HWMON ...` lines ending `GLOS-HWMON found=...` (or `none`); the chips'
registers and what they mean are `kernel/drv/hwmchip.c`'s, tested on the host with the data sheets' values
(`tests/host/hwmon_test.c`). A monitor chip found is a device of its own in the Devices page (`kind=system
driver=hwmon`, its temperatures under it); `[devices] off = hwmon` leaves the board's monitors alone, nothing looked
for, and a chip's own name there that chip.

In order of safety:

1. **The CPU's own, no probing.** Intel: MSR 19Ch (IA32_THERM_STATUS), only where CPUID 1's EDX bit 22 says the
   CPU has it, and through `try_rdmsr` (a #GP is a failed read). With a digital readout (CPUID 06h EAX bit 0: a
   Core Duo, Core 2 and later) its degrees below TjMax: TjMax from MSR 1A2h on the Core i's and later, else 100 C
   by the model (Intel's for the Core Duo and the Core 2's mobile parts; a Core 2 desktop part's may be 85 or 90,
   and the line says "assumed"). Without one (a Pentium 4, a Pentium M: their diodes are for a board's sensor) the
   thermal monitor's state alone, bits 0 and 1 (`ok`, `hot now`, `was hot`), and TM1's enable from MSR 1A0h. AMD's
   family 0Fh, revisions F and G (BKDG 32559; the revision guide 33610 for which models): the northbridge's
   function 3 (00:18.3, 1022:1103), F3xE4's CurTmp (revision F bits 23:16, G bits 23:14 in quarters), 49 below
   zero at 0, and Tcontrol (minus TjOffset * 2) where it differs. A dual core's two sensors by its select bits (bit
   2: 1 is CPU0's on these revisions; bit 6 sensor 0), written a byte at a time and put back: the register's bit
   31 trips the CPU off if a 1 is written there. Revisions before F have no CurTmp in their BKDG (26094): none.
   Pentium IIs and IIIs, K6s and K7s have nothing software can read.
2. **The board's monitor over the SMBus.** The host of an Intel PIIX4 (function 3), an ICH (class 0C05h) or a VIA
   VT82C596/686/8231/8233/8235/8237, only if the BIOS left it on. Byte reads alone ("read byte data"), at 2Ch-2Fh
   and 4Ch-4Dh, and at a Winbond's LM75-like sub-addresses once its register 4Ah has named them: no quick
   commands, nothing written to a device. Each address's first read is register 00h (an index with bits 7:5
   clear), and nobody answering ends it there. A chip is told by its maker's and its chip's ID registers before
   anything else is read; one that matches nothing known is logged and left alone. An ICH's INUSE_STS semaphore is
   taken for each batch; a host found busy is left to whoever has it; two time-outs and it is never used again.
   Known: Winbond W83781D, W83782D, W83783S, W83627HF; Asus AS99127F; National LM78/LM79, LM85, LM87, LM90, LM86,
   LM89/LM99; Analog Devices ADM9240, ADM1027/ADT746x, ADM1032, ADT7461; Dallas DS1780; SMSC EMC6D10x; Genesys
   GL518SM. LM75s alone have no ID registers: not read.
3. **A Super-I/O's monitor**, only where the south bridge is known to send 2Eh and 4Eh to the LPC bus: an ICH's
   LPC_EN says so (bits 12 and 13; E6h up to the ICH5, 82h from the ICH6), VIA's LPC bridges send there what
   nothing of theirs claims. Elsewhere (PIIX4 and ISA boards) those ports could be anything's (the PIC's aliases on
   a 486), and nothing is written; nor on a laptop's mobile ICH (the T42's and the nc6000's ICH4-M): its
   temperatures are its embedded controller's, and 4Eh is the range Intel gives a microcontroller. The key goes to the index port (Winbond 87h 87h; ITE 87h 01h 55h 55h, or AAh last
   at 4Eh), then IDs 20h and 21h are read; a chip not known gets AAh (Winbond's and SMSC's way out, an index to
   the rest) and nothing more. A known one: its monitor's logical device selected (07h, set back after), its
   activation (30h) and base (60h, 61h) read, and out. A monitor the BIOS left off stays off. Its vendor ID through
   base+5 and base+6 before anything else; a Winbond's banks 1 and 2 chosen for a moment (4Eh) and set back. No
   blind ISA probing: the classic 290h is read only where a Super-I/O's configuration says the monitor is there.
   Known: Winbond W83627HF, THF, EHF/EHG, DHG, DHG-P, W83637HF, W83687THF, W83697HF, W83667HG; ITE IT8705F,
   IT8712F, IT8716F, IT8718F, IT8720F, IT8721F, IT8726F, IT8728F.

Loop A has nothing to read (`temp_case` in the ssh suite, `SSH_ONLY=temp`): 86Box's bf6 has the PIIX4E's SMBus
with only its memory's SPD on it and a W83977EF Super-I/O, which has no monitor, and its Pentium II no MSR 19Ch;
the HOT-433A no SMBus and a 486. The case checks that both say `none`, that the bf6's SMBus is found by its PCI IDs
and its six addresses go unanswered, that no Super-I/O key is written and no unidentified chip's port touched, and
that nothing warns. 86Box's boards with monitors (an AS99127F or W83781D on Asus, Abit and Supermicro Slot 1
boards, the GL518SM on the AX6BC; a VT82C686's own sensors, which GLOS doesn't read yet) would need a profile of
RetroGPU's harness.

## The CPU's power management as found: `glos power` (the survey, 2026-12-21)

The owner's choice for power management's next steps (docs/v1-route.md) was "Survey first, then ACPI": before any
C1E bit or ACPI register is written, `glos power` (kernel/drv/power.c) says what the PC has, read-only, and a
`GLOS-POWER` line says it as GLOS starts:

- **The CPU:** HLT is C1 everywhere; MONITOR/MWAIT and leaf 5's sub-states; C1E where it can be read: Intel's Core 2
  and later in MSR_POWER_CTL (1FCh) bit 1, AMD's family 0Fh (revision F on) in the Interrupt Pending MSR
  (C001_0055h: bit 28 C1E on halt, bit 27 SMI on halt), each read through try_rdmsr (a #GP is "unread"); the
  Pentium 4 (Prescott) and Pentium D have C1E by the BIOS alone ("bios": nothing to read). On the Athlon 64 C1E
  stops the TSC and the local APIC timer while in it: GLOS's clocks by the TSC (uclock, machines' PIT) would stand
  still, so C1E there is a clock's question before a power one. The TSC: invariant (8000_0007h EDX bit 8) or not.
- **ACPI, without an AML interpreter:** the RSDP (the EBDA's first KB, E0000h-FFFFFh), the RSDT's tables; the FADT's
  SCI, SMI_CMD and ACPI_ENABLE, the mode now (SCI_EN), the PM1, PM2 and PM timer blocks, the timer's width and
  whether it ticks, C2's and C3's latencies; the MADT's processors; each processor's P_BLK from the DSDT's and
  SSDTs' Processor() objects (by opcode; P_LVL2 at +4, P_LVL3 at +5); `\_S5`'s SLP_TYP values.

In Loop A (ssh suite, SSH_ONLY=power): the bf6 (Pentium II, 440BX) has ACPI with the PIIX4's PM timer at 4008h, C2
(90 us) and C3 (900 us) by the P_BLK at 4010h and `\_S5`; the 486 no CPUID and no ACPI. QEMU (SeaBIOS) has ACPI,
the PM timer at 608h and a Processor without a P_BLK.

### Turning the PC off, and C2 (step 3, 2026-12-21)

The owner's choices: GLOS stays in the mode the BIOS left the PC in (nothing is written to SMI_CMD, SCI_EN is left
as found: no SCI handler, the BIOS's SMM keeps the power button, the lid and the fans); C2 is off by default, a
setting turns it on, to be proven on the benches with `glos temp` before any default changes.

- **`glos poweroff`** (and the shell's `SHUTDOWN`): as `glos reboot`, a DOS job running refuses it (`--end-dos`
  ends them, `--check` lists them) and the apps are asked first (2.40's "May we end?", why `GLOS_END_POWEROFF`;
  `--force` asks nobody). Then GLOS leaves as `glos exit` does (the disks flushed first: below); at vm_leave's
  end, every device left and the PICs DOS's again, a tenth of a second, then `\_S5`'s SLP_TYP and SLP_EN
  to PM1a_CNT (and PM1b_CNT), interrupts off. Intel's and VIA's PM1_CNT take SLP_EN in the BIOS's mode too. If
  the PC is still on a second later (`GLOS-POWER off=failed`), or there is no `\_S5` (`off=none why=no-acpi`,
  `no-s5`), GLOS stops as `glos exit` does: "It is safe to switch this PC off".
- **Every end flushes the disks first** (the owner's 2026-12-22, "Yes, exit and reboot": `glos exit` says "safe
  to switch this PC off", and it must be): `glos exit`, `glos restart` and `glos poweroff` at vm_leave's start,
  `glos reboot`, Ctrl+Alt+Del, an update's restart and the network rescue before the reset (power.c's
  power_flush): every volume's held writes out (vdos_flush_now: GLOS holds a FAT's and its folders' changes, and
  the volume's clean bit, up to two seconds, a stick's one; a file's close writes its own entry at once), from
  another thread by asking the system VM's idle (two seconds at most: a DOS program that never idles), then each
  IDE disk's FLUSH CACHE. `GLOS-END flush why=exit|restart|poweroff|reboot|cad|update|rescue volumes=N
  disks=F/D` says it. Before, an exit or a reboot within two seconds of a write left the volume marked unclean
  (QEMU, 2026-12-22: the file whole, FAT[1]'s clean bit clear) and the drives' write caches unflushed.
- **`[power] idle = c2`** (at GLOS's next start): where the survey says C2 "yes" (a 6-byte P_BLK, a latency of
  100 us or less), the idle thread reads P_LVL2 (P_BLK+4) with interrupts off at the CPU, as ACPI's idle does: the
  chipset stops the clock until an interrupt, the break event, comes; then a PM timer read (ACPI's own wait) and
  HLT as ever, which takes the interrupt at once (and waits as before wherever the read stopped nothing). `glos
  power` counts the entries; `GLOS-POWER idle=c2 port=...` says it once GLOS.CFG is read, and `GLOS-POWER
  idle=hlt asked=c2 why=no-c2` where the PC has none. C2 keeps the TSC and the local APIC timer running (C3 is where they may stop:
  its own step, with the PM timer as the clock).

### The PM timer as GLOS's clock (2026-12-24)

The deeper idle states left on the benches stop the TSC: C3 on the Pentium M laptops (the T42s: C2 1 us, C3 85 us
by P_BLK 1010h) and C1E on the Athlon 64 (bench H, which has no C2 or C3: its FADT's latencies say so, and no
PM2_CNT for C3's bus-master arbitration). GLOS's own tick is the RTC's (IRQ 8, 1024 Hz; no local APIC timer), which
runs on in both, so only what the kernel measures by the TSC needs care, and the owner's choice (2026-12-24) is
"Only while no DOS program runs" for when such an idle may be used:

- **The kernel's TSC, `ktsc()`** (power.h): the CPU's TSC plus `power_tsc_adj`, which `power_deep_enter`/`leave`
  move on around a TSC-stopping idle by ACPI's PM timer (3.579545 MHz; the two read together, interrupts off): what
  the TSC missed, at the rate measured at the start (`GLOS-POWER tsc per_pm_tick= mhz=`: 20 ms of PM ticks). An idle
  in which the TSC ran adds nothing: less than 128 PM ticks (36 us) or an eighth missing is the reads' own time
  (powermath.c, `power_tsc_lost`; tests/host/powermath_test.c). vjoy's rate (game ports, machines' PIT between
  ticks) and MIDI's microseconds read `ktsc()`.
- **When:** `power_deep_allowed()`: no job of DOS's (agent.c's `agent_dos_busy`: a job runs or waits whose program
  isn't GLOS's own app, kind 1, as its EXEC found it) and no machine running a program not GLOS's own app
  (ndm.c's `ndm_dos_busy`, any machine, a shell's or a Terminal's too). A DOS program's RDTSC is the CPU's own,
  which such an idle stops; GLOS's apps (the desktop among them) never read it (sdk, apps: none do).
- `glos power` says `tsc: N cycles per PM tick (M MHz); idles measured A, the TSC stopped in B (C ms lost)` and
  `deep idle now: allowed` or `not: a program` / `not: a machine`. With `[power] idle = c2` each C2 idle is measured
  (C2 keeps the TSC), which proves the floor on real PCs before C3 and C1E use it.
- **`[power] idle = c3`** (off by default, as C2; at GLOS's next start): ACPI's C3 by P_LVL3 (P_BLK+5) while
  `power_deep_allowed()`, as Linux's acpi_idle_enter_bm on one CPU: a bus master since the last look (PM1_STS's
  BM_STS, cleared) takes C2 this time; otherwise interrupts off, PM2_CNT's ARB_DIS set (the bus masters held while
  the caches aren't snooped), P_LVL3 read, the PM timer read, ARB_DIS cleared, the TSC made good, then HLT. BM_RLD
  (PM1_CNT bit 1) is set so a bus master's request wakes C3 (SCI_EN is left as found). A PC without PM2_CNT gets
  C2 (`GLOS-POWER idle=c2 asked=c3 why=no-arb`: the bf6's PIIX4); with C3 over 1000 us or no P_BLK, `no-c3`; a TSC
  whose rate wasn't measured, `no-clock`. While a DOS program runs it's C2 (`glos power`: "N for a program"). The
  T42s (C3 85 us, PM2_CNT 1020h) are where it will be proven, with the owner's OK; the Athlon 64's C1E is next.
  **2026-12-31, t42pro (ICH4-M, main b2955bb6):** C3 entered 0 times in five minutes, all 382,823 idles C2 "for a
  bus master" (the clock right: 300.3 s here, 300 s there; the owner saw the RV350's screen as ever): GLOS's three
  UHCIs ran their schedules with nothing plugged in, each reading its frame list every millisecond, and BM_STS was
  set at every look. So **a USB controller with nothing on its root ports for a second stops its schedule**
  (`kernel/include/usbidle.h`, uhci.c's `idle_look`: UHCI's Run/Stop cleared, OHCI to USBSUSPEND, EHCI's
  asynchronous schedule off; Linux's uhci-hcd AUTO_STOPPED and its OHCI's and EHCI's like it) and the USB thread's
  look at the ports every 100 ms, by their registers, starts it again for a connection before the port's settle
  and reset as ever; `glos usb`'s `schedule=stopped stops=N`, a `GLOS-USB uhci 00:1d.0 schedule=stopped` log line at
  each change. A device plugged in (a USB mouse, a stick, mounted or not) keeps its controller running, and C3 off
  while it's there, as Linux without selective suspend. Only controllers GLOS drives (none left to DOS or to the
  BIOS is), and not one that died.

In Loop A (ssh suite, SSH_ONLY=poweroff): on the bf6 C2 is entered (the count grows over five seconds) and `glos
poweroff` turns 86Box's PIIX4 off (SLP_TYP 0, PM1a_CNT 4040h as the BF6's FADT gives it; 86Box's IDE disk has no
FLUSH CACHE: flushed=0/1); on the 486 C2 is refused and GLOS stops. QEMU's SeaBIOS PC turns off too (PM1a_CNT
604h, flushed=1/1). `GLOS-POWER fadt ...` gives the FADT's blocks as found, for the benches' surveys.


### AMD K8 P-states: the read-only survey (2026-12-29)

The owner's plan "Cool'n'Quiet plan for bench H" (a Claude Docs doc, 12-29): GLOS may run an AMD family 0Fh CPU
(revision F or G) in its lowest P-state while no DOS program runs and the CPU is nearly idle, on any such CPU that
passes every check. Step 1, this one, only reads. Every number is from AMD's BKDG for NPT family 0Fh (publication
32559 rev 3.08, kept at /srv/bulk/ref/amd-32559-bkdg-0fh.pdf), and `kernel/drv/k8pstate.c` decodes it (no I/O;
`tests/host/k8pstate_test.c` checks it against the guide's tables).

- **CPUID 8000_0007h EDX** bits 1 and 2: FID and VID control (both needed for any later step).
- **FIDVID_STATUS (MSR C001_0042h)** read through try_rdmsr (a refused read is said so): the current, start and
  maximum FID and VID, the maximum ramp VID, FidVidPending, the voltage step and intermediate-state support.
- **AMD's recognition algorithm** (10.5.1.1, its first step): P[Max] = MaxFID at MaxVID + 2 (the maximum voltage less
  50 mV), P[Min] = StartFID at StartVID (the power-up state); its special case (MaxFID 2Ah with a MaxVID) gives
  start + 1 GHz and 1000 MHz. FID to MHz is 800 + 100 per step (tables 66, 67); VID to volts is table 71 (1.550 V
  less 25 mV a code to 1Fh, then 0.7625 V less 12.5 mV).
- **The BIOS's _PSS** from the DSDT and the SSDTs the RSDT lists: each "_PSS" the scan meets is looked at once the
  scan is done (a package outgrows the scan's 64-byte margin). A Name() of a plain package of six-integer packages is
  read (the first; a dual core's two are the same), its control fields decoded (FID, VID with bit 5 from the status
  field, VST, MVS, RVO, IRT, PLL lock time, 10.6.2.1); a Method() is counted, not read (it needs AML).
- **The PowerNow! PSB**: "AMDK7PNOW!" on a 16-byte boundary in F0000h-FFFFFh, and its version.

`glos power` gives them as `p-states:`, `fidvid:`, `p-states by AMD's rule:`, `_pss:` (with "matches AMD's P[Max] and
P[Min]: yes|no") and `psb:` lines; any other CPU with CPUID says `p-states: none GLOS reads (not an AMD family 0Fh
CPU)`. The boot log has `GLOS-POWER k8 control= fidvid= pss= named= methods= psb=` on a K8. Nothing is written: no
MSR, no ACPI register. Loop A's power case checks the Intel bf6's line and the 486's silence; QEMU's `-cpu
Opteron_G2` (KVM refuses the MSR) checks the refused-read path. Bench H's own reading waits for the owner's OK.

### AMD K8 P-states: switching, `[power] pstates = low` (2026-12-29)

Steps 3 to 6 of the owner's Cool'n'Quiet plan (12-29: "Yes, build steps 3-7"; down only with no DOS program AND the
CPU nearly idle; on any K8 that passes every check). Off by default; at the next start.

- **Only where every check passes** (`kernel/drv/cnq.c`'s checks, else `GLOS-POWER pstates=off asked=low why=`):
  an AMD family 0Fh (`not-k8`), FID and VID control (`no-fidvid-control`), FIDVID_STATUS read with nothing pending
  (`fidvid-unread`, `fidvid-pending`), the BIOS's _PSS read and matching AMD's P[Max]/P[Min] (`no-pss`,
  `pss-method`, `pss-mismatch`: the BIOS declares P-states only where the board can switch, BKDG 10.5.1), the boot
  state within MaxVID..StartVID (`boot-state`), the TSC's measured rate and a ticking PM timer (`no-clock`,
  `no-pm-timer`), the _PSS's timings (`pss-timings`), AMD's planner finding both paths (`no-plan`).
- **Two states**: full speed is the BIOS's own boot state, recorded before any change (bench H: 2600 MHz at
  1.325 V, none of its seven _PSS states; DOS-GL times itself by the TSC rate measured at boot), never AMD's P[Max];
  low is P[Min] (StartFID at StartVID, the power-up state). The board's timings: the most cautious of the _PSS
  entries' (longest VST, IRT, PLL lock; smallest MVS; largest RVO).
- **The planner** (`k8_plan`, kernel/drv/k8pstate.c; BKDG 10.5.7.2, figures 8-15): phase 1 VID-only steps up in
  voltage by MVS each (VST after) to the RVO above the final voltage (up in frequency or voltage) or above the
  current one, never past MaxRampVID; phase 2 FID steps (VID held) of at most 200 MHz of VCO frequency (tables 66,
  67: below 1600 MHz the VCO is twice the core's), through FIDs of 1600 MHz and up only (one P-state below that, the
  target), an odd FID first to the even below, the final odd one last, IRT after each; phase 3 one VID step to the
  final VID. Bench H down: VID 9, 8, 7; FID 12h, 10h, 0Eh, 02h; VID 12h (6 writes); up: VID 12h to 7 one code at
  a time; FID 0Eh, 10h, 12h; VID 9 (15 writes).
- **Each step** written to FIDVID_CTL (C001_0041h: NewFID, NewVID, InitFidVid; StpGntTOCnt = PLL lock us x 200 on
  FID steps), FidVidPending waited for (2 ms at most, 10 us a look), the CPU's FID and VID read back and compared,
  then the VST or IRT counted by the PM timer (`power_pm_wait_us`: the TSC can't time it, its rate changes). A
  fault, a timeout or a mismatch: `GLOS-WARN pstate failed=down|up err=`, one attempt back to full speed, P-states
  off until the next start (`glos power`: "off after a fault"). Transitions are one at a time and run with
  preemption off (a few ms).
- **The policy** (thread `cnq`, a look every ~100 ms by `sched_idle_ticks`): down after 5 s with no DOS program or
  machine (`power_deep_allowed`) and 95% halted over 2 s; up at once for a program, or a 100 ms under 70% halted
  ("busy"), and then 5 s again before down (no flapping). **Before any DOS program**, synchronously: agent.c's two
  job queues and ndm.c's machine start and EXEC call `cnq_full()`, so a program's first instruction (and DOS-GL's
  TSC calibration) is at full speed. **At every end**: `power_flush()` calls it first (exit, reboot, power-off,
  Ctrl+Alt+Del, an update's restart, rescue).
- **The clock**: the time at P[Min] is one deep idle, `power_deep_enter()` before the first step down and
  `power_deep_leave()` after the last step up; those now nest (a C3 inside it is the outer one's).
- `glos power`: "p-state switching: on ([power] pstates = low); now low|full; full = the BIOS's N MHz, low = M MHz;
  switches, seconds low, last up for: job|machine|busy|program|end". Boot log `GLOS-POWER pstates=low boot= min=
  vst= mvs= rvo= irt= pll=`; each switch `GLOS-POWER pstate=low|full why=`.
- Tests: `tests/host/k8pstate_test.c` (the planner: AMD's figure 9, bench H's paths, refusals); `tests/host/
  cnq_test.c` (cnq.c on a simulated K8 that checks every FIDVID_CTL write against AMD's rules: down, up, the policy,
  a fault, a wedge, each refusal); Loop A `cnq-bf6` (refused on Intel, C2's clock as ever); QEMU's Opteron (no FID/VID
  control: refused). The real proof is bench H, with the owner's OK.
- **Bench H's live test (12-30)**, the owner's OK: switching worked first time (every step's read-back matched,
  under 1 ms a switch), and it found three things, fixed on branch cnqsafe:
  - the low time's TSC wasn't made good: one pm_since across seconds or hours, and the 24-bit PM timer wraps every
    4.68 s ("72 s low, 0 ms lost"). Now the outermost deep time's PM ticks are summed in a u64 (`power_deep_tick`,
    from cnq's look every ~100 ms) and `power_tsc_lost64` does the sum (days without overflow);
  - glos power's "fidvid: now" was the start's survey: FIDVID_STATUS is read now when asked;
  - two VIA SATA stalls (bench H's 4th and 5th) came with switches during the BIOS's disk DMA (each FID step keeps
    bus masters from memory a moment, BKDG 10.6.2.1.5; the drive never finished, GLOS's capture). No switch now
    while a disk command may be in flight: the IDE hold taken around each switch (`ide_hold_for`) and `disk_busy()`
    0 with it held; a down-switch that can't have them is put off (glos power counts them), an up-switch waits 200 ms
    at most, then goes anyway (" disk=busy"; a program's TSC rate first).
    **Not the cause, 12-31:** with the guard in, a 6th stall came on the first upload after a pstates=low boot with
    no switch for 4.4 s before it and the CPU at full speed throughout; then, in DOS-GL's separating test (the
    owner's OK), two more with **pstates off** (each boot checked), both on the first SFTP upload after a boot (21 s
    and 14.6 min after it), the same LBA region. The trigger is bench H's first heavy write after a boot; the
    switches were coincident (/srv/bulk/sep-test/RESULTS.md). The guard stays: a FID step's bus-master hold during
    a transfer is still best avoided.
- **The end's disk flush is bounded** (`power_flush`): it takes the IDE hold within 2 s (`ide_hold_for(2000)`), else
  `GLOS-END flush ... disks=skipped why=busy holder=`. Before, a BIOS INT 13h stuck under the hold made a forced
  reboot wait for ever (bench H, 12-30: it needed the owner's power cycle). A warm reset keeps the drive's power,
  and a BSY drive takes no FLUSH CACHE anyway.
