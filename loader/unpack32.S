/* The 32-bit unpacker's entry (loader/unpack32.h): the blob's first bytes. pm_enter (stub.asm) jumps here with
   paging off, CS 08h, DS ES SS 10h (flat), interrupts off, ESI the argument block. Its own stack, the C code
   (relative calls only: the blob runs wherever the loader put it), then back to real mode through 38h:_pm_ret
   with the result in EAX, jumped to through a far pointer as the kernel's leave_to_loader jumps. */
        .code32
        .section .text.entry, "ax"
        .globl  _start
_start:
        movl    (%esi), %esp                    /* args->stack_top */
        pushl   %esi                            /* (kept here too, not trusted to the C code alone) */
        pushl   %esi
        call    unpack32
        addl    $4, %esp
        popl    %esi
        subl    $8, %esp                        /* 38h:_pm_ret as a far pointer, jumped through as the kernel's */
        movl    4(%esi), %ecx                   /* leave_to_loader does (kernel/arch/stubs.S): args->ret_off */
        movl    %ecx, (%esp)
        movl    $0x38, 4(%esp)
        ljmpl   *(%esp)
        .section .note.GNU-stack, "", @progbits
