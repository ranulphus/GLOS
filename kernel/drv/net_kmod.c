/* A network card's driver as a loadable one (docs/v1/loadable-drivers-plan.md K3): its glos_kmod, built once a driver
 * (the Makefile's NET_KMODS: its name, its probe and its turn among the network cards', nic.c's old chain's) and linked
 * with kernel/drv/NAME.c into build/kmod/NAME.o. */
#include "kmod.h"
#include "nic.h"

const struct kmod glos_kmod = { KMOD_MAGIC, KMOD_ABI, KMOD_NET, KMOD_ORDER, 0, KMOD_NAME, KMOD_PROBE, 0 };
