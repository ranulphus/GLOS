/* The loader's 32-bit unpacker (loader/unpack32.h): one flat blob from UNPACK32_BASE, its entry (unpack32.S) first.
   The Makefile links it at two bases and wants the same bytes: position-independent. No bss: it is copied as is. */
ENTRY(_start)
SECTIONS
{
    . = UNPACK32_BASE;
    .text : { KEEP(*(.text.entry)) *(.text .text.*) }
    .rodata : { *(.rodata .rodata.*) }
    .data : { *(.data .data.*) *(.got) *(.got.plt) }
    .bss : { *(.bss .bss.*) *(COMMON) }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
ASSERT(SIZEOF(.bss) == 0, "unpack32: no bss (the blob is copied as it is)");
