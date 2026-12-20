# GLOS updates and error reports (plan)

The owner, 2026-12-16: "We need an update service that can download GLOS updates from the internet (our server) and
the ability to post error reports there too when we have crashes." The owner's choices, the same day:

| Question | Choice |
|---|---|
| Where | **Our own server**: one domain, static update files and a small HTTPS receiver for reports (a Let's Encrypt certificate: in the Mozilla roots GLOS ships). Releases leave GitHub (PRD D58 keeps packages there). |
| Error reports | **Asked each time**: what would be sent is shown, Send or Don't send; a setting makes it always or never |
| Updates | **Downloaded and checked in the background, installed at the next restart** ("Update ready: restart to install") |
| Order | **Updates first**, error reports after |

## 1. What GLOS has already

- **Signed packages** (M10, D58): PKG fetches over HTTPS (Mozilla's roots, CERTS.DAT), and takes an index only with an
  Ed25519 signature by a key in `C:\GLOS\KEYS\PKG\` (`glos-pkg-ed25519 BASE64 COMMENT`); `tools/pkg/pkg.py` makes keys,
  packages and signed indexes. The owner's offline key exists (2026-10-20) and GLOS ships its public half.
- **A kernel changed safely** (the native rescue, kernel/core/starts.c): `glos kernel try` starts a kernel once,
  `glos kernel keep` makes it GLOSK.BIN (the one before GLOSK.PRV); the loader counts starts, and after two that never
  ran two minutes it starts GLOSK.PRV by itself.
- **Programs' crash reports**: `GLOS-CRASH` lines and `C:\GLOS\CRASH\CRASHnnn.TXT` (supervisor.md 19).
- **Not yet**: a kernel panic is said on the screen and COM1 alone; nothing of it is left for the next start.

## 2. The server

All of it static but the reports' receiver; HTTPS only.

```
/glos/stable/LATEST.TXT   LATEST.SIG     the channel's current release: "GLOS-LATEST 1", version, its folder
/glos/testing/...                        (the benches' channel: a release goes there first)
/glos/releases/1.3.0/MANIFEST.TXT  MANIFEST.SIG
/glos/releases/1.3.0/files/...           every file of the release, as it goes on the PC (GLOSK.BIN, GLOS.EXE, ...)
/glos/releases/1.3.0/symbols/glosk.elf   (not for PCs: the server's, to decode a report's stack)
POST /glos/report                        an error report (section 5)
```

MANIFEST.TXT: `GLOS-RELEASE 1`, then `version`, `build` (git describe), `api` (GLOS_MAJOR.MINOR), `loader` (the
oldest loader it starts under), `notes` (a line for the desktop), then a line a file: its path under GLOS's folder,
size, SHA-256, and its kind (kernel, loader, program, data). The signature is PKG's form, over MANIFEST.TXT's bytes,
by the owner's offline key: the server and any mirror are trusted for nothing. `tools/update/release.py` makes a
release folder from a build and signs it (the key offline, as pkg.py's).

## 3. On the PC

- **Settings** (`[update]` in GLOS.CFG): `server` (our URL), `channel` (stable, or testing on the benches), `check`
  (daily, or never).
  As built (2026-12-17, sdk/config/cfg.c): `[update] check = on|off` (off), `[update] channel` (up to 15 of a-z, 0-9
  and -; stable) and `[report] send = ask|always|never` (ask), each taking effect at once; `server` isn't one. The
  user sets them on the Control Panel's **Updates** page, the two sections in a group each, Updates and Crash
  reports (its search finds the three by "update"; `CONTROL UPDATE` or `CONTROL REPORT` opens it), or with `glos
  config set` / CONFIG.
- **`glos update`** at the shell and over SSH: `check` (LATEST and the manifest, their signatures; what differs from
  what is here), `download` (into `C:\GLOS\UPDATE\<version>\`, only the files whose SHA-256 differ from the PC's: a
  release that changes the kernel and two apps downloads three files), `status`, `install` (at the next start),
  `cancel`.
- **The service** (U4): checks once a day when the network is up, downloads in the background, then says "GLOS 1.3.0
  is ready: restart to install" (a notification and the tray: the Desktop session's part; as built, "As built: the
  desktop's side, updates").
- **Installing at the start**, before any program runs: each staged file checked again against the manifest, the
  one it replaces renamed to `*.OLD` in `C:\GLOS\UPDATE\PREVIOUS\`, the new one renamed into place (renames, no copies:
  a power cut leaves the old or the new file, never half of one). The kernel goes in as GLOSK.NEW for one start
  (`glos kernel try`'s path) and is kept (`keep`) after its two-minute mark; if it never gets there twice, the loader
  starts GLOSK.PRV as it does today, and the update service puts the rest back from PREVIOUS and says so.
- **A loader older than the manifest's** `loader`: the update installs the loader too (GLOSLDR.SYS, written in place
  as SETUP writes it), or refuses with a reason; never a kernel the PC's loader can't start.

## 3a. UP1 as built (2026-12-16)

`UPDATE CHECK | DOWNLOAD | STATUS` (apps/update, a program in GLOS's folder like REPORT; `/URL`, `/CHANNEL`, `/CERTS`,
`/RESOLVE`; GLOSUPDATE names another server): LATEST and MANIFEST each checked against KEYS\PKG (apps/shared/
sigcheck.c, PKG's own check taken out of apps/pkg for both); the files whose SHA-256 differ from the PC's listed, and
downloaded into UPDATE\<version>\ with MANIFEST.TXT, MANIFEST.SIG and STAGED.TXT. A manifest naming the PC's own (the
list in update.c's own(), release.py's the same) is refused whole; a file that isn't the manifest's is removed and the
download fails. `tools/update/release.py make | latest | verify` builds a release from the install's own file list
(tools/floppy/install.py's glos_files, the PC's own left out) and signs it with PKG's key form. Loop A apps' update
case (PKG_ONLY=update, in the pkg suite: its signing wants the host's Python). Installing at the start is UP2.

## 4. Stages (updates first)

| Stage | What | Checks |
|---|---|---|
| UP1 | The manifest's format, `tools/update/release.py` (make, sign, verify), `glos update check` and `download` | host tests of the manifest parser (a bad signature, a file's hash, a missing field refused); Loop A: a test server on the host with the suite's test key (as loopa-pkg's), check and download of a release that changes 3 files |
| UP2 | `install` at the next start, the kernel's one start and keep, PREVIOUS and putting back | Loop A: an update installed and kept; a release whose kernel panics at its start put back by itself (two starts, GLOSK.PRV, the files from PREVIOUS); a power cut mid-install (the emulator killed) then started again |
| UP3 | Error reports and reports sent by hand (section 5) | Loop A: a CRASHME's report and a forced panic's queued, shown, sent to the test server, its content checked; `glos report make` with a note: its id answered, the server's copy holding the log, the device profile and GLOS.CFG without its secrets |
| UP4 | The service, the daily check, "restart to install" (Desktop: the notification and the tray) | Loop A: the service's download in the background with a game running (its frame times unchanged) |

**Order (the owner, 2026-12-16):** the reports sent by hand first, before UP1: built the same day as `REPORT`
(apps/report; section 5's "Reports sent by hand"; Loop A apps' report case, and one sent to the real server from
Loop A over TLS). Then UP1-UP4, then the crash reports' saving and asking (UP3's rest).

Each stage behind a full gate (UP2 touches the start). The server's own part (the files, and the receiver for UP3) is
built beside them: a small program (section 6) and a deploy script.

## 5. Error reports

- **A kernel panic kept**: `C:\GLOS\CRASH\PANIC.DAT` made at a start (64 KB, as GLOSK.RCV is made), its sectors
  known; the panic handler writes its report there in place, by the disk driver's polled path, no file system call
  and no cluster allocated. The next start finds it, turns it into a CRASHnnn.TXT and clears it.
- **What a report holds**: the build id, the CPU and the cards (`glos devices`' kinds and ids), the crash report
  itself (registers, stack, the program's name, the last 4 KB of the kernel's log); a random install id (made at the
  first start, in GLOS.DAT), never the PC's name, its MAC, its users' files or paths outside GLOS's folder.
- **Asked each time** (the owner's choice): after a crash the desktop shows the report as it will be sent, Send / Don't
  send / Always / Never; over SSH `glos report list`, `show N`, `send N`, `drop N`. `[report] send = ask` (or
  `always`, `never`).
- **Sent** by HTTPS POST to `/glos/report` from an outbox (`C:\GLOS\CRASH\OUTBOX\`) when the network is up, tried
  again later if not; at most 64 KB a report, 10 a day.

**Reports sent by hand** (the owner, 2026-12-16: "the ability for me to post log files to the server as reports, even
when nothing has crashed technically ... you might not always have access to the device via SSH but we need to learn
what has gone wrong or about a particular device that we are trying to add support for"):

- **Made on purpose**, from the desktop ("Send a report...": as built, the Control Panel's Updates page and
  the Start menu: "As built: the desktop's side") or `REPORT [NOTE]` at the PC's own prompt (as built: a program in GLOS's folder): a line or a paragraph of the user's ("the sound stops after a minute", "new laptop,
  its Wi-Fi card"), then what GLOS gathers, shown before it goes (the user sent it: no other question asked).
- **What it gathers**, each part a section the user can untick:
  - the logs: this start's kernel log whole (`glos log`'s), the last start's if it was kept, the loader's, the
    CRASHnnn.TXT files not sent yet;
  - the device profile, for hardware we are adding: every PCI function's ids, class and full configuration space,
    its BARs and IRQ; the USB devices' descriptors; the card's VBE information and mode list (as VBELIST says it);
    `glos devices`, `glos audio`, `glos net` and the stat kinds' records; the CPU's CPUID leaves; the BIOS's E820 map
    and its date and vendor strings;
  - GLOS.CFG, with every secret left out (passwords, keys, tokens: the PASSWD file and the KEYS folder are never
    read for it).
- **Larger**: up to 1 MB (a log of a long run), in one POST (the SDK's http_get sends a body held in memory: a
  DJGPP program's flat memory has the room).
- **Its number**: the server answers each report with a short id (`R-20261216-0042`), shown and kept in
  `glos report list`, so the owner can say "look at R-20261216-0042" and the report is read on the server, the PC
  needing no SSH.

## As built: the desktop's side (2026-12-17)

Branch `reports` (the Desktop session's). What a crash report becomes on the PC's own screen, and a report sent by
hand from the desktop; REPORT (apps/report, GLOS's) does every gathering and sending. Each of REPORT's newer words
(GLOS's branch uprep: `/LIST`, `/NOLOG` `/NODEVICES` `/NOSETTINGS`, `/PREVIEW`, `/DECLINE`) is used only when
`REPORT /?`'s usage names it: main's REPORT names none, and would take an option it doesn't know for a hand report's
note, and **send** it, so it is never run blind and keeps today's behaviour.

- **The kernel's hook** (agreed with GLOS, the kernel's owner): `void (*crash_notice)(const char *path)`
  (kernel/include/crash.h), called by kernel/dbg/crash.c once a CRASHnnn.TXT is written and by panicsave.c's keep()
  after its kfile_write, with the file's path. It is NULL until the desktop's first turn, which sets it to
  `desk_crash_event` (as deskdrv.c sets watch_drive_notice). crash.c runs on a fault's path, so that function only
  copies the path into a queue of four (interrupts saved and off; more than four in one turn are counted, logged
  `GLOS-DESK crash lost=N`) and wakes the desktop.
- **The desktop's turn** (kernel/wm/deskcrash.c; its words kernel/wm/crashwords.c, tested on the host by
  tests/host/crashwords_test.c): for each path queued, `[report] send` read (kcfg_get):
  - `ask` (the default): `REPORTS.EXE /CRASH NAME ...` started as the desktop starts its other programs
    (api2_shell_start: the clock's CONTROL.EXE time), a crash file in GLOS's CRASH folder by its name alone, up to
    three to one dialog;
  - `always`: `REPORT /QUIET /CRASH PATH` run at once as a job of the desktop's own with no window (agent_post_job,
    as services.c and saver.c run theirs: an app, its words kept, which the notice needs), one at a time, five
    minutes at most; its last line read, and a notice: "A crash report was sent: R-...", or "A crash report wasn't
    sent (WHY): it is kept, and will be sent later". (UPDATE's half-hourly `REPORT /FLUSH` sweep, which also sends
    crash reports with `always`, leaves crash files younger than two minutes alone, GLOS's of the same day: a fresh
    crash is the desktop's send's, never sent twice.)
  - `never`: nothing.

  A line each: `GLOS-DESK crash ask|sent|never PATH` (sent with ` id=R-...`; a send REPORT failed is
  `GLOS-DESK crash kept PATH why=...`). A path is dealt with once while the desktop runs (told twice, or told and
  found at the start).
- **At the desktop's start** (ten seconds after its first turn, its start list's programs first), the crash reports
  not sent from before a restart (a panic's among them), in crashwords.c's order (`crashw_look_next`): with `send =
  never`, nothing. Otherwise GLOS's `CRASH\CRASH*.TXT` (not `CRASH\SENT`'s or `CRASH\KEPT`'s) listed with their dates
  by a thread of its own (kfile_volume and fsv_readdir: the desktop never waits on a disk). **None, the usual start:
  the end, no program run** (`GLOS-DESK crash look found=0`): a DOS program ten seconds after each start would cost a
  486 and land in Loop A's timed cases (the coordinator's order, 2026-12-17). Some: `REPORT /?`, then, if it names
  `/LIST`, `/LIST`, whose "crash, not sent" lines are kept (one waiting in the outbox goes: its Send was given
  already); the newest three of those dealt with as above (`GLOS-DESK crash look found=N offered=K [list]`). GLOS's
  folder on the BIOS's disk (not the file system's own, so unread): nothing offered at the start.
- **REPORTS.EXE** (apps/reports, a toolkit app, linked static as the apps not yet moved: 666,771 bytes as built,
  494,080 as shipped (stripped: tools/shipstrip.py), against 368,858 as built shared; it **joins SHARED_APPS with its own Loop A case**, the
  shared toolkit plan's rule for an app moved, once GLOS's report receiver is usable in Loop A). It runs REPORT as a
  line of GLOS's shell (GLOS_RUN_SHELL, as the Control Panel runs CLOCK and the Monitor SERVICES), its words read every
  150 ms, the window never waiting: "Working: ..." and REPORT's own progress ("Gathering: glos cpu...", "Sending 7342
  bytes to GLOS's server...") while it runs, Send and the rest greyed. `REPORT /?` first, for what it takes.
  - **`/CRASH FILE ...`** ("Crash Report"): "A program crashed" (or "GLOS stopped last time (a panic)"), the program
    named from the report's first line (`prog=`), what happened in words (`vec=0e`: "a page fault (exception 0Eh)";
    a panic's own GLOS-PANIC line), which report (and "2 of 3"); the crash file's text at once, read-only,
    monospaced, wrapped and scrolled (its first 32 KB), then with `/PREVIEW` the report **exactly as Send would send
    it** in its place (`REPORT /QUIET /CRASH FILE /PREVIEW`: nothing kept or sent; the buttons greyed meanwhile; no
    preview: the file stays, said). **Send** (the default) and **Don't Send** (Esc), and a check box **"Do the same
    next time, without asking"**: ticked with Send, `[report] send = always`; with Don't Send, `never`
    (glos_setting_set, as the Control Panel's Updates page writes it). A check rather than two more buttons: four
    buttons crowd the dialog and "Always" or "Never" alone don't say of what; the choice is made with the action it
    repeats, and the Control Panel takes it back. Send shows the result: the id (`R-20261217-0001`) in a field to
    choose and copy (and Copy), or "Not sent: WHY." and "It is kept, and will be sent when the network answers" (the
    outbox) or "It is kept in GLOS's REPORTS folder" (main's REPORT). Don't Send, with `/DECLINE`: `REPORT /DECLINE
    FILE` (the file to `CRASH\KEPT`: neither /LIST, the sweep nor the desktop's start offers it again; with "do the
    same", `never` as well); without, the file is left where it is. Then Next (or Close).
  - **No argument, or `/SEND`** ("Send a Report"): the user's note (many lines: one line in REPORT's header, in
    quotation marks, the shell's own signs `< > | & ^ %` and quotation marks made harmless), what goes with it as
    three ticks (GLOS's log and the crash reports not sent; the PC's devices; its settings, GLOS.CFG without
    passwords or keys: REPORT's `/NOLOG`, `/NODEVICES`, `/NOSETTINGS`), a line that the note, GLOS's version and a
    random number for the PC always go, never its name or addresses; **Preview...** (with `/PREVIEW`: `REPORT
    /QUIET /PREVIEW [/NO...] "NOTE"`, the report shown read-only in a window of its own), **Send** (`REPORT [/NO...]
    "NOTE"`), **Save Without Sending** (`REPORT /SAVE ...`: the kept file named), Close; the id shown to copy. A
    REPORT whose usage doesn't name the three options has the ticks ticked and greyed, "This GLOS's REPORT sends all
    three: it can't leave one out"; no usage at all (REPORT didn't run): the same, "REPORT didn't say what it can
    leave out: all three go", and Send says why it fails if it does.
  - Lines on stdout: `REPORTS start crash N` / `start send`, `REPORTS run ARGS`, `REPORTS can preview decline parts`
    (what `/?` named; `none`), `REPORTS preview BYTES`, `REPORTS sent ID`, `REPORTS saved FILE`, `REPORTS failed ...`,
    `REPORTS declined NAME` (or `dont-send NAME` without /DECLINE), `REPORTS setting send = always|never`, `REPORTS
    parts chosen|all`, `REPORTS end`. A close while a send (or a decline) runs asks first.
- **Where "Send a Report..." is**: the Control Panel's Updates page, a button under the Crash reports heading (`CONTROL
  report` on stdout; `REPORTS.EXE /SEND`, detached); and the Start menu, "Send a Report" among GLOS's own programs
  (FILES' list). The toolkit has no shared Help menu (each app builds its own: gui_about is a dialog only), so it is
  not in the apps' Help menus.
- **The host's shim** (tests/host/glosshim.c): a line of the shell whose program is REPORT is made up, never run
  (REPORT talks to GLOS's real server): `REPORT /?` answers the branch's usage (or main's), a send its progress at
  once and its last line a second and a half on (`REPORT sent id=R-20261217-0001 ...`, then 0002 ...), `/SAVE` a kept
  file, `/PREVIEW` a report (a crash's with its file's lines, read from the drives; the parts left out said so),
  `/DECLINE` the file moved to `CRASH\KEPT` in the drives; `report ok|fail|old` in a script (before its run too):
  sent, refused as with the server unreachable (kept, waiting), or main's REPORT (none of the newer words, kept
  without an outbox). `SHIM REPORT ARGS` on stdout for each.
- **Tests**: tests/host/crashwords_test.c (host-test: the modes, crash files' names, REPORTS's argument, main's and
  the branch's usage, /LIST's lines and its filter, a send's last line, the notices within a notice's 128 bytes, the
  newest three, and the start's look step by step: an empty CRASH folder ends it with no REPORT run, `never` at once,
  the folder unread, main's REPORT without /LIST); GUI scripts, host-only (REPORT made up): reports-crash.txt (three
  reports from tests/gui/mkcrash.py's fixture, each previewed: a page fault sent with "always", a panic kept while the
  server doesn't answer, an invalid instruction declined with "never"), reports-crash-old.txt (main's REPORT: the
  crash file shown, Don't Send leaves it), reports-send.txt (a note with the shell's signs, two parts left out,
  previewed, sent, copied, saved), reports-send-old.txt (main's REPORT: the ticks greyed, no Preview..., the failure
  kept), control-report.txt (the button). Pictures changed: control-updates' nine (the Crash reports group's new
  row); the Start menu's (start, start-tiles, files' launcher: the list's scroll bar, one entry more; nothing else
  moves).
- **Owed**: a Loop A case (a release staged by hand in UPDATE on a native PC: the icon, the notice, Restart with
  Notepad open, the start after it with its install and its notice); "Last checked" on the Updates page from
  UPDATE\CHECKED.TXT (GLOS's updfix writes it: `checked: DATE RESULT`). GLOS's updfix gave FAILED.TXT its
  `back: BUILD`, stopped the service's notification, holds a release whose kernel was put back, and removes an old
  FAILED.TXT at a good install.

## As built: the desktop's side, updates (2026-12-17)

Branch `upd-tray` (the Desktop session's). "GLOS 1.3.0 is ready: restart to install" on the PC's own screen: UPDATE
(apps/update, GLOS's: its SERVICE checks daily and downloads) stages a release and names it in UPDATE\PENDING.TXT,
the next start installs it (kernel/core/update.c); the desktop says so, and restarts the PC when asked.

- **How the desktop learns of it** (kernel/wm/deskupd.c; its words kernel/wm/updwords.c, tested on the host by
  tests/host/updwords_test.c): it looks at GLOS's UPDATE folder by a thread of its own, the desktop never waiting on
  a disk: three seconds after its first turn, at once on the update service's notification, else once a minute. A
  look reads PENDING.TXT (`GLOS-PENDING 1`, a version of letters, digits and `. - _ +`, no `..`), the staged
  release's MANIFEST.TXT's `notes:` when PENDING.TXT names another version (its first kilobyte), INSTALLED.TXT,
  KEEP.TXT and FAILED.TXT until no kernel is on its trial, and TOLD.TXT once; a PC that has never had an update
  reads one missing file a minute. GLOS's folder on a drive of the file system's own alone (a BIOS disk's would go
  through DOS, a game's machine waiting for it): elsewhere it is never looked at (`GLOS-DESK update look off
  why=folder-not-native`).
- **The update service posts no notification** (GLOS's updfix): the desktop's look at PENDING.TXT is the only
  signal, and its notice (whose Restart asks first) the only one. The service logs `UPDATE service ready version=V:
  staged (PENDING.TXT)`.
- **Each notice once**: UPDATE\TOLD.TXT (`GLOS-TOLD 1`, then `ready:`, `installed:`, `failed:`, the versions said;
  UPDATE is the PC's own: no release touches it), written by the look before the desktop says it.
- **The tray's icon**, there while an update is staged: the glyph set's "download" (Font Awesome's, sdk/gui/glyphs.c)
  as one of GLOS's one-bit tray pictures (trayart.h), its tooltip "GLOS V is ready: restart to install". A press
  (or the right button): its menu, **Restart to install GLOS V**, **What's new...** (when the release has notes: they
  are shown as a notice, "What's new in GLOS V", for 20 seconds: one line, the manifest's), **Later**. Twice: the
  Control Panel's Updates page.
- **The notice** (`GLOS-DESK update ready V`): "GLOS V is ready", "Restart to install it now, or later from its icon
  on the task bar.", a **Restart** button; 15 seconds. **A notice's one button** (deskshell.c's
  deskshell_note_act, for any of GLOS's own notices: its words, and the work its press does on the desktop's thread
  with the manager locked; four such may wait at once, a fifth has no button); its close box and its time running
  out do nothing. Apps' notifications had two buttons already (the API's).
- **Restart** (the menu's or the notice's; `GLOS-DESK update restart V`), as built first: programs open (an app's
  own window with a button on the task bar), a pop-up at the icon asked first ("These programs will be closed:"),
  then `glos reboot`. **As the Start menu's since 2026-12-19** (branch `upd-restart`; GLOS's 681304a3 gave `glos
  reboot --update --check` and `--update --end-dos`): lines of GLOS's shell (shsess_exec, each session kept to its
  end: freed sooner, GLOS's asking would be dropped), as FILES' Start menu runs Restart the PC:
  1. `glos reboot --update --check`: the DOS programs that can't answer, "glos reboot: running: C:\WP\WP.EXE (job
     3)" or "... running: WAITSEC.COM in machine 1", exit 1 (0: none). Some: a pop-up at the icon, "These DOS
     programs will be ended:" ("This DOS program ..."), their file names (three, then "and N more"), "Restart to
     install GLOS V anyway?", **Restart anyway**, **Cancel** (`GLOS-DESK update restart dos=N`). Restart anyway: `glos
     reboot --update --end-dos` (`GLOS-DESK update restart anyway`). None, or a GLOS that knows no --check: `glos
     reboot --update` (which refuses for DOS programs itself).
  2. GLOS asks its apps (API 2.40, docs/v1/end-session.md; why GLOS_END_UPDATE: their questions say "restart to
     install an update"), its lines on stdout followed (kernel/wm/updwords.c's updw_ask_feed): from "asking N
     programs", **one notice kept up to date** (deskshell_note_put: its words replaced in place, drawn again with its
     time from now, 60 seconds; closed or run out, the next line brings it back): "Restarting to install GLOS V:
     asking 2 programs...", then "Restarting to install GLOS V: waiting for Notepad..." while a program asks its user
     (the first of those still asking; "NOTEPAD.EXE" said as a word, "Notepad"). No window, no End anyway: each app's
     own question has Cancel, and a silent one is taken as yes.
  3. A refusal (`GLOS-DESK update restart refused code=N`), the same notice's words: "glos reboot: refused by
     NOTEPAD.EXE, PAINT.EXE" is "Notepad and Paint cancelled the restart. The update is still ready." (three named,
     then "and N more"); "a job is running" (a DOS program started since the check), "A DOS program is running or
     waiting to run: end it, then restart."; another, "GLOS can't restart now: WHY." ("already asking the apps").

  The pop-up naming the open programs went: GLOS asks them itself now.
- **After a restart**: installed and kept, "GLOS updated", "GLOS was updated to V." (`GLOS-DESK update installed
  V`); while its kernel is on its trial (KEEP.TXT) nothing yet: a minute's look says it once the kernel is kept.
  Put back, "Update put back", "The update to V didn't start, so GLOS went back to W (WHY)." (`GLOS-DESK update
  failed V back=W`), WHY FAILED.TXT's `why:` (left out when the words don't fit a notice's 128 bytes), W its `back:`
  (roll_back writes none yet: GLOS's to add) or this kernel's build (git describe); never said once an install has
  followed it (INSTALLED.TXT there: FAILED.TXT is left by a later install).
- **The Control Panel's Updates page**: a line under the update settings, from UPDATE's own files read by the
  Control Panel (gui_fopen) every three seconds while the page is shown: "GLOS V is ready: restart to install it."
  with **Restart now**; else "The update to V didn't start: GLOS went back to W." and "Why: WHY." on a line of its
  own (W as the desktop's); "The last update installed GLOS V."; "No update is waiting to be installed." (`CONTROL update ready V|failed V|installed V|none`).
  Not UPDATE STATUS: it names no version for PENDING.TXT, lists the installed releases' folders as staged (their
  STAGED.TXT stays), and is a DOS program to run each time. Its button, **Restart now** (Restart... until 2026-12-19,
  which asked Yes or No first: "The programs that are open are closed first"), asks GLOS to end as the Start menu's
  Restart the PC does: the Start menu's flow, moved from apps/files/power.c to **apps/shared/endflow.c** (FILES and
  CONTROL link it; power.c keeps GLOS's own apps' titles and the desktop's window), with `update` set: `glos reboot
  --update --check`; DOS programs, "This DOS program will be ended: WP.EXE (C:\WP). Restart to install GLOS V
  anyway?" (**Restart anyway**: `glos reboot --update --end-dos`; Cancel), else `glos reboot --update`;
  "Restarting..." half a second into GLOS's asking, its programs live ("Waiting for Notepad: it's asking you about
  unsaved work"), **End anyway** (`glos reboot --force`) and **Cancel**; "Notepad cancelled the restart." for a
  refusal, the shell's words for another, under the title "Restart". Programs by a profile's title, else as a word
  ("Notepad"); `CONTROL update restart V`, then endflow's lines, `CONTROL shell LINE`, `CONTROL power-window ...`,
  `power-line`, `power-dos`, `power-anyway`, `power-cancelled`, `power-refused` (FILES' with its own word). "Last
  checked" isn't there: nothing on the disk says when the service last checked (owed: GLOS's).
- **The host's shim** (tests/host/glosshim.c): a script's `update staged V | none | failed V [W] | installed V`
  (before its run too) writes GLOS's UPDATE folder in the drives as UPDATE and the start leave it; `glos reboot`, a
  line of the shell, is made up ("SHIM GLOS reboot", its end 0.3 s on), refused after `reboot busy` with sshd.c's
  words (`reboot ok` again). Since 2026-12-19 its made-up 2.40 `glos reboot` (fake_power_run, the `power ...` lines)
  takes `--update` before `--check` or `--end-dos` as well as alone, the same but for the asking's why, said in a
  line of its own when the apps are asked: "SHIM GLOS reboot asks why=update" (`why=restart`, `why=exit` for the
  rest); after `power enddos no` (an early 2.40 build) `--update --check` is no command either.
- **Tests**: tests/host/updwords_test.c (host-test: the files read, TOLD.TXT made and read again, what is news step
  by step from staged to kept to put back, a failure after an install never said, the words within their room, the
  service's notification and no other, glos reboot's refusal, when to look); GUI scripts, host-only:
  control-update-ready.txt (staged: the line, Restart... asked, No, Yes and glos reboot; refused, the message) and
  control-update-states.txt (put back, installed, none, staged, read again while shown). Pictures changed (against
  the branch's base, every Control Panel script at 8, 16 and 32 bits: 168 the same): the Updates page's ten, its
  Updates group's new line ("No update is waiting to be installed." where the drives have no UPDATE folder):
  control-updates' nine and control-report's one (no other app's code changed). The desktop's (kernel-drawn) icon, notice and
  pop-up have no host pictures: Loop A's (owed).
  (2026-12-19, the restart as the Start menu's) updwords_test also follows glos reboot's lines word for word as
  endsess.c and sshd.c write them (each kind, a line in two reads, a last line without its end, one too long), the
  check's DOS programs (three named, the fourth counted) and when the question is asked (exit 1 with some; not 0, not
  127), the notice step by step as programs begin and stop asking their users, "refused by" said with one, two,
  three and five names, the question's lines within a pop-up's 48 bytes; notes_test the notice said anew (waiting,
  shown: drawn again with its time from now, gone: -1). GUI script control-update-ready.txt (host-only), anew:
  staged, Restart now with nothing to ask (--update --check, --update, GLOS ends); Notepad asking its user,
  "Restarting..." and its refusal; a DOS program, its question, Cancel, then Restart anyway (--update --end-dos,
  `SHIM GLOS reboot asks why=update`); a GLOS without --update --check, the refusal in the shell's words.
  Pictures (against the branch's base, every script at 8, 16 and 32 bits: 3,660 the same): control-update-ready's
  ready (Restart now's words) and refused ("Notepad cancelled the restart." where sshd.c's job refusal was) changed,
  its ask (the old Yes/No question) gone, asking, dos and refused-job new; control-update-states' ready (Restart
  now); files-power's and start-power's all the same (the Start menu's flow moved to endflow.c unchanged). grip's six
  differ by the drives' copy time alone (their Modified column, the run's clock: so on any two runs).
- **The kernel's image**: 737 -> 739 of its 768 pages (`__kernel_end` c03e1000 -> c03e3000): +8,928 bytes of code
  and words (deskupd.c 3.7 KB, updwords.c 4.3 KB, the rest deskshell.c's button and desktray.c's icon), +1 KB of
  statics (a look's results, the version and notes kept, four notices' buttons); TOLD.TXT's and a manifest's text
  in a kilobyte of the heap, only while a look runs.
  (2026-12-19, the restart as the Start menu's) 734 of 768 pages before and after (`__kernel_end` c03de000): the
  base's .data ended 16 bytes short of .bss's page (.bss is 4 KB aligned), so 17 bytes more would have cost a page. The
  restart's code and words are +3,648 bytes at -O2 (updwords.c's line following and refusal's names the most, notes.c's
  notes_put, deskshell.c's deskshell_note_put); deskupd.c and the desk's three words files (updwords.c, crashwords.c,
  drvwords.c, cold code) are built with -Os now (the Makefile's per-object KCFLAGS, as dos21.c and shlib.c), 4.4 KB
  less: text and rodata 752 bytes under the base's (2,062,617 against 2,063,369), .bss +192 bytes (the lines
  followed, the errors kept; the old question's 160-byte buffer gone), 484 bytes left in the last page.
- **Owed**: a Loop A case (a release staged by hand in UPDATE on a native PC: the icon, the notice, Restart with
  Notepad open, the start after it with its install and its notice; and the service's notification taken; since
  2026-12-19 also the desk's DOS programs' pop-up with a machine's program running, the notice while Notepad asks,
  and its refusal: GLOS's 681304a3 is needed for --update --check and --update --end-dos, until then the desk and the
  Control Panel run --update alone, refused while a DOS program runs); from GLOS:
  `back: W` in FAILED.TXT (roll_back knows its own build), a record of the last check for "Last checked", the
  service's own Restart now (unused now: it can go, or stay), not staging again a release whose kernel was put back
  (it is said once; the service would download it again the next day), and a word if SERVICE's notification's title
  changes (desk_update_heard knows it by "GLOS V is ready").
- **"Last checked"** (2026-12-20, branch small1220): the Updates group's last line, "Last checked: DATE HH:MM" from
  UPDATE\CHECKED.TXT (GLOS's updfix writes it after every check: `checked: 2026-12-20T09:30:00 RESULT`), the date as
  the region writes one (`gui_date_text`, as the Date and Time page's clock), "Last checked: Never" without the file;
  read with PENDING.TXT and the rest every three seconds while the page is shown, so a check that ends then is said
  (`CONTROL update checked DATE`, or `never`). The shim's `update checked WHEN [RESULT]` and `update never` write and
  take away the file; control-update-states.txt has Never, then a check's date while the page is open, then a later
  one. Pictures changed: the Updates page's (the line under the state).

## 6. The server's program

**As built (2026-12-16):** the owner's domain **updates.nulph.dev** reaches the build host's nginx (the proxy of the
owner's other nulph.dev sites), whose *.nulph.dev certificate (Let's Encrypt, ECDSA P-256, chained to ISRG Root X1/X2:
BearSSL's to check) serves it. `tools/server/install-nginx.sh` installed the site (the owner's leave for sudo, for this
site alone): `/glos/report` to the receiver (POST only, 1 MB, no access log), `/glos/` the releases' folder
(`/srv/bulk/glos-server/updates/`, GET only), the rest 404. The receiver, `tools/server/glos_reportd.py` (Python's
standard library alone), runs as a user service (`glos-reportd.service`, `tools/server/deploy.sh`) on 127.0.0.1:8470
and keeps reports in `/srv/bulk/glos-server/reports/YYYY/MM/DD/R-YYYYMMDD-NNNN.txt` and `.meta`; `reports.py list` and
`show ID` read them there. `tools/server/test_reportd.py` checks it (13 cases: the refusals, 1 MB, 50 a day an install).
The first report over HTTPS from outside the program: R-20261216-0001 (curl, the build host).

What follows was the plan before it:

Static files served by the web server; one small program behind it for `POST /glos/report`: checks the size and the
fields, stores the report, decodes its stack against that build's `symbols/glosk.elf` (addr2line, as the panics are
read by hand today), and groups reports by build and fault address. A page lists the groups (newest first), each
with its reports and its decoded stack, and the reports sent by hand by their ids; reachable by us alone. The same
reports by id for our tools (an authenticated `GET /glos/report/<id>`, or a script over SSH to the server), so a
session asked to "look at R-20261216-0042" can read it. To be decided with the owner: the host, the domain, and
who can see the reports' page.

## 7. Open questions for the owner

- The server: its host and domain (and its operating system), when it is to be set up.
- The first release on the update channel: which build, and the version numbering (1.0.0, or by date).
