# "May we end?": asking apps before GLOS ends (API 2.39, proposed)

Status: **agreed with the Desktop session** (2026-12-17; its two additions below: modified windows, focus), not
built. The header's definitions are on branch endsess (`include/glos/api.h`, marked "proposed") for the toolkit's
side. It goes into `api-2.md` (CORE, WIN) when it is built, after ROSS's 2.37 and 2.38.

## Why

A restart today loses unsaved work. `glos reboot`, the Start menu's Restart and Shut down, an update's restart and
`glos exit` all send every app GLOS_EV_END, and the toolkit quits without asking. Windows asks first
(WM_QUERYENDSESSION). GLOS should too: an app with unsaved work can say "not yet", or ask its user, and GLOS then
says who refused instead of ending.

## The asking

1. **Who asks.** Every way GLOS ends goes through one asking step in the kernel before GLOS_EV_END:
   - `glos reboot`, `glos exit` and `glos poweroff` over SSH or the console;
   - the desk's Start menu: Restart and Shut down;
   - an update's Restart (the desk's notice, which runs the Start menu's restart);
   - anything later that ends GLOS.

   `--force` (SSH, console) and the desk's "End anyway" skip it, and then GLOS_EV_END follows as today.
2. **Who is asked.** Every app that can answer: those with a window, and those at a terminal (GLOS_INIT_TERMINAL:
   the Editor at an SSH login with unsaved text). Background services (no window, no terminal) are not asked.
3. **The event.** GLOS_EV_QUERY_END (CORE event 4) carries `why`, so the app's dialog can say which:

   | why | |
   |---|---|
   | GLOS_END_RESTART (1) | a restart (glos reboot, the Start menu's Restart) |
   | GLOS_END_POWEROFF (2) | shut down |
   | GLOS_END_EXIT (3) | GLOS leaves for DOS (glos exit) |
   | GLOS_END_UPDATE (4) | a restart to install an update |

   It also carries `ask`, a number the answer gives back, so a late answer to an earlier asking is ignored.
4. **The answer.** CORE's new call END (GLOS_CORE_END, CORE function 13) takes `ask` and one of:

   | answer | |
   |---|---|
   | GLOS_END_YES (1) | may end: nothing unsaved, or saved, or the user said Don't Save |
   | GLOS_END_NO (0) | not now: the user said Cancel |
   | GLOS_END_ASKING (2) | asking my user: wait for my 1 or 0 |

5. **Time.** Each app has **5 seconds** to answer. ASKING within them gives it **5 minutes** for its final YES or
   NO. Meanwhile the desk shows "Waiting for Notepad..." with **End anyway**. An app that ends meanwhile counts
   as YES.
   - **Silence by 5 s** counts as YES, so a hung app can't hold GLOS, **unless** a window of the app's is marked
     modified (GLOS_PROP_WIN_MODIFIED, WIN property 25, which the toolkit sets while a window's document has
     unsaved changes): then it is taken as ASKING, so a busy app on a slow PC (Paint mid-filter, a long save)
     doesn't lose its work. It then has the 5 minutes, and End anyway, like any ASKING app.
   - **An ASKING app with no YES or NO after its 5 minutes** counts as NO: nothing ends, so unsaved work isn't
     lost by default; End anyway is the way past it.
   - The desk may also mark a modified window's task bar button (a dot).
6. **Focus.** While an asking is on, an asked app may bring its window and its Save dialog to the front and take
   the keyboard, even if the user is in another window or the desk's "Waiting for..." has it. Raising is allowed
   only to asked apps, and only until its answer or the asking's end.
7. **The outcome.**
   - **All YES:** GLOS_EV_END to every app, and GLOS ends as today.
   - **Any NO:** nothing ends. Every app that answered YES or was asked gets GLOS_EV_END_CANCELLED (CORE event 5),
     so its dialogs close and it goes on. The asker is told who refused:
     - `glos reboot` prints `glos reboot: refused by NOTEPAD.EXE, PAINT.EXE` and exits 2;
     - the desk gets the names of those that said NO and of those still asking when End anyway wasn't pressed.
   - **A second ending asked for while one is asking** is refused with "already asking": `glos reboot` prints that
     and exits 2; the desk is told the same.
8. **DOS programs.** Programs in machines can't answer, but may hold unsaved work (a word processor). Before the
   apps are asked, the asker gets their names, "running: WP.EXE in machine 3", one line each:
   - `glos reboot` without `--force` refuses while machines run, as it does for DOS jobs today, and prints them;
   - the desk can say "These DOS programs will be ended: WP.EXE. Restart anyway?" and then ask the apps.

## The calls

- **CORE END** (13): `struct glos_end { unsigned size, ask, answer; }`. Errors: HANDLE (no asking now, or `ask` not
  the current one's); REFUSED (the app wasn't asked, or its answer is already final: a YES or NO isn't changed);
  ARGUMENT (an answer other than 0, 1, 2); ROOM (size). ASKING after ASKING is taken (its 5 minutes run from the
  first).
- **CORE event 4, GLOS_EV_QUERY_END:** `struct glos_ev_query_end { struct glos_ev h; unsigned ask, why; }`.
- **CORE event 5, GLOS_EV_END_CANCELLED:** the header and `ask`.
- **WIN property 25, GLOS_PROP_WIN_MODIFIED:** 0 or 1, the app's to set (the toolkit's documents).
- **For the desk (kernel, not the API):** `end_ask(why, flags, done)`, where `done(result)` is told ENDING,
  REFUSED (and the names), BUSY ("already asking") or DOS (the machines' names, before any asking, unless
  flags say they were confirmed). `end_waiting()` lists who is still asking, for "Waiting for...". `end_anyway()`
  is End anyway.
- **libglos:** `glos_end_reply(ask, answer)`. The toolkit (Desktop's side): a `gui_on_query_end` hook, and by
  default Save / Don't Save / Cancel for every window marked modified.

## Settled with the toolkit (the Desktop session, 2026-12-17)

- Both events' header `handle` is 0.
- GLOS_PROP_WIN_MODIFIED is readable by GET too (the desk's task bar reads it in the kernel).
- `why` is 1 to 4 from this kernel; an app shows a general wording for any other.
- During an asking, an asked app's WIN FOCUS and SHOW are honoured (the focus rules' exception), until its answer
  or the asking's end.
- QUERY_END and END_CANCELLED come on the app's ordinary event queue, terminal apps' too: an app that filters EVENT
  by area must include CORE's.
- The toolkit (`gui_on_query_end`, `gui_end_reply`, `gui_window_modified`) answers ASKING at once and raises each
  modified window with Save / Don't Save / Cancel worded by `why`.

## Compatibility

An app built for 2.38 or before never answers: after 5 s it counts as YES, so it ends as today. VERSION's CORE
bitmap gains function 13. GLOS_EV_END is unchanged.

## Checks (when built)

- Host: the asking's state machine (`kernel/app/endask.c`): answers in every order, timeouts, ASKING then
  YES/NO/none, silence with and without a modified window, a second asking, an app ending meanwhile.
- Loop A, api suite: APITEST's case `end` (a YES app, a NO app, an ASKING app answering late, a silent one), each
  through `glos reboot` (exit 2 and the names, or an ending).
- Loop A, desk suite (Desktop): Notepad with unsaved text, Restart from the Start menu: the Save dialog; Cancel
  keeps GLOS running; Don't Save restarts.
- APITEST's version case and the four places of an API bump.
