/* The 32-bit unpacker's entry (loader/unpack32.h): the blob's first bytes. pm_enter (stub.asm) jumps here with
   paging off, CS 08h, DS ES SS 10h (flat), interrupts off, ESI the argument block. Its own stack, the C code
   (relative calls only: the blob runs wherever the loader put it), then back to real mode through 38h:_pm_ret
   with the result in EAX, as a kernel's round trip comes back. */
        .code32
        .section .text.entry, "ax"
        .globl  _start
_start:
        movl    (%esi), %esp                    /* args->stack_top */
        pushl   %esi
        call    unpack32
        addl    $4, %esp                        /* (ESI kept: the C code saves it, as cdecl says) */
        pushl   $0x38
        pushl   4(%esi)                         /* args->ret_off */
        lretl
        .section .note.GNU-stack, "", @progbits
