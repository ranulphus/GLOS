/* PCI devices' names, from PCIIDS.DAT (tools/mkpciids.py makes it from the PCI ID Project's list; THIRD_PARTY.md):
   the Control Panel's Devices page and the Task Manager's. One pass through the packed list finds every name asked
   for; nothing of it is kept but those. */
#ifndef PCIIDS_H
#define PCIIDS_H

struct pci_name {
    unsigned short vendor, device;      /* asked */
    char vendor_name[64], device_name[96];      /* -> the list's ("" where it has none) */
};

/* The names of n devices, from the file at path: the number of the n whose vendor it knows; -1 no such file, or
   not one of mkpciids.py's (the names are then ""). */
int pciids_lookup(const char *path, struct pci_name *want, int n);
/* The same from a file the caller opened (a FILE *: the toolkit's gui_open_beside, say), which it closes. */
int pciids_lookup_file(void *file, struct pci_name *want, int n);
/* A device's name as the Devices pages show it: the list's name for the device, after its vendor's short name (what
   the vendor's list name has in brackets, "[AMD/ATI]", else its first word, "Intel") unless it begins with that;
   with only its vendor known, that short name, what it is (`what`: the caller's words for its class) and its
   device's number; with neither (n NULL: not looked up), what it is and both numbers. */
void pciids_label(const struct pci_name *n, const char *what, unsigned vendor, unsigned device, char *out,
                  unsigned room);

#endif
