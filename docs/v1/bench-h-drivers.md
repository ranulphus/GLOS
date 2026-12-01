# Bench H's drivers: RTL8169 network, HD Audio, EDIT's Alt keys

**Status: asked for by the owner 2026-12-01 ("Ask GLOS for both drivers", through ROSS), first in the order ("Both
drivers + EDIT first", before display modes M6-M9). Built on GLOS branch `benchh`.** Bench H (an AMD K8 on VIA's
K8T890 and VT8237A, its Radeon X700 DOS-GL's) was installed from the USB stick the same day; GLOS found neither
its network nor its sound, and EDIT's menus didn't open by their Alt keys at its own screen.

| | Device | Driver | Tested in Loop A | Silicon |
|---|---|---|---|---|
| Network | Realtek RTL8110SC (10EC:8167), the RTL8169 family (10EC:8169, 1186:4300) | kernel/drv/rtl8169.c | yes, through 86Box's RTL8139C+ in its C+ mode, whose descriptors are the 8169's (GLOS.EXE /RTLCPLUS: the net and ssh suites' `rtl8139c+:cplus`) | bench H |
| Sound | VIA VT8237A's HD Audio (1106:3288); any PCI class 0403h controller | kernel/drv/hda.c | no (86Box has no HD Audio) | bench H |
| Keys | EDIT's Alt+letter at the PC's own screen, a USB keyboard by the BIOS's legacy emulation | (to find) | Loop A's `glos key` already works | bench H |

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
