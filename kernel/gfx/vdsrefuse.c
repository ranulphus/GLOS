/* VDS for the card families' loadable drivers (K5; docs/v1/loadable-drivers-plan.md): refusals.
 *
 * The HAL takes the physical addresses of DOS memory a card fetches by DMA from VDS (hal/include/mga/vds.h): the
 * Radeons' ring and GART, the Rage 128's ring, the Savage4's command DMA, the 3Dlabs' DMA. In the kernel there is no
 * DOS memory to lock: the port's sys_dos_alloc gives none, and a kernel address is not a physical one. So VDS is
 * "present" (a caller never takes a linear address for a physical one, as it would without VDS) and every lock
 * refuses, nothing held; each such caller then writes through the CPU (decided with DOS-GL, 2026-12-16: savage
 * bci.c, 3dlabs dma.c, radeon cp.c, rage cce.c all do). DMA rings in the kernel's drivers come later, measured, with
 * memory of the kernel's own (dma_alloc). */
#include "mga/vds.h"

int vds_present(void) { return 1; }

int vds_lock(uint32_t lin, uint32_t bytes, vds_lock_t *l)
{
    (void)lin, (void)bytes;
    if (l)
        l->locked = 0, l->id = 0;
    return -1;
}

void vds_unlock(vds_lock_t *l) { (void)l; }

int vds_lock_pages(uint32_t lin, uint32_t bytes, vds_lock_t *locks, uint32_t *phys, int max)
{
    (void)lin, (void)bytes, (void)locks, (void)phys, (void)max;
    return -1;
}

void vds_unlock_pages(vds_lock_t *locks, int n) { (void)locks, (void)n; }

int vds_lock_life(uint32_t lin, uint32_t bytes, uint32_t *phys, void (*stop)(void))
{
    (void)lin, (void)bytes, (void)phys, (void)stop;
    return -1;
}

void vds_exit(void) {}
