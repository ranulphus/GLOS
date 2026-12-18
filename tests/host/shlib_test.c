/* GUI.SHL's header (include/glos/shlib.h; docs/v1/shared-toolkit-plan.md 3.2; step S1), in make host-test:
 *
 *   shlib_test FILE            (build/sdk/GUI.SHL, made by make shlib)
 *
 * The built library is read as the kernel will read it, its sizes printed for the record, and copies of it doctored
 * one way each are refused, each for its own reason: the magic, `at`, the sizes (a part over its 2 MB, a file shorter
 * or longer than its header says, the cut-short copy among them), the spare words, the CRC (a byte of the payload,
 * the CRC itself).
 *
 * shl_parse below is the host's stand-in for the kernel's parser (kernel/dpmi/shlib.c, step S2), against the same
 * struct: S2 compiles the kernel's own here in its place, as vds_test compiles kernel/vm/vds.c.
 *
 * And the library's start, __gui_lib_start (sdk/gui/shlib.c, compiled here for the host), over tables as
 * tools/mkshlib.py's imps.s makes them: a 1.1 library of three imports, the third with a fallback. An app built for 1.1
 * has its own three in the slots; one built for 1.0 (two) gets the fallback in the third; one that leaves out an
 * import with no fallback, or needs 1.2, is refused. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "glos/shlib.h"

static int failures;

int __gui_lib_start(const void *const *imports, unsigned count, unsigned need);        /* sdk/gui/shlib.c */
extern unsigned __gui_app_minor;
static int app_a, app_b, app_c, fb_c;   /* (their addresses stand for the app's functions and the fallback) */
const void *__gui_imp[3];
const void *const __gui_imp_fallback[3] = { 0, 0, &fb_c };
const unsigned __gui_imp_count = 3;
const unsigned __gui_lib_minor = 1;
static int styles_put;                  /* (the parity plan's S6: the library's start puts resources' styles to use) */
void gui_res_styles(void);
void gui_res_styles(void) { styles_put++; }

static void lib_start(const char *what, const void *const *imports, unsigned count, unsigned need, int want,
                      const void *s0, const void *s1, const void *s2)
{
    int r;
    __gui_imp[0] = __gui_imp[1] = __gui_imp[2] = 0;
    __gui_app_minor = 99;
    styles_put = 0;
    r = __gui_lib_start(imports, count, need);
    if (r != want || (want == 0 && (__gui_imp[0] != s0 || __gui_imp[1] != s1 || __gui_imp[2] != s2
                                    || __gui_app_minor != need || styles_put != 1))) {
        printf("shlib_test: FAIL __gui_lib_start, %s: %d, slots %s%s%s, the app's minor %u\n", what, r,
               __gui_imp[0] == s0 ? "a" : "?", __gui_imp[1] == s1 ? "b" : "?",
               __gui_imp[2] == s2 ? (s2 == &fb_c ? "F" : "c") : "?", __gui_app_minor);
        failures++;
    }
}

static void lib_start_cases(void)
{
    const void *const app[4] = { &app_a, &app_b, &app_c, &app_a };
    lib_start("an app of 1.1", app, 3, 1, 0, &app_a, &app_b, &app_c);
    lib_start("an app of 1.0: the fallback in the third", app, 2, 0, 0, &app_a, &app_b, &fb_c);
    lib_start("an import of 1.0 left out", app, 1, 0, -1, 0, 0, 0);
    lib_start("an app needing 1.2", app, 3, 2, -1, 0, 0, 0);
    lib_start("an app with an import more: the library's three", app, 4, 1, 0, &app_a, &app_b, &app_c);
    printf("shlib_test: __gui_lib_start: an app's imports in the slots, an older app's missing ones the fallbacks; "
           "resources' styles put to use\n");
}

static unsigned crc32(const unsigned char *p, size_t n)
{
    unsigned c = 0xFFFFFFFFu;
    while (n--) {
        int k;
        c ^= *p++;
        for (k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

/* NULL, the file is good (its header in *h); or what is wrong with it */
static const char *shl_parse(const unsigned char *file, size_t len, struct glos_shl_header *h)
{
    if (len < GLOS_SHL_HEADER)
        return "short";
    memcpy(h, file, sizeof *h);
    if (memcmp(h->magic, GLOS_SHL_MAGIC, GLOS_SHL_MAGIC_LEN) != 0)
        return "magic";
    if (h->at != GLOS_MOD_AT)
        return "at";
    if (h->code > GLOS_MOD_PART || h->data > GLOS_MOD_PART || h->bss > GLOS_MOD_PART - h->data)
        return "sizes";
    if (len != (size_t)GLOS_SHL_HEADER + h->code + h->data)
        return "length";
    if (h->spare[0] || h->spare[1] || h->spare[2])
        return "spare";
    if (crc32(file + GLOS_SHL_HEADER, len - GLOS_SHL_HEADER) != h->crc)
        return "crc";
    return NULL;
}

static void put32(unsigned char *p, unsigned v)
{
    memcpy(p, &v, 4);
}

static unsigned get32(const unsigned char *p)
{
    unsigned v;
    memcpy(&v, p, 4);
    return v;
}

/* a copy of the file with one thing changed, refused for `want` */
static void doctored(const char *what, const unsigned char *file, size_t len, size_t newlen, unsigned at, int add,
                     unsigned value, const char *want)
{
    unsigned char *copy = malloc(len + 16);
    struct glos_shl_header h;
    const char *why;
    memcpy(copy, file, len);
    memset(copy + len, 0, 16);
    if (add)
        put32(copy + at, get32(copy + at) + value);
    else if (at < len)
        copy[at] ^= (unsigned char)value;
    why = shl_parse(copy, newlen, &h);
    if (!why || strcmp(why, want) != 0) {
        printf("shlib_test: FAIL %s: %s, not refused for its %s\n", what, why ? why : "taken", want);
        failures++;
    }
    free(copy);
}

#define OFF(f) ((unsigned)__builtin_offsetof(struct glos_shl_header, f))

int main(int argc, char **argv)
{
    FILE *f;
    unsigned char *file;
    long len;
    struct glos_shl_header h;
    const char *why;
    char name[GLOS_SHL_NAME_LEN + 1];
    if (argc != 2) {
        fprintf(stderr, "usage: shlib_test GUI.SHL\n");
        return 2;
    }
    if (!(f = fopen(argv[1], "rb")) || fseek(f, 0, SEEK_END) != 0 || (len = ftell(f)) < 0) {
        printf("shlib_test: FAIL %s: can't be read (make shlib)\n", argv[1]);
        return 1;
    }
    rewind(f);
    file = malloc((size_t)len + 1);
    if (fread(file, 1, (size_t)len, f) != (size_t)len) {
        printf("shlib_test: FAIL %s: can't be read\n", argv[1]);
        return 1;
    }
    fclose(f);

    if ((why = shl_parse(file, (size_t)len, &h)) != NULL) {
        printf("shlib_test: FAIL %s refused as built: %s\n", argv[1], why);
        return 1;
    }
    memcpy(name, h.name, GLOS_SHL_NAME_LEN);
    name[GLOS_SHL_NAME_LEN] = 0;
    if (strcmp(name, "GUI") != 0 || h.major != 1 || !h.exports || !h.imports || !h.stamp) {
        printf("shlib_test: FAIL %s: name '%s', %u.%u, %u slots, %u imports, stamp %08x\n", argv[1], name, h.major,
               h.minor, h.exports, h.imports, h.stamp);
        failures++;
    }
    /* (the jump table after the read-only exports' 4 KB, plan 2.1: slot 0 a jump to the library's start) */
    if (h.code < 0x1000 + 8u * h.exports || file[GLOS_SHL_HEADER + 0x1000] != 0xE9) {
        printf("shlib_test: FAIL %s: no jump at the jump table's start (code offset 1000h)\n", argv[1]);
        failures++;
    }
    printf("shlib_test: %s %s %u.%u: code %u, data %u, bss %u bytes (payload %u, file %ld); %u slots, %u imports; "
           "stamp %08x, crc %08x\n", argv[1], name, h.major, h.minor, h.code, h.data, h.bss, h.code + h.data, len,
           h.exports, h.imports, h.stamp, h.crc);

    doctored("magic", file, (size_t)len, (size_t)len, 0, 0, 0x20, "magic");
    doctored("magic's newline", file, (size_t)len, (size_t)len, 7, 0, 0x0A ^ 0x0D, "magic");
    doctored("at another offset", file, (size_t)len, (size_t)len, OFF(at), 1, 0x1000, "at");
    doctored("at 0", file, (size_t)len, (size_t)len, OFF(at), 1, 0u - GLOS_MOD_AT, "at");
    doctored("code over 2 MB", file, (size_t)len, (size_t)len, OFF(code), 1, GLOS_MOD_PART, "sizes");
    doctored("bss over the data's 2 MB", file, (size_t)len, (size_t)len, OFF(bss), 1, GLOS_MOD_PART, "sizes");
    doctored("data over 2 MB", file, (size_t)len, (size_t)len, OFF(data), 1, GLOS_MOD_PART, "sizes");
    doctored("code a byte more than the file has", file, (size_t)len, (size_t)len, OFF(code), 1, 1, "length");
    doctored("data a byte less", file, (size_t)len, (size_t)len, OFF(data), 1, 0xFFFFFFFFu, "length");
    doctored("cut short (a failed copy)", file, (size_t)len, (size_t)len - 4096, 0, 1, 0, "length");
    doctored("a byte too many", file, (size_t)len, (size_t)len + 1, 0, 1, 0, "length");
    doctored("the header alone", file, (size_t)len, GLOS_SHL_HEADER, 0, 1, 0, "length");
    doctored("half a header", file, (size_t)len, GLOS_SHL_HEADER / 2, 0, 1, 0, "short");
    doctored("a spare word", file, (size_t)len, (size_t)len, OFF(spare) + 4, 1, 1, "spare");
    doctored("a byte of the code", file, (size_t)len, (size_t)len, GLOS_SHL_HEADER + 0x1001, 0, 0x01, "crc");
    doctored("the data's last byte", file, (size_t)len, (size_t)len, (unsigned)len - 1, 0, 0x80, "crc");
    doctored("the CRC", file, (size_t)len, (size_t)len, OFF(crc), 1, 1, "crc");
    free(file);
    lib_start_cases();
    printf("shlib_test: %d failures\n", failures);
    return failures != 0;
}
