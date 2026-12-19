# "May we end?": asking apps before GLOS ends (API 2.40)

Status: **agreed with the Desktop session** (2026-12-17; its two additions below: modified windows, focus).
**The kernel half is built as API 2.40** (2026-12-18; 2.39 went to NET's NEAR_PORT): `kernel/app/endsess.c` with
`endask.c`'s state, CORE END, both events, WIN MODIFIED, libglos's `glos_end_reply`, and `glos reboot`, `glos
restart` and `glos exit` asking (`--force` skips; `glos reboot --update` asks with GLOS_END_UPDATE). See "As built"
at the end. The toolkit's side (`gui_on_query_end`) and the desk's "Waiting for..." are the Desktop session's.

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
   - The desk marks a modified window's task bar button: a dot at its right end, in the bar's text colour (the
     focus's on the button in front), redrawn when the property changes; a group's button while any of its
     windows is marked, and that window's line in the group's menu (kernel/wm/wm.c, deskpop.c; wm_test's
     `unsaved`).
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
- **For the desk (kernel, not the API):** as built, a polled pair rather than a callback
  (`kernel/include/endsess.h`): `end_ask(why)` gives the asking's number (0: "already asking"), and
  `end_poll(ask, names, room)` turns the deadlines and says END_ON, END_ENDING (GLOS may end: the asker ends it),
  END_REFUSED (who, in names) or END_GONE. `end_drop(ask)` if the asker goes; `end_waiting(names, room)` lists who
  is still to answer, for "Waiting for..."; `end_anyway()` is End anyway. The DOS programs' list (point 8) is the
  asker's: `glos reboot` already refuses while machines or jobs run, without `--force`.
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

## As built (2.40, 2026-12-18)

- **Askers:** sshd's `glos reboot`, `glos restart`, `glos exit` (k_exec; the shell's GLOS commands, the Start menu's
  Power and the update app's `glos reboot` come there). The command's channel waits (a stream, looked at every
  eighth of a second) and then ends GLOS as before, or prints `<command>: refused by A.EXE, B.EXE` and exits 2.
  Ctrl+C: `<command>: stopped: nothing ends`, exit 130, the apps told END_CANCELLED. `glos poweroff` doesn't
  exist yet: GLOS_END_POWEROFF waits for it.
- **Who is asked:** the API's apps (not sessions, not those ending) owning a window on the desk or run at a
  terminal: `app_askable`, from `desk_owners`. The asker itself (the Start menu's Files, the update app) is asked
  too: until the toolkit answers, such an app is silent and counts YES after 5 s.
- **Focus (point 6):** WIN FOCUS and SHOW aren't restricted for an app's own windows today, so the exception needs
  nothing; if a focus rule comes, asked apps (ASKED or ASKING) are its exception.
- **Stale askings:** one whose asker hasn't looked for 60 s is dropped at the next `end_ask` (none should be:
  the channel's drop ends it).
- **Progress lines (Desktop, 12-18: the Start menu's Files reads its job's output for its own "Waiting for..." and
  End anyway = `--force`):** on stdout as they happen, `<cmd>: asking N programs` (only when some are asked), then
  `<cmd>: waiting for X.EXE (asking its user)`, `X.EXE said yes`, `said no`, `ended`, `didn't answer: taken as
  yes`; the refusal on stderr. `glos reboot`'s refusal for running jobs lists them first, `<cmd>: running: LINE (job
  N)`; `glos reboot --check`, `glos restart --check` and `glos exit --check` print those lines alone, exit 1 if any
  (0 if none), and end nothing (exit and restart end DOS programs unasked, as before). Only DOS programs that can't
  answer are listed and counted (a job or machine whose program is an app is asked instead: Desktop, 12-19), so
  `glos reboot` no longer refuses for an app's job; `glos reboot --end-dos` ends the DOS programs without refusing
  and still asks the apps (the Start menu's "Restart anyway"). With `--update` too (`glos reboot --update --end-dos`,
  `glos reboot --update --check`) the same, the asking's why GLOS_END_UPDATE: the update's Restart (Desktop, 12-19).
- **Log:** `GLOS-SESSION end-ask=N why=W apps=K`, then `end-ask=N may end`, `refused by ...` or `dropped: ...`.
- **Tests:** tests/host/endask_test.c (the state machine); APITEST job's end-modified, end-none, end-refused,
  end-modified-waits, end-already, end-over (an APITEST endchild child that says NO, or is silent with a modified
  window and says NO at 7 s; the case's own APITEST says YES).
