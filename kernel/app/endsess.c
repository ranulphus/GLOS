/* "May we end?" (API 2.40, docs/v1/end-session.md): the kernel's side of the asking. endask.c keeps its state (and
 * its host test drives it); here the apps asked are found, told (GLOS_EV_QUERY_END, GLOS_EV_END_CANCELLED) and
 * heard (CORE END), and the asker (sshd's glos reboot, glos restart, glos exit) looks now and then (end_poll),
 * which turns the deadlines: 5 s to answer, 5 minutes after ASKING, silence YES unless a window is modified. One
 * asking at a time. The state is touched with interrupts off: the apps' calls, their ends and the asker are
 * different threads. */
#include <string.h>

#include "api2int.h"
#include "app.h"
#include "appint.h"
#include "desk.h"
#include "endask.h"
#include "endsess.h"
#include "io.h"
#include "kprintf.h"
#include "timer.h"

#define END_STALE (60u * 1024u)                 /* ticks an asker may not look before its asking is dropped */

static struct endask ea;
static u32 next_ask, looked_at;
static u8 mod_now[ENDASK_MAX];                  /* (end_poll's) each member's modified window, looked up before */
static u8 told[ENDASK_MAX];                     /* (end_news's) each member's state as last told */

static void tell(u32 id, u32 kind, u32 ask, u32 why)   /* (interrupts off) */
{
    struct app *a = app_by_id(id);
    struct glos_ev_query_end ev;                /* (END_CANCELLED's is its first part) */
    if (!a || !a->v2)
        return;
    memset(&ev, 0, sizeof ev);
    ev.ev.size = kind == GLOS_EV_QUERY_END ? sizeof ev : sizeof(struct glos_ev_end_cancelled);
    ev.ev.kind = kind;
    ev.ask = ask;
    ev.why = why;
    a2_post(a, &ev.ev, 0);
}

static void cancelled(void)                     /* (interrupts off) the asked apps told; the asking over */
{
    u32 i;
    for (i = 0; i < ea.n; i++)
        tell(ea.m[i].id, GLOS_EV_END_CANCELLED, ea.ask, 0);
    endask_end(&ea);
}

u32 end_ask(u32 why, u32 *asked)
{
    void *owners[64];
    u32 ids[ENDASK_MAX], n, ask, i, f, stale = 0;
    char names[ENDASK_MAX][16];
    u32 no = desk_owners(owners, 64);           /* (the desk's lock: before interrupts go off) */
    f = irq_save();
    if (ea.ask && timer_ticks() - looked_at > END_STALE) {
        stale = ea.ask;                         /* (its asker went without a drop: none should) */
        cancelled();
    }
    if (ea.ask) {
        irq_restore(f);
        return 0;
    }
    n = app_askable(owners, no, ids, names, ENDASK_MAX);
    ask = endask_begin(&ea, &next_ask, why, timer_ticks(), ids, (const char (*)[16])names, n);
    looked_at = timer_ticks();
    for (i = 0; i < ea.n; i++) {
        told[i] = EA_ASKED;
        tell(ea.m[i].id, GLOS_EV_QUERY_END, ask, why);
    }
    irq_restore(f);
    if (asked)
        *asked = n < ENDASK_MAX ? n : ENDASK_MAX;
    if (stale)
        kprintf("GLOS-SESSION end-ask=%u dropped: its asker stopped looking\n", stale);
    kprintf("GLOS-SESSION end-ask=%u why=%u apps=%u\n", ask, why, n);
    return ask;
}

static int modified(u32 id)                     /* (endask_turn's: from mod_now, looked up before) */
{
    u32 i;
    for (i = 0; i < ea.n; i++)
        if (ea.m[i].id == id)
            return mod_now[i];
    return 0;
}

static void news_into(char *news, u32 room)    /* (interrupts off) */
{
    u32 i, at = 0;
    if (!room)
        return;
    news[0] = 0;
    for (i = 0; i < ea.n; i++) {
        const struct endask_member *m = &ea.m[i];
        char line[64];
        u32 len;
        if (m->state == told[i])
            continue;
        if (m->state == EA_ASKING)
            ksnprintf(line, sizeof line, "waiting for %s (asking its user)\n", m->name);
        else if (m->state == EA_NO)
            ksnprintf(line, sizeof line, "%s said no\n", m->name);
        else if (m->gone)
            ksnprintf(line, sizeof line, "%s ended\n", m->name);
        else if (m->silent)
            ksnprintf(line, sizeof line, "%s didn't answer: taken as yes\n", m->name);
        else
            ksnprintf(line, sizeof line, "%s said yes\n", m->name);
        len = (u32)strlen(line);
        if (at + len + 1 > room)
            break;                              /* (the rest next time) */
        memcpy(news + at, line, len + 1);
        at += len;
        told[i] = m->state;
    }
}

int end_poll(u32 ask, char *names, u32 room, char *news, u32 nroom)
{
    void *who[ENDASK_MAX];
    u32 i, n, f;
    int r;
    if (room)
        names[0] = 0;
    if (nroom)
        news[0] = 0;
    f = irq_save();
    if (!ask || ea.ask != ask) {
        irq_restore(f);
        return END_GONE;
    }
    n = ea.n;
    for (i = 0; i < n; i++)
        who[i] = app_by_id(ea.m[i].id);
    irq_restore(f);
    for (i = 0; i < n; i++)                     /* (the desk's lock: interrupts on; an app ended since is compared,
                                                   not followed) */
        mod_now[i] = who[i] && desk_owner_modified(who[i]);
    f = irq_save();
    if (ea.ask != ask) {
        irq_restore(f);
        return END_GONE;
    }
    looked_at = timer_ticks();
    r = endask_turn(&ea, timer_ticks(), modified);
    news_into(news, nroom);                     /* (before an outcome ends the asking) */
    if (r == EA_REFUSED) {
        endask_names(&ea, EA_NO, names, room);
        cancelled();
    } else if (r == EA_ENDING) {
        endask_end(&ea);
    }
    irq_restore(f);
    if (r == EA_REFUSED)
        kprintf("GLOS-SESSION end-ask=%u refused by %s\n", ask, names);
    else if (r == EA_ENDING)
        kprintf("GLOS-SESSION end-ask=%u may end\n", ask);
    return r == EA_REFUSED ? END_REFUSED : r == EA_ENDING ? END_ENDING : END_ON;
}

void end_drop(u32 ask)
{
    u32 f = irq_save();
    int was = ask && ea.ask == ask;
    if (was)
        cancelled();
    irq_restore(f);
    if (was)
        kprintf("GLOS-SESSION end-ask=%u dropped: its asker went\n", ask);
}

int end_answer(struct app *a, u32 ask, u32 answer)
{
    u32 f = irq_save();
    int r = endask_answer(&ea, a->id, ask, answer, timer_ticks());
    irq_restore(f);
    return r == ENDASK_E_HANDLE ? GLOS_E_HANDLE : r == ENDASK_E_REFUSED ? GLOS_E_REFUSED
         : r == ENDASK_E_ARGUMENT ? GLOS_E_ARGUMENT : 0;
}

void end_gone(u32 id)
{
    u32 f = irq_save();
    endask_gone(&ea, id);
    irq_restore(f);
}

u32 end_waiting(char *names, u32 room)
{
    char more[160];
    u32 f = irq_save(), k = 0, i, at, len;
    if (room)
        names[0] = 0;
    if (ea.ask) {
        endask_names(&ea, EA_ASKED, names, room);
        endask_names(&ea, EA_ASKING, more, sizeof more);
        at = room ? (u32)strlen(names) : 0;
        len = (u32)strlen(more);
        if (len && at + (at ? 2 : 0) + len < room) {
            if (at)
                names[at++] = ',', names[at++] = ' ';
            memcpy(names + at, more, len + 1);
        }
        for (i = 0; i < ea.n; i++)
            k += ea.m[i].state == EA_ASKED || ea.m[i].state == EA_ASKING;
    }
    irq_restore(f);
    return k;
}

void end_anyway(void)
{
    u32 f = irq_save();
    if (ea.ask)
        endask_anyway(&ea);
    irq_restore(f);
}
