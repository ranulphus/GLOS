/* The network card GLOS takes (PRD §8.1): the first of an RTL8139, an Intel
 * 8255x and an NE2000 that is there and can be had.
 *
 * None is taken when a packet driver is loaded (it owns the card). A PCI
 * card is refused when it has no interrupt line, or when another function
 * shares the line and can't be made quiet (kernel/drv/dev.c: the IRQ would
 * no longer reach the device's DOS driver; docs/devices.md). */
#include "glos/bootinfo.h"
#include "dev.h"
#include "devlist.h"
#include "io.h"
#include "kprintf.h"
#include "kmod.h"
#include "nic.h"
#include "pci.h"
#include "vm.h"

struct nic *nic0;
static struct pci_dev *pdev;            /* the PCI card nic_pci_on set going, and its command register before */
static u32 pcmd;
static const char *refused;             /* why no card was looked for (the Devices list's) */

const char *nic_refusal(void) { return refused; }

/* A packet driver's signature at any of the vectors they use: the vector. */
static int packet_driver(void)
{
    u32 v, x, lin;
    for (v = 0x60; v <= 0x80; v++) {
        x = vm_rd32(v * 4);
        lin = (x >> 16) * 16 + (x & 0xFFFF) + 3;
        if (x && lin + 8 < 0x110000 && !memcmp(vm_ptr(lin), "PKT DRVR", 8))
            return (int)v;
    }
    return 0;
}

int nic_pci(struct pci_dev *d, const char *name)
{
    char with[12], w[8], why[24];
    if (dev_pci_off(d, name)) {                 /* ([devices] off: DOS's) */
        kprintf("GLOS-NET refuse card=%s reason=off\n", name);
        return -1;
    }
    if (d->irq == 0 || d->irq == 2 || d->irq >= 16) {
        kprintf("GLOS-NET refuse card=%s reason=no-irq irq=%u\n", name, d->irq);
        dev_note(pci_where(d, w), name, DEVS_REFUSED, "no-irq", 0);
        return -1;
    }
    if (dev_take_line(d, with, sizeof with) != 0) {     /* (others on its line: quiet, or it's refused) */
        kprintf("GLOS-NET refuse card=%s reason=shared-irq irq=%u with=%s\n", name, d->irq, with);
        ksnprintf(why, sizeof why, "shared-irq:%s", with);
        dev_note(pci_where(d, w), name, DEVS_REFUSED, why, 0);
        return -1;
    }
    return 0;
}

void nic_claimed(struct nic *n, struct pci_dev *d)
{
    nic0 = n;                                   /* (before its handler: a card with an interrupt pending from before,
                                                   a warm restart's, has it at once, and net_irq wants nic0. A probe
                                                   in kmod's thread runs with interrupts flowing: the setup floppy's
                                                   second start panicked in net_irq on a NULL nic0, 2026-12-16) */
    vm_claim_irq(n->irq, net_irq);
    if (d)
        pci_claim(d);
    if (d) {
        char w[8];
        dev_note(pci_where(d, w), n->name, DEVS_ON, "", 0);
    } else {                                    /* (an ISA card: its ports and line) */
        char res[40];
        ksnprintf(res, sizeof res, "io=%04x-%04x irq=%u", n->base, n->base + 0x1F, n->irq);
        dev_note(n->name, n->name, DEVS_ON, "", res);
    }
    kprintf("GLOS-NET card=%s base=%x irq=%u mac=%02x:%02x:%02x:%02x:%02x:%02x\n", n->name, n->base, n->irq, n->mac[0],
            n->mac[1], n->mac[2], n->mac[3], n->mac[4], n->mac[5]);
}

void nic_pci_on(struct pci_dev *d)
{
    pdev = d;
    pcmd = pci_read32(d->bus, d->dev, d->fn, 4) & 0xFFFF;
    pci_write32(d->bus, d->dev, d->fn, 4, pcmd | 0x05);    /* I/O, bus master */
}

/* The card stopped before GLOS goes: left running, a PCI card went on writing
   the frames it received into GLOS's memory, DOS's again by then, and an
   Intel 8255x still at work may hang on the next driver's reset. Its PCI
   command register goes back as it was; the status half written as 0
   clears nothing. */
void nic_leave(void)
{
    if (nic0 && nic0->stop)
        nic0->stop(nic0);
    if (pdev)
        pci_write32(pdev->bus, pdev->dev, pdev->fn, 4, pcmd);
}

int nic_probe(void)
{
    if (vm.bi->flags & BI_F_USBCARD) {          /* [net] card = usb (U10): the USB adapter's when it comes */
        kprintf("GLOS-NET refuse reason=config-usb (a USB adapter is the card)\n");
        refused = "net-usb";
        return -1;
    }
    return nic_probe_own();
}

/* (U10) The PC's own card, [net] card = usb or not: net.c's fallback when no USB adapter does. */
int nic_probe_own(void)
{
    int pd;
    if (vm.bi->flags & BI_F_NOCARD) {           /* [net] card = off */
        kprintf("GLOS-NET refuse reason=config\n");
        refused = "net-setting";
        return -1;
    }
    pd = packet_driver();
    if (pd) {
        kprintf("GLOS-NET refuse reason=packet-driver int=%02x\n", pd);
        refused = "packet-driver";
        return -1;
    }
    return e1000_probe() == 0 || igb_probe() == 0 || rtl8169_probe() == 0 || rtl8139_probe() == 0
           || e100_probe() == 0 || rhine_probe() == 0
           || pcnet_probe() == 0 || tulip_probe() == 0
           || bge_probe() == 0 || kmod_probe(KMOD_NET) == 0 ? 0 : -1;   /* (the loadable ones last: the NE2000,
                                                   docs/v1/loadable-drivers-plan.md K3) */
}
