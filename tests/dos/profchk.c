/* PROFCHK (GLOS M4e): what a program's profile (GLOS.CFG's [program
 * PROFCHK.EXE], supervisor.md §11.2) gives it. Reports on COM1:
 *     HX-PROF var=<GLOSPROF, or -> path=<PATH's first 8 bytes> largest=<KB> got=<KB>
 * largest is DPMI 0500h's largest block; got is what 0501h hands over in
 * 256 KB blocks before it fails (stopping at 256 MB). DJGPP.
 * With an argument "stdout" (in a native machine, which has no serial port)
 * the line goes to its standard output, and xms=<KB> follows: XMS 88h's free
 * memory before the blocks (-1: no XMS), for GLOS's caps on DOS programs'
 * memory (2026-12-08). PROFCHK env NAME prints one variable on standard output (2026-12-10). */
#include <dpmi.h>
#include <pc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void ser(const char *s)
{
    for (; *s; s++) {
        int n = 0;
        while (!(inportb(0x3FD) & 0x20) && ++n < 100000) ;
        outportb(0x3F8, *s);
    }
}

#ifdef GLW_MARK
/* (GLWCHK: DOS-GL's mark, as its GLWIN code has it in .data: GLOS reads it as a program that may have a desktop
   window, kind 2, with no cap on its memory but its profile's) */
__attribute__((used)) char glw_mark[16] = { 'G', 'L', 'O', 'S', '-', 'G', 'L', 'W', 0, 1 };
#endif

/* XMS 3.0's free memory (88h's EDX), KB: -1 with no XMS. */
static long xms_free(void)
{
    __dpmi_regs r;

    memset(&r, 0, sizeof r);
    r.x.ax = 0x4300;
    __dpmi_int(0x2F, &r);
    if (r.h.al != 0x80)
        return -1;
    memset(&r, 0, sizeof r);
    r.x.ax = 0x4310;
    __dpmi_int(0x2F, &r);
    r.x.cs = r.x.es;
    r.x.ip = r.x.bx;
    r.x.ss = r.x.sp = 0;
    r.h.ah = 0x88;
    r.h.bl = 0;
    __dpmi_simulate_real_mode_procedure_retf(&r);
    return r.h.bl ? 0 : (long)r.d.edx;
}

int main(int argc, char **argv)
{
    __dpmi_free_mem_info fi;
    __dpmi_meminfo m;
    unsigned long got = 0;
    const char *v = getenv("GLOSPROF"), *p = getenv("PATH");
    int out = argc > 1 && !strcmp(argv[1], "stdout");
    long x = out ? xms_free() : 0;
    char line[160];

    if (argc > 1 && !strcmp(argv[1], "args")) {  /* (2026-12-11) PROFCHK args ...: how many it was given, and the
                                                   last: a line longer than DOS's 126 characters comes whole (its
                                                   environment's CMDLINE, DJGPP's start-up's when the tail says 127) */
        size_t t = 0;
        int k;
        for (k = 2; k < argc; k++)
            t += strlen(argv[k]) + 1;
        printf("HX-ARGS argc=%d total=%u last=%s\n", argc, (unsigned)t, argc > 2 ? argv[argc - 1] : "-");
        return 0;
    }
    if (argc > 2 && !strcmp(argv[1], "env")) {   /* (2026-12-10) PROFCHK env NAME: the variable on stdout, alone:
                                                   "HX-ENV NAME=value" or "HX-ENV NAME -" (GLOS_CPURATE, cpurate's case) */
        const char *e = getenv(argv[2]);
        printf("HX-ENV %s%s%s\n", argv[2], e ? "=" : " ", e ? e : "-");
        return 0;
    }
    __dpmi_get_free_memory_information(&fi);
    while (got < 256ul * 1024) {
        m.size = 256 * 1024;
        if (__dpmi_allocate_memory(&m) != 0)
            break;
        got += 256;
    }
    if (out) {
        printf("HX-PROF var=%s path=%.8s largest=%lu got=%lu xms=%ld\n", v ? v : "-", p ? p : "-",
               fi.largest_available_free_block_in_bytes / 1024, got, x);
        return 0;
    }
    snprintf(line, sizeof line, "HX-PROF var=%s path=%.8s largest=%lu got=%lu\r\n", v ? v : "-", p ? p : "-",
             fi.largest_available_free_block_in_bytes / 1024, got);
    ser(line);
    return 0;
}
