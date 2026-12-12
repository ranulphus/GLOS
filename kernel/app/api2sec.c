/* API 2.0's SECRETS (include/glos/api.h; docs/v1/phase-b.md step 13): PUT, GET and REMOVE over the store
 * (kernel/core/secrets.c).
 *
 * Whose a secret is: the calling app's program's file name ("TERM.EXE"), or, for a shared one, "*": for GLOS's
 * own programs, and for those the user allowed that name (a grant in the store: `glos secrets allow`). A store
 * that is locked (a master password not yet given since GLOS started) is opened by the user in the desktop's
 * dialog (kernel/wm/deskpass.c), which these calls wait for: they are made without the app's lock. */
#include <string.h>

#include "api2int.h"
#include "desk.h"
#include "dpmi.h"
#include "io.h"
#include "kprintf.h"
#include "mm.h"
#include "secrets.h"
#include "secstore.h"

static u32 error(int r)
{
    return r == SEC_E_NONE ? GLOS_E_NOT_FOUND : r == SEC_E_ROOM ? GLOS_E_ROOM : r == SEC_E_LONG ? GLOS_E_ARGUMENT
         : GLOS_E_REFUSED;                      /* (locked, no store, a file that can't be read) */
}

/* (N6g.6b step 7) A machine's app's unlocking cut for its interrupt: again after its handler, its dialog open (the
   call made again finds it: deskpass.c's owner), its wait for ever (a person's typing) */
static int again(struct trapframe *tf)
{
    tf->ecx = 0xFFFFFFFFu;
    tf->edx = A2_RESUME;
    return 2;
}

static int call(struct app *a, struct trapframe *tf, u32 fn)
{
    struct glos_secret q;
    char name[64];                              /* (63 bytes and their end) */
    u8 value[1024];
    const char *owner = a->prog;
    u32 size, i, len = 0;
    int r;
    if (a2_rd(tf, &q, sizeof q, &size) != 0 || (q.flags & ~(u32)GLOS_SECRET_SHARED))
        return a2_fail(tf, GLOS_E_ARGUMENT);
    for (i = 0; i < sizeof name; i++)
        if (user_rd((u16)tf->ds, q.name + i, &name[i], 1) != 0)
            return a2_fail(tf, GLOS_E_ARGUMENT);
        else if (!name[i])
            break;
    if (i == sizeof name || !i || !owner[0])
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (secrets_state() == SEC_NONE)
        return a2_fail(tf, GLOS_E_REFUSED);
    if (secrets_state() == SEC_LOCKED && (r = desk_password(a)) != 0)  /* the user's to open: asked now, once at a time */
        return r == -2 ? again(tf) : a2_fail(tf, GLOS_E_REFUSED);
    if (q.flags & GLOS_SECRET_SHARED) {
        if (!app_own(a) && !secrets_granted(a->prog, name))
            return a2_fail(tf, GLOS_E_REFUSED);
        owner = "*";
    }
    if (fn == GLOS_SECRETS_PUT) {
        if (q.count > sizeof value || (q.count && user_rd((u16)tf->ds, q.buffer, value, q.count) != 0))
            return a2_fail(tf, GLOS_E_ARGUMENT);
        r = secrets_put(owner, name, value, q.count);
        memset(value, 0, sizeof value);
        return r ? a2_fail(tf, error(r)) : a2_ok(tf, 0);
    }
    if (fn == GLOS_SECRETS_REMOVE)
        return (r = secrets_remove(owner, name)) != 0 ? a2_fail(tf, error(r)) : a2_ok(tf, 0);
    if ((r = secrets_get(owner, name, value, sizeof value, &len)) != 0)
        return a2_fail(tf, error(r));
    q.length = len;
    i = len < q.count ? len : q.count;
    r = (i && user_wr((u16)tf->ds, q.buffer, value, i) != 0) || a2_wr(tf, &q, sizeof q, size) != 0;
    memset(value, 0, sizeof value);
    if (r)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    return len > q.count ? a2_fail(tf, GLOS_E_ROOM) : a2_ok(tf, 0);
}

/* STORE: the store's state; its unlocking and its master password's change, which the user does in the desktop's
   own dialogs (deskpass.c): this thread waits for them, as GET's does. */
static int store(struct app *a, struct trapframe *tf)
{
    struct glos_secrets_store q;
    u32 size;
    int bad = 0;
    if (a2_rd(tf, &q, sizeof q, &size) != 0 || q.what > GLOS_STORE_PASSWORD)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if (q.what == GLOS_STORE_PASSWORD && !app_own(a))
        return a2_fail(tf, GLOS_E_REFUSED);     /* (the user's to do, from GLOS's own Control Panel) */
    if (q.what != GLOS_STORE_STATE) {
        if (secrets_state() == SEC_LOCKED) {
            int p = desk_password(a);
            if (p == -2)
                return again(tf);               /* (N6g.6b step 7: its dialog open, the call made again) */
            bad = p != 0;
        } else if (secrets_state() != SEC_OPEN)
            bad = 1;
        if (!bad && q.what == GLOS_STORE_PASSWORD)
            bad = desk_password_change(a) != 0;
    }
    q.state = (u32)secrets_state();             /* (SEC_ and GLOS_STORE_ are the same numbers) */
    q.has_password = (u32)secrets_has_password();
    if (a2_wr(tf, &q, sizeof q, size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    return bad ? a2_fail(tf, GLOS_E_REFUSED) : a2_ok(tf, 0);
}

/* (2.26) The store open for GLOS's own program a, the user asked to open it if it is locked: 0, -2 again, or
   GLOS_E_ fail's code. */
static int own_open(struct app *a)
{
    int p;
    if (!app_own(a) || secrets_state() == SEC_NONE)
        return GLOS_E_REFUSED;                  /* (GLOS's own programs alone: another's sees no grant, gives none) */
    if (secrets_state() == SEC_LOCKED && (p = desk_password(a)) != 0)
        return p == -2 ? -2 : GLOS_E_REFUSED;
    return secrets_state() == SEC_OPEN ? 0 : GLOS_E_REFUSED;
}

/* GRANTS: the shared secrets' names and the grants, as lines (secrets_list). */
static int grants(struct app *a, struct trapframe *tf)
{
    struct glos_secrets_grants q;
    u32 size, len = 0, cap, n;
    char *b;
    int r;
    if (a2_rd(tf, &q, sizeof q, &size) != 0)
        return a2_fail(tf, GLOS_E_ARGUMENT);
    if ((r = own_open(a)) != 0)
        return r == -2 ? again(tf) : a2_fail(tf, (u32)r);
    cap = q.room < 2 * SS_ROOM ? q.room : 2 * SS_ROOM;  /* (the store's 16 KB as lines: twice that at most) */
    if (!(b = kmalloc(cap + 1)))
        return a2_fail(tf, GLOS_E_MEMORY);
    r = secrets_list(b, cap, &len);
    n = len < cap ? len : cap;
    q.length = len;
    if (r == 0 && ((n && user_wr((u16)tf->ds, q.buffer, b, n) != 0) || a2_wr(tf, &q, sizeof q, size) != 0))
        r = 1;
    kfree(b);
    if (r)
        return a2_fail(tf, r == 1 ? GLOS_E_ARGUMENT : error(r));
    return len > q.room ? a2_fail(tf, GLOS_E_ROOM) : a2_ok(tf, 0);
}

/* GRANT: a program let use a shared secret, or no more, once the user has said yes in GLOS's own window. */
static int grant(struct app *a, struct trapframe *tf)
{
    struct glos_secrets_grant q;
    char prog[16], name[64], l1[80], l2[80];
    u32 size, i;
    int r;
    if (a2_rd(tf, &q, sizeof q, &size) != 0 || q.allow > 1 || a2_text_in(tf, q.program, prog, 13) < 0
        || a2_text_in(tf, q.name, name, sizeof name) < 0 || !secrets_grant_fit(prog, name))
        return a2_fail(tf, GLOS_E_ARGUMENT);    /* (too long, or a control character: refused, never cut) */
    for (i = 0; prog[i]; i++)                   /* (an app's program's name: its file's, in capitals) */
        if (prog[i] >= 'a' && prog[i] <= 'z')
            prog[i] = (char)(prog[i] - 32);
    if ((r = own_open(a)) != 0)
        return r == -2 ? again(tf) : a2_fail(tf, (u32)r);
    if (secrets_granted(prog, name) == (int)q.allow)    /* (as asked already: nothing to ask the user) */
        return q.allow ? a2_ok(tf, 0) : a2_fail(tf, GLOS_E_NOT_FOUND);
    ksnprintf(l1, sizeof l1, q.allow ? "Let %s use the shared secret" : "Stop %s using the shared secret", prog);
    ksnprintf(l2, sizeof l2, "\"%s\"?", name);
    r = desk_confirm(a, l1, l2);
    if (r == -2)
        return again(tf);
    if (r != 0)
        return a2_fail(tf, GLOS_E_REFUSED);     /* (the user said no, or there is nobody to ask) */
    r = secrets_grant(prog, name, (int)q.allow);
    return r ? a2_fail(tf, error(r)) : a2_ok(tf, 0);
}

int api2_secrets(struct app *a, struct trapframe *tf, u32 n)
{
    u32 fn = GLOS_FN(GLOS_AREA_SECRETS, n);
    if (fn == GLOS_SECRETS_STORE)
        return store(a, tf);
    if (fn == GLOS_SECRETS_GRANTS)
        return grants(a, tf);
    if (fn == GLOS_SECRETS_GRANT)
        return grant(a, tf);
    if (fn == GLOS_SECRETS_PUT || fn == GLOS_SECRETS_GET || fn == GLOS_SECRETS_REMOVE)
        return call(a, tf, fn);
    return a2_fail(tf, GLOS_E_FUNCTION);
}
