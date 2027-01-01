# The games dashboard: Library, Store, Hardware, Controllers, System (plan)

**Status (2026-12-31): plan and mock screens (step D0), for the owner's review; nothing is built.** The Desktop
session's to build; the kernel's, the loader's and the drivers' parts (section 9's asks) are the GLOS session's.
**(2027-01-01) D1's first part is built** (branch d1): DASH.EXE's frame, the toolkit's focus by direction and pads as
keys, `[boot] shell`, the Start menu's and the desktop's entries; asks 1-3 wait on the GLOS session ("As built" at the
end). **D1's second part is built** (branch d1b, on GLOS's API 2.46 and its boot modes, branch dashk): the Guide and
Win+G, the shell watched and handed over, Switch to desktop and back ("As built (D1, second part)").

The owner, 2026-12-31, with two pictures of the idea (`GLOS-GamingMode.jpeg`, the home screen, and `GLOS-Store.jpeg`,
the Store; kept outside the repository, with the MGA-Glide checkout's docs): a **games-console dashboard**, as
Windows 11's full-screen Xbox mode is, which **is also the Store and replaces the Games app**. On every screen:

- the GLOS wordmark at the top left; a strip of tabs, **Library, Store, Hardware, Controllers, System** (the home
  picture lacks Store by accident); at the top right a pad's mark when one is connected, the network and the clock;
- at the bottom left the pad's buttons and what they do there (A Launch, X Config, B Back; on the Store A Select,
  X Preview, B Back); at the bottom right pills with the PC's real processor and sound card.

The **Library** is a row of box art, the focused game larger in a glowing frame, its title, **PLAY NATIVE**, the
hardware it was made for as coloured tags (VGA 320x200, SB16 OPL3, REAL x86, 16-BIT DOS), a line of maker, kind and
how it runs, and a **QUICK LAUNCH** row of small tiles. The **Store** is a featured game's banner (title, a line under
it, a button to get it, tags, a line about its program), then rows: **NEW FOR GLOS & DOS** and **CLASSIC DOS
ARCHIVE**.

This plan says what each screen shows and where its data comes from, how it is driven by a pad, keys and a mouse,
how GLOS starts into it and leaves it, how games are launched and set up, what the Store holds and how it installs,
how the look scales from a 486 to a Pentium 4, what the toolkit and GLOS must add, and the steps, each with its
tests. Section 0 has the mock screens, drawn by GLOS's own toolkit.

## The owner's decisions (2026-12-31)

Asked with the question tool:

| Question | Choice |
|---|---|
| How GLOS starts | **Three boot modes: dashboard, desktop, text console. A fresh install starts the desktop**; the dashboard is one step away (a desktop icon, the Start menu, the pad's Guide button). The mode is changed in the dashboard's System tab, in the Control Panel and in SETUP |
| The Store's first release | **Free first, paid later**: freeware, shareware episodes (where their makers allow it to be passed on), GLOS's own games and ports, and **"add a game I own"** (brought in from the user's own disks or CD). Accounts, payments and VAT are a later step |
| Which PCs | **Every PC, the look scaled**: the same layout everywhere; on a 486 or an 8-bit card a flat, simpler look (no glow, no animation, covers made at their size beforehand); the full look on Pentium-class PCs at 16 and 32 bits |
| What next | **This design page and mock screens first**, for review before anything is built |

And before:

- **2026-12-11:** the Games Library becomes the Store's "My Library": the library's logic (`apps/shared/gamedb.c`,
  `gamelib.c`) kept apart from its window. Here it is the Library tab.
- **2026-12-13:** the Games app on hold until the Store is planned properly; **DOSBench dropped** (the Games
  Library plan's "DOSBench from a game's page" is gone).
- **2026-11-06** (the Games Library's review): box art is the user's own pictures, the games' icons and screenshots;
  **nothing fetched online in v1**, a source later only if its terms allow. The Store's art comes from GLOS's own
  catalogue server (6.2): the owner's question 5.
- **2026-11-19:** Fifth Wheel and Echoes of the Void "are too big and need to have their own development timelines";
  GLOS ships two games of its own (Fall Line, Cushion).

## The rules it keeps

- **The shared toolkit's ABI** (shared-toolkit-plan.md 5.4): each new structure and function in section 8 is marked
  as the parity plan marks them: **(toolkit's)**, **(callback's)**, **(app's)** (frozen once released, its size
  first), **(opaque)**, **(new function)** (a slot appended to `sdk/gui/exports.list`, GUI.SHL's minor grown).
- **API additions** (section 9) in the next minor of the day (2.46 if nothing comes first), by the API's own rules,
  bumped in its four places (api.h, `version()`'s bits, `tests/shell/basic.out`, APITEST's version case).
- **Fix the toolkit, the window manager or the API, never work round them in an app** (the owner, 2026-12-11).
  What the mocks draw by hand in canvases (section 0) becomes the toolkit's before the dashboard is built.
- **As toolkit 2 has it:** usable by keys alone (here by a pad alone too), 640x480 at least, 8, 16 and 32 bits,
  colours by role, UTF-8, `GUI_T` on every string a user sees.
- **No new Help pages before UAT** (the owner's rule): the dashboard's page comes after it.
- **No game's art, logos or names in GLOS's own pictures** beyond facts: the mocks' covers are made in code.

## 0. The mock screens

Drawn by GLOS's own toolkit (`sdk/gui`) on the host's shim, exactly as an app's window is drawn for the GUI goldens:
`tests/host/dashmock.c`, a host-only prototype with made-up data, never built for GLOS. `make dash-mock` (in the dev
container, as `gui-goldens`) draws them again into `build/host/dashmock-shots/` and packs them into
`docs/v1/apps/dashboard-mock/` (`tests/host/dashmock/pack.py`). Its scripts are `tests/host/dashmock/library.txt` and
`store.txt`; each runs at three screens, the full look with `[display] font_smoothing` on. The prototype chooses its
look by 7.1's rule (8 bits flat; 16 and 32 bits full, the shim's CPU rating being 6). It is not in APPS (the host
apps' list), `gui-goldens` or Loop A's suites, and has no DJGPP rule: nothing of it is in GLOS's image.

The covers are nobody's box art: a gradient and a few shapes each (a slope with firs for Fall Line, an arena for
Cushion, a road and a lorry for Fifth Wheel), the title written over it. The titles are GLOS's own games, the owner's
dgk games and made-up ones (Cave Runner, Moon Base, Star Patrol ...) standing for games a user brings from their own
disks. The Store shows no prices (decision 2): FREE, INSTALLED, DOWNLOAD and IMPORT.

**The Library, the full look (1024x768, 32 bits; the CPU pill says a Pentium III):**

![The Library at 1024x768x32, the full look](dashboard-mock/library-1024x768x32.png)

**The Library, the flat look (640x480, 8 bits: a 486's):**

![The Library at 640x480x8, the flat look](dashboard-mock/library-640x480x8.png)

**The Store, the full look (1024x768, 32 bits):**

![The Store at 1024x768x32, the full look](dashboard-mock/store-1024x768x32.png)

**The Store, the flat look (640x480, 8 bits):** a small screen leaves the line about the featured game's program to
its page, and puts the tiles' badges at their top, so the titles have the width.

![The Store at 640x480x8, the flat look](dashboard-mock/store-640x480x8.png)

**At 800x600, 16 bits (the full look):**
[the Library](dashboard-mock/library-800x600x16.png), [the Store](dashboard-mock/store-800x600x16.png).

### What the toolkit draws in them today

- **Text:** every label in the scaled TrueType faces (`gui_font_scaled`, Liberation Sans from PDFFONTS.DAT, R1), at
  sizes from the screen's height (never below 11 pixels), smoothed at 16 and 32 bits.
- **Buttons with styles** (S1-S4): PLAY NATIVE and GET (flat, rounded, green, the pad's A as a picture beside the
  text); the hardware tags (flat buttons in the tags' colours); the Quick Launch tiles (a cover's small copy beside
  the title); the footer's pills (a dot beside the text); the tabs.
- **Boxes with styles:** the tab strip's and the hero's panels (a face colour and a line round it).
- **The ground** of the full look as a style's picture (`gui_style_picture`, S3): a dark gradient, a faint grid at
  the top left, a few lines as a circuit board's; the flat look's a colour.
- **8 bits:** pictures dithered into the palette's cube by `gfx_image`; the flat look's colours are the cube's own,
  so fills and pictures agree.

### What it can't match yet, and what the plan adds

| The concept | The mocks today | Added by |
|---|---|---|
| A row of box art, the focused one larger, the row cut by the screen's edges | A canvas draws it (the `gui_tiles` grid is of 32-pixel icons) | The shelf widget (8.3) |
| PLAY NATIVE over the focused card's foot | Widgets can't overlap: Play sits under the card | The shelf draws its focused card's button (8.3) |
| The focus's glowing frame and corner marks; Play and Buy glowing when focused | Drawn in the canvases; the toolkit's focus is a dotted line | A style's focus look (8.4) |
| Rounded panels and pills (the tab strip, the banner, the status pills, Play) | Only buttons have shapes: corners at most 8 pixels, not smoothed; boxes square | Shapes for boxes, a pill shape, smoothed corners (8.5) |
| The chosen tab's underline (amber into green) | Not drawn | The tabs' style (8.7) |
| Tabs tight at 640x480 | A button is five lines of its text wide at least (`GUI_BTN_W`): the strip fills the header at 640 | A style's least size (8.5) |
| Two-line titles on the Quick Launch tiles | A button's text is one line | The shelf's landscape tiles (8.3) |
| "AUDIO:" bold and the card's name plain in one pill | A button has one font | Left as it is |
| The wordmark's glow | A canvas blurs the text (the flat look: a label) | The dashboard's own picture of it, made per size: no toolkit change |
| The pad, network and button marks | Canvases | Icons in ICONS.DAT (`tools/mkicons.py`) |
| A Wi-Fi mark | GLOS has no Wi-Fi: the mark will be the network's link (cable, USB network), Wi-Fi when GLOS has it | 2.1 |
| Smoothed text | Only by `[display] font_smoothing` (the mocks set it for the full look) | The owner's question 9 |
| A wide screen (the pictures are 16:9) | GLOS's usual modes are 4:3: five cards and a part across, not six | Sizes from the screen's height (7.2); wide custom modes show more |
| The ground's picture | Kept by the toolkit at 4 bytes a pixel, 3 MB at 1024x768 | Pictures kept at the screen's depth (8.8) |

## 1. What GLOS has already

- **The Games Library** (`apps/games`, GAMES.EXE; `games-library.md`): the folders of games scanned (C:\GAMES first)
  and games known by their files (`gamedb.c`: 91 well-known games, title, year, maker, kind, program, a companion
  file, set-up program, direct mode); the library in GAMES.CFG (`gamelib.c`: each game's folder, program, picture,
  notes, favourite, time played, last played, times); thumbnails made and kept (`thumbs.c`); a game's Properties as
  its `[program NAME.EXE]` profile; Play by the profile, the time counted.
- **Packages** (`apps/pkg`, PKG.EXE; `tools/pkg/pkg.py`; PRD D58): sources of signed indexes (INDEX.TXT, INDEX.SIG:
  Ed25519 by a key in `KEYS\PKG\`), zips with their size and SHA-256; GLOSPKG.INI says where a package goes and
  its programs' profiles (set when installed, taken out when removed); FreeDOS's repositories as unsigned sources; a
  window with its work on a worker's thread (`win.c`); downloads to 16 MB (`MAX_DOWNLOAD`).
- **The update service** (`update-plan.md`): the owner's server, `updates.nulph.dev`, static files under `/glos/`
  (LATEST, MANIFEST, signed by the owner's offline key) and a receiver for crash reports; the Control Panel's
  Updates page.
- **The toolkit:** styles (S1-S9: colours, fonts, borders, padding, pictures, button looks and shapes, owner-drawn
  items, resource properties), scaled fonts (R1), tiles (`gui_tiles`), canvases, pictures fitted (`gui_picture_fit`),
  tasks on a worker's thread (`gui_task_start`, `gui_task_post`), timers.
- **The desktop's effects** (`kernel/wm/desk.c`, `[desktop] effects = auto|on|off`): rounded corners and shadows,
  on by itself at 16 or 32 bits with a CPU rating (CPURATE's) of 1 or more (`FX_RATING`, a Pentium II 300's), and
  told to apps as the theme's `effects`.
- **Full-screen apps** (`fullscreen-apps.md`): `GLOS_WS_FULL` (no frame, the whole screen, no task bar); shown by
  the display itself when alone in front (F1); a game's own mode inside a larger desktop (`GLOS_WF_OWN_MODE`, F3);
  DOS-GL's `DGL_GLOS_FULL` (F2).
- **Pads** (`docs/gamepad.md`): GLOS's USB stack (UHCI, OHCI, EHCI), HID pads, Xbox 360 and Xbox One/Series pads
  (`kernel/drv/xpad.c`), two at once; `glos joy` for scripts; the virtual game port; `[joystick] map`, `range`,
  `port`, and a program's own `joymap`; for apps `GLOS_INPUT_PADS` and `GLOS_EV_PAD` (buttons 1 A, 2 B, 3 X, 4 Y,
  5 LB, 6 RB, 7 View, 8 Menu, 9-10 the sticks' clicks; the D-pad moves the left stick). **Not there:** the Guide
  button (the 360's report has it, byte 3 bit 2, which `xpad.c` leaves; GIP sends it in a message of its own, 07h,
  not read), the triggers.
- **The desktop's shell:** FILES.EXE, one of `[desktop] start`'s programs (`kcfg_desktop_started`), registered as
  the shell (`GLOS_SHELL_DESKTOP`), told of the Start key and Ctrl+Alt+Del (`GLOS_EV_SHELL` LAUNCH, TASKS); if it
  can't start or ends, the desktop's own notice (`kernel/wm/desknoshell.c`: Try again, Text console), which watches
  FILES.EXE by its name.
- **Starting GLOS:** the loader's start-up menu (`loader/main.c`, `[boot] default`, `timeout`), its F8 dialog ("Start
  GLOS how?": Normal, Safe, Safe console only, Text console only, Show every step), BOOTNEXT's line for the next
  start alone; `[display] mode = none` (no desktop); `glos display on` and `off`.
- **Machines and profiles:** every DOS program in a machine of its own (N6g); `[program NAME.EXE]`: `screen =
  window|full`, `direct`, `machine`, `memory`, `env`, `autoexec`, `joymap`, `args`, `dir`, `title`, `icon`, `menu`,
  `group`; a program a machine's COMMAND.COM starts gets its own profile too (2026-12-20, the owner's choice: a
  batch file's game); the virtual Sound Blaster (`[sound] virtual`, `vsb.md`) and soft FM; CD audio, and ISO and
  CUE/BIN images as drives.
- **What the PC is:** SYS STAT's kinds (the Task Manager's, 2.21-2.41): SYSTEM (the CPU's name, clock and rating),
  MEMORY, DEVICE_LIST (every device and its driver), PCI, USB_LIST, DRIVES, NETIFS, GPU (the card's lock), AUDIO and
  DISPLAY (as `glos audio` and `glos display` say).

## 2. The screens

The dashboard is one app, **DASH.EXE** (`apps/dash`), a full-screen window (`GLOS_WS_FULL`), its tabs pages of one
window. GAMES.EXE retires with D2: its library file (GAMES.CFG) is the Library's, read and written by the same
`gamelib.c`.

### 2.1 Every screen

- **The header:**
  - the wordmark (the dashboard's own picture, a size for each screen height; the flat look's without its glow);
  - the tabs, the chosen one amber;
  - at the right: a pad's mark while one is plugged in (INPUT PADS, `GLOS_EV_PAD`'s plug and unplug), the network's
    (NETIFS: the link up, an address from DHCP) and the clock (as `[region]` writes times).
- **The footer:**
  - the pad's buttons that do something on this screen, each with its word (A, X and B as in the pictures; Y where it
    sorts or finds);
  - the pills: the processor (SYSTEM's `cpu_name` and `cpu_mhz`: "Pentium III 1.4 GHz") and the sound card
    (DEVICE_LIST's audio device as `glos audio` names it; "Sound Blaster 16 (virtual)" where the game sees the
    virtual one). A third, the display card, on screens wide enough (DEVICE_LIST's display device).
- **Notifications** are the desktop's (drawn over the full-screen window). While a game is in front they wait
  (`fullscreen-apps.md`'s open question: the owner's question 10).

### 2.2 Library (the home tab)

- **The shelf:** the games, the last played first, then the rest by title; the focused one in the middle, larger,
  framed (the glow in the full look). Its title on its cover. Under it:
  - **PLAY NATIVE** (A): as its profile says (section 5);
  - its **tags**: from the catalogue's entry when the game is known there (6.2), else from `gamedb.c`'s and the
    profile's ("DOS", "SOUND BLASTER", "DIRECT"), else none;
  - a line: maker, kind, how it runs ("Native MS-DOS in a machine", "A GLOS app, full screen", "DOS-GL, full
    screen"), and the time played.
- **QUICK LAUNCH:** the games played last, as small tiles; A plays at once. Below the shelf so a pad reaches it with
  one Down.
- **All games** (Y): the library as a grid of covers, sorted (title, last played, time played, favourites) and found
  by typing (a keyboard) or by an on-screen row of letters (a pad: the shelf's own, 8.3).
- **A game not there any more** (its program gone at the last scan: gamelib's `gone`): its cover dimmed, "Not found:
  scan again or remove".
- **Data:** `gamelib.c` (GAMES.CFG), `gamedb.c`, the catalogue (6.2) when a game is matched, the profiles (SETTINGS),
  the covers' cache (7.3).

### 2.3 A game's page (A on a game, or View)

- Its cover large at the left; at the right its title, tags, the line of maker, kind and year, what it needs and
  whether this PC has it (from the catalogue: "Needs a Matrox G200 or better: this PC has an S3 ViRGE", in amber),
  the time played and when last, the user's notes.
- **Buttons:** PLAY NATIVE (A), **PLAY IN A WINDOW** (where it can: section 5), **CONFIG** (X), **SET UP** (its
  set-up program, where `gamedb.c` or the catalogue names one), **FAVOURITE** (Y), **REMOVE FROM LIBRARY** (nothing on
  the disk is touched, as today), **UNINSTALL** (a Store package: PKG's remove).
- **A port without its data** (6.1): "Needs your game files" and **ADD FROM A DISK** in place of Play (6.3).
- **Screenshots** taken while it ran (later; the Games Library plan's), as a row.

### 2.4 A game's Config (X)

A form over its profile, `[program NAME.EXE]` in GLOS.CFG, read and written through SETTINGS as the Games Library's
Properties are today (section 5 has each row's meaning):

- **Screen:** full screen or a window (`screen`); its own machine (`machine`); direct mode (`direct`).
- **Sound:** the card it sees: the virtual Sound Blaster 16, the PC's own card, or none (a new key: ask 5); its
  `BLASTER` (`env`); FM by soft FM or the chip.
- **Memory:** the most it is given (`memory`: auto, none, or a number of KB).
- **Speed:** slower for a game that runs too fast on a fast PC (later: ask 7).
- **Controller:** the pad's mapping onto the game port (`joymap`, the Control Panel's editor) and, new, onto keys
  (ask 6): a picture of the pad, each button's key chosen from a list.
- **Program:** its arguments, its folder, a batch file first (`args`, `dir`, `autoexec`).
- **Reset to the catalogue's** (a known game: the profile the catalogue gives).

### 2.5 Store

- **The featured game** (the catalogue's choice): its banner (the catalogue's art), title, a line, its tags, a line
  about its program ("32-bit DOS program (DJGPP), Pentium II and a Matrox G200 or better"), and **GET** (A): FREE now,
  a price later (D7); INSTALLED and PLAY when it is.
- **Rows**, as the catalogue's `[row]` sections say: in the first release "NEW FOR GLOS & DOS" (GLOS's own and the
  ports), "CLASSIC DOS ARCHIVE" (freeware and shareware), "FREEDOS GAMES", and "FROM YOUR OWN DISKS" (the ports
  that take a user's data, with the import's tile first). Each tile: art, title, a badge (FREE, DOWNLOAD,
  INSTALLED, UPDATE, IMPORT, NEEDS YOUR DISK).
- **Y:** find in the catalogue (title, maker, kind, tag), and filters: runs on this PC, free, installed.
- **Data:** the catalogue (6.2), PKG's installed list (`PKG\NAME.LST`), the Library.

### 2.6 A Store item's page (A on a tile; X previews)

- The banner, title, tags, the description (Markdown, shown by the toolkit's rich view: `markdown.c`), screenshots
  (X: one at a time, the whole screen), what it needs against this PC (green "Runs on this PC", amber with the
  reason), its size, its version, its licence in a line ("Freeware: passed on with its author's permission",
  "Shareware: episode 1; the rest from its maker"), its maker's address (shown, not opened).
- **GET / INSTALL:** PKG's install from the Store's source (6.2): its steps as a bar on the button (fetching,
  checking, unpacking), cancellable (B). Then the game is in the Library and PLAY is offered.
- **UPDATE** when the catalogue has a newer version; **UNINSTALL** (PKG's remove: exactly what it put).

### 2.7 Hardware

What this PC is, for games, in a page of large rows, each opening its details:

- **Processor:** SYSTEM's name, clock and CPURATE's rating ("about a Pentium III 1 GHz").
- **Memory:** MEMORY's, and what DOS programs are given (`[dos] memory`).
- **Display:** the card (DEVICE_LIST), its memory, the mode (DISPLAY), and its 3D for DOS-GL by family (Matrox,
  Radeon, GeForce, Savage, Permedia, S3, SiS, or the software renderer).
- **Sound:** the card and its driver (DEVICE_LIST, AUDIO), FM (a chip, or soft FM), what games are told (the virtual
  Sound Blaster's `BLASTER`), MIDI out.
- **Controllers:** what is plugged in (USB_LIST), the game port's source.
- **Network and disks:** the link and the address (NETIFS); each drive's free room (DRIVES), which an install
  needs.
- **What runs here:** the Library's and the Store's tags against this PC: which need more than it has.
- **Data:** SYS STAT's kinds above (the Task Manager's); nothing new but ask 8.

### 2.8 Controllers

- The pads plugged in, by name and kind (DEVICE_LIST's `is=xbox360-pad`, `hid-pad`), each with a live picture: the
  sticks, the buttons, the D-pad as GLOS_EV_PAD has them (the Control Panel's Game controllers page's test).
- **Which pad is joystick A and B**, the game port on or off (`[joystick] port`), the axes' range (`range`), the
  mapping (`map`): the Control Panel's editor (`control-padmap`), in the dashboard's look.
- **The Guide button's stand-in** for a pad without one (a SNES pad): Select and Start held together (a choice).
- **Keys:** the keyboard's equivalents (section 3) shown.

### 2.9 System

- **GLOS starts with:** Desktop, Dashboard or Text console (`[boot] shell`, section 4).
- **Switch to the desktop** (section 4) and **Text console** (the desktop off, as the no-shell notice's button).
- **The look:** automatic, flat or full (`[desktop] effects`: the dashboard follows the desktop's rule, 7.1); the
  screen's mode (the Control Panel's Display page opened).
- **Sound:** the master volume (the Mixer's).
- **Updates:** GLOS's update service's state ("Update ready: restart to install", the Control Panel's Updates page's
  source), and the Store's games with updates.
- **Restart and Shut down** (END: GLOS's asking of every app).
- **About:** GLOS's version, the dashboard's, the catalogue's date.

## 3. Navigation

**The focus** is on one tile, button or tab at a time, shown by its frame (the flat look's: a two-pixel line in the
accent and the corner marks; the full look's: the frame, the marks and the glow). It moves by direction to the
nearest that way (8.1); in a shelf along the shelf, the shelf scrolling to keep it in the middle. Each row and tab
remembers its own focus: Up from Quick Launch comes back to the game it left. Up from the top row reaches the tabs.

| Pad | Keyboard | Mouse | Does |
|---|---|---|---|
| D-pad, left stick | arrows | pointing | move the focus; held: again after 400 ms, then every 80 ms |
| A | Enter, Space | a click | launch, choose, press |
| B | Esc, Backspace | the right button on the ground | back: a page closes; on a tab's top level, nothing (dashboard mode) or back to the desktop (desktop mode) |
| X | F2 | (a button on the page) | Config (Library), Preview (Store) |
| Y | F3, or typing | (a button) | find, sort and filter |
| LB, RB | Ctrl+Page Up, Ctrl+Page Down, Ctrl+Tab | a press on a tab | the tab before, the next |
| View | F1 | | the focused game's page |
| Menu | the menu key, Shift+F10 | the right button on an item | the item's menu (Favourite, Remove, Properties) |
| Guide | the Windows key with G | | the dashboard from anywhere (section 4, ask 1) |
| Right stick | Page Up, Page Down | the wheel | scroll a long page (a game's description) |

- **The mouse** points and clicks as anywhere in GLOS; a press on a tile focuses it, a second launches it (as a
  double click). The pointer hides while a pad or keys drive it and shows when the mouse moves.
- **In dashboard mode** the Windows key and Ctrl+Esc (GLOS's LAUNCH) bring the Library's top, and Ctrl+Alt+Del
  (TASKS) the dashboard's list of what runs (switch to it, end it).

## 4. Boot modes and switching

**One setting, `[boot] shell = desktop|dashboard|console`** ("GLOS starts with", default `desktop`; the name is the
owner's question 1):

- **desktop:** as today: the desktop at `[display] mode`, `[desktop] start`'s programs, FILES.EXE the shell.
- **dashboard:** the desktop's screen and window manager as ever, but the shell started is **DASH.EXE**, full
  screen, registered as the shell (`GLOS_SHELL_DESKTOP`); `[desktop] start`'s other programs start beside it
  (services, tray apps); FILES.EXE not until it is asked for. The tour and tips (`[desktop] tour`, `tips`) wait for
  the desktop.
- **console:** no desktop this start, as F8's "Text console only" (the loader's `BI_F_NODESK`), but **`[display]
  mode` is left as it is**, so `glos display on` brings the desktop back at its mode (today the console is `mode =
  none`, which forgets the mode).

**Where it is set:**
- the dashboard's System tab;
- the Control Panel's Start-up page (it shows `[boot]`'s keys already: the new key is on it by the schema);
- SETUP, on its screen of the start-up menu's default and wait (`setup.md`: a third row);
- F8's dialog for one start (ask 2: "Dashboard this time"), and BOOTNEXT (`glos dashboard`).

**From the dashboard to the desktop** (System's Switch to desktop, or B at the top level in desktop mode):
- in **dashboard mode**, the shell is handed over: DASH asks GLOS to make FILES.EXE the shell (ask 3), FILES starts
  and registers, and DASH hides (kept running, so the Guide brings it back at once; ended instead on a PC of less
  than 24 MB, the owner's question 3). The desktop's no-shell notice never shows for a hand-over;
- in **desktop mode**, DASH is an app in front of the desktop: it hides (or ends, as above).

**From the desktop to the dashboard:** the Guide button (ask 1), a desktop icon and the Start menu's Games entry
(DASH.EXE's profile: `menu = 1`, `desktop = 1`, `group = Games`, in place of GAMES.EXE's), the Windows key with G.

**From the dashboard to the console:** System's Text console (as `glos display off`). Back: `glos display on`.

**If DASH can't start** (GUI.SHL refused, DASH.EXE missing) or crashes as the shell: the no-shell notice as for
FILES today, its first button Try again, a second **Desktop** (FILES as the shell this time), the third Text console.

## 5. Launching games

**PLAY NATIVE** is the game's own way, full screen, as fast as the PC allows:

- **A DOS program:** in its machine, full screen from its start (`screen = full`); exclusive (a session) where its
  profile says direct mode or the program needs the card itself (DOS-GL's own full screen).
- **A GLOS app** (Fall Line, Cushion): full screen (`GLOS_WS_FULL`), the app's own switch (Fall Line's F11) asked for
  by a word on its command line (`-full`: new, Fall Line's and Cushion's).
- **A DOS-GL program under GLOS:** full screen as an app (`DGL_GLOS_FULL=1` in its environment: F2, F3's own mode)
  where the card can draw for an app (Matrox), else a session.

**PLAY IN A WINDOW** (the game's page): a DOS program's machine in a window of its own (its Terminal); a DOS-GL program
windowed (`GLOS_DRAW_VRAM`, Matrox) or by its software renderer; a GLOS app in its window.

**While it runs:**
- the dashboard keeps the job's handle (JOB) and waits; the game's time counted at its end (`gamelib_played`);
- **the Guide button** (ask 1): from a full-screen app or a machine, the dashboard comes in front (a machine switched
  away from as by Ctrl+Alt+Tab; the game goes on behind, as GLOS's apps and machines do); from an exclusive session,
  nothing: a session in a graphics mode can't be switched away from (`fullscreen-apps.md`), and the Guide is not
  passed to the game either;
- at its end the dashboard is in front again, on the game's page; a crash's report (`CRASH\CRASHnnn.TXT`) offered as
  the desktop offers it.

**A game's Config** (2.4) writes its profile; each row is today's key except:
- **the card it sees** (ask 5): today `[sound] virtual` is for every machine, and a game's choice is its `BLASTER`
  alone;
- **the pad as keys** (ask 6): today the pad feeds the game port alone (`joymap`); many DOS games take only keys;
- **speed** (ask 7, later).

## 6. The Store

### 6.1 What "free first" holds

Candidates for the first catalogue, each to be checked for its licence and, where it is somebody else's, its
maker's permission (6.4). Which go in is the owner's (question 4).

| What | Examples | Its data | Licence and state |
|---|---|---|---|
| **GLOS's own games** | Fall Line (SKI.EXE), Cushion (HVCRAFT.EXE) | GLOS's | GLOS's; installed with GLOS already: shown INSTALLED, updated with GLOS |
| **The owner's dgk games** | Fifth Wheel, Pilot Islands, Echoes of the Void | their own | the owner's; "their own timelines" (2026-11-19): each when it is ready, free or not as the owner says |
| **Ports, with free data** | PrBoom-plus (Doom's engine) with Freedoom's levels; ClassiCube | Freedoom's (a BSD-style licence); ClassiCube's own | the engines' licences; the data's terms to check |
| **Ports, the user's data** | Quake, Quake II, Half-Life, Quake III Arena, Return to Castle Wolfenstein, Duke Nukem 3D, Doom (PrBoom-plus), Need for Speed II SE, Jonah Lomu Rugby | the user's, from their disks or CD (6.3) | each port's licences (DOS-Ports' folders); the engine from the Store, the data never; a port with code that isn't free to pass on (NFS II SE's build carries EA's code; Half-Life's game code is under Valve's SDK terms) only if that is cleared |
| **Shareware episodes** | the first episodes of shareware games whose licences let them be passed on unchanged, free of charge | the episode's | each licence read; written permission kept where the licence is unclear (6.4) |
| **Freeware** | games their rights holders released as freeware for anyone to pass on | the game's | the release's terms kept with the entry |
| **FreeDOS's games** | FreeDOS's repositories' games group | the package's | each package's own (its LSM); PKG reads FreeDOS's sources already, unsigned and said so |
| **Add a game I own** | anything on the user's disks | the user's | nothing is distributed (6.3) |

MIDI Studio's demonstration songs and other non-games are not the Store's (the owner's question 4).

### 6.2 The catalogue

**On the server**, beside the update service's files (`updates.nulph.dev`, static, HTTPS):

```
/glos/store/stable/CATALOG.TXT  CATALOG.SIG    the catalogue and its signature
/glos/store/stable/art/ID/...                  each item's pictures, made at the looks' sizes (7.3)
/glos/store/stable/text/ID.MD                  each item's description
/glos/store/pkg/INDEX.TXT  INDEX.SIG  *.ZIP    a PKG source: the games' packages
/glos/store/testing/...                        the benches' channel first, as the updates' is
```

**CATALOG.TXT** is text, as GLOSPKG.INI is, signed whole (CATALOG.SIG is PKG's form, `glos-pkg-ed25519 BASE64
COMMENT`, by the Store's key: the owner's question 7):

```
GLOS-CATALOG 1
date = 2027-02-01
featured = PILOTISL
[row new]
title = New for GLOS & DOS
items = FWHEEL PILOTISL ECHOES CUSHION SKI
[item PILOTISL]
title = Pilot Islands
kind = glos                      (glos, port, freeware, shareware, freedos, import)
package = PILOTISL 1.0           (PKG's name and version; none for an import)
maker = ...
genre = Simulation
year = 2026
players = 1
tags = GLOS NATIVE|DOS-GL 3D|SB16|REAL x86
needs = rating 1; memory 32768; dosgl matrox; drive 60000
licence = The owner's: free
art = cover banner tile shot1 shot2
run = PILOTIS.EXE                (the program the Library plays, and its profile below)
profile = screen=full; memory=none
data =                           (a port: the files its data must have, 6.3)
known = PILOTIS.EXE 1834520 sha1:...; DATA\WORLD.PAK 40221184
```

- **Tags** are the catalogue's words in fixed colours by their first word (VGA and resolutions amber, sound cyan,
  GLOS NATIVE green, the processor white, the program's kind grey), so a new tag needs no new dashboard.
- **Needs** in words GLOS can check: a CPU rating, memory, a DOS-GL family, a sound kind, free room.
- **Read** by `apps/shared/catalog.c` (D5), every number checked, a line it can't read passed over, the whole refused
  without a good signature; host-tested and fuzzed (as `pkg`'s index is).
- **Kept** on the PC with its date (`DASH\CATALOG.TXT`), read again at most once a day or when asked; the Store works
  from the kept copy without the network.

**Installing** is PKG's: the catalogue names a package, the Store's PKG source has it signed. PKG's installing moves
into `apps/shared/pkglib.c` (D5), used by PKG.EXE and by the dashboard, its work on the dashboard's worker thread
(as PKG's window has it: `win.c`), with its steps and a cancel; `MAX_DOWNLOAD` grows past 16 MB (Quake II's demo,
Freedoom) with the zip streamed to the disk. The package's GLOSPKG.INI sets the program's profile as now; the
dashboard then adds the game to the Library (`gamelib_add`) with its catalogue id.

### 6.3 Add a game I own

- **Where from:** a drive or a folder the user chooses (D:, the CD; C:\GAMES; a stick).
- **Found** by the catalogue's `known` lines (names, sizes, and a hash of one file where names are common) and by
  `gamedb.c`'s list; what neither knows, by the Library's own rule (a program named as its folder, or the only one)
  and then by hand (`gamelib_add`).
- **For a game on CD** (Jonah Lomu Rugby): its files copied to C:\GAMES\NAME, or the whole disc kept as an image
  (CUE/BIN, ISO) beside it, mounted as its CD drive while it runs, so it plays without the disc (CD audio from the
  image).
- **For a port:** the engine installed from the Store (6.2), the user's data files found and copied (or pointed at)
  where the engine wants them; the Library's game is then playable.
- **The profile** the catalogue gives (direct mode, memory, sound), else gamedb's (`direct`), else none.
- **Nothing is sent anywhere:** the matching is on the PC against the kept catalogue.

### 6.4 Licences and pictures

- **Box art and classic titles are other people's.** The concept's covers are third parties' art: the catalogue
  carries a picture only with its rights holder's permission (or our own: GLOS's games, the owner's, the ports'
  own free art). Otherwise a game's cover is made as the mocks' are (a gradient and its title), or the user's own
  picture or a screenshot, as the Games Library has it.
- **Names** are facts: the Store names games as they are named, without their logos.
- **Shareware and freeware:** each licence read for passing on through a download server; where it is unclear,
  the maker's written permission asked for and kept on the server with the entry (not shipped). An entry whose
  permission is withdrawn is taken out of the next catalogue; the PC keeps what it installed.
- **Ports:** the engine's licence (GPL for most) means its source is offered: the catalogue's entry links DOS-Ports'
  commit, as the package's.

### 6.5 Paid, later (D7: sketched only)

- **Accounts** on our server; the PC keeps a token in GLOS's secrets store, never a password.
- **Paying** on a provider's own page, never through GLOS: the PC shows a short code and an address to open on a
  phone or another computer, and is told when it is paid (a 486's TLS and fonts are no place for card numbers).
- **VAT:** a provider that sells as the merchant of record charges the buyer's country's VAT and files it; the
  owner's choice of provider.
- **Licences:** a signed record for each purchase (the account, the item, the date), checked by the dashboard before
  an install; nothing in the games themselves.
- **Refunds, prices by country, makers' payouts:** its own plan, when the owner asks.

## 7. Scaling the look

### 7.1 The two looks

**The rule** is the desktop's (`[desktop] effects`): **full** at 16 or 32 bits with a CPU rating of 1 or more (a
Pentium II 300 and up), or `effects = on`; **flat** at 8 bits, on a PC that doesn't rate (a 486: CPURATE's 0), or
`effects = off`. The theme's `effects` tells the app (no new API). The layout is the same in both.

| | Flat | Full |
|---|---|---|
| The ground | a colour | a picture: gradient, grid, lines |
| Corners | square | rounded and smoothed |
| The focus | a two-pixel frame and the corner marks | the frame, the marks and a glow |
| Under a cover's title | a dark band | a gradient |
| Moving the focus | at once | a slide of the shelf, 150 ms (at most 8 frames), if the owner wants one (question 8) |
| Text | 1-bit | smoothed |
| Colours | the palette's cube's own (so fills and pictures agree) | any |
| Covers | made at their sizes beforehand, dithered by `gfx_image` | the same, at the screen's depth |

### 7.2 Screens

- **Sizes from the screen's height** (1024x768's, times height / 768), text never below 11 pixels, the side margins
  and the tiles' sizes with it; 640x480 the least.
- **A small screen** (below 800 wide) leaves the featured game's second line to its page, puts tiles' badges at their
  top and tightens the tabs (as the mocks).
- **A wide screen** (GLOS's custom modes) shows more cards across; nothing else changes.

### 7.3 Covers

- **From the catalogue:** each item's art at a large size and at the looks' sizes (the server makes them: 6.2), so
  a 486 never scales a large picture.
- **From the user** (a picture given, a screenshot): read by stb_image on the dashboard's worker thread, in the
  wallpaper's three steps (`wallmake.h`: read, decode, fit; called off between them), refused past the wallpaper's
  4 megapixels, fitted by `gui_picture_fit` to each size the screens draw (the shelf's card, its focused card, a
  Quick Launch tile, a Store tile).
- **Kept** at the screen's depth and size in `DASH\COVERS\` (as `thumbs.c` keeps thumbnails: by the source's size
  and date), so each is decoded once for each screen; the oldest dropped past a limit (2 MB on the disk).
- **Drawn** as they come: a placeholder (the made cover: a gradient and the title) until then.

### 7.4 Memory on a 16 MB PC

PRD's budget leaves 9-12 MB for apps with the desktop at 16 MB. The flat look at 640x480x8:

| What | Size |
|---|---|
| The shelf's covers (seven cards at 94x131, the focused at 131x181) and a screen ahead each side | 260 KB |
| Quick Launch's (five at 30x30) | 5 KB |
| The Store's two rows (twelve tiles at 129x74) and the banner (300x145) | 160 KB |
| The scaled fonts' glyphs (`gui_font_budget`) | 256 KB |
| The catalogue (a hundred items) and the Library (a few hundred games) | 150 KB |
| The dashboard's code and data (GUI.SHL shared) | about 250 KB |
| **In all** | **about 1.1 MB** |

The full look at 1024x768x32 holds about 3 MB of covers and the ground's picture (3 MB now: 8.8), so it needs 32 MB;
the full look's rule does not look at memory today: below 24 MB the dashboard keeps only the covers on the screen
(the owner's question 3 has the same limit).

## 8. The toolkit's additions

Each under shared-toolkit-plan.md 5.4's rules and in Controls (a page each), with its host goldens at 8, 16 and 32
bits.

1. **Focus by direction** (new function): `gui_window_spatial(win, on)`: the arrows (and a pad's D-pad, below) move the
   focus to the nearest widget that takes it that way (by the rectangles' centres, the overlap along the way
   preferred), where no widget takes the arrow itself (a list keeps its own). The parity plan's `gui_reveal` scrolls
   to it.
2. **Pads as keys** (new function): `gui_pads(win, on)`: GLOS_EV_PAD (the window's, `GLOS_PADS_EVENTS`) made into the
   keys of section 3's table, repeated while held, so every widget works with a pad; the app also told the pad's
   own buttons (`GUI_EV_KEY` with `GUI_K_PAD_A` ... above GLOS's key codes) for Guide, View and Menu.
3. **The shelf** (new function): `gui_shelf(parent, const struct gui_shelf_model *m)`:
   - `struct gui_shelf_model` **(app's: size first, frozen)**: count, item, the pictures' source, the shape (portrait
     covers with the focused one larger, or landscape tiles), the sizes;
   - `struct gui_shelf_item` **(callback's)**: title, badge and its colour, a progress (0-1000, -1 none), dimmed,
     the id;
   - pictures through a callback that may say "not yet" (a task makes it; `gui_shelf_picture_ready(w, id)` (new
     function) draws it);
   - the focused card's own button (Play) drawn over its foot and pressed with A;
   - Left and Right along it, scrolled to keep the focus in the middle (portrait) or in view (landscape); Enter:
     GUI_ON_ACTIVATE; the focus moved: GUI_ON_SELECT (the line under it follows);
   - an on-screen row of letters for finding with a pad (Y);
   - the looks by the theme's `effects` (7.1).
4. **The focus's look** (new function): `gui_style_focus(s, look, rgb)`: a frame, corner marks, and a glow in the full
   look, for any styled widget (Play, GET, a tab), in place of the dotted line.
5. **Shapes for boxes and a pill** (new functions): `gui_style_shape(s, shape, radius)` for boxes (the hero, the
   tab strip, the pills), `GUI_SHAPE_PILL` (the radius half the height), corners smoothed at 16 and 32 bits where
   effects are on; `gui_style_least(s, w, h)`: a style's least size, which may be below `GUI_BTN_W` (tight tabs).
6. **A TV layout:** not a desktop theme. The dashboard's look is a resource file of styles (S6's style properties,
   `DASH.RES`), its sizes from the screen's height (a style's font in pixels, set at the start and when the mode
   changes). Under a contrast theme (Synthwave) its own colours give way to the theme's roles, as the parity plan's
   decision 4 has it for every app.
7. **The tabs' style:** the strip as pills with the chosen tab's underline, by S5's owner-drawn tabs, LB and RB as
   Ctrl+Page Up and Down.
8. **Pictures at the screen's depth:** a style's picture (and the shelf's covers) kept in the window's format, not
   at 4 bytes a pixel (half at 16 bits: 1.5 MB less for a 1024x768 ground); and a ground the app can draw in bands
   from a small source (a gradient and a few lines need no copy of the screen's size). The toolkit's own record: no
   ABI change.
9. **Animation:** none new: `gui_timer` and a shelf's offset (the slide, if wanted).

## 9. Asks of GLOS (the GLOS session's)

Named here as asks; each is the GLOS session's to design and build, in the minor of its day.

1. **The Guide button:**
   - `xpad.c` passes the 360's Guide (byte 3 bit 2) and GIP's (message 07h, its virtual key) as button 11
     (`GLOS_PAD_GUIDE`); a HID pad's Home button by its usage where it has one; a pad without one, Select and Start
     held (the Controllers tab's choice);
   - never passed to the game port or a game;
   - the desktop takes it as a system key: to the app that asks for it (DASH: a new `what` of GLOS_EV_SHELL,
     `GLOS_SHELL_GUIDE`, or a call to be told), or, with none, GLOS starts DASH.EXE (as `[desktop] start`'s
     programs are started); in a full-screen machine, the machine switched away from first (as Ctrl+Alt+Tab); in an
     exclusive session, nothing;
   - the keyboard's equivalent, the Windows key with G, the same.
2. **The boot mode:** `[boot] shell` in the schema; the loader's console mode as F8's text option but with `[display]
   mode` left alone; `kcfg_desktop_started` starting DASH.EXE as the shell in dashboard mode; F8's "Dashboard this
   time" and "Desktop this time", and BOOTNEXT's words.
3. **The shell handed over:** `GLOS_SHELL_DESKTOP` gains the program to be the next shell (or a call of its own):
   GLOS starts it and the old shell lets go when the new one registers; the no-shell notice (`desknoshell.c`,
   `shellwords.c`) watches the registered shell, not FILES.EXE by its name, and says nothing for a hand-over; its
   notice gains a Desktop button when the shell was DASH.
4. **Pads for the dashboard:** the triggers (LT, RT) and the D-pad as buttons in `struct glos_pad` (new fields at its
   end); each pad's name and kind (INPUT PADS, as DEVICE_LIST has them).
5. **A game's own sound card:** `[program] sound = virtual|card|none` (today `[sound] virtual` is every machine's,
   read at the start): the machine's virtual Sound Blaster on or off for that program, its `BLASTER` set to match.
6. **A pad as keys for DOS games:** `[program] padkeys` (each button and direction to a key), fed into the machine's
   keyboard while the program runs, beside `joymap`'s game port.
7. **A game's speed (later):** a slower machine for games that run too fast on a fast PC. Only noted: the owner
   left the VM tick alone on 2026-12-15, and this is new kernel work.
8. **Hardware as records:** AUDIO and DISPLAY as structures (the card's name, its driver, FM by chip or soft FM, the
   virtual Sound Blaster's `BLASTER`; the display card's name, memory, the mode, its DOS-GL family) where today they
   are `glos audio`'s and `glos display`'s text, as DEVICE_LIST became one (2.33).
9. **Notifications while a game is in front** held back (F3's open question), as `[desktop] quiet` holds them.

## 10. Steps

Each step merges alone, its host tests green and its Loop A cases run; "host" is the host's unit tests and GUI
goldens (`tests/gui/dash-*.txt` at 8, 16 and 32 bits), "Loop A" its cases. Steps that change existing pictures say
so.

| Step | What | Tests |
|---|---|---|
| **D0** | This plan; the mock screens (`tests/host/dashmock.c`, `make dash-mock`) | `make dash-mock` draws the six pictures; `host-test-run` unchanged |
| **D1** | The shell and the boot modes: DASH.EXE's frame (header, tabs, footer, the two looks, an empty page a tab); focus by direction and pads as keys (8.1, 8.2); `[boot] shell` (the schema, the Control Panel's Start-up page by itself, SETUP's row); asks 1-3; Switch to desktop and back; the Start menu's and the desktop's entries | host: `cfg_test` (the key), `shellwords_test` (a hand-over says nothing), `dash-frame.txt` (tabs by LB/RB's keys, the focus by arrows, both looks), `control-boot.txt`; Loop A: a boot case (dashboard: `GLOS-CFG desktop-start` with DASH.EXE, then `GLOS-DESK shell up`; Switch to desktop: FILES the shell, no `noshell` line; console: no desktop, `glos display on` at the kept mode), the Guide by `glos joy`'s button 11 bringing DASH in front, SETUP's text case with the row |
| **D2** | The Library: the shelf (8.3, Controls' page), the covers' cache (7.3), Quick Launch, all games, PLAY NATIVE, the time counted; GAMES.EXE retired (its GUI scripts become DASH's; the tour's "DOS programs" picture changes) | host: `controls-shelf.txt`, `gamelib_test` as today, `dash-library.txt` on the games scripts' tree (found, focus moved, played, the time counted); Loop A: DASH in NATIVE_APPS, a game played full screen (Fall Line) and its time, the 486 profile's flat look |
| **D3** | A game's page and its Config (2.3, 2.4): profile rows, PLAY IN A WINDOW, Set Up; asks 5 and 6 when built | host: `dash-game.txt`, `dash-config.txt` (GLOS.CFG's profile by `file`); Loop A: the suite's PrBoom-plus played full screen in its machine by its profile, then in a window |
| **D4** | Hardware, Controllers, System (2.7-2.9); ask 4, ask 8 when built | host: `dash-hardware.txt` on the shim's made-up devices, `dash-pads.txt` (the shim's pads: plugged, moved, the mapping), `dash-system.txt`; Loop A: `glos joy`'s pad live on the Controllers tab |
| **D5** | The Store: `catalog.c`, its screens, PKG's install as `pkglib.c` (PKG.EXE on it, its scripts unchanged), add a game I own (6.3) | host: `catalog_test.c` (parsing, the signature, refusals, fuzz), `pkgtool_test` and `pkg*.txt` unchanged, `dash-store.txt` on `pkgshim.c`'s made-up server (browse, get, installed, played), `dash-import.txt` on a made-up CD's tree; Loop A: `loopa-pkg` grows a Store case (a signed catalogue and package from the suite's server: installed from the Store, in the Library, removed) |
| **D6** | The catalogue's server side: `tools/store/catalog.py` (make, sign, verify; the art made at the looks' sizes), `/glos/store/` beside `/glos/releases/`, testing then stable | host: `catalog.py`'s own tests (as `test_reportd.py`), a catalogue made by it read by `catalog_test`; then with the owner, a catalogue on `testing` read by a bench PC |
| **D7** | Paid (6.5): its own plan, when the owner asks | (its plan's) |

**Dependencies:** D1 needs the GLOS session's asks 1-3 (D1 can build its frame against the shim first, as the
toolkit's steps do). D2 needs the shelf; D3 the profile's keys (asks 5 and 6 can follow); D5 needs D6's format (both
written together, the server's side published after). The toolkit's additions (8.1-8.5) land in Controls before the
dashboard uses them.

## 11. Risks

- **A 486's speed:** a whole 640x480 screen of covers, scaled text and a shelf that scrolls. Covers kept at the
  screen's depth and size, the flat look's plain grounds, no slide: measured on the 486 bench before D2 merges (not
  sized from 86Box).
- **Memory on a 16 MB PC** (7.4), the more with DASH and FILES both resident after a hand-over.
- **The Guide in an exclusive session** does nothing: a user in a DOS-GL game in a session must quit the game.
- **Two shells' keys:** in dashboard mode with FILES started, which takes Ctrl+Esc: the registered shell alone.
- **A contrast theme** turns the dashboard's colours into Synthwave's (decision 4): right for those who need it,
  but the dashboard then looks like the desktop.
- **Licences:** a Store passes games on: every entry's terms read, permissions kept; box art only with permission.
- **The catalogue's key:** a Store key apart from the system's packages' (the owner's question 7) limits what a
  stolen key could sign.
- **ABI:** the shelf's model and item are frozen at their release: built and used in Controls and the dashboard
  before GUI.SHL's release that has them.
- **Downloads on old networks:** an NE2000 on a 486 fetches a 10 MB game in minutes; PKG's progress, cancel and
  checks matter, and a resumed download (later).

## 12. Open questions for the owner

**Answered 2027-01-01 (question tool), after the owner saw the mocks and this page:**
- **4 (in part):** the owner's dgk games (Fifth Wheel, Echoes of the Void, Pilot Islands) are **free in the Store's
  first release**, each once it's ready (their own timelines still stand). The rest of the first catalogue stays open.
- **5:** **yes**: the Store fetches its signed catalogue and its covers from GLOS's own server (updates.nulph.dev),
  cached on the PC; the Library works offline with what is cached. This supersedes 2026-11-06's "nothing online in v1"
  for the Store's art (cleared with its rights holders, as 6 says).
- **7:** the catalogue has **its own signing key**, apart from the key that signs packages and updates; GLOS ships its
  public half.
- **8:** **a short slide** (~150 ms) when the focus moves, in the full look only; the flat look jumps at once.

The others below stand with the recommendations given in this page until the owner says otherwise.


1. **The setting:** `[boot] shell = desktop|dashboard|console` ("GLOS starts with")?
2. **The Guide's stand-ins:** the Windows key with G on a keyboard, Select and Start held on a pad without a Guide?
3. **After Switch to desktop:** the dashboard stays running, hidden (back at once), on a PC of 24 MB or more, and ends
   below that?
4. **The first catalogue:** which of 6.1's go in (the dgk games when ready, and free or not; Freedoom with PrBoom-plus;
   which shareware and freeware); non-games (MIDI Studio's songs) left out?
5. **Box art from our own server:** the 2026-11-06 decision said nothing online in v1; the Store's art would come from
   GLOS's catalogue server, cleared with its rights holders. Allowed?
6. **Permissions:** who asks the makers of shareware and freeware for theirs, and is a licence's own text enough where
   it allows passing on?
7. **The catalogue's key:** its own key (recommended), or the owner's offline key that signs packages and updates?
8. **The full look's slide** when the focus moves (150 ms), or none in either look?
9. **Smoothed text:** the dashboard's full look always smoothed, whatever `[display] font_smoothing` says?
10. **Notifications while a game is in front:** held until it ends?
11. **F8's menu:** "Dashboard this time" and "Desktop this time" among its entries?
12. **PLAY NATIVE's name** for GLOS's own apps and DOS-GL programs too (all "native" full screen), with PLAY IN A
    WINDOW the other?

## As built (D1, first part: the frame, the toolkit's keys, the setting; 2027-01-01)

On branch d1 (from dash-plan). D1's kernel-independent half; asks 1-3 (the Guide button, the boot modes' loader and
desktop side, the shell handed over) are the GLOS session's, asked for at the same time. What was done, and what the
plan had wrong or left open:

1. **DASH.EXE** (`apps/dash`: `dash.c`, `look.c`, `facts.c`), a new app on the shared toolkit from its start
   (SHARED_APPS; its static copy by `make shared-statics`), in GLOS's programs (`tools/floppy/install.py`) and the native
   suite's NATIVE_APPS. Full screen (`GLOS_WS_FULL`), as 2.1 draws it:
   - **the header:** the wordmark (the full look's glow, the flat look's label), the tabs (the chosen one amber), the
     pad's mark while a pad is plugged in (GLOS_EV_PAD's news: a box shown or hidden), the network's (NETIFS: an
     interface up with an address, its link not down; looked at every 5 seconds; struck through in red when down) and
     the clock (TIME and REGION: 24 or 12 hours), its width the widest time's, so the strip doesn't move as it ticks;
   - **the pages:** each tab's empty but for its name and what it will hold ("Coming in D2: your games on a shelf,
     Quick Launch, and PLAY NATIVE"; D5 the Store; D4 the rest);
   - **the footer:** the pad's buttons that do something on the tab (A Launch, X Config, B Back; the Store A Select,
     X Preview, B Back; Hardware A Details; Controllers and System A Select; each with B Back), and the pills: the CPU
     (SYSTEM's `cpu_name` tidied: the brand string's marks, "CPU", "Processor", the maker and its own clock taken out,
     or a CPU without one named by its family and model, "GenuineIntel family 6 model 5" a Pentium II; then
     `cpu_mhz` as "350 MHz" or "1.4 GHz") and the AUDIO (`glos audio`'s `card=`, STAT AUDIO, by the driver's word:
     "Sound Blaster 16", "Ensoniq AudioPCI" ...). Not DEVICE_LIST's audio device as 2.1 said: DEVICE_LIST names a PCI
     card only by PCIIDS.DAT, and the card the mixer plays on is `glos audio`'s;
   - **the looks** by the desktop's rule itself, computed by DASH (`[desktop] effects` on or off says; auto: 16 or 32
     bits and a CPU rating of 1 or more), not the theme's `effects` as 7.1 said: a theme without corners or shadows
     (Terminal, Ninety-Eight; the host's) has its `effects` always 0, which would give such a desktop the flat look on
     a Pentium 4. Made again when the screen's size or the setting changes;
   - **the keys:** the arrows, the D-pad and the left stick move the focus by direction (the tabs, in D1); Enter, Space
     or A chooses the focused tab; Ctrl+Page Up and Down, Ctrl+Tab, LB and RB the tab before and after, round (as the
     toolkit's tabs); Esc, Backspace or B at a tab's top ends DASH, an app on the desktop. In dashboard mode B at the
     top is to do nothing (section 3): DASH can't know it is the shell until ask 2 starts it so, and ask 3 hands over;
   - **`DASH [library|store|hardware|controllers|system]`** starts at that tab; "DASH ..." lines for the tests.
   - **The mocks' drawing moved into `look.c`** (the pictures in memory, the ground, the wordmark's glow, the pad's and
     the network's marks, the hints' rings, the pills, the header and the footer); `tests/host/dashmock.c` draws its
     Library and Store inside that frame, and `make dash-mock`'s six pictures are byte for byte the committed ones.
2. **The toolkit (8.1, 8.2), `sdk/gui/nav.c`:** two new functions, appended to `exports.list`; one import appended
   (`glos_pads`); `struct gui_window` grew at its end by `nav` (1172 to 1176 bytes, 5.4's grow-at-end; abi.txt written
   again); GUI.SHL 1.0 still (nothing released). `gui_window_spatial(win, on)`: the arrows to the nearest focusable
   widget that way where the focus doesn't take them, by Android's FocusFinder rule (a candidate overlapping the focus
   across the way wins, always left and right, up and down while its near edge is nearer than the other's far edge;
   else 13 times the gap along the way squared plus the centres' distance across it squared); none that way, the key
   goes on to `on_key`; and Ctrl+Page Up, Ctrl+Page Down and Ctrl+Tab in such a window with no tabs widget reach its
   `on_key` (the dashboard's strip: 8.7's tabs' style later). `gui_pads(win, on)`: GLOS_EV_PAD asked for and made
   keys for the window while it (or its dialog or pop-up) has the keyboard, as section 3's table: the D-pad and left
   stick the arrows (again after 400 ms, then every 80), A Enter, B Esc, X F2, Y F3, LB and RB Ctrl+Page Up and Down,
   the right stick Page Up and Down; **Menu the Menu key** (the context menu, which the toolkit acts on already) rather
   than a code of its own as 8.2 listed it; View, Guide (button 11, once ask 1 passes it), the sticks' clicks and the
   rest `GUI_K_PAD + n` for the app. A window that asks for neither is as before: every GUI script's pictures are
   unchanged (grip's two differ run to run as they did: a folder's time). **Not done: Controls' page for them**
   (section 8's "in Controls, a page each").
3. **`[boot] shell = desktop|dashboard|console`** (CFG_CHOICE, CFG_RESTART, default desktop) in the schema's existing
   `[boot]`, its first key: the Control Panel's Start-up page by itself ("GLOS s&tarts with", T: S, W, G and D are the
   menu's keys', P Apply's, H Help's); the loader and the kernel take it as a known key (no `GLOS-WARN cfg-key`) and do
   nothing with it yet (ask 2). **SETUP** asks it on a third "Starting the PC" screen (the desktop, the games
   dashboard, the text console), says it on the summary, writes it only when it isn't the desktop (or the medium's
   GLOS.CFG has it); under GLOS its DISK line carries `/SET:boot.shell=` only then, and to keep inside DOS's 126
   bytes drops a `boot.default` or `boot.timeout` the medium's GLOS.CFG (which DISK copies) has already. SETUP.EXE
   about 1 KB larger (79,860 bytes).
4. **The Start menu's and the desktop's entries:** "Dashboard" (DASH.EXE, the game icon) in FILES' list of GLOS's own
   programs, on the desktop after Paint, not a DASH.EXE profile (`menu = 1`, `desktop = 1`, `group = Games`) as
   section 4 said: GLOS's own programs are FILES' list; the Games entry stays GAMES.EXE's until D2 retires it.
5. **Tests:** host: `nav_test` (the focus by direction: a window that didn't ask unchanged, a grid's neighbours, an
   edge to `on_key`, the beam rule against the distances alone, hidden, disabled and Tab-less widgets passed over, a
   list's own arrows; pads: nothing before `gui_pads`, each button's key, a held button not pressing, the stick and its
   repeat, a pad taken out letting go, the app still told), `dashfacts_test` (the CPU's and the card's words),
   `cfg_test` (`[boot] shell`: its values, a refusal's words, written beside the menu's keys and read back, unset);
   GUI scripts `dash-frame` (#host-only, 640x480: the tabs by the arrows, Enter, Ctrl+Page Up and Down and Ctrl+Tab,
   and by a pad: plugged in, the D-pad held, RB, LB, A, B; flat at 8 bits, full at 16 and 32), `dash-frame-big`
   (#host-only, 1024x768), `dash-start` (native too: flat by `[desktop] effects off`, the PC's own parts masked, a
   pad's B ending it) and `control-boot` (the row, Find by its label and its description, the choice, Apply's line).
   The shim tells an app that asks (GLOS_PADS_EVENTS) of each `pad` as GLOS_EV_PAD, and answers STAT AUDIO (the
   Crystal chip its devices have). Loop A (not run here): the native suite runs dash-start and control-boot; SETUP's
   three cases take the third screen (the plain-DOS one chooses the dashboard and finds `shell = dashboard` in the
   installed GLOS.CFG).
6. **Waiting on the GLOS session:** asks 1-3, and with them D1's other half: B at the top doing nothing in dashboard
   mode, Switch to desktop and back, the Guide bringing DASH in front, `shellwords_test`, the boot modes' Loop A
   cases, SETUP's row acted on at the next start.

## As built (D1, second part: the Guide, the shell handed over; 2027-01-01)

On branch d1b, with GLOS's branch dashk merged (627333ed: API 2.46's SHELL HANDOVER, GLOS_SHELL_HANDED and
GLOS_SHELL_GUIDE, uhci.c's Guide press calling `deskin_guide`; 97663057 and 0c0c10cc: F8's and BOOTNEXT's shell for one
start, `kcfg_shell_mode`, DASH.EXE started as the shell in dashboard mode). The Desktop session's half of asks 1 and 3:

1. **The Guide in the kernel** (kernel/wm): `deskin_guide(pad)` in deskin.c (joy.h's; uhci.c's weak one replaced) may
   be called from the USB interrupt or thread: it only notes the press (interrupts off) and kicks the desktop's thread.
   A full-screen machine is switched away from at once (`ndm_screen_switch`, as Ctrl+Alt+Tab, when `nds_owner()` says
   a machine has the screen) and the shell told when the desktop is back (or after 10 s); with no desktop, or a
   session's program holding the screen (`display_held()` with no machine: an exclusive session), nothing. On the
   desktop's thread (desknoshell.c's `desknoshell_guide`, built for size): `api2_shell_guide(pad)` tells the shell; with
   none, DASH.EXE is started (`api2_shell_start`, as the clock's Control Panel is), not while the shell this start
   posted is still starting (the 486's Files takes seconds to register) nor again within 15 s. "GLOS-DESK guide pad=P
   to=shell|dash|none". **Win+G** is vkbc.c's (`hotkey`, where Ctrl+Alt+Tab and the kill keys are): the Windows keys
   (E0 5B, E0 5C) held, G calls `deskin_guide(-1)` once a press and the G is nobody's, whatever has the keyboard (the
   desktop, a full-screen machine). Not in deskin.c as the brief had it: a full-screen machine's keys never reach the
   desktop's input. A pad's Guide can't be pressed by `glos joy` (its pads go to the game port, not through uhci.c):
   Loop A presses Win+G.
2. **The shell watched, not FILES.EXE by name** (desknoshell.c, shellwords.c): `shellw_is_shell` knows DASH.EXE (2) as
   well as FILES.EXE (1), so the notice's watch arms for the dashboard config.c posts in dashboard mode. When another
   program registers as the shell (a hand-over's next one, the Guide's DASH, one run by hand) its job is watched from
   then (`app_began_as`, its name by `app_askable`; "GLOS-DESK shell now seq=N prog=P"), the old shell's end no news.
   Nothing is said while `api2_shell_handing()` is 1. When the shell that ended was the dashboard the notice says "The
   dashboard isn't running: ..." and its second button is **Desktop** (FILES.EXE started as the shell: "GLOS-DESK
   noshell desktop"; the log's noshell line ends "shell=dash"). **Two buttons, not three** as section 4 drew it: a
   notice is 240 pixels wide and holds two (Try again, Desktop); the text console stays Ctrl+Alt+Del's, as the text
   says. The Guide's work on the desktop's thread is in desknoshell.c (built for size), deskin.c keeping the hook:
   GLOSK.PAK 927,756 to 928,324 bytes (568 more; the image 2,059,248 to 2,060,784).
3. **DASH as the shell** (apps/dash): started with no argument (as GLOS starts it, and as FILES is the shell with
   none), it asks to be the shell (GLOS_SHELL_DESKTOP) and is let in when no other is, or as a hand-over's next one;
   with a tab's name it is an app always (dash-start.txt and dash-frame's scripts now start it so: the native suite's
   desktop has no shell, and the shim's lets every app in). As the shell: Guide, Win+G, the Windows key and Ctrl+Esc
   (GLOS_SHELL_GUIDE, _LAUNCH) bring it in front at the Library's top; Ctrl+Alt+Del (_TASKS) Monitor's task list until
   D4's own; B at a tab's top nothing, B in a page back to its tab. The System page holds **Switch to desktop** (the
   shell's only): SHELL HANDOVER of FILES.EXE; told it went (HANDED x 0) it is an app: on 24 MB or more it stays,
   **minimised, not hidden** (the plan's answer to question 3: a hidden window can't be given the focus by another
   program, `wm_set_focus` refuses it, and WIN FOCUS by number brings a minimised one back), below 24 MB it ends; told
   x 1, "The desktop didn't start." and it stays the shell.
4. **Files** (apps/files): section 4 has the desktop's Dashboard entry start DASH as an app in desktop mode, so it is
   not a hand-over (DASH.EXE with no argument, refused as the shell while Files is it). GLOS_SHELL_GUIDE: the Start
   menu taken away, and the dashboard in front: the running DASH's window given the focus (PROGRAMS, then its windows,
   then WIN FOCUS by number: the minimised one after a Switch to desktop comes back), or DASH.EXE started. HANDED x 0:
   Files ends (nothing of Files hands over yet).
5. **libglos:** `glos_shell_handover(program, args)`.
6. **Tests:** host: `shellwords_test` (DASH.EXE a shell, its words and Desktop, a hand-over saying nothing, the next
   shell watched from its registering), GUI scripts (#host-only) `dash-shell` (the shell: Esc nothing, Switch to desktop,
   HANDED 1's message, HANDED 0 and minimised, then an app without the button), `dash-shell-small` (16 MB: it ends),
   `dash-app` (another shell there: an app), `dash-guide` (the Guide from the System page's button, Win+G, the launcher:
   the Library's top), `files-guide` (the Start menu taken away, DASH started; HANDED 0 ends Files). The shim's `guide
   [PAD]`, `handed X`, `shell other|none` and `memory MB`; its HANDOVER says "SHIM shell handover P". Loop A (written,
   not run here): the desk suite's `dashboard` case (DESK_ONLY=dashboard; bf6 with the G200): [boot] shell =
   dashboard, DASH up as the shell, Win+G to it, Esc nothing, Switch to desktop and the hand-over with no notice, Win+G
   through Files bringing the minimised DASH back, Files' end in its own words, Win+G with no shell starting DASH as
   the shell, DASH's end and the notice's Desktop.
7. **Found, the GLOS session's:** `kcfg_shell_mode` (config.c) compares `[boot] shell` with strcmp, where the schema
   and the loader take any case (cfg_test writes `CONSOLE`): `shell = Dashboard` typed by hand starts the desktop (the
   loader's flag covers console; dashboard has none from GLOS.CFG). And cfg_test, which includes config.c, no longer
   linked after its part 2 (vm, shellw_is_shell): fixed here (20988b01).
8. **Waiting:** nothing of GLOS's for D1 (its boot modes came while this was built); the Loop A dashboard case, the
   native suite's dash-start with its argument, and a bench's real pad Guide (the 360's, GIP's) are the gate's and a
   bench's to run.
