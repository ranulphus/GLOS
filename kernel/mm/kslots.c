/* The kmap window's slots (kslots.h). */
#include "kslots.h"

int kslots_take(struct kslots *k)
{
    u32 i, s, w;

    for (i = 0; i < KSLOTS; i++) {
        s = (k->next + i) % KSLOTS;
        w = k->held[s >> 5];
        if (w == 0xFFFFFFFFu && !(s & 31)) {    /* (a word of 32 held: past it at once) */
            i += 31;
            continue;
        }
        if (!(w & (1u << (s & 31)))) {
            k->held[s >> 5] = w | 1u << (s & 31);
            k->next = (s + 1) % KSLOTS;
            if (++k->n > k->peak)
                k->peak = k->n;
            return (int)s;
        }
    }
    return -1;
}

int kslots_give(struct kslots *k, u32 slot)
{
    if (slot >= KSLOTS || !(k->held[slot >> 5] & (1u << (slot & 31))))
        return -1;
    k->held[slot >> 5] &= ~(1u << (slot & 31));
    k->n--;
    return 0;
}
