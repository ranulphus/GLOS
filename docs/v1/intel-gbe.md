# Intel's gigabit cards (PRO/1000 and igb)

The owner, 2026-12-02: "Can we add support for Intel PRO/1000 MT Mobile Connection?" (a ThinkPad T42's 82540EP,
8086:101E), then "Can we add support for the whole family?", choosing three generations now and the newest later:

| Generation | Chips | Driver | Tested in | Silicon |
|---|---|---|---|---|
| 1: PCI/PCI-X 8254x | 82540EM/EP, 82541, 82543, 82544, 82545, 82546, 82547 | kernel/drv/e1000.c (`e1000`) | QEMU: e1000 (82540EM), e1000-82544gc, e1000-82545em | the ThinkPad T42 (82540EP Mobile) |
| 2: PCIe PRO/1000 | 82571, 82572, 82573, 82574, 82583, 80003ES2LAN; ICH8, ICH9, ICH10's ports (82566, 82567, 82562V/G/GT) | kernel/drv/e1000.c (`e1000e`) | QEMU: e1000e (82574L) | none on hand yet |
| 3: igb | 82575, 82576, 82580, I350, I210, I211 | kernel/drv/igb.c | QEMU: igb (82576) | none on hand yet |
| (later) PCH | 82577-82579, I217-I219 | - | - | wants a machine: their Management Engine's and power states' rules |

86Box has none of these: QEMU is their Loop A. `make usb-stick FLOPPY_AUTHKEYS=build/qemu/qkey.pub USB_HOST=qemu`,
then `tools/qemu/nictest.sh MODEL PORT`: the image booted natively with that card, DHCP, SSH, SFTP up and down
compared byte for byte (QEMU's user networking makes uploads slow for every card, the RTL8139 too: a check of
correctness, not of speed).

## How they work

Both generations 1 and 2 use the 8254x's legacy descriptors: a receive and a transmit ring of 16-byte descriptors
(the buffer's address, its length, the status byte the card sets: DD, EOP), the registers through BAR0 (memory,
128 KB, mapped whole). The receive ring's tail (RDT) moves on as frames are taken; frames to send go in at the
transmit tail (TDT), RS asking for DD back. The card strips the CRC (RCTL.SECRC), pads short frames (TCTL.PSP),
takes every multicast (RCTL.MPE: mDNS) and broadcasts. The MAC address is the card's receive address 0, loaded
from its EEPROM at reset; else EERD's words 0-2 (the 82541's and the PCIe chips' EERD has the address at bit 2 and
done at bit 1, the 82540's at 8 and 4; the 82543 and 82544 have none). The link is autonegotiated by the PHY
inside, read from STATUS. Interrupts as bench H's RTL8169: the card's own mask off in the IRQ handler and on after
the service (its line stays open for others on it), ICR's causes kept as it clears on reading.

Generation 3 (igb.c) keeps the legacy transmit descriptors but uses its queue 0's own registers (C000h,
E000h), each queue enabled by its control's bit 25, and the "advanced, one buffer" receive descriptors (SRRCTL):
the status, errors and length are written back over the buffer's address, so a descriptor given back has its
address written again. (QEMU's 82576 writes that format whatever SRRCTL says: legacy receive descriptors came back
in it, unread.) Its copper PHY is powered up and its autonegotiation restarted through MDIC after the reset (QEMU's
waits for the restart before it says the link).

Generation 2's start differs (the 8257x and ICH manuals): the card's PCIe master disabled and its pending bit seen
clear before the reset; after it the NVM's load waited for (the 82571/72's EECD auto-read, the 82573/74/83's
EEMNGCTL configuration done, the ICH's LAN_INIT_DONE, then cleared); CTRL_EXT.DRV_LOAD set (cleared again at leave,
the port the management firmware's again); TXDCTL bit 22 set ("must be 1" on the 8257x).

Written from Intel's public software developer's manuals and datasheets; Linux's e1000, e1000e and igb (GPL) as a
behaviour reference only; device IDs from pci.ids.

## Not yet

The ICH ports' software/firmware semaphores (the ME's), PHY quirks of the ICH10's BM PHY, the 82571/72's TARC
errata bits: taken as they come, with a machine to test on. Jumbo frames, checksum offload, interrupt moderation:
not used.
