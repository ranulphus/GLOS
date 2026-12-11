/* lptstub/vm.h - the BIOS's data area for lpt_test.c (its LPT bases at 408h). */
#ifndef K_VM_H
#define K_VM_H
#include "types.h"
u8 vm_rd8(u32 lin);
#endif
