/* "May we end?" (API 2.39, docs/v1/end-session.md): the asking's state, apart from the kernel's apps and events so a
 * host test can drive it (tests/host/endask_test.c). The kernel's side (app.c's end_ask) fills it with the apps to
 * ask, posts their GLOS_EV_QUERY_END, hands it their CORE END answers and their ends, and turns it from the VM
 * thread; it says when GLOS may end, or who refused. */
#ifndef ENDASK_H
#define ENDASK_H

#include "types.h"

#define ENDASK_MAX      32              /* apps asked at once (GLOS's apps: fewer) */
#define ENDASK_ANSWER   (5u * 1024u)    /* ticks to answer: 5 s */
#define ENDASK_USER     (300u * 1024u)  /* ... after ASKING, for the user's: 5 minutes */

enum { EA_ASKED, EA_ASKING, EA_YES, EA_NO };            /* a member's state */
enum { EA_ON, EA_ENDING, EA_REFUSED };                  /* the asking's: still on, all said YES, someone said NO */

struct endask_member {
    u32 id;                             /* the app's */
    u8 state;
    u8 silent;                          /* YES by silence (5 s, no modified window), not by its answer */
    u8 gone;                            /* YES by its end */
    u32 since;                          /* ticks: when asked, or when it said ASKING */
    char name[16];                      /* its program's, for "refused by" */
};

struct endask {
    u32 ask;                            /* this asking's number; 0: none on */
    u32 why;                            /* GLOS_END_ */
    u32 n;
    struct endask_member m[ENDASK_MAX];
};

/* An asking begins (now: ticks): its number (never 0), or 0 if one is on already ("already asking"). The members
   are those given (at most ENDASK_MAX: the rest aren't asked, as if they'd said YES). */
u32 endask_begin(struct endask *e, u32 *next_ask, u32 why, u32 now, const u32 *ids, const char (*names)[16], u32 n);
/* An app's answer (CORE END): 0, or CORE END's error (docs/v1/end-session.md): ENDASK_E_HANDLE (no asking on, or not
   its number), ENDASK_E_REFUSED (not a member, or its answer already final: YES and NO are), ENDASK_E_ARGUMENT (not
   an answer). ASKING after ASKING is taken (its 5 minutes from the first). */
#define ENDASK_E_HANDLE   (-1)
#define ENDASK_E_REFUSED  (-2)
#define ENDASK_E_ARGUMENT (-3)
int endask_answer(struct endask *e, u32 id, u32 ask, u32 answer, u32 now);
/* An app ended meanwhile: YES. */
void endask_gone(struct endask *e, u32 id);
/* The deadlines (now: ticks; modified(id): 1 if a window of the app's is marked modified): an ASKED one silent past
   ENDASK_ANSWER is YES, or ASKING when it has a modified window (5 minutes more); an ASKING one past ENDASK_USER is
   NO (nothing ends: the work isn't lost by default). Then EA_ON, EA_ENDING (every member YES) or EA_REFUSED (any
   NO, once none is still ASKED or ASKING). */
int endask_turn(struct endask *e, u32 now, int (*modified)(u32 id));
/* End anyway (the desk's button): every member not NO is YES; the turn after says EA_ENDING unless one said NO. */
void endask_anyway(struct endask *e);
/* The names of the members in a state (EA_NO: who refused; EA_ASKED and EA_ASKING: who is still to answer),
   parted by ", " into out (room bytes): their number. */
u32 endask_names(const struct endask *e, int state, char *out, u32 room);
/* The asking over (its outcome taken): no asking on. */
void endask_end(struct endask *e);

#endif
