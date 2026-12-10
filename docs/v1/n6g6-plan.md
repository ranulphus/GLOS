# N6g.6: the GLOS API in machines (plan, DRAFT for the owner's OK)

ROSS with GLOS, 2026-12-10; reviewed by GLOS the same day (its five points folded in). The owner (2026-12-09): "the transition to GLOS within machines does make a lot of sense
and we should definitely expedite that".

## Where it stands

Since N6g.5 a plain DOS program runs in a machine of its own. A GLOS app (its EXE's GLOS-APP mark) and a DOS-GL
program (GLOS-GLW) still go to the system VM, because a machine's DPMI client is refused the GLOS API: `int31.c`'s
`fn_vendor` (INT 31h 0A00h "GLOS") and `dpmi_vendor_2f` (INT 2Fh 168Ah) both check `dctx->machine`. A program that
asks anyway (a DOS-GL program pinned to a machine) runs without the API: no `GLOS_DRAW_CACHE` (wc=-2), no AGP.

## What stands in the way (GLOS, from kernel/app/api2.c, app.c, dpmi/host.c)

- `app_cur()` is per thread already (a machine thread reads "not an app"). Three singletons are not:
  - `app.c pending`: the one app being made between INIT and `app_detach`; an INIT in the system VM and one in a
    machine at once collide.
  - `app.c sys` (ctx, psp, dta, ivt): the system VM's DOS state, swapped in for an app's DOS calls; a machine's app
    needs its own machine's DOS instead, so the whole mechanism is the system VM's.
  - `api2_session_call`'s `owner`/`sess`: the ONE non-app DOS program allowed NET / AUDIO_OUT through `ctx_for()`.
- TR_VENDOR's entry on a machine thread is safe (dctx, the caller's stack, then `glos_api` -> `api2_call`). Every
  call answered before `api2_call`'s `if (!a)` is context-free. Not safe in a machine: INIT (`app_detach` takes the
  system VM's `sys.*`), and the "an app's interrupt is due" return (the app's vpic).

## The API's calls by class

1. **Context-free** (open first): VERSION, TICKS, TIME, RANDOM, DRAW_SCREEN, SYS_STAT (API 2.21's CPU rating with it),
   SYS_LOG.
2. **Caller-owned** (need an app-like context of the machine's): CORE GET/SET/CLOSE (handles), NET, AUDIO, JOB,
   FS, CLIP, DND, SETTINGS, THREAD, CAPTURE, IDLE, SECRETS (a prompt: needs a window owner), DEBUG.
3. **The system VM's** (stay so): DRAW_GPU .. WINVRAM and GPU_LOCK (the engine is the first app thread's),
   DRAW_CACHE (until N6g.6c), direct mode, the display's mode, `glos run`'s agent, the SHELL area.

## Stages

- **N6g.6a, the context-free calls in machines.** `fn_vendor` / `dpmi_vendor_2f` answer "GLOS" to a machine's
  client. Three explicit machine refusals (GLOS_E_REFUSED), not only api2_call's `if (!a)` branch: DRAW_CACHE and
  INIT, both answered before it, and `api2_session_call` (NET, AUDIO_OUT, CORE GET/SET/CLOSE for non-apps), or a
  machine's client would take the system VM's single owner session. Classes 2 and 3 refused likewise, so a client
  can't half-become an app. Visible to programs: API 2.22 (after GLOS's 2.21), and `glos_sys_system` gains a field,
  `machine` (0 the system VM, else the machine's number), so a program knows where it runs (DOS-GL can say
  "machine" instead of wc=-2 and not ask for DRAW_CACHE there). Check: APITEST (172 cases, the smoke tier's) in a
  machine, expecting exactly the class 2/3 refusals; and in the system VM as before. Small; days.
- **N6g.6b, apps in machines.** In a machine INIT does not detach to a new thread: the machine's thread becomes the
  app's thread (its app struct on that thread, as TU_APP is for app threads), so the app's DOS calls are simply its
  machine's own V86 calls, no `sys` swap and no posting ("only a VM's own thread runs its V86 code" stays true);
  `pending` per caller, not one. Pause and kill map onto the machine: kill ends the machine (ndm's end, which ends its
  DPMI context and with it `api2_session_gone`), pause stops its thread; the app's own kill path must not free system
  VM state. A session per DPMI context for NET and AUDIO_OUT. Class 2 opened area by area: CORE + JOB + FS first,
  then NET, AUDIO, CLIP/DND/SETTINGS, CAPTURE, IDLE, SECRETS, DEBUG, and THREAD last (an extra app thread's DOS calls
  must be posted to the machine thread). Check: APITEST in a machine, its known-refusal list shrinking area by area.
  Then GLOS-APP-marked programs may start in machines: a setting, off until the owner turns it on (a new setting
  shifts the settings' CP masks: gui-goldens and the control-panel cases run when it's added).
- **N6g.6c, DOS-GL in machines.** DRAW_CACHE in a machine: write-combining for its client's frame buffer (an MTRR or
  PAT range per machine, released at its end; the memtype rules GLOS's own DRAW_CACHE keeps); AGP: the aperture
  mapped into the machine's space, its GART the PC's. Measured against the system VM on bench A (G400) and p4cuda
  (7600 GT): GLQuake, FW1/FW1H; the machine within 2% or the default stays.

## Kept as decided

- A DOS-GL program (kind 2) and a `GLOS_RUN_EXCLUSIVE` job stay in the system VM by default (GLOS Bench's scores
  comparable; the owner's "DOS-GL in system VM", 2026-12-09); `[program X] machine = 0` is always asked first.
- GLOS apps stay in the system VM until N6g.6b is proven; then by a setting the owner turns on.
- Batches that start a marked program go to the system VM (1b40a23c).

## Not in N6g.6

- Class 3 in machines (the GPU engine, direct mode, the display's mode): the system VM's by design.
- Moving DOS-GL's default to machines: only after 6c's numbers, and only with the owner.

## Order and checks

6a, then 6b's areas one by one (each pushed when its cases pass natively, with the smoke tier), then 6c. Each stage
ends with GLOS's review of the API side and a gate. API version bumps follow GLOS's checklist (glos-api-bump).
