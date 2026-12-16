/* The NE2000 as a loadable driver (docs/v1/loadable-drivers-plan.md K3): its glos_kmod, linked with ne2k.c into
 * build/kmod/ne2k.o. Its turn among the network cards' is today's: the last (nic.c's chain). */
#include "kmod.h"
#include "nic.h"

const struct kmod glos_kmod = { KMOD_MAGIC, KMOD_ABI, KMOD_NET, 9, 0, "ne2k", ne2k_probe, 0 };
