/* A loadable driver's object linked into memory (kmod.h; docs/v1/loadable-drivers-plan.md K0). From the ELF
 * specification (the System V ABI and its i386 supplement: ET_REL, SHT_REL, R_386_32 and R_386_PC32): its
 * allocated sections laid out one after the other, each at its own alignment, its symbols given addresses (a
 * section's base and its value, an absolute one's value, an undefined one's from the kernel's exports by name),
 * and each REL entry applied in place (the addend is the word already there). Everything about the object is
 * checked against its length before it is read: a damaged pack refuses, it never faults. Pure: no kernel calls,
 * host tested (tests/host/kmod_test.c). */
#include <string.h>

#include "kmod.h"
#include "../../loader/inflate.h"

#define ET_REL       1
#define EM_386       3
#define SHT_SYMTAB   2
#define SHT_STRTAB   3
#define SHT_RELA     4
#define SHT_NOBITS   8
#define SHT_REL      9
#define SHF_ALLOC    2u
#define SHN_UNDEF    0u
#define SHN_LORESERVE 0xFF00u
#define SHN_ABS      0xFFF1u
#define SHN_COMMON   0xFFF2u
#define STB_GLOBAL   1
#define STB_WEAK     2
#define R_386_NONE   0
#define R_386_32     1
#define R_386_PC32   2
#define R_386_PLT32  4
#define MAX_SECTIONS 128u

struct ehdr {
    u8 ident[16];
    u16 type, machine;
    u32 version, entry, phoff, shoff, flags;
    u16 ehsize, phentsize, phnum, shentsize, shnum, shstrndx;
};

struct shdr {
    u32 name, type, flags, addr, offset, size, link, info, addralign, entsize;
};

struct sym {
    u32 name, value, size;
    u8 info, other;
    u16 shndx;
};

static u32 rd32(const u8 *p) { return p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }

static void wr32(u8 *p, u32 v) { p[0] = (u8)v, p[1] = (u8)(v >> 8), p[2] = (u8)(v >> 16), p[3] = (u8)(v >> 24); }

/* A string of the table at strtab's section, NUL-ended within it: else 0. */
static const char *str_at(const u8 *obj, const struct shdr *t, u32 off)
{
    u32 i;
    if (off >= t->size)
        return 0;
    for (i = off; i < t->size; i++)
        if (!obj[t->offset + i])
            return (const char *)obj + t->offset + off;
    return 0;
}

static int fail(const char **why, const char **what, const char *w, const char *on)
{
    *why = w;
    *what = on ? on : "";
    return -1;
}

int kmod_link(const u8 *obj, u32 len, kmod_resolve res, kmod_alloc alloc, void *ctx, struct kmod_image *out,
              const char **why, const char **what)
{
    struct ehdr e;
    struct shdr sh[MAX_SECTIONS];
    u32 place[MAX_SECTIONS];                    /* each allocated section's offset from base */
    const struct shdr *symtab = 0, *symstr = 0, *names = 0;
    u32 i, k, size = 0, maxalign = 16, nsyms;
    u8 *base;

    memset(out, 0, sizeof *out);
    if (len < sizeof e)
        return fail(why, what, "short", "header");
    memcpy(&e, obj, sizeof e);
    if (memcmp(e.ident, "\177ELF", 4) || e.ident[4] != 1 || e.ident[5] != 1)
        return fail(why, what, "not-elf32-le", "header");
    if (e.type != ET_REL || e.machine != EM_386)
        return fail(why, what, "not-i386-relocatable", "header");
    if (e.shentsize != sizeof(struct shdr) || !e.shnum || e.shnum > MAX_SECTIONS || e.shstrndx >= e.shnum
        || e.shoff > len || (len - e.shoff) / sizeof(struct shdr) < e.shnum)
        return fail(why, what, "bad-sections", "header");
    memcpy(sh, obj + e.shoff, e.shnum * sizeof(struct shdr));
    for (i = 0; i < e.shnum; i++)               /* every section's bytes within the object */
        if (sh[i].type != SHT_NOBITS && sh[i].type != 0 && (sh[i].offset > len || sh[i].size > len - sh[i].offset))
            return fail(why, what, "bad-section", "");
    names = &sh[e.shstrndx];
    if (names->type != SHT_STRTAB)
        return fail(why, what, "bad-section-names", "");

    /* The layout: each allocated section at its alignment, one after the other. */
    for (i = 0; i < e.shnum; i++) {
        const char *n = str_at(obj, names, sh[i].name);
        u32 a = sh[i].addralign ? sh[i].addralign : 1;
        place[i] = 0;
        if (!(sh[i].flags & SHF_ALLOC))
            continue;
        if (n && (!strncmp(n, ".ctors", 6) || !strncmp(n, ".init_array", 11) || !strncmp(n, ".dtors", 6)
                  || !strncmp(n, ".fini_array", 11)))
            return fail(why, what, "constructors", n);  /* (nobody would run them) */
        if (a & (a - 1) || a > 4096)
            return fail(why, what, "bad-alignment", n);
        if (a > maxalign)
            maxalign = a;
        size = (size + a - 1) & ~(a - 1);
        place[i] = size;
        if (sh[i].size > 0x01000000u - size)
            return fail(why, what, "too-big", n);
        size += sh[i].size;
    }
    if (!size)
        return fail(why, what, "empty", "");
    if (!(out->raw = alloc(ctx, size + maxalign)))
        return fail(why, what, "no-memory", "");
    base = (u8 *)(((u32)(unsigned long)out->raw + maxalign - 1) & ~(maxalign - 1));
    out->base = base;
    out->size = size;
    for (i = 0; i < e.shnum; i++)
        if ((sh[i].flags & SHF_ALLOC) && sh[i].type != SHT_NOBITS)
            memcpy(base + place[i], obj + sh[i].offset, sh[i].size);
        else if (sh[i].flags & SHF_ALLOC)
            memset(base + place[i], 0, sh[i].size);

    /* The symbol table: one. */
    for (i = 0; i < e.shnum; i++)
        if (sh[i].type == SHT_SYMTAB) {
            if (symtab)
                return fail(why, what, "two-symbol-tables", "");
            symtab = &sh[i];
        }
    if (!symtab || symtab->entsize != sizeof(struct sym) || symtab->link >= e.shnum
        || sh[symtab->link].type != SHT_STRTAB)
        return fail(why, what, "no-symbols", "");
    symstr = &sh[symtab->link];
    nsyms = symtab->size / sizeof(struct sym);

    /* Each REL section's entries applied to its section's bytes in memory. */
    for (i = 0; i < e.shnum; i++) {
        const struct shdr *r = &sh[i];
        if (r->type == SHT_RELA)
            return fail(why, what, "rela", str_at(obj, names, r->name));
        if (r->type != SHT_REL || r->info >= e.shnum || !(sh[r->info].flags & SHF_ALLOC))
            continue;                           /* (a debug section's relocations: not loaded) */
        if (r->link != (u32)(symtab - sh) || r->entsize != 8)
            return fail(why, what, "bad-relocations", str_at(obj, names, r->name));
        for (k = 0; k + 8 <= r->size; k += 8) {
            u32 off = rd32(obj + r->offset + k), info = rd32(obj + r->offset + k + 4), sidx = info >> 8, s;
            u32 type = info & 0xFF, at;
            struct sym y;
            const char *n;
            if (type == R_386_NONE)
                continue;
            if (sh[r->info].type == SHT_NOBITS || off > sh[r->info].size || sh[r->info].size - off < 4)
                return fail(why, what, "relocation-outside", str_at(obj, names, sh[r->info].name));
            if (sidx >= nsyms)
                return fail(why, what, "bad-symbol", "");
            memcpy(&y, obj + symtab->offset + sidx * sizeof y, sizeof y);
            n = str_at(obj, symstr, y.name);
            if (y.shndx == SHN_UNDEF) {
                if (!n || !*n || !(s = res(ctx, n))) {
                    if ((y.info >> 4) == STB_WEAK)
                        s = 0;
                    else
                        return fail(why, what, "unresolved", n);
                }
            } else if (y.shndx == SHN_ABS) {
                s = y.value;
            } else if (y.shndx == SHN_COMMON) {
                return fail(why, what, "common", n);    /* (built without -fno-common) */
            } else if (y.shndx >= e.shnum || y.shndx >= SHN_LORESERVE || !(sh[y.shndx].flags & SHF_ALLOC)) {
                return fail(why, what, "symbol-not-loaded", n);
            } else {
                s = (u32)(unsigned long)base + place[y.shndx] + y.value;
            }
            at = place[r->info] + off;
            if (type == R_386_32)
                wr32(base + at, rd32(base + at) + s);
            else if (type == R_386_PC32 || type == R_386_PLT32)
                wr32(base + at, rd32(base + at) + s - ((u32)(unsigned long)base + at));
            else {
                static char t[4];
                t[0] = (char)('0' + type / 100 % 10), t[1] = (char)('0' + type / 10 % 10);
                t[2] = (char)('0' + type % 10), t[3] = 0;
                return fail(why, what, "relocation-type", t);
            }
        }
    }

    /* Its glos_kmod: a global symbol of a loaded section, checked. */
    for (k = 0; k < nsyms; k++) {
        struct sym y;
        const char *n;
        memcpy(&y, obj + symtab->offset + k * sizeof y, sizeof y);
        n = str_at(obj, symstr, y.name);
        if (!n || strcmp(n, "glos_kmod") || (y.info >> 4) != STB_GLOBAL)
            continue;
        if (y.shndx >= e.shnum || !(sh[y.shndx].flags & SHF_ALLOC) || y.value > sh[y.shndx].size
            || sh[y.shndx].size - y.value < sizeof(struct kmod))
            return fail(why, what, "bad-header", n);
        out->head = (const struct kmod *)(base + place[y.shndx] + y.value);
        break;
    }
    if (!out->head)
        return fail(why, what, "no-header", "glos_kmod");
    if (out->head->magic != KMOD_MAGIC)
        return fail(why, what, "bad-header", "magic");
    if (out->head->abi != KMOD_ABI)
        return fail(why, what, "abi", out->head->name[0] ? out->head->name : "");
    if (!out->head->start)
        return fail(why, what, "no-start", out->head->name);
    *why = *what = "";
    return 0;
}

/* ---- the pack */

int kpack_trailer(const struct kpack_trailer *t, u32 file_len, u32 stamp, const char **why)
{
    if (file_len < sizeof *t || t->magic != KPACK_TRAILER) {
        *why = "no-pack";
        return -1;
    }
    if ((t->flags & ~KPACK_DEFLATED) || t->off > file_len - sizeof *t || t->len != file_len - sizeof *t - t->off
        || t->len < sizeof(struct kpack_head)) {
        *why = "bad-trailer";
        return -1;
    }
    if (t->stamp != stamp) {
        *why = "other-build";
        return -1;
    }
    *why = "";
    return 0;
}

u32 kpack_adler(const u8 *p, u32 n)
{
    u32 a = 1, b = 0, i;
    for (i = 0; i < n; i++) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return b << 16 | a;
}

int kpack_check(const u8 *pack, u32 len, const char **why)
{
    struct kpack_head h;
    u32 i;
    if (len < sizeof h) {
        *why = "short";
        return -1;
    }
    memcpy(&h, pack, sizeof h);
    if (h.magic != KPACK_MAGIC) {
        *why = "not-a-pack";
        return -1;
    }
    if (h.bytes > len || h.bytes < sizeof h || h.count > (h.bytes - sizeof h) / sizeof(struct kpack_entry)) {
        *why = "bad-size";
        return -1;
    }
    if (kpack_adler(pack + sizeof h, h.bytes - sizeof h) != h.adler) {
        *why = "bad-sum";
        return -1;
    }
    for (i = 0; i < h.count; i++) {
        const struct kpack_entry *e = kpack_entry(pack, i);
        u32 j;
        for (j = 0; j < sizeof e->name && e->name[j]; j++)
            ;
        if (j == sizeof e->name || !j || e->off > h.bytes || e->len > h.bytes - e->off
            || e->off < sizeof h + h.count * sizeof *e || kpack_adler(pack + e->off, e->len) != e->adler) {
            *why = "bad-entry";
            return -1;
        }
    }
    *why = "";
    return 0;
}

const struct kpack_entry *kpack_entry(const u8 *pack, u32 i)
{
    return (const struct kpack_entry *)(pack + sizeof(struct kpack_head) + i * sizeof(struct kpack_entry));
}

/* ---- (2026-12-18, kpackz) a pack stored deflated */

u32 kpack_raw_size(const u8 *stored, u32 len)
{
    struct kpack_zhead z;
    if (len < sizeof z)
        return 0;
    memcpy(&z, stored, sizeof z);
    return z.magic == KPACK_ZMAGIC && z.bytes == len ? z.raw : 0;
}

struct unpack { const u8 *in; u32 in_n; u8 *out; u32 room, got; u8 *win; };

static unsigned un_fill(const unsigned char **p, void *ctx)
{
    struct unpack *u = ctx;
    unsigned n = u->in_n;
    *p = u->in;
    u->in_n = 0;                                /* (all of it at once: the stored pack is in memory) */
    return n;
}

static int un_flush(unsigned n, void *ctx)
{
    struct unpack *u = ctx;
    if (n > u->room - u->got)
        return 1;                               /* (more than the head said: stop) */
    memcpy(u->out + u->got, u->win, n);
    u->got += n;
    return 0;
}

int kpack_unpack(const u8 *stored, u32 len, u8 *out, u32 room, void *state, u8 *window, const char **why)
{
    struct kpack_zhead z;
    struct unpack u;
    u32 raw = kpack_raw_size(stored, len);
    if (!raw || raw > room || raw < sizeof(struct kpack_head)) {
        *why = "bad-zhead";
        return -1;
    }
    memcpy(&z, stored, sizeof z);
    u.in = stored + sizeof z, u.in_n = len - sizeof z, u.out = out, u.room = raw, u.got = 0, u.win = window;
    if (inflate_stream_r(state, un_fill, un_flush, &u, window) != 0) {
        *why = "bad-deflate";
        return -1;
    }
    if (u.got != raw || kpack_adler(out, raw) != z.raw_adler) {
        *why = "bad-raw";
        return -1;
    }
    *why = "";
    return 0;
}
