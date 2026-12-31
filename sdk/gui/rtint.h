/* The rich-text document's insides (the parity plan's item 1, step R2): sdk/gui/rtext.c (the document, its edits and
 * their undo), sdk/gui/rtfile.c (GRT, docs/v1/grt.md). include/glos/gui.h has the app's side, gui_rtext_*.
 *
 * The text is a piece table (piece.h, the code editor's): paragraphs are its lines. Formats are kept once each in the
 * document (interned, counted): a run, a paragraph and an undo step hold a counted pointer, so two formats are the
 * same when their pointers are. A picture is a counted record of its own, shared by the formats (and documents) that
 * name it; its bytes and pixels are counted blobs, which a picture shown at another size shares. */
#ifndef RTINT_H
#define RTINT_H

#include "guiint.h"
#include "piece.h"

/* ---- formats */
struct rt_blob {                        /* bytes shared by pictures (counted) */
    unsigned refs;
    unsigned long len;
    unsigned char b[1];
};
struct rt_pic {                         /* a picture (counted): what a U+FFFC shows */
    unsigned refs;
    char type[16];
    struct rt_blob *data;               /* its file's bytes */
    struct rt_blob *px;                 /* its pixels (w * h unsigneds), or NULL */
    int w, h, show_w, show_h;
    char *extra;                        /* GRT's attributes this version doesn't know (malloc'd), or NULL */
    long num;                           /* (rtfile.c's, while it reads or writes) its number in the file */
    int filled;                         /* (rtfile.c's, while it reads) its block was read */
};
struct rt_cval {                        /* a character format's value */
    int family, px;
    unsigned flags;                     /* GUI_RF_BOLD ... _LOWERED */
    unsigned rgb, back;
    struct rt_pic *pic;                 /* the picture a U+FFFC shows (one reference while interned), or NULL */
    char *extra;                        /* GRT's attributes this version doesn't know ("x=1 y"), or NULL */
};
struct rt_cf {                          /* ... interned */
    unsigned refs;
    struct rt_cval v;
};
struct rt_pval {                        /* a paragraph format's value */
    signed char kind, list, depth, align;
    short start, ntabs;
    short left, right, first, before, after, line;
    short tabs[GUI_RTABS];
    char *extra;
};
struct rt_pf {
    unsigned refs;
    struct rt_pval v;
};
#define RT_CF_FLAGS (GUI_RF_BOLD | GUI_RF_ITALIC | GUI_RF_UNDERLINE | GUI_RF_STRIKE | GUI_RF_RAISED | GUI_RF_LOWERED)

/* ---- runs: each byte's format, and the end's. runs[i] covers [at, runs[i + 1].at), the last up to the length and 1
   (the document's end, a paragraph mark of its own). Neighbours differ; runs[0].at is 0. (R3) A run's start is
   rt_run_at's: runs[i].at, and the document's `rshift` more from run `rfrom` on (a shift owed, as the paragraphs'
   starts have one). */
struct rt_run {
    unsigned long at;
    struct rt_cf *f;
};
struct rt_span {                        /* a list's run: so many bytes in a format (a reference held) */
    unsigned long len;
    struct rt_cf *f;
};
struct rt_list {
    int n;
    struct rt_span *s;
};

struct rt_step;
struct gui_rtext {
    struct ptable t;
    struct rt_run *runs;
    int nruns, rroom;
    struct rt_pf **paras;               /* one a paragraph (pt_lines) */
    long npara, proom;
    struct rt_cf **cfs;                 /* the interned formats */
    int ncf, cfroom;
    struct rt_pf **pfs;
    int npf, pfroom;
    struct gui_undo *undo;
    int busy;                           /* (an undo or a redo being done: its changes are no steps) */
    int group;                          /* gui_rtext_begin's depth */
    struct rt_step *pending;            /* ... the step it gathers, */
    char gname[40];                     /* ... its name */
    unsigned gbefore;                   /* ... and the state before it */
    unsigned changes, state, serial;
    void (*watch)(void *ctx, long para, long gone, long made);
    void *watch_ctx;
    /* GRT's (rtfile.c) */
    struct rt_cval base;                /* the base the file had (have_base), kept while some text has it */
    int have_base;
    char *lines;                        /* lines this version doesn't know, as read (with their '\n's), or NULL */
    /* (R3) The paragraphs' index: paragraph i starts at pst[i], and `shift` more from paragraph `from` on (a shift
       owed: typing in one place moves the starts after it by changing `shift` alone; another place settles the
       starts between the two). pst has room for proom paragraphs, as paras has. */
    long *pst;
    long from, shift;
    /* (R3) The view showing it (rtview.c's: its layout told which paragraphs changed, as `watch` is; -1 0 0 as the
       document is freed) */
    void (*lay_fn)(void *ctx, long para, long gone, long made);
    void *lay_ctx;
    /* (R3) The runs' starts from run rfrom on are rshift more than runs[].at says (rt_run_at) */
    int rfrom;
    long rshift;
};

static inline unsigned long rt_run_at(const struct gui_rtext *d, int i)
{
    return d->runs[i].at + (unsigned long)(i >= d->rfrom ? d->rshift : 0);
}

/* rtext.c's, for rtfile.c */
extern const struct rt_cval rt_default_cval;
extern const struct rt_pval rt_default_pval;
struct rt_cf *rt_cf_get(struct gui_rtext *d, const struct rt_cval *v); /* interned: a reference (NULL: no memory) */
void rt_cf_put(struct gui_rtext *d, struct rt_cf *f);
struct rt_pf *rt_pf_get(struct gui_rtext *d, const struct rt_pval *v);
void rt_pf_put(struct gui_rtext *d, struct rt_pf *f);
int rt_cval_same(const struct rt_cval *a, const struct rt_cval *b);
int rt_pval_same(const struct rt_pval *a, const struct rt_pval *b);
struct rt_pic *rt_pic_new(void);
void rt_pic_unref(struct rt_pic *p);
struct rt_blob *rt_blob_new(const void *b, unsigned long len);
void rt_blob_unref(struct rt_blob *b);
int rt_run_index(const struct gui_rtext *d, unsigned long at); /* the run byte `at` is in */
struct gui_rtext *rt_new(void);         /* an empty document, without its undo (NULL: no memory) */
void rt_free(struct gui_rtext *d);      /* ... freed (its undo with it, if it has one) */
/* d's contents replaced by from's (made by rt_new and filled), which is freed; d's undo cleared. */
void rt_take(struct gui_rtext *d, struct gui_rtext *from);
/* A document made by rt_new given its contents: text (n bytes, malloc'd: its own now), each byte's format and the
   end's (spans, n + 1 bytes in all, each a reference of d's: taken) and each paragraph's (paras, a reference of d's
   each: taken), its '\n's and 1. -1: no memory (nothing taken). */
int rt_install(struct gui_rtext *d, char *text, unsigned long n, const struct rt_span *spans, int nspans,
               struct rt_pf **paras, long npara);
int rt_utf8_ok(const unsigned char *s, unsigned long n);       /* UTF-8, no NUL, no surrogates or overlong forms */
long rt_para_start(const struct gui_rtext *d, long p);  /* (R3: the index's) where paragraph p starts (p < npara) */
long rt_para_of(const struct gui_rtext *d, unsigned long at);  /* the paragraph byte `at` is in (at <= the length) */
int rt_index_sound(const struct gui_rtext *d); /* (rtext_test's) the index is the text's: 1 */

#endif
