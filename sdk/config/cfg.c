/* GLOS.CFG's schema and its checks (include/glos/config.h; PRD §10.7, D53).
 *
 * Shared by the loader (Open Watcom, 16-bit), the kernel, the Control Panel
 * (DJGPP) and the host tests, so it uses nothing of a C library: its own
 * small string helpers only. */
#include "glos/config.h"
#include "glos/tz.h"

/* ---- the schema */

const char *const cfg_sections[] = { "display", "input", "joystick", "usb", "sound", "net", "devices", "time", "region", "cache",
                                     "memory", "power", "vnc", "desktop", "saver", "services", "shell", "open",
                                     "program", "boot", "edit", "ssh", "dos", "update", "report", 0 };

const struct cfg_key cfg_schema[] = {
    /* [display] (M6, M7, M8) */
    { "display", "mode", CFG_MODE, CFG_NOW, 0, 0, 0, "none", "&Screen",
      "The desktop's screen: WIDTHxHEIGHTxBITS, or none for text mode (no desktop)" },
    { "display", "accel", CFG_CHOICE, CFG_DESKTOP, 0, 0, "on|off", "on", "&Drawing engine",
      "A Matrox card's engine draws the desktop (off: the processor does)" },
    { "display", "clocks", CFG_CHOICE, CFG_RESTART, 0, 0, "auto|bios", "auto", "Card's cloc&ks",
      "A Matrox G400 runs on the clocks Matrox's own driver uses, where its BIOS has them (auto: half as fast "
      "again), or on those the BIOS leaves it on (bios)" },
    { "display", "write_combining", CFG_CHOICE, CFG_RESTART, 0, 0, "auto|on|off", "auto", "Fast &framebuffer writes",
      "Write-combining for the video card's linear framebuffer, which software renderers write several times "
      "faster with: auto for the cards it has been checked on, on for any card, off" },
    { "display", "card", CFG_TEXT, CFG_RESTART, 4, 7, "pciaddr", "auto", "Display &card",
      "Which display card GLOS starts and shows its screen on: auto, the one the PC's BIOS started, or another "
      "card's PCI address (as glos pci lists it, 01:00.0): GLOS then places its ranges and runs its BIOS" },
    { "display", "refresh", CFG_CHOICE, CFG_NOW, 0, 0, "auto|60|70|75|85", "auto", "&Refresh rate (Hz)",
      "The screen's refresh rate, where the card's BIOS can set one (VBE 3.0) and the monitor says it takes it "
      "(its EDID): auto keeps the BIOS's own" },
    { "display", "quarter", CFG_CHOICE, CFG_NOW, 0, 0, "auto|zoom|monitor|draw", "auto", "&Quarter modes",
      "How a quarter mode (half the width and height of one the monitor lists: 960x540 of 1920x1080) is shown: "
      "zoom, the card's own (each pixel two by two at the monitor's timing: sharp; a Matrox card's); monitor, a "
      "timing of its own that the monitor scales; draw, the picture doubled into the whole size (any card, a copy "
      "a frame); auto, the first of them the card has" },
    { "display", "aspect", CFG_CHOICE, CFG_NOW, 0, 0, "stretch|centre", "stretch", "&Narrow modes",
      "How a mode narrower than a widescreen monitor (1024x768 on 1920x1080) is shown: stretch, the monitor's own "
      "way; centre, in the middle at its own pixels with black bars (twice as large where that fits), the "
      "monitor's timing kept (display modes M9: a card GLOS times modes for)" },
    { "display", "gpu_watchdog", CFG_NUMBER, CFG_NOW, 50, 60000, "off", "500", "Engine &watchdog (ms)",
      "How long the desktop waits for an app's turn with the engine before ending the app" },
    { "display", "font_smoothing", CFG_CHOICE, CFG_PROGRAM, 0, 0, "on|off", "off", "Smooth &text",
      "Programs draw their text smoothed at 16 and 32 bits (the desktop's own stays crisp)" },
    /* [input] (M9) */
    { "input", "repeat_delay", CFG_CHOICE, CFG_NOW, 0, 0, "250|500|750|1000", "500", "Repeat &delay (ms)",
      "How long a key is held before it repeats" },
    { "input", "repeat_rate", CFG_NUMBER, CFG_NOW, 2, 30, 0, "10", "Repeat &rate (a second)",
      "How many times a second a held key repeats" },
    { "input", "pointer_speed", CFG_CHOICE, CFG_NOW, 0, 0, "1|2|3", "1", "Pointer &speed",
      "How far the pointer moves for the mouse's movement: 1, 2 or 3 times" },
    { "input", "double_click", CFG_NUMBER, CFG_APP, 200, 1000, 0, "500", "Dou&ble click (ms)",
      "The longest time between the presses of a double click" },
    /* [joystick]: the virtual game port (docs/gamepad.md) */
    { "joystick", "port", CFG_CHOICE, CFG_NOW, 0, 0, "auto|virtual|off", "auto", "&Game port",
      "auto: GLOS answers port 201h while a joystick source (a USB pad, glos joy) is on, and the PC's own game port "
      "is used otherwise; virtual: always GLOS's; off: always the PC's" },
    { "joystick", "range", CFG_NUMBER, CFG_NOW, 100, 10000, 0, "1124", "Axis &range (microseconds)",
      "How long an axis's one-shot runs at its far end (24 at the near end): 1124 as a 100 kΩ stick" },
    { "joystick", "map", CFG_TEXT, CFG_NOW, 0, 47, "line", "lx ly rx ry 1 2 3 4", "&Mapping",
      "What of a pad drives the port: for A's X and Y and B's X and Y one of lx ly rx ry (-ly: the other way; none), "
      "then for the buttons A1 A2 B1 B2 the pad's button's number (1 to 16; none)" },
    /* [usb]: GLOS's own USB stack (docs/gamepad.md) */
    { "usb", "enabled", CFG_CHOICE, CFG_RESTART, 0, 0, "on|off", "on", "&USB",
      "GLOS drives the PC's USB controllers itself (UHCI and OHCI) and finds what is plugged in; off: they are left to "
      "the BIOS and DOS" },
    { "usb", "ehci", CFG_CHOICE, CFG_RESTART, 0, 0, "off|on", "off", "USB &2.0 speed for disks",
      "A USB 2.0 disk at high speed (EHCI); everything else stays at USB 1.1's speed. Off: every device at USB 1.1's "
      "speed (not yet tried on a real PC)" },
    { "usb", "irq", CFG_CHOICE, CFG_RESTART, 0, 0, "on|off", "on", "USB &interrupts",
      "The controllers say by their interrupt when a transfer or a report is done; off: GLOS looks every millisecond "
      "instead (for a PC whose USB interrupt goes astray)" },
    /* (U9, the owner's model, 2026-12-08: as Windows' Device Manager gives a USB serial port a COM number) a USB RS232
       adapter's COM number, by its line (USB1-USB4, numbered as GLOS finds them: kernel/include/line.h) */
    { "usb", "serial1", CFG_CHOICE, CFG_NOW, 0, 0, "auto|none|COM1|COM2|COM3|COM4", "auto", "&First USB serial port",
      "The COM number of the first USB serial adapter (USB1): auto, the lowest one no port of the PC's (on, in the "
      "Devices page) nor another adapter has; none, no COM number. A program set to that COM port reaches the adapter" },
    { "usb", "serial2", CFG_CHOICE, CFG_NOW, 0, 0, "auto|none|COM1|COM2|COM3|COM4", "auto", "&Second USB serial port",
      "The COM number of the second USB serial adapter (USB2): auto, the lowest one no port of the PC's (on, in the "
      "Devices page) nor another adapter has; none, no COM number. A program set to that COM port reaches the adapter" },
    { "usb", "serial3", CFG_CHOICE, CFG_NOW, 0, 0, "auto|none|COM1|COM2|COM3|COM4", "auto", "&Third USB serial port",
      "The COM number of the third USB serial adapter (USB3): auto, the lowest one no port of the PC's (on, in the "
      "Devices page) nor another adapter has; none, no COM number. A program set to that COM port reaches the adapter" },
    { "usb", "serial4", CFG_CHOICE, CFG_NOW, 0, 0, "auto|none|COM1|COM2|COM3|COM4", "auto", "F&ourth USB serial port",
      "The COM number of the fourth USB serial adapter (USB4): auto, the lowest one no port of the PC's (on, in the "
      "Devices page) nor another adapter has; none, no COM number. A program set to that COM port reaches the adapter" },
    /* [sound] (M8) */
    { "sound", "mixer", CFG_CHOICE, CFG_NOW, 0, 0, "on|off", "on", "&Mixer",
      "GLOS plays the Sound Blaster 16 and mixes the apps' sound (off: programs have the card)" },
    { "sound", "volume", CFG_NUMBER, CFG_NOW, 0, 100, 0, "100", "&Volume",
      "The master volume of what GLOS's mixer plays, in percent" },
    { "sound", "mute", CFG_CHOICE, CFG_NOW, 0, 0, "on|off", "off", "M&ute",
      "GLOS's mixer plays nothing" },
    { "sound", "rate", CFG_CHOICE, CFG_NOW, 0, 0, "11025|22050|44100", "22050", "Mixing &rate (Hz)",
      "Samples a second the mixer plays" },
    { "sound", "midi", CFG_CHOICE, CFG_NOW, 0, 0, "fm|port", "fm", "MI&DI out",
      "Where the Player and MIDI Studio play MIDI: the card's FM synthesiser, or its MIDI port (an MPU-401: a "
      "synthesiser plugged into it); the other where that one is not there" },
    { "sound", "blaster", CFG_BLASTER, CFG_RESTART, 0, 40, 0, "", "&Card (BLASTER)",
      "Where the Sound Blaster is, as BLASTER says it (A220 I5 D1 H5); empty: BLASTER's" },
    { "sound", "virtual", CFG_CHOICE, CFG_RESTART, 0, 0, "on|off", "on", "Virtual &Sound Blaster",
      "DOS programs find a Sound Blaster 16 that plays through GLOS's mixer, on any card it drives (off: they have "
      "the PC's own card)" },
    { "sound", "crystal", CFG_TEXT, CFG_RESTART, 1, 95, "line", "auto", "Cr&ystal chip",
      "A Crystal CS423x chip GLOS sets up when there is no SB16 (docs/crystal-audio.md): auto, off, or its resources "
      "(wss=534 sb=220 fm=388 irq=5 dma=1 cap=0 game=200 ctrl=120)" },
    { "sound", "cdaudio", CFG_CHOICE, CFG_NOW, 0, 0, "auto|analog", "auto", "CD &audio",
      "A music CD's sound: auto reads it through the mixer where the drive can (its volume the mixer's, played "
      "with the rest), analog leaves it to the drive's own output to the card (its cable). Images: the mixer's" },
    /* (SF2, docs/v1/soft-fm-plan.md: auto's rule is provisional, SF4 sets it from the benches) */
    { "sound", "soft_fm", CFG_CHOICE, CFG_RESTART, 0, 0, "auto|on|off", "auto", "Soft &FM",
      "Where the card has no FM synthesiser, GLOS makes one in software and plays MIDI through the mixer: auto on a "
      "Pentium Pro or later, on on any PC, off never" },
    /* [net] (M5) */
    { "net", "hostname", CFG_TEXT, CFG_NOW, 1, 15, "host", "glos", "Host &name",
      "This machine's name on the network (NAME.local)" },
    /* (C3a, 2026-11-29: the address by hand or by DHCP, applied at once, as IPCONFIG /SET and ip addr set them) */
    { "net", "address", CFG_TEXT, CFG_NOW, 1, 31, "ipcidr", "dhcp", "A&ddress",
      "dhcp: asked of the network's DHCP server; an address of this PC's own with its network's size "
      "(192.168.1.50/24, or the mask after it: 192.168.1.50 255.255.255.0); none: no address" },
    { "net", "gateway", CFG_TEXT, CFG_NOW, 0, 15, "ipaddr", "", "&Gateway",
      "With an address of its own: the router to other networks (192.168.1.1); empty: none. With dhcp, the DHCP "
      "server's" },
    { "net", "dns", CFG_TEXT, CFG_NOW, 0, 31, "iplist", "", "Na&me servers",
      "One or two name servers (192.168.1.1, or 1.1.1.1 8.8.8.8); empty: the DHCP server's" },
    /* (C3c, 2026-11-30: ROUTE ADD -p and ip route add keep theirs here) */
    { "net", "routes", CFG_TEXT, CFG_NOW, 0, 190, "routes", "", "&Routes",
      "Networks beyond the gateway, through another router on this network: 192.168.5.0/24 10.0.2.9, more after "
      "commas (metric 2 after one: GLOS weighs none, the longest match wins); empty: none" },
    { "net", "card", CFG_CHOICE, CFG_RESTART, 0, 0, "auto|off|usb", "auto", "Network c&ard",
      "off: no card, the cable link alone; usb: a USB adapter's, not the PC's own (auto: the PC's own, else USB)" },
    { "net", "cable", CFG_TEXT, CFG_RESTART, 1, 31, "line", "off", "&Cable link",
      "The network over a cable to another computer (docs/cable.md): off; server COM1 or client COM1 (a serial "
      "cable, COM1 to COM4, with a speed after it if not 115200); server LPT1 or client LPT1 (a parallel LapLink "
      "cable, LPT1 to LPT3)" },
    { "net", "cable_share", CFG_CHOICE, CFG_NOW, 0, 0, "on|off", "on", "&Share the network over the cable",
      "A PC with a network card and a cable link as its server lets the PC at the cable's far end onto its network, "
      "with an address of its own there" },
    { "net", "cable_join", CFG_CHOICE, CFG_RESTART, 0, 0, "on|off", "on", "&Join the network at the cable's far end",
      "A PC with no network card asks over its cable link for an address of the far PC's network" },
    /* [time] (M10): network time, the zone */
    { "time", "sntp", CFG_CHOICE, CFG_NOW, 0, 0, "on|off", "on", "&Network time",
      "The clock is set from a time server (SNTP) when the network is up, and kept so" },
    { "time", "server", CFG_TEXT, CFG_NOW, 1, 63, "hostport", "pool.ntp.org", "Time &server",
      "The SNTP server's name or address, and :port if it isn't 123" },
    { "time", "zone", CFG_TEXT, CFG_NOW, 1, 47, "tz", "UTC0", "Time &zone",
      "Where the PC is, as a POSIX TZ string: GMT0BST,M3.5.0/1,M10.5.0 is the United Kingdom's" },
    { "time", "interval", CFG_NUMBER, CFG_NOW, 1, 168, 0, "24", "&Ask again (hours)",
      "How often the time server is asked again" },
    /* [region]: how dates, times and numbers are written (API 2.0 step 5; include/glos/region.h) */
    { "region", "date", CFG_CHOICE, CFG_NOW, 0, 0, "yyyy-mm-dd|dd/mm/yyyy|dd.mm.yyyy|dd-mm-yyyy|mm/dd/yyyy", "yyyy-mm-dd",
      "&Date", "How a date is written: the order of the year, the month and the day, and what is between them" },
    { "region", "clock", CFG_CHOICE, CFG_NOW, 0, 0, "24|12", "24", "&Clock (hours)",
      "The time on a clock of 24 hours, or of 12 with AM and PM" },
    { "region", "decimal", CFG_CHOICE, CFG_NOW, 0, 0, "point|comma", "point", "Decimal &mark",
      "What is written between a number's whole part and the rest" },
    { "region", "thousands", CFG_CHOICE, CFG_NOW, 0, 0, "comma|point|space|none", "comma", "&Thousands mark",
      "What is written between a number's groups of three digits" },
    { "region", "first_day", CFG_CHOICE, CFG_NOW, 0, 0, "monday|sunday", "monday", "&Week starts on",
      "The first day of the week in a calendar" },
    { "region", "codepage", CFG_CHOICE, CFG_PROGRAM, 0, 0, "dos|437|850|852|866|737", "dos", "Code pa&ge",
      "The characters of file names and of DOS programs' text: what DOS says its code page is, or one named here" },
    { "region", "layout", CFG_CHOICE, CFG_NOW, 0, 0, "us|uk", "us", "&Keyboard layout",
      "Which character each key types: a US keyboard's, or a British one's (DOS programs go by DOS's own KEYB)" },
    { "region", "language", CFG_CHOICE, CFG_APP, 0, 0, "en", "en", "&Language",
      "The language of GLOS's own words" },
    /* [cache]: the disk cache (docs/disk-cache.md) */
    { "cache", "enabled", CFG_CHOICE, CFG_NOW, 0, 0, "on|off|verify|count", "on", "&Disk cache",
      "GLOS keeps what DOS reads from the hard disks in spare memory; verify also reads the disk and compares, count "
      "keeps nothing and counts. Its 4 KB block buffer comes with GLOS's next start" },
    { "cache", "size", CFG_NUMBER, CFG_NOW, 1, 2048, "auto", "auto", "Cache &size (MB)",
      "At most this much memory; auto: all that is spare, given back the moment anything needs it" },
    { "cache", "driver", CFG_CHOICE, CFG_NOW, 0, 0, "bios|glos|glos-read", "bios", "Disk dri&ver",
      "How the cache reads and writes IDE hard disks: through the BIOS, or by GLOS's own driver (a trial: "
      "each disk it can match to the BIOS's); glos-read: GLOS's driver reads, the BIOS writes" },
    { "cache", "sata_power", CFG_CHOICE, CFG_NOW, 0, 0, "bios|off", "bios", "SATA link &power",
      "off: a VIA SATA controller's (the VT8237A's family) links never enter their power-saving states, as Linux "
      "keeps them (a trial, for a disk that hangs soon after a power-up); bios: as the BIOS left them" },
    { "cache", "recover", CFG_CHOICE, CFG_NOW, 0, 0, "off|on", "off", "Disk &recovery",
      "A hard disk that stays busy under the BIOS's call for 20 seconds (a drive that hangs, which the BIOS never "
      "resets) has its channel reset once, and GLOS's log says so: a trial for PCs whose disk hangs" },
    /* [memory]: upper memory (docs/upper-memory.md) */
    { "memory", "stub_page", CFG_TEXT, CFG_RESTART, 3, 4, "page", "off", "&Upper memory page",
      "GLOS's resident part (2.6 KB) in a free 4 KB page above 640 KB: auto finds one from C800, or name it (D800). "
      "A page a card or ROM uses is refused" },
    { "memory", "ems", CFG_TEXT, CFG_RESTART, 2, 5, "ems", "auto", "&Expanded memory (EMS)",
      "DOS programs' expanded memory, with GLOS started by itself: auto (up to 8 MB), off, or the KB (64 to 32768). "
      "Its 64 KB window is the first free one above 640 KB" },
    /* [power]: the processor's idle (power management step 3, the owner's 2026-12-21: C2 off by default;
       kernel/drv/power.c). On the Control Panel's Memory page, a group of its own (apps/control/control.c) */
    { "power", "idle", CFG_CHOICE, CFG_RESTART, 0, 0, "hlt|c2|c3", "hlt", "&Idle state",
      "How the processor rests when nothing runs: hlt, the halt (C1, every PC); c2, ACPI's C2 where the PC's tables "
      "offer it (a lower power state, woken a little more slowly: see glos power); c3, ACPI's C3, lower still, "
      "while no DOS program runs (C2 then)" },
    { "power", "pstates", CFG_CHOICE, CFG_RESTART, 0, 0, "off|low", "off", "Cloc&k speed",   /* (K: the Memory
                                                   page's P is Apply's, I idle's, U and E [memory]'s, H Help's) */
      "AMD Athlon 64 and Opteron (family 0Fh): low runs the CPU at its lowest clock and voltage while no DOS program "
      "runs and it is nearly idle, back to full speed (the BIOS's own) before any program and when busy; only where "
      "the BIOS declares P-states (see glos power)" },
    /* [vnc] (M10 step F) */
    { "vnc", "enable", CFG_CHOICE, CFG_NOW, 0, 0, "on|off", "off", "&Viewers through SSH",
      "A VNC viewer may see and use the desktop, through an SSH tunnel to port 5900 (ssh -L): whoever may log in" },
    /* [desktop] (M9) */
    { "desktop", "start", CFG_TEXT, CFG_DESKTOP, 0, 120, "line", "", "&Start with the desktop",
      "Programs started when the desktop starts, from GLOS's folder (FILES.EXE draws the desktop's icons)" },
    { "desktop", "start_off", CFG_TEXT, CFG_DESKTOP, 0, 120, "line", "", "Kept, switched o&ff",
      "Programs the Startup lists keep switched off: GLOS never starts them (one also in start is started)" },
    { "desktop", "tour", CFG_CHOICE, CFG_DESKTOP, 0, 0, "off|on", "off", "Show the t&our again",
      "Help's tour of the desktop when the desktop next comes on, once (GLOS's installer sets it for the first start)" },
    { "desktop", "tips", CFG_CHOICE, CFG_DESKTOP, 0, 0, "off|on", "off", "T&ip of the day",
      "A tip from the user guide each time the desktop comes on" },
    { "desktop", "bar", CFG_CHOICE, CFG_NOW, 0, 0, "bottom|top", "bottom", "Task &bar at the screen's",
      "Where the task bar is: along the screen's bottom or its top" },
    { "desktop", "bar_hide", CFG_CHOICE, CFG_NOW, 0, 0, "off|on", "off", "Hi&de the task bar",
      "The task bar out of the way until the pointer reaches the screen's edge it is at" },
    { "desktop", "group", CFG_CHOICE, CFG_NOW, 0, 0, "auto|always|never", "auto", "&Group the task bar's buttons",
      "A program's windows share one button on the task bar (auto: when their buttons would be too narrow)" },
    { "desktop", "quiet", CFG_CHOICE, CFG_NOW, 0, 0, "off|on", "off", "&Quiet: hold notifications back",
      "Notifications wait, and the task bar says how many: a press on that number shows them" },
    { "desktop", "recycle", CFG_CHOICE, CFG_NOW, 0, 0, "on|off", "on", "&Recycle folder",
      "What is deleted in Files goes to its drive's Recycle folder and can be had back (off: it is deleted at once)" },
    { "desktop", "snap", CFG_CHOICE, CFG_NOW, 0, 0, "on|off", "on", "S&nap to edges",
      "A window dragged to the screen's top fills it; dragged to a side, it fills that half" },
    { "desktop", "text", CFG_CHOICE, CFG_NOW, 0, 0, "small|normal|large", "normal", "Te&xt size",
      "The size of the text in windows, menus and dialogs: every program lays its windows out again" },
    { "desktop", "theme", CFG_CHOICE, CFG_NOW, 0, 0, "classic|terminal|synthwave|ninety-eight", "classic", "&Theme",
      "The desktop's look: Classic (grey, ribbed title bars, bevels), Terminal (green on black), Synthwave (neon on "
      "indigo) or Ninety-Eight (a teal desktop, deep bevels, blue title bars)" },
    { "desktop", "effects", CFG_CHOICE, CFG_NOW, 0, 0, "auto|on|off", "auto", "&Effects",
      "A theme's rounded corners and shadows: auto draws them with 16 or 32 bits of colour on a fast enough PC" },
    { "desktop", "wallpaper", CFG_PATH, CFG_NOW, 0, 119, 0, "", "&Wallpaper",
      "A picture for the desktop (PNG, JPEG, BMP, GIF or TGA); empty: the theme's colour" },
    { "desktop", "wallpaper_style", CFG_CHOICE, CFG_NOW, 0, 0, "fill|stretch|centre|tile", "fill", "Wallpaper st&yle",
      "How the picture is put on the desktop: made to cover it, made its size, in its middle, or side by side" },
    { "desktop", "colour", CFG_TEXT, CFG_NOW, 5, 6, "colour", "theme", "Desktop co&lour",
      "The desktop's colour where no picture covers it: theme (the theme's), or red, green and blue as six hexadecimal digits (204060)" },
    /* [devices]: the devices GLOS's drivers leave to DOS (phase F, the Devices page; kernel/drv/devlist.c) */
    { "devices", "off", CFG_TEXT, CFG_RESTART, 0, 190, "line", "", "&Left to DOS",
      "Devices GLOS's drivers leave to DOS: a PCI device by its place (00:03.0), sb16, crystal or ne2000, spaces "
      "between them" },
    /* [services]: the background apps (phase D; kernel/core/services.c) */
    { "services", "run", CFG_TEXT, CFG_NOW, 0, 190, "line", "", "Pr&ograms",
      "Programs GLOS starts with itself and starts again if they end: their command lines, ; between them" },
    /* [saver]: the screen saver and the screen's power (API 2.0 step 5; kernel/wm/idle.c) */
    { "saver", "wait", CFG_NUMBER, CFG_NOW, 1, 240, "off", "off", "&Wait (minutes)",
      "The saver comes on when nobody has touched the keyboard or the mouse for so long (off: never)" },
    { "saver", "saver", CFG_CHOICE, CFG_NOW, 0, 0, "blank|stars|pipes|text|objects|maze", "blank", "&Saver",
      "What the saver shows: a black screen, stars, pipes, a word that turns, tumbling blocks, or a walk in a maze" },
    { "saver", "text", CFG_TEXT, CFG_NOW, 0, 12, "line", "GLOS", "&Text saver's word",
      "The word the text saver shows: capitals and digits, twelve at most (as the saver next starts)" },
    { "saver", "speed", CFG_CHOICE, CFG_NOW, 0, 0, "slow|normal|fast", "normal", "Sp&eed",
      "How fast the savers move (as the saver next starts)" },
    { "saver", "detail", CFG_CHOICE, CFG_NOW, 0, 0, "less|normal|more", "normal", "&Detail",
      "How much the savers draw: the stars, the pipes at once, the blocks, the maze's size (as the saver next starts)" },
    { "saver", "power", CFG_NUMBER, CFG_NOW, 1, 240, "off", "off", "Screen &off after (minutes more)",
      "The screen's power is turned off so long after the saver came on, where the card can (off: never)" },
    /* [shell] (M3, M4e) */
    { "shell", "comspec", CFG_PATH, CFG_RESTART, 0, 79, 0, "", "&COMMAND.COM",
      "The command interpreter for batch files and the console (empty: COMSPEC, or found)" },
    { "shell", "command", CFG_CHOICE, CFG_RESTART, 0, 0, "glos|dos", "glos", "COMMAND.COM for progra&ms",
      "What a DOS program that shells out is given: GLOS's own COMMAND.COM, which is GLOS's shell, or the DOS's "
      "(for a program that needs the real one)" },
    { "shell", "autoexec", CFG_PATH, CFG_RESTART, 0, 79, 0, "", "&AUTOEXEC.BAT",
      "As the shell: the batch file run first (empty: the boot drive's \\AUTOEXEC.BAT)" },
    { "shell", "text_mode", CFG_CHOICE, CFG_NOW, 0, 0, "80x25|80x50|80x30|80x60|132x25|132x43|132x50|native", "80x25",
      "&Text mode",
      "The PC's own screen with GLOS's prompt (no desktop): its columns and rows. 80x30 and 80x60 on 640x480's timing "
      "(any card); 132 columns where the card's BIOS has the mode (VESA's text modes); native: the monitor's own "
      "size in characters of 8x16 at its own timing (cards GLOS times modes for); 80x25 where a choice can't be "
      "had or the monitor refuses it. DOS programs start in 80x25 unless their profile keeps it (display modes M10)" },
    { "shell", "prompt", CFG_CHOICE, CFG_RESTART, 0, 0, "on|off", "on", "&Prompt on the PC's screen",
      "With no desktop: GLOS's shell at the PC's own screen and keyboard (off: a line that says GLOS runs)" },
    { "shell", "envsize", CFG_NUMBER, CFG_RESTART, 256, 32768, 0, "1024", "&Environment (bytes)",
      "As the shell: the master environment's size" },
    { "shell", "options", CFG_TEXT, CFG_RESTART, 0, 79, "line", "", "&Flags",
      "The loader's flags: /DPMITRACE, /NOVME, /GDB, /DIRECT" },
    /* [boot] (native GLOS's start-up menu: the loader reads them, GLOSLDR.SYS; 2026-11-25) */
    /* (2027-01-01, the games dashboard's D1: docs/v1/apps/dashboard-plan.md 4; the loader's and the desktop's to act
       on, the plan's asks 2 and 3. T: the Start-up page's S, W, G and D are the keys below, P Apply's, H Help's) */
    { "boot", "shell", CFG_CHOICE, CFG_RESTART, 0, 0, "desktop|dashboard|console", "desktop", "GLOS s&tarts with",
      "What GLOS shows when it starts: the desktop; the games dashboard, full screen (the desktop a step away); or the "
      "text console, no desktop ([display] mode kept: glos display on brings the desktop at it)" },
    { "boot", "default", CFG_TEXT, CFG_RESTART, 1, 12, "boot", "glos", "&Start",
      "What the start-up menu starts when nobody chooses: glos, dos (the DOS on GLOS's volume), or partition N" },
    { "boot", "timeout", CFG_NUMBER, CFG_RESTART, 0, 60, "off", "5", "&Wait (seconds)",
      "How long the start-up menu waits before starting it (0: at once; off: until a key is pressed)" },
    { "boot", "glos_name", CFG_TEXT, CFG_RESTART, 0, 31, "line", "", "&GLOS's name",
      "GLOS's line in the menu (empty: GLOS)" },
    { "boot", "dos_name", CFG_TEXT, CFG_RESTART, 0, 31, "line", "", "&DOS's name",
      "The other system's line in the menu (empty: as the loader finds it, MS-DOS or Windows)" },
    /* [edit] (C2's E4, docs/v1/edit.md): EDIT, GLOS's text editor, as it starts */
    { "edit", "tabs", CFG_NUMBER, CFG_PROGRAM, 1, 16, 0, "8", "&Tab width",
      "The columns a tab moves to the next multiple of, as EDIT shows a file's tabs" },
    { "edit", "shortcuts", CFG_CHOICE, CFG_PROGRAM, 0, 0, "on|off", "off", "Nano's &shortcut bar",
      "EDIT shows nano's keys in two rows at the bottom of its screen (EDIT /N: on for that time)" },
    /* [ssh] (the owner, 2026-12-03: a password set at install beside authorized keys, switchable off) */
    { "ssh", "passwords", CFG_CHOICE, CFG_NOW, 0, 0, "on|off", "on", "&Password logins",
      "Logins over SSH as glos with the password set at install (KEYS\\PASSWD), as well as with authorized keys: "
      "off, keys alone. A wrong password is answered a second late, three end the connection, and an address that "
      "keeps trying waits half a minute" },
    /* [dos] (N6g.4, the owner's choice of 2026-12-02: a [dos] autoexec every machine runs first, and a profile's own) */
    { "dos", "autoexec", CFG_PATH, CFG_NOW, 0, 79, 0, "", "&AUTOEXEC for machines",
      "A batch file every native machine runs first, before its program (GLOS's COMMAND.COM CALLs it): the resident "
      "programs it loads (a mouse driver, DOSLFN) are that machine's, its variables its program's; empty: none" },
    { "dos", "memory", CFG_NUMBER, CFG_NOW, 1024, 4194304, "none", "65536", "&Memory for DOS programs (KB)",
      "The most memory a plain DOS program is given of each kind (DPMI, XMS, EMS), in a machine or the system VM: "
      "some fail with more. GLOS apps and DOS-GL's programs have no limit; a program's profile may say otherwise; "
      "none: no limit" },
    { "dos", "machines", CFG_CHOICE, CFG_NOW, 0, 0, "on|off", "on", "Machine for &every program",
      "Natively, each DOS program in a machine of its own (not GLOS's apps but as below, direct mode, DOS-GL's "
      "programs or machine = 0); off: only machine = 1's" },
    /* (N6g.6b; on by default, the owner's choice of 2026-12-11: "Make it the default") */
    { "dos", "apps_in_machines", CFG_CHOICE, CFG_NOW, 0, 0, "on|off", "on", "&GLOS apps in machines",
      "With machines for every program: GLOS's apps too, each in a machine of its own (not those using the card's "
      "engine through DOS-GL, the shell and the disk tools, nor machine = 0's); off: GLOS's apps in the system VM" },
    /* [update] (docs/v1/update-plan.md 3; 2026-12-17, the names agreed with GLOS's UPDATE.EXE): the update service's
       daily check, and its channel (a folder of releases on GLOS's server: lower-case letters, digits and hyphens) */
    { "update", "check", CFG_CHOICE, CFG_NOW, 0, 0, "on|off", "off", "&Check for updates",
      "Look for a new GLOS on GLOS's server once a day; a release is downloaded in the background and installed at "
      "the next restart" },
    { "update", "channel", CFG_TEXT, CFG_NOW, 1, 15, "channel", "stable", "&Update channel",
      "Which releases: stable unless told otherwise" },
    /* [report] (update plan 5; REPORT.EXE's): a crash's report sent or not */
    { "report", "send", CFG_CHOICE, CFG_NOW, 0, 0, "ask|always|never", "ask", "&Send crash reports",
      "After a crash: ask each time, send without asking, or never send (reports sent by hand always go)" },
    /* [open] (M9): a kind of file and the program that opens it */
    { "open", "*", CFG_PATH, CFG_NOW, 0, 79, 0, "", "Opened by",
      "The program the file manager opens a kind of file with (.TXT = NOTEPAD.EXE)" },
    /* [program NAME.EXT] (M4e; M9's from title on) */
    { "program", "title", CFG_TEXT, CFG_NOW, 0, 40, "line", "", "&Title",
      "Its name in the launcher and on the desktop (empty: the file's)" },
    { "program", "args", CFG_TEXT, CFG_PROGRAM, 0, 120, "line", "", "&Arguments",
      "What it is started with" },
    { "program", "dir", CFG_PATH, CFG_PROGRAM, 0, 79, 0, "", "&Folder",
      "Where it starts (empty: its own folder)" },
    { "program", "icon", CFG_CHOICE, CFG_NOW, 0, 0, "program|game|tool|text|picture|sound|network", "program",
      "&Icon", "Its picture in the launcher and on the desktop" },
    { "program", "menu", CFG_CHOICE, CFG_NOW, 0, 0, "0|1", "0", "In the &launcher", "It is in the launcher's menu" },
    { "program", "desktop", CFG_CHOICE, CFG_NOW, 0, 0, "0|1", "0", "On the des&ktop", "It has an icon on the desktop" },
    { "program", "screen", CFG_CHOICE, CFG_PROGRAM, 0, 0, "window|full", "window", "&Screen",
      "In a machine: in its terminal (from the desktop, a Terminal of its own) until it wants the screen, or "
      "full-screen from the start (always from a full-screen app)" },
    { "program", "direct", CFG_CHOICE, CFG_PROGRAM, 0, 0, "0|1|learned|library", "0", "&Direct mode",
      "It runs at IOPL 3 with the PC's ports (PRD D20). learned and library are GLOS's own (its watchdog's, the Games "
      "library's for a game known to need it): as 1, but where soft FM plays the music it runs trapped, as direct "
      "mode's ports have no FM chip" },
    { "program", "machine", CFG_CHOICE, CFG_PROGRAM, 0, 0, "auto|1|0", "auto", "&Own machine",
      "Natively, a DOS machine of its own (1) or the system VM (0); auto: as [dos] machines says" },
    { "program", "text_mode", CFG_CHOICE, CFG_PROGRAM, 0, 0, "80x25|keep", "80x25", "Te&xt mode",
      "At the PC's own prompt with a wider text mode ([shell] text_mode): 80x25 for it, or keep the wide one (a "
      "program that asks the BIOS for its screen's size)" },
    { "program", "memory", CFG_NUMBER, CFG_PROGRAM, 0, 4194304, "auto|none", "auto", "&Memory (KB)",
      "The most memory it is given of each kind (DPMI, XMS, EMS). auto: [dos] memory for a plain DOS program, no "
      "limit for a GLOS app or a DOS-GL program; none: no limit (0 is auto)" },
    { "program", "serial", CFG_CHOICE, CFG_PROGRAM, 0, 0, "none|COM1|COM2|COM3|COM4", "none", "&Wired COM port",
      "In its own machine: its COM port of that number wired to the PC's own (the others: GLOS's log)" },
    { "program", "autoexec", CFG_PATH, CFG_PROGRAM, 0, 79, 0, "", "&Batch file first",
      "In its own machine: a batch file run before it, after [dos] autoexec (its resident programs that machine's, "
      "its variables the program's)" },
    { "program", "group", CFG_TEXT, CFG_NOW, 0, 31, "line", "", "Gro&up",
      "Its group in the Start menu" },
    { "program", "path", CFG_PATH, CFG_NOW, 0, 79, 0, "", "Path (director&y)",
      "The folder its file is in (empty: GLOS's own, or DOS's PATH)" },
    { "program", "tasks", CFG_TEXT, CFG_NOW, 0, 191, "line", "", "&Jump list",
      "Its tasks in the Start menu: Label=ARGUMENTS;..." },
    { "program", "verbs", CFG_TEXT, CFG_NOW, 0, 191, "line", "", "&Verbs",
      "What it offers for kinds of file beside opening them: .KIND:Label=ARGUMENTS;..." },
    { "program", "env", CFG_ENV, CFG_PROGRAM, 0, 190, 0, "", "&Environment",
      "NAME=VALUE lines added to its environment" },
    { "program", "joymap", CFG_TEXT, CFG_PROGRAM, 0, 47, "line", "", "&Controller mapping",
      "Its own pad mapping ([joystick] map) while it runs: the same eight words (empty: [joystick] map's)" },
};

const int cfg_schema_n = (int)(sizeof cfg_schema / sizeof cfg_schema[0]);

/* ---- helpers (no C library) */

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int same(const char *a, const char *b)
{
    for (; *a && lower((unsigned char)*a) == lower((unsigned char)*b); a++, b++)
        ;
    return !*a && !*b;
}

static int same_n(const char *a, const char *b, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (lower((unsigned char)a[i]) != lower((unsigned char)b[i]))
            return 0;
    return 1;
}

static int len(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

/* why = a, b, c (as much as fits) */
static int say(char *why, int room, const char *a, const char *b, const char *c)
{
    int n = 0;
    const char *parts[3];
    int i;
    parts[0] = a, parts[1] = b, parts[2] = c;
    if (!why || room <= 0)
        return -1;
    for (i = 0; i < 3; i++) {
        const char *p = parts[i];
        while (p && *p && n < room - 1)
            why[n++] = *p++;
    }
    why[n] = 0;
    return -1;
}

/* A whole number (digits only), into *v: 0, or -1. */
static int hexval(char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }
static int hexpair(const char *s) { return hexval(s[0]) >= 0 && hexval(s[1]) >= 0; }

static int number(const char *s, long *v)
{
    long n = 0;
    if (!*s)
        return -1;
    for (; *s; s++) {
        if (*s < '0' || *s > '9' || n > 100000000L)
            return -1;
        n = n * 10 + (*s - '0');
    }
    *v = n;
    return 0;
}

/* value is one of the choices "a|b|c" */
static int one_of(const char *choices, const char *value)
{
    const char *p = choices;
    int vn = len(value);
    while (p && *p) {
        const char *e = p;
        while (*e && *e != '|')
            e++;
        if (e - p == vn && same_n(p, value, vn))
            return 1;
        p = *e ? e + 1 : e;
    }
    return 0;
}

void cfg_kind(const char *section, char *out, int room)
{
    int i = 0;
    if (same_n(section, "program ", 8) || same(section, "program"))
        section = "program";
    while (section[i] && i < room - 1) {
        out[i] = (char)lower((unsigned char)section[i]);
        i++;
    }
    out[i] = 0;
}

long cfg_page(const char *v)
{
    long seg = 0;
    int i;
    if (same(v, "off"))
        return 0;
    if (same(v, "auto"))
        return 1;
    for (i = 0; i < 4; i++) {
        int c = lower((unsigned char)v[i]);
        if (c >= '0' && c <= '9')
            seg = seg * 16 + (c - '0');
        else if (c >= 'a' && c <= 'f')
            seg = seg * 16 + (c - 'a' + 10);
        else
            return -1;
    }
    return !v[4] && !(seg & 0xFF) && seg >= 0xC800 && seg <= 0xEF00 ? seg : -1;
}

/* (cfg_text_set's) out[at..] = s, n bytes, or room exceeded */
static int put_n(char *out, int at, int room, const char *s, int n)
{
    int i;
    if (at < 0 || at + n > room)
        return -1;
    for (i = 0; i < n; i++)
        out[at + i] = s[i];
    return at + n;
}

/* A line's text between its spaces: *b, *e */
static void trim(const char *l, int n, int *b, int *e)
{
    *b = 0, *e = n;
    while (*b < *e && (l[*b] == ' ' || l[*b] == '\t'))
        (*b)++;
    while (*e > *b && (l[*e - 1] == ' ' || l[*e - 1] == '\t'))
        (*e)--;
}

int cfg_text_set(const char *in, int n, const char *section, const char *key, const char *value, char *out, int room)
{
    const char *eol = "\r\n";
    int i, o = 0, in_it = 0, done = 0, found = 0, mark = -1, el, sl = len(section), kl = len(key);

    for (i = 0; i < n && in[i] != '\n'; i++)
        ;
    if (i < n && (i == 0 || in[i - 1] != '\r'))
        eol = "\n";
    el = len(eol);
    for (i = 0; i < n;) {
        int s = i, e, b, t, set_here = 0, drop = 0;
        while (i < n && in[i] != '\n')
            i++;
        e = i > s && in[i - 1] == '\r' ? i - 1 : i;
        if (i < n)
            i++;
        trim(in + s, e - s, &b, &t);
        if (t > b && in[s + b] == '[') {        /* a section begins: the one wanted left without the key, it goes in */
            int nb = b + 1, ne;
            for (ne = nb; ne < t && in[s + ne] != ']'; ne++)
                ;
            if (in_it && !done)
                set_here = 1;
            while (nb < ne && (in[s + nb] == ' ' || in[s + nb] == '\t'))
                nb++;
            while (ne > nb && (in[s + ne - 1] == ' ' || in[s + ne - 1] == '\t'))
                ne--;
            in_it = ne - nb == sl && same_n(in + s + nb, section, sl);
            found |= in_it;
        } else if (in_it && t > b && in[s + b] != ';' && in[s + b] != '#') {
            int k = b, ke;
            while (k < t && in[s + k] != '=')
                k++;
            for (ke = k; ke > b && (in[s + ke - 1] == ' ' || in[s + ke - 1] == '\t'); ke--)
                ;
            if (k < t && ke - b == kl && same_n(in + s + b, key, kl)) {
                if (done)
                    drop = 1;           /* (a second line of the key's) */
                else {
                    o = put_n(out, o, room, key, kl);
                    o = put_n(out, o, room, " = ", 3);
                    o = put_n(out, o, room, value, len(value));
                    o = put_n(out, o, room, eol, el);
                    done = 1, mark = o;
                    continue;
                }
            }
        }
        if (set_here) {                         /* after the section's last line that isn't blank */
            int at = mark, tail = o - mark, j;
            char line[200];
            int ln = 0;
            ln = put_n(line, ln, (int)sizeof line, key, kl);
            ln = put_n(line, ln, (int)sizeof line, " = ", 3);
            ln = put_n(line, ln, (int)sizeof line, value, len(value));
            ln = put_n(line, ln, (int)sizeof line, eol, el);
            if (ln < 0 || o < 0 || o + ln > room)
                return -1;
            for (j = tail - 1; j >= 0; j--)
                out[at + ln + j] = out[at + j];
            for (j = 0; j < ln; j++)
                out[at + j] = line[j];
            o += ln;
            done = 1;
        }
        if (drop)
            continue;
        o = put_n(out, o, room, in + s, e - s);
        o = put_n(out, o, room, eol, el);
        if (in_it && t > b)
            mark = o;                           /* (the section's last line with something on it, so far) */
        if (o < 0)
            return -1;
    }
    if (in_it && !done) {
        int at = mark, tail = o - mark, j, ln = kl + 3 + len(value) + el;
        if (o + ln > room)
            return -1;
        for (j = tail - 1; j >= 0; j--)
            out[at + ln + j] = out[at + j];
        o = at;
        o = put_n(out, o, room, key, kl);
        o = put_n(out, o, room, " = ", 3);
        o = put_n(out, o, room, value, len(value));
        o = put_n(out, o, room, eol, el);
        o += tail;
        done = 1;
    }
    if (!found) {                               /* a new section at the end, after a blank line */
        if (o > 0 && !(o >= 2 * el && out[o - el - 1] == '\n') && o >= el)
            o = put_n(out, o, room, eol, el);
        o = put_n(out, o, room, "[", 1);
        o = put_n(out, o, room, section, sl);
        o = put_n(out, o, room, "]", 1);
        o = put_n(out, o, room, eol, el);
        o = put_n(out, o, room, key, kl);
        o = put_n(out, o, room, " = ", 3);
        o = put_n(out, o, room, value, len(value));
        o = put_n(out, o, room, eol, el);
    }
    return o;
}

int cfg_section_ok(const char *section)
{
    char kind[16];
    int i;
    if (same_n(section, "program ", 8)) {       /* a program's: NAME.EXT (N6g.5: or a pattern, * and ?) */
        const char *n = section + 8;
        int dot = 0, k = 0;
        for (; *n; n++, k++) {
            if (*n == '.')
                dot++;
            else if (!((*n >= 'A' && *n <= 'Z') || (*n >= 'a' && *n <= 'z') || (*n >= '0' && *n <= '9') || *n == '_'
                       || *n == '-' || *n == '~' || *n == '!' || *n == '$' || *n == '*' || *n == '?'))
                return 0;
        }
        return k > 0 && k <= 12 && dot <= 1;
    }
    cfg_kind(section, kind, sizeof kind);
    for (i = 0; cfg_sections[i]; i++)
        if (same(kind, cfg_sections[i]) && !same(kind, "program"))
            return 1;
    return 0;
}

const struct cfg_key *cfg_find(const char *section, const char *key)
{
    char kind[16];
    int i;
    cfg_kind(section, kind, sizeof kind);
    for (i = 0; i < cfg_schema_n; i++)
        if (same(kind, cfg_schema[i].section)) {
            if (cfg_schema[i].key[0] == '*' && !cfg_schema[i].key[1]) {
                if (key[0] == '.' && len(key) >= 2 && len(key) <= 5)    /* an [open] key: .EXT (four letters
                                                                           at most: a long name's .HTML) */
                    return &cfg_schema[i];
            } else if (same(cfg_schema[i].key, key)) {
                return &cfg_schema[i];
            }
        }
    return 0;
}

int cfg_colour(const char *value, unsigned *rgb)
{
    unsigned c = 0;
    int i;
    if (same(value, "theme"))
        return 1;
    for (i = 0; i < 6; i++) {
        char d = value[i];
        c <<= 4;
        if (d >= '0' && d <= '9')
            c |= (unsigned)(d - '0');
        else if ((d | 0x20) >= 'a' && (d | 0x20) <= 'f')
            c |= (unsigned)((d | 0x20) - 'a' + 10);
        else
            return -1;
    }
    if (value[6])
        return -1;
    *rgb = c;
    return 0;
}

static int text_class(const char *cls, const char *v)
{
    for (; *v; v++) {
        unsigned char c = (unsigned char)*v;
        if (same(cls, "host") || same(cls, "hostport")) {
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-'
                  || (same(cls, "hostport") && (c == '.' || c == ':'))))
                return 0;
        } else if (same(cls, "channel")) {      /* (an update channel: a folder's name on the server, as it is) */
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'))
                return 0;
        } else if (c < 0x20 || c == 0x7F) {     /* "line": anything printable */
            return 0;
        }
    }
    return 1;
}

/* (C3a) IPv4 addresses as GLOS.CFG and the network commands write them. An address's numbers are kept as lwIP
   keeps one in memory: the first number in the low byte. */
const char *cfg_ip4(const char *s, unsigned long *ip)
{
    unsigned long a = 0, n;
    int i, d;
    for (i = 0; i < 4; i++) {
        if (i && *s++ != '.')
            return 0;
        for (n = 0, d = 0; *s >= '0' && *s <= '9' && d < 4; s++, d++)
            n = n * 10 + (unsigned long)(*s - '0');
        if (!d || d > 3 || n > 255)
            return 0;
        a |= n << (8 * i);
    }
    if (ip)
        *ip = a;
    return s;
}

static unsigned long ip4_mask(int bits)          /* (in memory's order, as an address) */
{
    unsigned long m = 0;
    int i;
    for (i = 0; i < bits; i++)
        m |= 1ul << (8 * (i / 8) + 7 - i % 8);
    return m;
}

int cfg_ip4_net(const char *s, unsigned long *ip, unsigned long *mask)
{
    unsigned long a, m = 0;
    int bits = -1, i;
    if (!(s = cfg_ip4(s, &a)))
        return -1;
    if (*s == '/') {
        for (s++, bits = 0, i = 0; *s >= '0' && *s <= '9' && i < 2; s++, i++)
            bits = bits * 10 + (*s - '0');
        if (!i || bits < 1 || bits > 32)
            return -1;
        m = ip4_mask(bits);
    } else if (*s == ' ') {
        while (*s == ' ')
            s++;
        if (!(s = cfg_ip4(s, &m)))
            return -1;
        for (bits = 0; bits <= 32 && ip4_mask(bits) != m; bits++)
            ;
        if (bits < 1 || bits > 32)                  /* (a mask's ones in a row from the left, at least one) */
            return -1;
    } else {
        return -1;
    }
    while (*s == ' ')
        s++;
    if (*s)
        return -1;
    if (ip)
        *ip = a;
    if (mask)
        *mask = m;
    return bits;
}

int cfg_ip4_list(const char *s, unsigned long out[2])
{
    int n = 0;
    for (;;) {
        unsigned long a;
        while (*s == ' ' || *s == ',')
            s++;
        if (!*s)
            return n;
        if (n == 2 || !(s = cfg_ip4(s, &a)) || (*s && *s != ' ' && *s != ','))
            return -1;
        if (out)
            out[n] = a;
        n++;
    }
}

/* (C3c) [net] routes: "192.168.5.0/24 10.0.2.9, 172.16.0.0/12 10.0.2.9 metric 2" (a network, its router on this
   one, a metric if not 1), at most max; how many, or -1. A network with bits outside its size is refused. */
int cfg_routes(const char *s, unsigned long *dest, unsigned long *mask, unsigned long *gw, unsigned *metric, int max)
{
    int n = 0;
    for (;;) {
        char net[20];
        unsigned long d, m, g, k = 1;
        int i, slash = 0;
        while (*s == ' ' || *s == ',')
            s++;
        if (!*s)
            return n;
        for (i = 0; *s && *s != ' ' && *s != ',' && i < (int)sizeof net - 1; i++)
            slash |= (net[i] = *s++) == '/';
        net[i] = 0;
        if (n == max || !slash || cfg_ip4_net(net, &d, &m) <= 0 || (d & ~m))
            return -1;
        while (*s == ' ')
            s++;
        if (!(s = cfg_ip4(s, &g)) || (*s && *s != ' ' && *s != ','))
            return -1;
        while (*s == ' ')
            s++;
        if (s[0] == 'm' && s[1] == 'e' && s[2] == 't' && s[3] == 'r' && s[4] == 'i' && s[5] == 'c' && s[6] == ' ') {
            for (s += 7, k = 0, i = 0; *s >= '0' && *s <= '9' && i < 4; s++, i++)
                k = k * 10 + (unsigned long)(*s - '0');
            if (!i || !k || (*s && *s != ' ' && *s != ','))
                return -1;
        }
        if (dest)
            dest[n] = d, mask[n] = m, gw[n] = g, metric[n] = (unsigned)k;
        n++;
    }
}

/* (parity plan V1) A CFG_TEXT setting's check of its class, alone: for the toolkit's checks and SETUP. */
int cfg_check_class(const char *cls, const char *v, char *why, int room)
{
    int vl = len(v);
    if (!cls)
        cls = "";
    if (same(cls, "page")) {
        if (cfg_page(v) < 0)
            return say(why, room, "off, auto, or a page's segment from C800 to EF00 (D800)", "", "");
        return 0;
    }
    if (same(cls, "ipcidr")) {   /* (C3a) dhcp, none, or an address and its size */
        if (same(v, "dhcp") || same(v, "none") || cfg_ip4_net(v, 0, 0) > 0)
            return 0;
        return say(why, room, "dhcp, none, or an address with its network's size (192.168.1.50/24)", "", "");
    }
    if (same(cls, "ipaddr")) {   /* empty, or an address */
        const char *e = vl ? cfg_ip4(v, 0) : v;
        if (e && !*e)
            return 0;
        return say(why, room, "an address (192.168.1.1), or empty", "", "");
    }
    if (same(cls, "iplist")) {   /* empty, or one or two addresses */
        if (cfg_ip4_list(v, 0) >= 0)
            return 0;
        return say(why, room, "one or two addresses (1.1.1.1 8.8.8.8), or empty", "", "");
    }
    if (same(cls, "routes")) {   /* (C3c) empty, or networks and their routers */
        if (cfg_routes(v, 0, 0, 0, 0, 8) >= 0)
            return 0;
        return say(why, room, "networks and their routers (192.168.5.0/24 10.0.2.9, ...), at most 8, or empty",
                   "", "");
    }
    if (same(cls, "pciaddr")) {  /* auto, or BB:DD.F in hex (glos pci's form) */
        if (same(v, "auto"))
            return 0;
        if (vl != 7 || v[2] != ':' || v[5] != '.' || !hexpair(v) || !hexpair(v + 3) || hexval(v[3]) > 1
            || v[6] < '0' || v[6] > '7')
            return say(why, room, "auto, or a PCI address as glos pci lists it (01:00.0)", "", "");
        return 0;
    }
    if (same(cls, "ems")) {      /* auto, off, or KB: 64 to 32768, 16 KB pages */
        long kb;
        if (same(v, "auto") || same(v, "off"))
            return 0;
        if (number(v, &kb) != 0 || kb < 64 || kb > 32768 || kb % 16)
            return say(why, room, "auto, off, or the KB from 64 to 32768, a multiple of 16", "", "");
        return 0;
    }
    if (same(cls, "boot")) {
        if (same(v, "glos") || same(v, "dos"))
            return 0;
        if (len(v) == 11 && v[0] == 'p' && v[9] == ' ' && v[10] >= '1' && v[10] <= '8') {
            char head[10];
            int i;
            for (i = 0; i < 9; i++)
                head[i] = v[i];
            head[9] = 0;
            if (same(head, "partition"))
                return 0;
        }
        return say(why, room, "glos, dos, or partition 1 to 8", "", "");
    }
    if (same(cls, "colour")) {
        unsigned rgb;
        if (cfg_colour(v, &rgb) < 0)
            return say(why, room, "theme, or six hexadecimal digits: red, green, blue (as 204060)", "", "");
        return 0;
    }
    if (same(cls, "tz")) {
        struct tz z;
        if (tz_parse(v, &z) != 0)
            return say(why, room, "not a POSIX time zone (as GMT0BST,M3.5.0/1,M10.5.0 or UTC0)", "", "");
        return 0;
    }
    if (!same(cls, "line") && !same(cls, "host") && !same(cls, "hostport") && !same(cls, "channel"))
        return say(why, room, "no such kind of value", "", "");
    if (!text_class(cls, v))
        return say(why, room, same(cls, "host") ? "letters, digits and hyphens only"
                          : same(cls, "hostport") ? "a name or an address, and :port"
                          : same(cls, "channel") ? "lower-case letters, digits and hyphens only"
                          : "a character that isn't printable", "", "");
    if ((same(cls, "host") || same(cls, "hostport")) && v[0] == '-')
        return say(why, room, "can't begin with a hyphen", "", "");
    if (same(cls, "hostport")) {
        const char *c = v;
        long port = 0;
        while (*c && *c != ':')
            c++;
        if (*c == ':') {                    /* (a port: 1-65535, nothing after) */
            for (c++; *c >= '0' && *c <= '9' && port <= 65535; c++)
                port = port * 10 + (*c - '0');
            if (*c || port < 1 || port > 65535)
                return say(why, room, "a port is 1-65535, after the one colon", "", "");
        }
    }
    return 0;
}

int cfg_check(const struct cfg_key *k, const char *v, char *why, int room)
{
    long n;
    int vl = len(v);
    switch (k->type) {
    case CFG_CHOICE:
        if (!one_of(k->choices, v))
            return say(why, room, "not one of ", k->choices, "");
        return 0;
    case CFG_NUMBER:
        if (k->choices && one_of(k->choices, v))
            return 0;
        if (number(v, &n) != 0 || n < k->min || n > k->max) {
            char range[48];
            long a = k->min, b = k->max;
            int i = 0, j;
            char t[16];
            for (j = 0; a || !j; a /= 10)       /* (the range written out by hand: no printf here) */
                t[j++] = (char)('0' + a % 10);
            while (j)
                range[i++] = t[--j];
            range[i++] = '-';
            for (j = 0; b || !j; b /= 10)
                t[j++] = (char)('0' + b % 10);
            while (j)
                range[i++] = t[--j];
            range[i] = 0;
            if (k->choices) {                   /* (and its words: "1-240 (or off)", "0-4194304 (or auto|none)") */
                const char *w = " (or ";
                while (*w)
                    range[i++] = *w++;
                for (w = k->choices; *w && i < (int)sizeof range - 2;)
                    range[i++] = *w++;
                range[i++] = ')';
                range[i] = 0;
            }
            return say(why, room, "a number from ", range, "");
        }
        return 0;
    case CFG_TEXT:
        if (vl > k->max)
            return say(why, room, "too long", "", "");
        if (vl < k->min)
            return say(why, room, "empty", "", "");
        return cfg_check_class(k->choices ? k->choices : "line", v, why, room);
    case CFG_MODE: {
        long w = 0, h = 0, b = 0;
        const char *p = v;
        if (same(v, "none"))
            return 0;
        while (*p >= '0' && *p <= '9')
            w = w * 10 + (*p++ - '0');
        if (*p == 'x' || *p == 'X') {
            p++;
            while (*p >= '0' && *p <= '9')
                h = h * 10 + (*p++ - '0');
            if (*p == 'x' || *p == 'X') {
                p++;
                while (*p >= '0' && *p <= '9')
                    b = b * 10 + (*p++ - '0');
            }
        }
        if (*p || w < 320 || w > 4096 || h < 200 || h > 4096 || (b != 8 && b != 16 && b != 24 && b != 32))
            return say(why, room, "none, or WIDTHxHEIGHTxBITS (320-4096, 200-4096, 8, 16, 24 or 32)", "", "");
                                                /* (24: packed, GLOS's own mode where a card has it: the ViRGE's) */
        return 0;
    }
    case CFG_PATH: {
        const char *p;
        if (vl > k->max)
            return say(why, room, "too long", "", "");
        for (p = v; *p; p++)
            if ((unsigned char)*p < 0x20 || *p == '"' || *p == '<' || *p == '>' || *p == '|' || *p == '*' || *p == '?')
                return say(why, room, "not a DOS path", "", "");
        return 0;
    }
    case CFG_BLASTER: {
        const char *p = v;
        int seen = 0;
        if (vl > k->max)
            return say(why, room, "too long", "", "");
        while (*p) {
            char c = (char)lower((unsigned char)*p);
            if (*p == ' ' || *p == '\t') {
                p++;
                continue;
            }
            if (c < 'a' || c > 'z' || !p[1] || p[1] == ' ')
                return say(why, room, "A220 I5 D1 H5: letters each with their value", "", "");
            p++;
            while (*p && *p != ' ' && *p != '\t') {
                if (!((*p >= '0' && *p <= '9') || (lower((unsigned char)*p) >= 'a' && lower((unsigned char)*p) <= 'f')))
                    return say(why, room, "A220 I5 D1 H5: letters each with their value", "", "");
                p++;
            }
            if (c == 'a')
                seen |= 1;
        }
        if (vl && !(seen & 1))
            return say(why, room, "no port (A220)", "", "");
        return 0;
    }
    case CFG_ENV: {
        const char *p;
        if (vl > k->max)
            return say(why, room, "too long", "", "");
        for (p = v; *p && *p != '='; p++)
            if (*p == ' ' || (unsigned char)*p < 0x20)
                return say(why, room, "NAME=VALUE", "", "");
        if (!*p || p == v)
            return say(why, room, "NAME=VALUE", "", "");
        return 0;
    }
    }
    return say(why, room, "unknown kind of setting", "", "");
}
