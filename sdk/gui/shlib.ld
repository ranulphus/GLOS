/* The shared toolkit's fixed-address link: build/sdk/GUI.COF, packed by tools/mkshlib.py into build/sdk/GUI.SHL
 * (docs/v1/shared-toolkit-plan.md 2.1, 3.2 and 7; step S1). Linked by `tools/mkshlib.py --link` (make shlib) with
 * -L build/sdk/shlib, where `tools/mkshlib.py --generate` writes the three files included here from
 * include/glos/shlib.h and sdk/gui/exports.list:
 *   layout.ld  the window: __gui_at (GLOS_MOD_AT) and __gui_data_at (GLOS_MOD_DATA_AT)
 *   ro.ld      the read-only exports at their places from the code's start, then the 4 KB kept for them
 *   rw.ld      the read-write exports at their places from the data's start, then the 2 KB kept for them
 * Offsets in the program's segment, as an app sees them (its CS and DS base plus these: plan 2.1).
 *
 *   code, from GLOS_MOD_AT (shared, read-only):  the read-only exports; the jump table (.gui_jtab: slot 0
 *       __gui_lib_start, then exports.list's functions, 8 bytes each); code and constants (the import stubs
 *       among them)
 *   data, from GLOS_MOD_DATA_AT (each app's own): the read-write exports; the import table (.gui_imp, one slot an
 *       import, filled by __gui_lib_start); .data; then .bss right after it (zeroed, backed when first touched)
 *
 * The toolkit has no constructor or destructor and the library is started by its own function: any .ctors or
 * .dtors fails the link. The objects are built with -fdata-sections, so that each exported variable is a section of
 * its own (.rodata.NAME, .data.NAME) for ro.ld and rw.ld to place. */
OUTPUT_FORMAT("coff-go32")
ENTRY(___gui_lib_start)
INCLUDE layout.ld

SECTIONS
{
  .text __gui_at : {
    INCLUDE ro.ld
    *(.gui_jtab)
    *(.text .text.*)
    *(.rodata .rodata.* .rdata .rdata.* .const*)
    . = ALIGN(16);
  }
  .data __gui_data_at : {
    INCLUDE rw.ld
    *(.gui_imp)
    __gui_ctors = .;
    *(.ctors .ctors.* .ctor .ctor.* .dtors .dtors.* .dtor .dtor.*)
    ASSERT(. == __gui_ctors, "GUI.SHL: a constructor or destructor in the toolkit (plan 3.2: refused)");
    *(.data .data.*)
    . = ALIGN(16);
  }
  .bss ADDR(.data) + SIZEOF(.data) : {
    *(.bss .bss.*)
    *(COMMON)
    . = ALIGN(16);
  }
  /DISCARD/ : {
    *(.comment)
    *(.eh_frame* .gcc_exc* .note*)
  }
}
