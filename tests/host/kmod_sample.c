/* A loadable driver for kmod_test (built as the kernel builds a driver: -ffreestanding -fno-pic -fno-common): a
 * call and a data reference to the "kernel" (the test's exports), its own .data, .bss and .rodata, and a pointer from
 * one section to another, so that each kind of relocation is met. KMOD_SAMPLE_BAD_ABI: another driver ABI. */
#include "kmod.h"

#ifdef KMOD_SAMPLE_BAD_ABI
#define ABI (KMOD_ABI + 1)
#else
#define ABI KMOD_ABI
#endif

extern int host_add(int a, int b);              /* exported by the test */
extern int host_counter;

static int table[4] = { 1, 2, 3, 4 };           /* .data */
static int *ptr = &table[2];                    /* .data -> .data */
static volatile char bss_area[100];             /* .bss */

static int start(void)
{
    bss_area[5] = 7;
    host_counter += *ptr;
    return host_add(table[1], 40) + bss_area[5];
}

struct sample_ops {
    int (*f)(void);
};

static const struct sample_ops ops = { start };  /* .rodata -> .text */

const struct kmod glos_kmod = { KMOD_MAGIC, ABI, KMOD_NET, 5, 0, "sample", start, &ops };
