/* The kernel's entry: the header the loader (GLOSLDR.SYS) reads, then the first instructions.
   The loader arrives with paging on (its page tables), CS=08h, DS=ES=SS=10h,
   ESI = the struct bootinfo (linear, identity-mapped). */
        .code32
        .section .text.head, "ax"
        .globl  _start
_start:
        .long   0x4B4F4C47              /* "GLOK" (KERNEL_MAGIC) */
        .long   entry - _start
        .long   __file_end - _start
        .long   __kernel_end - _start
        .long   0x4D555341              /* "ASUM" (KERNEL_SUM): the word after it is the image's Adler-32 ... */
        .long   0                       /* ... of its bytes from 24 to its end, written after the link
                                           (tools/kernelsum.py); the loader checks it before jumping in */
entry:
        movl    $boot_stack_top, %esp
        pushl   $2                      /* EFLAGS clean: as DOS left them they may have NT and IOPL 3 set (MS-DOS */
        popfl                           /* 7.1's IO.SYS does, from its CPU test), and every thread inherits the */
        cld                             /* boot thread's; with NT an IRET is a task return, #TS (the bench, M10) */
        pushl   %esi
        call    kmain                   /* does not return: leave_to_loader() */
1:      cli
        hlt
        jmp     1b

        .bss
        .align  16
        .globl  boot_stack, boot_stack_top
boot_stack:
        .space  16384
boot_stack_top:

        .section .note.GNU-stack, "", @progbits
