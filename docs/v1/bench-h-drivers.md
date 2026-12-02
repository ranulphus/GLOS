# Bench H's drivers: RTL8169 network, HD Audio, EDIT's Alt keys

**Status: asked for by the owner 2026-12-01 ("Ask GLOS for both drivers", through ROSS), first in the order ("Both
drivers + EDIT first", before display modes M6-M9). Built on GLOS branch `benchh` and proven on bench H (named
athlon64 since: an Athlon 64 X2 5200+) the same day: the RTL8110SC at 100 Mb/s, DHCP, 16 MB by SFTP each way in 29
seconds, intact; HD Audio's ALC883 playing a tone on its line out (the owner's ear); EDIT's menus by Alt at its
screen. It carries ROSS's ndisk-fallback (the BIOS's calls for a disk GLOS's ATA driver fails), so it merges after
that.** What bench H taught GLOS, each now fixed on the branch:

- **A shared line's interrupts that GLOS's own devices raise stay GLOS's.** Bench H's IRQ 10 is the SATA
  controller's (native mode, driven by the BIOS: GLOS's ATA driver fails on it), the network card's and HD Audio's.
  GLOS gave every interrupt of a DOS-shared line to the VM too, and the BIOS's disk handler takes any interrupt of
  its line for its transfer's end: its reads came back early, stale, without an error (LBA 63 read as the MBR;
  every volume mounted by the BIOS failed, so no GLOS.CFG). A driver's handler now says when its own device asked
  (vm_irq_mine) and that interrupt isn't the VM's.
- **A card keeps its line open.** The network's IRQ handler masked the line at the PIC until the net thread had
  served the card; a card may now mask its own interrupts (the RTL8169 its IMR) instead.
- **Every bus master stops before a reset.** glos reboot resets the CPU by the keyboard controller, not the PCI
  bus: a receiving network card, a playing sound stream and USB's lists went on into the next system's memory.
- **Alt+letter at the PC's own screen.** The console's key translation gave no character with Alt (DOS's INT 16h
  has none), so its terminal sent nothing; it now sends ESC and the letter, as terminals do (`glos kbc` showed it:
  the key and its modifiers, and no bytes).
- Also learnt: the owner's USB stick loses writes it hasn't committed when the power is cut (a kernel SFTP'd to it
  came back with blank pages): write sticks with dd from the build host.

Bench H (an AMD K8 on VIA's K8T890 and VT8237A, its Radeon X700 DOS-GL's) was installed from the USB stick the same day; GLOS found neither
its network nor its sound, and EDIT's menus didn't open by their Alt keys at its own screen.

| | Device | Driver | Tested in Loop A | Silicon |
|---|---|---|---|---|
| Network | Realtek RTL8110SC (10EC:8167), the RTL8169 family (10EC:8169, 1186:4300) | kernel/drv/rtl8169.c | yes, through 86Box's RTL8139C+ in its C+ mode, whose descriptors are the 8169's (GLOS.EXE /RTLCPLUS: the net and ssh suites' `rtl8139c+:cplus`) | bench H |
| Sound | VIA VT8237A's HD Audio (1106:3288); any PCI class 0403h controller | kernel/drv/hda.c | no (86Box has no HD Audio) | bench H |
| Keys | EDIT's Alt+letter at the PC's own screen, any keyboard | kernel/shell/lcon.c (the console's key translation) | owed: a console case pressing Alt+F in EDIT | bench H |

## RTL8169

Two rings of 16-byte descriptors (OWN, EOR, FS, LS, the length; the buffer's address), 32 to receive and 16 to
send, 2 KB a buffer, whole frames (RMS 1536). The start as FreeBSD's re(4) has it: reset, the configuration
registers opened, C+ command, the rings' addresses, receive and transmit on, then RMS, MTPS, TCR, RCR, the
multicast filter open (mDNS). The PHY autonegotiates by itself; its link is logged from PHYstatus as it changes.
IRQ 10 is shared on bench H (SATA, HD Audio, USB): an interrupt with nothing in ISR is another's. Not in this
step: the PCIe RTL8168/8111 (their start differs chip by chip), checksum offload, jumbo frames.

## HD Audio

Commands by the immediate command registers (no CORB/RIRB: no DMA, nothing that depends on snooping). Codec
discovery: the first codec with an audio function group; its output path found from an output pin (line out,
then headphones, then speaker) through mixers and selectors to a DAC; amplifiers on it opened at 0 dB, a mixer's
other inputs muted, the pin's output (and headphone amplifier, EAPD) on. One output stream: two halves, a
two-entry buffer list interrupting at each (no position register read: VIA's LPIB is known to be unreliable);
CLFLUSH after each fill for a controller that doesn't snoop. The mixer's master volume is the path's output
amplifier nearest the DAC. Not in this step: recording, a second output (headphones and speakers at once),
jack sensing, HDMI codecs.

## EDIT's Alt keys

GLOS's console sends Alt+F as ESC f, which EDIT takes as Alt+F (as SSH terminals send it, which work). At bench
H's screen, with its USB keyboard through the BIOS's emulation, they don't: the scan codes GLOS sees for Alt and
the letter are to be logged there first (the keyboard's bytes as kernel/vm/vkbc.c gets them), then fixed where
they go astray.

## Tests and the bench

Loop A: the net suite and the ssh suite (DHCP, a TCP echo, mDNS, SFTP's 1 MB there and back) with the RTL8139C+
in C+ mode, beside the existing cases (the plain RTL8139 mode unchanged). Bench H (DOS-GL's; its OK of 2026-12-01:
our files in a folder of our own, the X700 left alone, DOS-GL told at each session's start and end, no
power-cycles): the 8110SC's DHCP, SSH and a 16 MB SFTP each way; HD Audio's start, its interrupts and the
owner's ear (a WAV played by Media Player); EDIT's menus by Alt at its screen.
