/* The loader's 32-bit unpacker for an LZMA-packed GLOSK.BIN ("GLOL", tools/packkernel.py --lzma; 2026-12-24):
 * built by the kernel's compiler into a flat, position-independent blob (loader/unpack32.S and unpack32.c, with
 * the LZMA SDK's decoder, third_party/lzma/LzmaDec.c), carried in GLOSLDR.SYS as bytes, copied by the loader to
 * extended memory and entered through pm_enter (stub.asm) with paging off: flat 4 GB segments, physical addresses. It unpacks the stream into the
 * image's place, puts its calls back (packkernel.py's rule, 32 KB at a time), and comes back to real mode through
 * _pm_ret with the image's Adler-32 in EAX (UNPACK32_BAD if the stream is damaged). Shared by both compilers:
 * the block's fields are 32 bits in each. */
#ifndef GLOS_UNPACK32_H
#define GLOS_UNPACK32_H

#ifdef __WATCOMC__
typedef unsigned long unpack32_u32;
#else
typedef unsigned int unpack32_u32;
#endif

#define UNPACK32_BAD 0xFFFFFFFFUL               /* (no Adler-32 is: both its halves are below 65521) */

/* The stream's settings (tools/packkernel.py's lzma_stream: raw LZMA1, no header of its own) */
#define UNPACK32_LC 3
#define UNPACK32_LP 0
#define UNPACK32_PB 2
#define UNPACK32_DICT 0x400000UL                /* (4 MB: more than the whole image) */
#define UNPACK32_ROOM 0x8000UL                  /* the decoder's room: its probabilities, ~16 KB for lc 3 */

struct unpack32_args {                          /* (at ESI on entry; the first two fields' places are unpack32.S's) */
    unpack32_u32 stack_top;                     /* 0: the unpacker's own stack (ESP) */
    unpack32_u32 ret_off;                       /* 4: _pm_ret's offset in the stub's segment (selector 38h) */
    unpack32_u32 out, out_size;                 /* the image's place and size */
    unpack32_u32 in, in_size;                   /* the stream */
    unpack32_u32 state, state_size;             /* the decoder's room (UNPACK32_ROOM bytes) */
};

#endif
