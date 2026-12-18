/* "May we end?" (API 2.39): the asking's state (endask.h; docs/v1/end-session.md). No kernel calls: the host test's
 * as much as the kernel's. */
#include <string.h>

#include "endask.h"

#define END_NO     0u                   /* (GLOS_END_NO, GLOS_END_YES, GLOS_END_ASKING: include/glos/api.h's) */
#define END_YES    1u
#define END_ASKING 2u

u32 endask_begin(struct endask *e, u32 *next_ask, u32 why, u32 now, const u32 *ids, const char (*names)[16], u32 n)
{
    u32 i;
    if (e->ask)
        return 0;
    memset(e, 0, sizeof *e);
    if (!++*next_ask)                           /* (never 0: that is "none on") */
        ++*next_ask;
    e->ask = *next_ask;
    e->why = why;
    e->n = n < ENDASK_MAX ? n : ENDASK_MAX;
    for (i = 0; i < e->n; i++) {
        e->m[i].id = ids[i];
        e->m[i].state = EA_ASKED;
        e->m[i].since = now;
        memcpy(e->m[i].name, names[i], sizeof e->m[i].name);
        e->m[i].name[sizeof e->m[i].name - 1] = 0;
    }
    return e->ask;
}

static struct endask_member *member(struct endask *e, u32 id)
{
    u32 i;
    for (i = 0; i < e->n; i++)
        if (e->m[i].id == id)
            return &e->m[i];
    return 0;
}

int endask_answer(struct endask *e, u32 id, u32 ask, u32 answer, u32 now)
{
    struct endask_member *m;
    if (!e->ask || ask != e->ask)
        return ENDASK_E_HANDLE;                 /* (no asking now, or an earlier one's number) */
    if (!(m = member(e, id)) || m->state == EA_YES || m->state == EA_NO)
        return ENDASK_E_REFUSED;                /* (not asked, or its answer final) */
    if (answer > END_ASKING)
        return ENDASK_E_ARGUMENT;
    if (answer == END_ASKING) {
        if (m->state == EA_ASKED)
            m->state = EA_ASKING, m->since = now;
        return 0;
    }
    m->state = answer == END_YES ? EA_YES : EA_NO;
    m->silent = 0;
    return 0;
}

void endask_gone(struct endask *e, u32 id)
{
    struct endask_member *m = e->ask ? member(e, id) : 0;
    if (m && m->state != EA_NO && m->state != EA_YES)
        m->state = EA_YES, m->gone = 1;
}

int endask_turn(struct endask *e, u32 now, int (*modified)(u32 id))
{
    u32 i, open = 0, no = 0;
    if (!e->ask)
        return EA_ENDING;
    for (i = 0; i < e->n; i++) {
        struct endask_member *m = &e->m[i];
        if (m->state == EA_ASKED && now - m->since >= ENDASK_ANSWER) {
            if (modified && modified(m->id))    /* (a busy app with unsaved work: its user's 5 minutes) */
                m->state = EA_ASKING, m->since = now;
            else
                m->state = EA_YES, m->silent = 1;
        }
        if (m->state == EA_ASKING && now - m->since >= ENDASK_USER)
            m->state = EA_NO;                   /* (nobody answered: nothing ends, the work kept) */
        if (m->state == EA_ASKED || m->state == EA_ASKING)
            open++;
        else if (m->state == EA_NO)
            no++;
    }
    if (open)
        return EA_ON;
    return no ? EA_REFUSED : EA_ENDING;
}

void endask_anyway(struct endask *e)
{
    u32 i;
    for (i = 0; i < e->n; i++)
        if (e->m[i].state == EA_ASKED || e->m[i].state == EA_ASKING)
            e->m[i].state = EA_YES;
}

u32 endask_names(const struct endask *e, int state, char *out, u32 room)
{
    u32 i, k = 0, at = 0;
    if (room)
        out[0] = 0;
    for (i = 0; i < e->n; i++) {
        const char *p = e->m[i].name;
        u32 len = (u32)strlen(p);
        if (e->m[i].state != state)
            continue;
        if (at + (k ? 2 : 0) + len + 1 <= room) {
            if (k)
                out[at++] = ',', out[at++] = ' ';
            memcpy(out + at, p, len + 1);
            at += len;
        }
        k++;
    }
    return k;
}

void endask_end(struct endask *e)
{
    e->ask = 0;
    e->n = 0;
}
