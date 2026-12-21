/* A shell's session in the kernel (shsess.h; docs/v1/shell.md, step S2a): GLOS's shell (sdk/shell) on a
 * thread of its own, its terminal two rings of bytes.
 *
 * The thread reads what is typed, a byte at a time: UTF-8 from the terminal, turned into the PC's code page,
 * which is what the shell's text is (as DOS's names and files are). With a line under way the bytes are the
 * line editor's (sdk/shell/edit.c); the line it gives is the shell's to run. What the shell and the editor
 * write goes the other way, the code page turned into UTF-8, errors in red and the prompt in bold where
 * there is a terminal.
 *
 * The shell's host here:
 *   - files: INT 21h through the DOS server (kernel/dos/dos.c), a request at a time, waited for; the server
 *     is held while the session lasts, as an SFTP session holds it (32 KB of DOS's memory);
 *   - programs: the agent's jobs (kernel/dos/agent.c), as an app's console jobs are: what one writes goes to
 *     the terminal, what is typed meanwhile is typed to it (a character with its key's scan code where the
 *     key is a common one), Ctrl+C is the program's Ctrl+C, and its end is the shell's to go on from. A program
 *     that turns out to be a GLOS app goes on beside the shell: at a terminal the prompt comes back, and what
 *     the app writes from then on (its printf: a graphical app's messages) still goes to the terminal that
 *     started it, above the line being typed; with no terminal the session follows the app to its end, and
 *     its exit code is the line's;
 *   - memory: the kernel's heap.
 *
 * Two threads touch a session: its own, and its terminal's side (the ssh thread), which only moves bytes in
 * and out of the rings, says the size, and frees it. The session's memory is freed by that side, once the
 * session's thread has said it has ended. */
#include <string.h>

#include "glos/bootinfo.h"
#include "glos/cp.h"
#include "glos/region.h"
#include "glos/api.h"
#include "glos/tz.h"
#include "app.h"
#include "agent.h"
#include "clock.h"
#include "cmdcom.h"
#include "display.h"
#include "kfile.h"
#include "../fs/fsv.h"
#include "../ndos/exe.h"
#include "dos.h"
#include "session.h"
#include "io.h"
#include "kapi.h"
#include "kcfg.h"
#include "kprintf.h"
#include "lcon.h"
#include "mixer.h"
#include "mm.h"
#include "ndm.h"
#include "sched.h"
#include "shsess.h"
#include "sshd.h"
#include "timer.h"
#include "vm.h"
#include "vdos.h"
#include "../../sdk/shell/shell.h"
#include "../fs/fatchk.h"
#include "../fs/fsv.h"
#include "vdos.h"
#include "../../sdk/shell/edit.h"

#define IN_RING  4096u                  /* powers of two */
#define OUT_RING 16384u
#define ERR_RING 4096u                  /* (with no terminal: what is written as errors, kept apart) */
#define BESIDE   4u                     /* apps beside a session whose output it still shows */
#define EXT_RING 4096u                  /* what a command of the SSH server's has written, on its way through */
#define PATH_AT  0u                     /* in the DOS server's buffer: a path, */
#define PATH2_AT 128u                   /* a second, */
#define DTA_AT   256u                   /* the find's state, */
#define DATA_AT  512u                   /* a file's bytes */
#define LPATH2_AT 256u                  /* (long names: paths of 255 bytes, the second here, and a find's record at
                                           DATA_AT: no DTA) */
#define P2(s)    ((s)->sh.lfn ? LPATH2_AT : PATH2_AT)

struct shsess {
    struct sh sh;
    struct ed ed;
    struct sh_host host;
    struct waitq wq;                    /* its thread waits here: for keys, for room to write, for its end */
    void (*kick)(void *arg);
    void *kick_arg;
    u8 in[IN_RING], out[OUT_RING], err[ERR_RING];
    volatile u32 ih, it, oh, ot, eh, et;
    volatile u32 cols, rows;
    volatile u8 closing, ended, resized;
    u8 tty, editing, quit;
    u8 local;                           /* the PC's own screen is its terminal (lcon.c): a DOS program it runs has
                                           that screen and its keyboard, as under DOS */
    u8 dos_held;                        /* it holds the DOS server (and so 32 KB of DOS's memory for its buffer) */
    char notes[4][128];                 /* what the person at the PC should know (shsess_note), yet to be shown */
    volatile u8 nnotes, redraw;
    u8 starting;                        /* (the shell's first words: a terminal's alone) */
    u8 folder;                          /* the shell has been told the folder DOS is in */
    char *line;                         /* with no terminal: the one line it is there to run */
    int code, page;
    u32 utf, utf_left;                  /* a UTF-8 character under way from the terminal */
    u32 job;                            /* the program that runs: the agent's number for it */
    u8 job_on;
    volatile u8 job_evt;                /* ... it has written, or moved on */
    u8 job_esc;                         /* a key's sequence under way, typed to it */
    u8 job_full;                        /* it has the PC's own screen: its terminal has been told */
    u8 job_wait;                        /* START /WAIT's: waited for when it becomes an app, not let go beside */
    /* (N6c) the job is a native machine's instead (a program whose profile says machine = 1, at a terminal, on a
       native boot): its output a stream, then its screen through xterm as it takes it (NDM_SEAMLESS) */
    struct ndm *mjob;
    u8 was_app;                                 /* (N6g.6b) a machine it ran had an app (INIT) */
    u8 mbuf[2048];
    u8 job_how;                         /* ... how: 'A' a piece of a line taken off and written again under the
                                           notice, 'B' a line ended first, 'P' plainly (the log's, with job_shown) */
    u32 job_shown;                      /* bytes of the program's output given to the terminal */
    void *via;                          /* a COMMAND.COM of GLOS's is this session's (cmdcom.c; S4c): it makes its
                                           DOS calls, starts its programs, and writes what it writes */
    char *cmd_env;                      /* ... and this was its environment: the shell's variables to start with */
    char *app_env;                      /* (2.29) the starting app's variables (JOB's RUN env: NAME=VALUE strings,
                                           a NUL after each and one more), set after the shell's own (the Terminal's
                                           tab secret, GLOS_TERM_KEY) */
    u32 cmd_xfer;                       /* ... its own buffer for the DOS calls, in bytes (dos.c) */
    u8 cmd_dry;                         /* ... its standard input is a file at its end: no more keys */
    u8 boot;                            /* the session that runs AUTOEXEC.BAT (S4d): at the file's end its variables
                                           become the system's environment */
    char *pre;                          /* (N6g.4) lines run first, each to its end: a machine's AUTOEXECs' CALLs */
    u8 full_start;                      /* (N6g.5 part two) the machines its lines start full-screen from their start
                                           (TERM -full: a profile's screen = full, or started from a full-screen app) */
    u8 one;                             /* (N6g.5) a terminal's session given a line (GLOS_RUN_SHELL with both, as
                                           api.h has it: TERM -close, the desktop's DOS programs): that line, then
                                           its end, its exit code the session's */
    u8 cmd_shell;                       /* ... it was started with no /C: lines are read (by DOS, through it) and
                                           run until EXIT */
    u16 cmd_std[2];                     /* a program's standard input and output put aside while files are in
                                           their place (handles; 0: not) */
    char io_in[SH_PATH], io_out[SH_PATH];       /* the next program's standard input and output (h_io): "" its own */
    u8 io_append;
    u8 want_key;                        /* the shell waits for a key (PAUSE, a batch file's question): sh_key() */
    volatile u8 stopped;                /* Ctrl+C was typed to a program: the shell is told when it asks (h_stop) */
    u8 out_cr;                          /* the last character written to the terminal was a carriage return */
    u8 out_mid;                         /* ... was neither that nor a line feed: the terminal is part way along a line */
    u8 out_text;                        /* the terminal's line has text on it (a carriage return keeps it: only a
                                           line feed ends it) */
    u8 eat_lf;                          /* the session's notice has ended a line the program ended with a carriage
                                           return alone: the line feed it sends next is that line's, not written */
    u8 mid_bad, nmid;                   /* that line so far (mid), while it is plain letters and short: the session
                                           can take it off the terminal and write it again under a notice of its
                                           own (job_turn); mid_bad: it is not to be had (a control code, too long) */
    char mid[96];
    char dir[80];                       /* the folder it starts in, where its opener said one ("": DOS's own) */
    u8 fg;                              /* the program that runs is a GLOS_INIT_TERMINAL app: the terminal is its,
                                           bytes each way as they are (shsess_term_*) */
    u8 fgin[1024];                      /* ... what was typed for it */
    volatile u32 fh, ft;
    u32 beside[BESIDE];                 /* apps it started, running beside it: what they write is still shown */
    u8 nbeside;
    char held[256];                     /* ... a line at a time: the part of one that has come so far */
    u32 nheld;
    u8 ahead[64];                       /* typed to a program that ended without reading it: typed here, then */
    u8 nahead, ahead_at;
    u8 ext[2][EXT_RING];                /* a command of the SSH server's (glos NAME) runs for the session: what
                                           it has written (the ssh thread's to fill), by stream */
    volatile u32 xh[2], xt[2];
    volatile u8 ext_on, ext_evt, ext_done;
    int ext_code;
    void *fin;                          /* (C3d) the command's < file, being given it as its input ... */
    u8 fin_buf[512];                    /* ... read so far, given up to fin_at */
    int fin_n, fin_at;
    u8 fin_state;                       /* 0 not begun, 1 being given, 2 given (or none: its end said) */
    struct dos_req q;
    u8 xfer[512];                       /* a request's paths */
    u8 lfn_known;                       /* (long names) the DOS asked whether it has them (sh.lfn the answer) */
    u32 nolfn;                          /* ... drives whose 71xxh calls it refused ("not supported", 7100h: a CD's
                                           under GLOS's DOS, as under MSCDEX with no Windows): short names there */
    u8 dta[43];
    struct shsess *next;                /* (freed by its terminal's side, its thread yet to end) */
};

static struct shsess *leaving;

/* ---- to the terminal */

/* Bytes as they are, to the terminal's side: what is written (stream 0), or with no terminal what is written
   as errors (1). The thread waits for room. */
static void cmd_out(struct shsess *s, int stream, const u8 *d, u32 n);

/* The bytes of the buffer the session's DOS calls go through: the DOS server's, or its COMMAND.COM's own. */
static u32 xfer_size(const struct shsess *s) { return s->via ? s->cmd_xfer : dos_xfer_size(); }

static void stream_bytes(struct shsess *s, int stream, const u8 *d, u32 n)
{
    u8 *ring = stream ? s->err : s->out;
    volatile u32 *head = stream ? &s->eh : &s->oh, *tail = stream ? &s->et : &s->ot;
    u32 size = stream ? ERR_RING : OUT_RING;
    if (s->via) {                               /* (a COMMAND.COM's session: through its own handles 1 and 2) */
        cmd_out(s, stream, d, n);
        return;
    }
    while (n) {
        u32 f = irq_save(), room, k, at;
        while ((room = size - (*tail - *head)) == 0 && !s->closing)
            thread_wait(waitq_named(&s->wq, "keys"), timer_ticks() + 256);
        if (s->closing) {                       /* (nobody to read it) */
            irq_restore(f);
            return;
        }
        k = n < room ? n : room;
        at = *tail % size;
        if (k > size - at)
            k = size - at;
        memcpy(ring + at, d, k);
        *tail += k;
        irq_restore(f);
        d += k, n -= k;
        s->kick(s->kick_arg);
    }
}

static void term_bytes(struct shsess *s, const u8 *d, u32 n) { stream_bytes(s, 0, d, n); }

/* Text in the PC's code page (and the sequences among it, which are ASCII), as UTF-8. lf: a line feed with no
   carriage return before it gets one (a file's own text). */
static void term_text(struct shsess *s, const char *t, int n, int lf)
{
    u8 b[256];
    u32 k = 0;
    int i;
    for (i = 0; i < n; i++) {
        u8 c = (u8)t[i];
        if (k > sizeof b - 4) {
            term_bytes(s, b, k);
            k = 0;
        }
        if (s->eat_lf) {                        /* (job_turn's notice ended the program's line for it) */
            s->eat_lf = 0;
            if (c == '\n')
                continue;
        }
        if (c == '\n')
            s->out_text = 0;
        else if (c >= 0x20 && c != 0x7F)
            s->out_text = 1;
        if (c == '\r' || c == '\n')             /* (the line under way: kept while it can be written again) */
            s->nmid = s->mid_bad = 0;
        else if (c < 0x20 || c == 0x7F || s->nmid == sizeof s->mid)
            s->mid_bad = 1;
        else if (!s->mid_bad)
            s->mid[s->nmid++] = (char)c;
        if (c < 0x80) {
            if (lf && c == '\n' && (i ? t[i - 1] != '\r' : !s->out_cr))    /* (a program's CR and LF may come
                                                   apart, a character at a time) */
                b[k++] = '\r';
            b[k++] = c;
        } else {
            u32 u = cp_char(s->page, c);
            if (u < 0x800) {
                b[k++] = (u8)(0xC0 | u >> 6);
            } else {
                b[k++] = (u8)(0xE0 | u >> 12);
                b[k++] = (u8)(0x80 | ((u >> 6) & 0x3F));
            }
            b[k++] = (u8)(0x80 | (u & 0x3F));
        }
    }
    if (n) {
        s->out_cr = t[n - 1] == '\r';
        s->out_mid = t[n - 1] != '\r' && t[n - 1] != '\n';
    }
    term_bytes(s, b, k);
}

static void ed_put(void *ctx, const char *t, int n) { term_text(ctx, t, n, 0); }

static void h_write(void *ctx, int kind, const char *t, int n)
{
    struct shsess *s = ctx;
    if (!s->tty) {                              /* no terminal: bytes as they are, errors apart; no prompt, and
                                                   none of the shell's greeting (a COMMAND.COM's session that
                                                   reads lines has the prompt, plain) */
        if ((kind != SH_PROMPT || (s->cmd_shell && !s->quit)) && !s->starting)       /* (none after EXIT) */
            stream_bytes(s, kind == SH_ERR, (const u8 *)t, (u32)n);
        return;
    }
    if (kind == SH_PROMPT) {
        char p[ED_PROMPT_MAX];
        int k = 0;
        if (s->quit)                            /* (EXIT: nothing more to ask) */
            return;
        if (n > ED_PROMPT_MAX - 8)
            t += n - (ED_PROMPT_MAX - 8), n = ED_PROMPT_MAX - 8;
        memcpy(p, "\033[1m", 4), k = 4;
        memcpy(p + k, t, (size_t)n), k += n;
        memcpy(p + k, "\033[0m", 4), k += 4;
        ed_begin(&s->ed, p, k);
        s->editing = 1;
        return;
    }
    if (s->editing) {                           /* (completion's names: below what is typed) */
        ed_away(&s->ed);
        s->editing = 0;
    }
    if (kind == SH_ERR)
        term_bytes(s, (const u8 *)"\033[31m", 5);
    term_text(s, t, n, kind == SH_TEXT);
    if (kind == SH_ERR)
        term_bytes(s, (const u8 *)"\033[0m", 4);
}

static int h_run(void *ctx, const char *command, const char *prog, const char *name, const char *cwd, const char *env,
                 int detach);

/* CLS: the terminal's screen; with no terminal the PC's own, as the DOS's CLS has always cleared it for a line
   sent to it (COMMAND.COM's, as a program). */
static int h_clear(void *ctx)
{
    struct shsess *s = ctx;
    if (s->tty) {
        term_bytes(s, (const u8 *)"\033[H\033[2J", 7);
        return 0;
    }
    if (s->via) {                               /* (a COMMAND.COM's session: that program clears it, by the BIOS) */
        u32 f;
        if (cmdcom_clear(s->via, s) != 0)
            return 1;
        f = irq_save();
        while (!cmdcom_cleared(s->via, s) && !s->closing)
            thread_block(waitq_named(&s->wq, "keys"));
        irq_restore(f);
        return 0;
    }
    return h_run(ctx, "CLS", 0, "CLS", "", "", 0) > 0 ? SH_UNDER_WAY : 1;
}

static void h_prompted(void *ctx) { (void)ctx; }

static void h_input(void *ctx, const char *line)
{
    struct shsess *s = ctx;
    if (s->tty && s->editing)
        ed_set(&s->ed, line);
}

static void h_quit(void *ctx, int code)
{
    struct shsess *s = ctx;
    s->quit = 1;
    s->code = code;
}

/* ---- files: INT 21h, through the DOS server */

static void req(struct shsess *s) { memset(&s->q, 0, sizeof s->q); }

static void call(struct shsess *s, u32 k, u16 ax, u16 bx, u16 cx, u16 dx)
{
    s->q.r[k].ax = ax, s->q.r[k].bx = bx, s->q.r[k].cx = cx, s->q.r[k].dx = dx;
    s->q.r[k].ds = s->q.r[k].es = DOS_XFER;
    if (k + 1 > s->q.n)
        s->q.n = k + 1;
}

/* A request that sends a path (and a second) to DOS. -1: too long for DOS anyway. */
static int paths(struct shsess *s, const char *a, const char *b)
{
    u32 two = P2(s), room = s->sh.lfn ? sizeof s->xfer : DTA_AT;
    req(s);
    memset(s->xfer, 0, sizeof s->xfer);
    if (strlen(a) >= two - PATH_AT || (b && strlen(b) >= room - two))
        return -1;
    strcpy((char *)s->xfer + PATH_AT, a);
    if (b)
        strcpy((char *)s->xfer + two, b);
    s->q.in = s->xfer, s->q.in_len = room, s->q.in_at = 0;    /* (8.3: not over the DTA at 256) */
    return 0;
}

/* (long names) A path's drive (its letter, or the shell's own drive). */
static int drive_of(const struct shsess *s, const char *path)
{
    int d = (path[0] | 32) - 'a';
    return path[0] && path[1] == ':' && d >= 0 && d < 26 ? d : s->sh.drive;
}

/* (long names) The path's drive takes 71xxh's calls: the DOS has them, and they weren't refused there. */
static int dl(const struct shsess *s, const char *path)
{
    return s->sh.lfn && !(s->nolfn >> drive_of(s, path) & 1);
}

/* (long names) After a 71xxh call failed: if DOS said "not supported" (7100h), the path's drive is short names'
   from now on, and 1: the caller makes the call again the short way (DJGPP's way too). */
static int refused(struct shsess *s, const char *path)
{
    if (s->q.error != 0x7100)
        return 0;
    s->nolfn |= 1u << drive_of(s, path);
    return 1;
}

/* The request made: 0, or -1 (DOS's error in s->q.error). */
/* The DOS server held while the session has calls to make. A login holds it from its start to its end, as an
   SFTP session does. The PC's own screen's session is there for good, so it holds it only while a line of its
   runs: at its prompt, and while a program it started has the PC, DOS has that memory (GLOS at rest takes 8 KB
   of conventional memory at most, PRD's P7; and a program started at the PC finds what plain DOS would give). */
static void hold(struct shsess *s)
{
    if (!s->dos_held) {
        dos_hold();
        s->dos_held = 1;
    }
}

static void let_go(struct shsess *s)
{
    if (s->dos_held) {
        s->dos_held = 0;
        dos_release();
    }
}

static int made(struct shsess *s)
{
    hold(s);
    s->q.via = s->via;                          /* (a COMMAND.COM's session: that program makes the calls, while it
                                                   is there) */
    s->q.gone = &s->closing;
    return dos_call(&s->q) != 0 || s->q.error ? -1 : 0;
}

/* ---- a COMMAND.COM of GLOS's (kernel/shell/cmdcom.c; docs/v1/shell.md, S4c): what its session does otherwise */

/* What the session writes: by DOS, to its COMMAND.COM's standard output or error, wherever those lead. */
static void cmd_out(struct shsess *s, int stream, const u8 *d, u32 n)
{
    u32 most = xfer_size(s) - DATA_AT;
    while (n) {
        u32 k = n < most ? n : most;
        req(s);
        call(s, 0, 0x4000, (u16)(1 + (stream != 0)), (u16)k, DATA_AT);
        s->q.in = d, s->q.in_len = k, s->q.in_at = DATA_AT;
        if (made(s) != 0)
            return;
        d += k, n -= k;
    }
}

/* DOS's drive and folder made the shell's: a program is started there, and they stay so when the line is done
   (COMMAND /C CD X changes the folder for whoever asked, as under DOS). */
static void cmd_folder(struct shsess *s, const char *cwd)
{
    int l = dl(s, cwd);
    if (!cwd[0] || cwd[1] != ':' || paths(s, cwd, 0) != 0)
        return;
    call(s, 0, 0x0E00, 0, 0, (u16)((cwd[0] | 32) - 'a'));
    call(s, 1, l ? 0x713B : 0x3B00, 0, 0, PATH_AT);
    if (made(s) != 0 && l && refused(s, cwd))
        cmd_folder(s, cwd);
}

/* (long names) INT 21h 716Ch for the path at PATH_AT: BX the access (0 read, 1 write), DX the action (01h open
   it, 10h make it, 11h open or make, 12h empty or make); the handle in AX */
static void lopen(struct shsess *s, u16 access, u16 action)
{
    call(s, 0, 0x716C, access, 0, action);
    s->q.r[0].si = PATH_AT;
}

/* A file in the place of the program's standard input (which 0) or output (1): the handle as it was is put
   aside (DOS's 45h) and the file's takes its number (46h). 0, or -1. */
static int cmd_std_set(struct shsess *s, int which, const char *path, int append)
{
    u16 h, kept;
    int l = dl(s, path);
    if (paths(s, path, 0) != 0)
        return -1;
    if (l) {                                    /* (716Ch: in, or out made new, or added to / made) */
        lopen(s, which == 0 ? 0 : 1, which == 0 ? 0x01 : append ? 0x11 : 0x12);
        if (made(s) != 0)
            return refused(s, path) ? cmd_std_set(s, which, path, append) : -1;
    } else if (which == 0) {
        call(s, 0, 0x3D00, 0, 0, PATH_AT);
    } else if (append) {
        call(s, 0, 0x3D01, 0, 0, PATH_AT);
    } else {
        call(s, 0, 0x3C00, 0, 0, PATH_AT);
    }
    if (!l && made(s) != 0) {
        if (which == 0 || !append || paths(s, path, 0) != 0)
            return -1;
        call(s, 0, 0x3C00, 0, 0, PATH_AT);     /* (nothing there to add to: made) */
        if (made(s) != 0)
            return -1;
    }
    h = s->q.r[0].ax;
    req(s);
    if (which && append)
        call(s, 0, 0x4202, h, 0, 0);            /* (to its end) */
    else
        call(s, 0, 0x4201, h, 0, 0);            /* (where it is: nothing changed) */
    call(s, 1, 0x4500, (u16)which, 0, 0);       /* the standard handle, put aside */
    if (made(s) != 0)
        goto close;
    kept = s->q.r[1].ax;
    req(s);
    call(s, 0, 0x4600, h, (u16)which, 0);       /* the file's handle is the standard one's number too */
    call(s, 1, 0x3E00, h, 0, 0);
    if (made(s) != 0) {
        req(s);
        call(s, 0, 0x3E00, kept, 0, 0);
        made(s);
        goto close;
    }
    s->cmd_std[which] = (u16)(kept + 1);
    return 0;
close:
    req(s);
    call(s, 0, 0x3E00, h, 0, 0);
    made(s);
    return -1;
}

static void cmd_std_back(struct shsess *s)      /* ... and the handles as they were */
{
    int which;
    for (which = 0; which < 2; which++)
        if (s->cmd_std[which]) {
            u16 kept = (u16)(s->cmd_std[which] - 1);
            req(s);
            call(s, 0, 0x4600, kept, (u16)which, 0);
            call(s, 1, 0x3E00, kept, 0, 0);
            made(s);
            s->cmd_std[which] = 0;
        }
}

/* The program is its COMMAND.COM's to start, in the shell's folder, with the shell's variables for its
   environment and the files named for its standard input and output. 1 (under way), or -1. */
/* (long names) A path as 8.3 (INT 21h 7160h, CL 1): a program's, for the agent and for EXEC, which take DOS's
   short names (and the agent's line is split at its first space). 0, or -1 (out as it was). */
static int is83_path(const char *p)       /* every part of it an 8.3 name in capitals */
{
    while (*p) {
        u32 base = 0, ext = 0, dot = 0;
        for (; *p && *p != '\\'; p++) {
            if (*p == ' ' || (*p >= 'a' && *p <= 'z') || *p == '+' || *p == ',' || *p == ';' || *p == '='
                || *p == '[' || *p == ']' || (*p == '.' && dot++))
                return 0;
            if (*p != '.')
                *(dot ? &ext : &base) += 1;
        }
        if (base > 8 || ext > 3)
            return 0;
        if (*p)
            p++;
    }
    return 1;
}

static int short_path(struct shsess *s, const char *path, char *out, u32 room)
{
    char b[128];
    sh_fmt(out, room, "%s", path);
    if (!dl(s, path))
        return -1;
    if (is83_path(path) && strlen(path) < 64)   /* (8.3 already: nothing asked) */
        return 0;
    if (paths(s, path, 0) != 0)
        return -1;
    call(s, 0, 0x7160, 0, 0x0001, 0);
    s->q.r[0].si = PATH_AT, s->q.r[0].di = DATA_AT;
    s->q.out = (u8 *)b, s->q.out_len = sizeof b, s->q.out_at = DATA_AT;
    if (made(s) != 0) {
        refused(s, path);                       /* (a CD's: 8.3 there already) */
        return -1;
    }
    b[sizeof b - 1] = 0;
    sh_fmt(out, room, "%s", b);
    return 0;
}

static int cmd_run(struct shsess *s, const char *command, const char *prog, const char *cwd)
{
    int bad = 0;
    char sp[128];
    if (!prog || strlen(command) < strlen(prog))
        return -1;
    if (s->sh.lfn && short_path(s, prog, sp, sizeof sp) == 0 && strcmp(sp, prog)) {    /* (EXEC's 80 bytes, 8.3) */
        cmd_folder(s, cwd);
        if (s->io_in[0])
            bad |= cmd_std_set(s, 0, s->io_in, 0) != 0;
        if (s->io_out[0] && !bad)
            bad |= cmd_std_set(s, 1, s->io_out, s->io_append) != 0;
        s->io_in[0] = s->io_out[0] = 0;
        if (bad || cmdcom_exec(s->via, s, sp, command + strlen(prog), s->sh.vars, s->sh.nvars) != 0) {
            cmd_std_back(s);
            return -1;
        }
        s->job_on = 1;
        return 1;
    }
    cmd_folder(s, cwd);
    if (s->io_in[0])
        bad |= cmd_std_set(s, 0, s->io_in, 0) != 0;
    if (s->io_out[0] && !bad)
        bad |= cmd_std_set(s, 1, s->io_out, s->io_append) != 0;
    s->io_in[0] = s->io_out[0] = 0;
    if (bad || cmdcom_exec(s->via, s, prog, command + strlen(prog), s->sh.vars, s->sh.nvars) != 0) {
        cmd_std_back(s);
        return -1;
    }
    s->job_on = 1;
    return 1;
}

static void cmd_job_turn(struct shsess *s)      /* its program has ended, perhaps */
{
    int code;
    if (!cmdcom_done(s->via, s, &code))
        return;
    cmd_std_back(s);
    s->job_on = 0;
    sh_ended(&s->sh, code);
}

void shsess_cmd_wake(struct shsess *s)          /* (cmdcom.c, the VM's thread: its program has ended) */
{
    u32 f = irq_save();
    s->job_evt = 1;
    thread_wake(&s->wq);
    irq_restore(f);
}

void shsess_cmd_stop(struct shsess *s)          /* ... or was killed: a batch file is not gone on with */
{
    s->stopped = 1;
}

static int is_root(const char *p) { return p[0] && p[1] == ':' && p[2] == '\\' && !p[3]; }

static int h_is_dir(void *ctx, const char *path)
{
    struct shsess *s = ctx;
    int l;
    if (is_root(path)) {                        /* a drive: its free space is asked for (FFFFh: no such drive) */
        req(s);
        call(s, 0, 0x3600, 0, 0, (u16)((path[0] | 32) - 'a' + 1));
        return made(s) == 0 && s->q.r[0].ax != 0xFFFF;
    }
    l = dl(s, path);
    if (paths(s, path, 0) != 0)
        return 0;
    call(s, 0, l ? 0x7143 : 0x4300, 0, 0, PATH_AT);    /* (7143h: BL 0, get them) */
    if (made(s) != 0)
        return l && refused(s, path) ? h_is_dir(ctx, path) : 0;
    return (s->q.r[0].cx & 0x10) != 0;
}

static void entry(struct sh_dirent *e, const u8 *dta)
{
    u32 i;
    memset(e, 0, sizeof *e);
    for (i = 0; i < 12 && dta[0x1E + i]; i++)
        e->name[i] = (char)dta[0x1E + i];
    e->dir = (dta[0x15] & 0x10) != 0;
    e->attr = dta[0x15];
    e->time = (u16)(dta[0x16] | dta[0x17] << 8);
    e->date = (u16)(dta[0x18] | dta[0x19] << 8);
    e->size = e->dir ? 0 : (u32)dta[0x1A] | (u32)dta[0x1B] << 8 | (u32)dta[0x1C] << 16 | (u32)dta[0x1D] << 24;
}

/* Find, into s->dta: the first of a path's, or the next after what s->dta holds. 0, or -1. */
static int find(struct shsess *s, const char *first)
{
    if (first) {
        if (paths(s, first, 0) != 0)
            return -1;
    } else {
        req(s);
        s->q.in = s->dta, s->q.in_len = sizeof s->dta, s->q.in_at = DTA_AT;
    }
    call(s, 0, 0x1A00, 0, 0, DTA_AT);
    if (first)
        call(s, 1, 0x4E00, 0, 0x37, PATH_AT);
    else
        call(s, 1, 0x4F00, 0, 0, 0);
    s->q.out = s->dta, s->q.out_len = sizeof s->dta, s->q.out_at = DTA_AT;
    return made(s);
}

/* (long names) An entry from a 714Eh/714Fh record (DOS's dates: SI 1): the long name, and the 8.3 one where it
   isn't that already. */
static void entry_lfn(struct sh_dirent *e, const u8 *r)
{
    u32 i;
    memset(e, 0, sizeof *e);
    for (i = 0; i < SH_NAME - 1 && r[0x2C + i]; i++)
        e->name[i] = (char)r[0x2C + i];
    for (i = 0; i < sizeof e->sname - 1 && r[0x130 + i]; i++)
        e->sname[i] = (char)r[0x130 + i];
    e->attr = r[0];
    e->dir = (r[0] & 0x10) != 0;
    e->time = (u16)(r[0x14] | r[0x15] << 8);
    e->date = (u16)(r[0x16] | r[0x17] << 8);
    e->size = e->dir ? 0 : (u32)r[0x20] | (u32)r[0x21] << 8 | (u32)r[0x22] << 16 | (u32)r[0x23] << 24;
}

/* (long names) Find: the first of a path's (714Eh, every kind but the volume's name), its search's handle in
   *h; or the next (714Fh, h). The record into rec (318 bytes). 0, or -1 (none, or no more). */
static int lfind(struct shsess *s, const char *first, u16 *h, u8 *rec)
{
    if (first) {
        if (paths(s, first, 0) != 0)
            return -1;
        call(s, 0, 0x714E, 0, 0x37, PATH_AT);
    } else {
        req(s);
        call(s, 0, 0x714F, *h, 0, 0);
    }
    s->q.r[0].si = 1;                           /* (DOS's dates and times) */
    s->q.r[0].di = DATA_AT;
    s->q.out = rec, s->q.out_len = 318, s->q.out_at = DATA_AT;
    if (made(s) != 0)
        return -1;
    if (first)
        *h = s->q.r[0].ax;
    return 0;
}

static void lfind_end(struct shsess *s, u16 h)  /* (71A1h: the search's handle given back) */
{
    req(s);
    call(s, 0, 0x71A1, h, 0, 0);
    made(s);
}

static int h_stat(void *ctx, const char *path, struct sh_dirent *e)
{
    struct shsess *s = ctx;
    if (is_root(path)) {
        memset(e, 0, sizeof *e);
        e->dir = 1;
        return h_is_dir(ctx, path) ? 0 : -1;
    }
    if (dl(s, path)) {
        u8 rec[318];
        u16 h;
        if (lfind(s, path, &h, rec) != 0)
            return refused(s, path) ? h_stat(ctx, path, e) : -1;
        lfind_end(s, h);
        entry_lfn(e, rec);
        return 0;
    }
    if (find(s, path) != 0)
        return -1;
    entry(e, s->dta);
    return 0;
}

/* A drive's volume: DOS's newer call first (INT 21h 7303h: a FAT32 volume's real size), else the old one
   (36h: 2 GB at most); its label by a search for the volume's own entry, and that entry's date and time. */
static int volume(struct shsess *s, int drive, u32 *unit, u32 *units, u32 *free_units, char label[12], u16 *date,
                  u16 *time)
{
    char root[8];
    u8 b[0x2C];
    u32 per, clusters, avail, i, k;
    sh_fmt(root, sizeof root, "%c:\\", 'A' + drive);
    memset(b, 0, sizeof b);
    paths(s, root, 0);                          /* (its buffer zeroed with the paths': DOS wants the structure's
                                                   level, its second word, 0 on entry, and answers "invalid
                                                   parameter" to anything else: MS-DOS 7.1 on bench-g400) */
    call(s, 0, 0x7303, 0, sizeof b, PATH_AT);
    s->q.r[0].di = PATH2_AT;
    s->q.out = b, s->q.out_len = sizeof b, s->q.out_at = PATH2_AT;
    (void)made(s);
    if (!s->q.error && !(s->q.r[0].flags & 1) && (b[4] | b[5] | b[6] | b[7]) && (b[8] | b[9])) {
        per = (b[4] | (u32)b[5] << 8 | (u32)b[6] << 16) * (b[8] | (u32)b[9] << 8);
        avail = b[12] | (u32)b[13] << 8 | (u32)b[14] << 16 | (u32)b[15] << 24;
        clusters = b[16] | (u32)b[17] << 8 | (u32)b[18] << 16 | (u32)b[19] << 24;
    } else {
        req(s);
        call(s, 0, 0x3600, 0, 0, (u16)(drive + 1));
        if (made(s) != 0 || s->q.r[0].ax == 0xFFFF)
            return -1;
        per = (u32)s->q.r[0].ax * s->q.r[0].cx;
        avail = s->q.r[0].bx, clusters = s->q.r[0].dx;
    }
    if (!per || !clusters)
        return -1;
    *unit = per, *units = clusters, *free_units = avail;
    label[0] = 0;
    *date = *time = 0;
    sh_fmt(root, sizeof root, "%c:\\*.*", 'A' + drive);
    if (paths(s, root, 0) == 0) {
        call(s, 0, 0x1A00, 0, 0, DTA_AT);
        call(s, 1, 0x4E00, 0, 0x08, PATH_AT);
        s->q.out = s->dta, s->q.out_len = sizeof s->dta, s->q.out_at = DTA_AT;
        if (made(s) == 0 && (s->dta[0x15] & 0x08)) {
            for (i = 0, k = 0; i < 13 && s->dta[0x1E + i] && k < 11; i++)
                if (s->dta[0x1E + i] != '.')            /* (11 characters, with a dot DOS puts after the eighth) */
                    label[k++] = (char)s->dta[0x1E + i];
            label[k] = 0;
            *time = (u16)(s->dta[0x16] | s->dta[0x17] << 8);
            *date = (u16)(s->dta[0x18] | s->dta[0x19] << 8);
        }
    }
    return 0;
}

static int h_space(void *ctx, int drive, unsigned long *total, unsigned long *left, char label[12])
{
    u32 per, clusters, avail;
    u16 date, time;
    if (volume(ctx, drive, &per, &clusters, &avail, label, &date, &time) != 0)
        return -1;
    *total = per >= 1024 ? clusters * (per >> 10) : clusters / (1024 / per);
    *left = per >= 1024 ? avail * (per >> 10) : avail / (1024 / per);
    return 0;
}

static int h_serial(void *ctx, int drive, unsigned long *serial);

/* (CK2, CHKDSK) A drive's volume read by its sectors, through DOS: INT 21h 7305h (FAT32's absolute read; GLOS's
   own DOS has it too), CK_AHEAD sectors at a time into the transfer buffer after the packet, kept for the reads
   after (the checker reads the FAT and the folders in order); one at a time where a run fails (the volume's end). */
#define CK_AHEAD 32
#define CK_DATA_AT 512

struct ck_io {
    struct shsess *s;
    int drive;
    unsigned long at;                           /* the first sector in buf, and how many */
    unsigned n;
    u8 buf[CK_AHEAD * FAT_SECTOR];
};

static int ck_fetch(struct ck_io *c, unsigned long lba, unsigned count)
{
    struct shsess *s = c->s;
    u16 seg = dos_xfer_seg();
    u8 pk[10];
    if (!seg)
        return -1;
    pk[0] = (u8)lba, pk[1] = (u8)(lba >> 8), pk[2] = (u8)(lba >> 16), pk[3] = (u8)(lba >> 24);
    pk[4] = (u8)count, pk[5] = (u8)(count >> 8);
    pk[6] = (u8)CK_DATA_AT, pk[7] = (u8)(CK_DATA_AT >> 8), pk[8] = (u8)seg, pk[9] = (u8)(seg >> 8);
    req(s);
    s->q.in = pk, s->q.in_len = sizeof pk, s->q.in_at = 0;
    call(s, 0, 0x7305, 0, 0xFFFF, (u16)(c->drive + 1));
    s->q.r[0].si = 0;
    s->q.out = c->buf, s->q.out_len = count * FAT_SECTOR, s->q.out_at = CK_DATA_AT;
    if (made(s) != 0)
        return -1;
    c->at = lba, c->n = count;
    return 0;
}

static int ck_read(void *ctx, unsigned long lba, unsigned char *buf, unsigned count)
{
    struct ck_io *c = ctx;
    while (count) {
        if (!(c->n && lba >= c->at && lba < c->at + c->n) && ck_fetch(c, lba, CK_AHEAD) != 0
            && ck_fetch(c, lba, 1) != 0)
            return -1;
        memcpy(buf, c->buf + (lba - c->at) * FAT_SECTOR, FAT_SECTOR);
        lba++, buf += FAT_SECTOR, count--;
    }
    return 0;
}

/* The checker's table, a word a cluster: the heap's, or whole pages of their own when it is past what the heap
   gives (HEAP_MAX, 4 MB: a volume of more than about a million clusters, the P3's 10 GB FAT32 with 1.2 million,
   2026-12-05, which CHKDSK then said "couldn't be read"). *big: which, for ck_table_free. */
static unsigned long *ck_table(unsigned long room, int *big)
{
    unsigned long *t = kmalloc(room);
    *big = 0;
    if (!t && (t = mm_win_alloc((u32)room)) != 0)
        *big = 1;
    return t;
}

static void ck_table_free(unsigned long *t, unsigned long room, int big)
{
    if (t && big)
        mm_win_free(t, (u32)room);
    else if (t)
        kfree(t);
}

/* (CK3) CHKDSK /F's mending, natively: on GLOS's own DOS's mount of a fixed disk's volume (vdos_machine_volume),
   under the volume's lock with no file open on it (fsv_locked_idle: any machine's files count), so there is one
   FAT cache, the volume's own, and nobody writes meanwhile. A floppy, a CD: not here. */
struct ck_fix {
    unsigned long *own;
    int files;
    sh_check_say say;
    void *sctx;
    struct fck_result fr;
};

static int ck_fix_fn(struct fsv_vol *v, void *arg)
{
    struct ck_fix *j = arg;
    int e = fck_fix(&v->fat, j->own, j->files, j->say, j->sctx, &j->fr);
    if (e == 0 && !j->fr.crossed)               /* (U7: mended and whole: marked clean, as ScanDisk marks it; a stick
                                                   taken out while written says so at its mount until then) */
        fat_mark_checked(&v->fat);
    return e;
}

static int h_mend(int drive, int mode, sh_check_say say, void *sctx, struct sh_check *r)
{
    int big = 0;
    char path[4] = { (char)('A' + drive), ':', '\\', 0 };
    struct fsv_vol *fv;
    struct ck_fix j;
    int d = -1, e;
    if (!(fv = vdos_machine_volume(path, &d)) || d != drive)
        return -1;
    if (!say)
        return 0;
    memset(&j, 0, sizeof j);
    if (!(j.own = ck_table(fck_room(&fv->fat), &big)))
        return -2;                              /* (not enough memory for its clusters) */
    j.files = mode == SH_CK_FILES, j.say = say, j.sctx = sctx;
    e = fsv_locked_idle(fv, ck_fix_fn, &j);
    ck_table_free(j.own, fck_room(&fv->fat), big);
    if (e != 0) {
        kprintf("GLOS-CHKDSK fix drive=%c refused=%d\n", 'A' + drive, e);
        return -1;
    }
    r->files = j.fr.files, r->hidden = j.fr.hidden, r->dirs = j.fr.dirs;
    r->file_units = j.fr.file_clusters, r->hidden_units = j.fr.hidden_clusters, r->dir_units = j.fr.dir_clusters;
    r->bad_units = j.fr.bad_clusters, r->free_units = j.fr.free_clusters;
    r->lost_units = j.fr.lost_clusters, r->lost_chains = j.fr.lost_chains, r->crossed = j.fr.crossed;
    r->problems = j.fr.problems, r->recovered = j.fr.recovered;
    kprintf("GLOS-CHKDSK fix drive=%c lost=%lu recovered=%lu\n", 'A' + drive, j.fr.lost_clusters, j.fr.recovered);
    return 0;
}

/* (CK2) CHKDSK's checker on the drive's volume (kernel/fs/fatchk.c), reading only; say 0: whether it can be.
   (CK3) /F's mending: natively (h_mend). */
static int h_check(void *ctx, int drive, int mode, sh_check_say say, void *sctx, struct sh_check *r)
{
    struct shsess *s = ctx;
    struct ck_io *c = kmalloc(sizeof *c);
    struct fat_vol *v = kmalloc(sizeof *v);
    unsigned long *own = 0;
    struct fck_result fr;
    int e = -1, big = 0;
    if (mode != SH_CK_CHECK) {
        kfree(c);
        kfree(v);
        return h_mend(drive, mode, say, sctx, r);
    }
    if (!c || !v)
        goto out;
    memset(c, 0, sizeof *c);
    c->s = s, c->drive = drive;
    if (drive < 0 || drive > 25 || fat_mount(v, ck_read, c, 437) != 0)
        goto out;
    if (!say) {
        e = 0;
        goto out;
    }
    if (!(own = ck_table(fck_room(v), &big))) {
        e = -2;                                 /* (not enough memory for its clusters) */
        goto out;
    }
    if (fck_check(v, own, say, sctx, &fr) == 0) {
        r->files = fr.files, r->hidden = fr.hidden, r->dirs = fr.dirs;
        r->file_units = fr.file_clusters, r->hidden_units = fr.hidden_clusters, r->dir_units = fr.dir_clusters;
        r->bad_units = fr.bad_clusters, r->free_units = fr.free_clusters;
        r->lost_units = fr.lost_clusters, r->lost_chains = fr.lost_chains, r->crossed = fr.crossed;
        r->problems = fr.problems;
        e = 0;
    }
out:
    if (own)
        ck_table_free(own, fck_room(v), big);
    if (v)
        kfree(v);
    if (c)
        kfree(c);
    return e;
}

/* (CHKDSK, C1d) A drive's volume as CHKDSK shows it. */
static int h_fsinfo(void *ctx, int drive, struct sh_fsinfo *f)
{
    u32 per, clusters, avail;
    u16 date, time;
    if (volume(ctx, drive, &per, &clusters, &avail, f->label, &date, &time) != 0)
        return -1;
    f->unit = per, f->units = clusters, f->free_units = avail;
    f->date = date, f->time = time;
    f->has_serial = h_serial(ctx, drive, &f->serial) == 0;
    return 0;
}

/* (MEM, C1d) DOS's memory control blocks, from the first (INT 21h 52h's list: the word before it) to the last,
   read in the system VM's memory, where DOS is (GLOS's own DOS keeps its tables there too, natively); upper
   memory linked into the chain for the walk (5803h) and left as it was, as MS-DOS's MEM does. An upper region
   ends at a block of DOS's own marked "SC" (memory that isn't DOS's to give: the screen's, a ROM's). n, or -1
   (the chain isn't one: not walked). */
#define MEM_BLOCKS 200

static int mcb_chain(struct shsess *s, struct sh_mem_block *b, int max)
{
    u32 seg, i;
    int n = 0, was = 1, linked = 0, region = 0, gap = 1, free;
    req(s);
    call(s, 0, 0x5200, 0, 0, 0);
    if (made(s) != 0)
        return -1;
    /* The first block's segment, the word before the List of Lists (GLOS's own DOS keeps it in conventional
       memory: FreeDOS's in the high memory area went with hosted mode's end) */
    seg = vm_rd16(vm_lin(s->q.r[0].es, (u16)(s->q.r[0].bx - 2)));
    req(s);
    call(s, 0, 0x5802, 0, 0, 0);
    if (made(s) == 0 && !(was = s->q.r[0].ax & 0xFF)) {
        req(s);
        call(s, 0, 0x5803, 1, 0, 0);
        linked = made(s) == 0;
    }
    for (i = 0; i < 4096 && seg && seg < 0xFFFF; i++) {
        u32 lin = seg << 4, mem = seg + 1, owner = vm_rd16(lin + 1), size = vm_rd16(lin + 3), k;
        u8 type = vm_rd8(lin);
        char name[9];
        if (type != 'M' && type != 'Z') {
            if (!i)
                n = -1;
            break;
        }
        for (k = 0; k < 8; k++) {               /* (the owner's name: its own block's MCB, bytes 8 to 15) */
            u32 at = owner == 8 || owner == mem ? lin : ((owner - 1) & 0xFFFF) << 4;
            u8 c = vm_rd8(at + 8 + k);
            name[k] = (char)(c >= 0x20 && c < 0x7F ? c : 0);
            if (!c)
                break;
        }
        name[k < 8 ? k : 8] = 0;
        free = !owner || mem == dos_xfer_seg();
        if (mem >= 0xA000 && owner == 8 && name[0] == 'S' && name[1] == 'C') {
            gap = 1;                            /* (not DOS's to give: between regions) */
        } else if (free && mem < 0xA000 && n > 0 && b[n - 1].type == SH_MB_FREE
                   && b[n - 1].seg + b[n - 1].bytes / 16 + 1 == mem) {
            /* Free, next to a free block: one, as DOS joins them when it next gives memory. The DOS server's transfer
               buffer counts as free: it is MEM's own calls' (allocated for them), and a program never sees it,
               GLOS's being 8 KB as MEM.EXE found it (gate 71's cache agent-p7, 2026-11-27). */
            b[n - 1].bytes += 16 + size * 16;
        } else if (n >= 0 && n < max) {
            struct sh_mem_block *x = &b[n++];
            memset(x, 0, sizeof *x);
            x->seg = mem, x->bytes = size * 16;
            if (mem >= 0xA000 && gap)
                region++, gap = 0;
            x->region = (unsigned char)(mem >= 0xA000 ? region : 0);
            if (free) {
                x->type = SH_MB_FREE;
            } else if (owner == 8) {
                sh_fmt(x->name, sizeof x->name, "SYSTEM");
                x->type = name[0] == 'S' && name[1] == 'C' ? SH_MB_SYSPROG : SH_MB_SYSDATA;
            } else {
                /* (GLOS's own, the loader's PSP, has no name in its MCB: GLOS's DOS adopted it, no EXEC made
                   it. "GLOS", as MS-DOS's MEM showed GLOS.EXE) */
                sh_fmt(x->name, sizeof x->name, "%s", !name[0] && owner == vm.loader_psp ? "GLOS" : name);
                x->type = owner == mem ? SH_MB_PROGRAM : vm_rd16((owner << 4) + 0x2C) == mem ? SH_MB_ENV : SH_MB_DATA;
            }
        }
        if (type == 'Z')
            break;
        seg += size + 1;
    }
    if (linked) {
        req(s);
        call(s, 0, 0x5803, 0, 0, 0);
        (void)made(s);
    }
    return n;
}

static int h_mem_blocks(void *ctx, struct sh_mem_block **out)
{
    struct sh_mem_block *b = kmalloc(MEM_BLOCKS * sizeof *b);
    int n;
    if (!b)
        return -1;
    if ((n = mcb_chain(ctx, b, MEM_BLOCKS)) < 0) {
        kfree(b);
        return -1;
    }
    *out = b;
    return n;
}

static int h_mem(void *ctx, struct sh_mem *m)
{
    struct shsess *s = ctx;
    struct sh_mem_block *b;
    u32 used, left, i;
    int n = h_mem_blocks(ctx, &b);
    if (n < 0)
        return -1;
    memset(m, 0, sizeof *m);
    m->conv_total = 655360;
    for (i = 0; i < (u32)n; i++) {
        unsigned long *total = b[i].region ? &m->umb_total : 0, *fr = b[i].region ? &m->umb_free : &m->conv_free;
        unsigned long *big = b[i].region ? &m->largest_umb : &m->largest;
        if (total)
            *total += b[i].bytes;
        if (b[i].type == SH_MB_FREE) {
            *fr += b[i].bytes;
            if (b[i].bytes > *big)
                *big = b[i].bytes;
        }
    }
    kfree(b);
    xms_figures(&used, &left);
    m->xms_total = (unsigned long)(used + left) * 1024, m->xms_free = (unsigned long)left * 1024;
    ems_vm_figures(&used, &left);
    m->ems_total = (unsigned long)used * 16384, m->ems_free = (unsigned long)left * 16384;
    req(s);                                     /* (DOS in the high memory area: 3306h's DH, bit 4) */
    call(s, 0, 0x3306, 0, 0, 0);
    m->hma = made(s) == 0 && (s->q.r[0].dx & 0x1000) != 0;
    return 0;
}

static int name_cmp(const char *a, const char *b)       /* (long names: their case aside, as Windows' order) */
{
    for (; *a && ((*a | 32) == (*b | 32) || (*a == *b)); a++, b++)
        ;
    return (u8)(*a >= 'A' && *a <= 'Z' ? *a | 32 : *a) - (u8)(*b >= 'A' && *b <= 'Z' ? *b | 32 : *b);
}

static int lfn_sort;                            /* (the session's sh.lfn, for before()) */

static int before(const struct sh_dirent *a, const struct sh_dirent *b)
{
    return a->dir != b->dir ? a->dir > b->dir : (lfn_sort ? name_cmp(a->name, b->name) : strcmp(a->name, b->name)) < 0;
}

/* (long names) h_dir_read's search by 714Eh/714Fh, its handle given back at the end */
static int lfn_dir_read(struct shsess *s, const char *pat, struct sh_dirent *e, u32 room, struct sh_dirent **out)
{
    struct sh_dirent one;
    u8 rec[318];
    u16 h = 0;
    u32 n = 0, i, j;
    int r, opened = 0;
    lfn_sort = 1;
    if ((r = lfind(s, pat, &h, rec)) != 0 && refused(s, pat))
        return -2;
    for (; r == 0; r = lfind(s, 0, &h, rec)) {
        opened = 1;
        if ((rec[0] & 0x08) || !strcmp((const char *)rec + 0x2C, ".") || !strcmp((const char *)rec + 0x2C, ".."))
            continue;                           /* (the volume's name; the folder itself and the one above) */
        if (n == room) {
            struct sh_dirent *more = kmalloc(room * 2 * sizeof *e);
            if (!more)
                break;
            memcpy(more, e, n * sizeof *e);
            kfree(e);
            e = more, room *= 2;
        }
        entry_lfn(&one, rec);
        for (i = n; i && before(&one, &e[i - 1]); i--)  /* folders first, then by name */
            ;
        for (j = n; j > i; j--)
            e[j] = e[j - 1];
        e[i] = one;
        n++;
    }
    if (opened)
        lfind_end(s, h);
    *out = e;
    return (int)n;
}

static int h_dir_read(void *ctx, const char *dir, struct sh_dirent **out)
{
    struct shsess *s = ctx;
    struct sh_dirent *e, one;
    char pat[SH_PATH + 8];
    u32 n = 0, room = 64, i, j;
    int r;
    *out = 0;
    if (!h_is_dir(ctx, dir))
        return -1;
    sh_fmt(pat, sizeof pat, dir[strlen(dir) - 1] == '\\' ? "%s*.*" : "%s\\*.*", dir);
    if (!(e = kmalloc(room * sizeof *e)))
        return -1;
    if (dl(s, dir) && (r = lfn_dir_read(s, pat, e, room, out)) != -2)
        return r;                               /* (-2: refused there, a CD's: the short way below) */
    lfn_sort = 0;
    for (r = find(s, pat); r == 0; r = find(s, 0)) {
        if ((s->dta[0x15] & 0x08) || !strcmp((const char *)s->dta + 0x1E, ".")
            || !strcmp((const char *)s->dta + 0x1E, ".."))
            continue;                           /* (the volume's name; the folder itself and the one above) */
        if (n == room) {
            struct sh_dirent *more = kmalloc(room * 2 * sizeof *e);
            if (!more)
                break;
            memcpy(more, e, n * sizeof *e);
            kfree(e);
            e = more, room *= 2;
        }
        entry(&one, s->dta);
        for (i = n; i && before(&one, &e[i - 1]); i--)  /* folders first, then by name */
            ;
        for (j = n; j > i; j--)
            e[j] = e[j - 1];
        e[i] = one;
        n++;
    }
    *out = e;
    return (int)n;
}

static void h_dir_free(void *ctx, struct sh_dirent *e)
{
    (void)ctx;
    if (e)
        kfree(e);
}

/* A file is DOS's handle, and one more (0 is no file). */
static void *h_open(void *ctx, const char *path, int mode)
{
    struct shsess *s = ctx;
    u16 h;
    if (paths(s, path, 0) != 0)
        return 0;
    if (dl(s, path)) {                          /* (716Ch: read it; empty it or make it; add to it or make it) */
        lopen(s, mode == 'r' ? 0 : 1, mode == 'r' ? 0x01 : mode == 'w' ? 0x12 : 0x11);
        if (made(s) != 0)
            return refused(s, path) ? h_open(ctx, path, mode) : 0;
        h = s->q.r[0].ax;
        if (mode == 'a') {
            req(s);
            call(s, 0, 0x4202, h, 0, 0);
            if (made(s) != 0) {
                req(s);
                call(s, 0, 0x3E00, h, 0, 0);
                made(s);
                return 0;
            }
        }
        return (void *)(u32)(h + 1u);
    }
    if (mode == 'a') {                          /* there already: opened to write, its end sought */
        call(s, 0, 0x3D02, 0, 0, PATH_AT);
        if (made(s) == 0) {
            h = s->q.r[0].ax;
            req(s);
            call(s, 0, 0x4202, h, 0, 0);
            if (made(s) == 0)
                return (void *)(u32)(h + 1u);
            req(s);
            call(s, 0, 0x3E00, h, 0, 0);
            made(s);
            return 0;
        }
        if (paths(s, path, 0) != 0)
            return 0;
        mode = 'w';
    }
    if (mode == 'w')
        call(s, 0, 0x3C00, 0, 0, PATH_AT);
    else
        call(s, 0, 0x3D00, 0, 0, PATH_AT);
    return made(s) == 0 ? (void *)(u32)(s->q.r[0].ax + 1u) : 0;
}

/* (S4b) The program h_run() starts next has these files for its standard input and output. */
static void h_io(void *ctx, const char *in, const char *out, int append)
{
    struct shsess *s = ctx;
    sh_fmt(s->io_in, sizeof s->io_in, "%s", in ? in : "");
    sh_fmt(s->io_out, sizeof s->io_out, "%s", out ? out : "");
    s->io_append = (u8)(append != 0);
}

/* (S4, batch files) A file opened to read: the next read is from pos. */
static int h_seek(void *ctx, void *f, unsigned long pos)
{
    struct shsess *s = ctx;
    req(s);
    call(s, 0, 0x4200, (u16)((u32)f - 1), (u16)(pos >> 16), (u16)pos);
    return made(s) == 0 ? 0 : -1;
}

/* The shell waits for a key: at a terminal, the next one typed (the session's loop gives it to sh_key()); with
   none there is nobody to press one. */
static int h_key(void *ctx)
{
    struct shsess *s = ctx;
    if ((!s->tty && !s->via) || s->cmd_dry)
        return 0;
    s->want_key = 1;                            /* (a COMMAND.COM's session: read by DOS, in its loop) */
    return SH_UNDER_WAY;
}

/* Ctrl+C has come since the shell last asked: typed to a program (job_key), or waiting among what is typed
   while a batch file runs lines of the shell's own. */
static int h_stop(void *ctx)
{
    struct shsess *s = ctx;
    u32 f = irq_save();
    int yes = s->stopped;
    s->stopped = 0;
    if (!yes && s->ih != s->it && s->in[s->ih % IN_RING] == 3) {
        s->ih++;
        yes = 1;
    }
    irq_restore(f);
    return yes;
}

static int h_read(void *ctx, void *f, void *buf, int n)
{
    struct shsess *s = ctx;
    u32 most = xfer_size(s) - DATA_AT;
    if (n <= 0)
        return 0;
    if ((u32)n > most)
        n = (int)most;
    req(s);
    call(s, 0, 0x3F00, (u16)((u32)f - 1), (u16)n, DATA_AT);
    s->q.out = buf, s->q.out_len = (u32)n, s->q.out_at = DATA_AT;
    return made(s) == 0 ? s->q.r[0].ax : 0;
}

static int h_put(void *ctx, void *f, const void *buf, int n)
{
    struct shsess *s = ctx;
    const u8 *p = buf;
    u32 most = xfer_size(s) - DATA_AT;
    while (n > 0) {
        u32 k = (u32)n < most ? (u32)n : most;
        req(s);
        call(s, 0, 0x4000, (u16)((u32)f - 1), (u16)k, DATA_AT);
        s->q.in = p, s->q.in_len = k, s->q.in_at = DATA_AT;
        if (made(s) != 0 || s->q.r[0].ax != k)
            return -1;                          /* (a full disk writes less) */
        p += k, n -= (int)k;
    }
    return 0;
}

static int h_close(void *ctx, void *f)
{
    struct shsess *s = ctx;
    req(s);
    call(s, 0, 0x3E00, (u16)((u32)f - 1), 0, 0);
    return made(s);
}

static int one_path(struct shsess *s, u16 ax, const char *path)
{
    if (paths(s, path, 0) != 0)
        return -1;
    call(s, 0, ax, 0, 0, PATH_AT);
    return made(s);
}

/* (long names: 7139h, 713Ah, 7141h with SI 0, the one file named; the short way where refused) */
static int one_call(struct shsess *s, u16 fn, const char *path)
{
    int l = dl(s, path), r = one_path(s, l ? (u16)(0x7100 | fn) : (u16)(fn << 8), path);
    if (r != 0 && l && refused(s, path))
        r = one_path(s, (u16)(fn << 8), path);
    return r;
}

static int h_mkdir(void *ctx, const char *path) { return one_call(ctx, 0x39, path); }
static int h_rmdir(void *ctx, const char *path) { return one_call(ctx, 0x3A, path); }
static int h_unlink(void *ctx, const char *path) { return one_call(ctx, 0x41, path); }

static int h_setattr(void *ctx, const char *path, unsigned attr)    /* (INT 21h 4301h: CX the attributes) */
{
    struct shsess *s = ctx;
    int l = dl(s, path);
    if (paths(s, path, 0) != 0)
        return -1;
    call(s, 0, l ? 0x7143 : 0x4301, l ? 1 : 0, (u16)(attr & 0x27), PATH_AT);   /* (7143h: BL 1) */
    if (made(s) != 0)
        return l && refused(s, path) ? h_setattr(ctx, path, attr) : -1;
    return 0;
}

/* (C1c, LABEL and TREE) A drive's volume serial number: INT 21h 6900h, DS:DX a buffer whose first word, the info
   level, is 0 (the paths' buffer, zeroed); the serial is its dword at 2. */
static int h_serial(void *ctx, int drive, unsigned long *serial)
{
    struct shsess *s = ctx;
    u8 b[0x19];
    if (paths(s, "", 0) != 0)
        return -1;
    call(s, 0, 0x6900, (u16)(drive + 1), 0, PATH2_AT);
    s->q.out = b, s->q.out_len = sizeof b, s->q.out_at = PATH2_AT;
    if (made(s) != 0)
        return -1;
    *serial = b[2] | (u32)b[3] << 8 | (u32)b[4] << 16 | (u32)b[5] << 24;
    return 0;
}

/* (C1c, LABEL) A drive's label set, as MS-DOS 7.1's LABEL.EXE sets it, by DOS: the old one deleted (13h with an
   extended FCB, attribute 08h, the name "???????????"), then the new one made (16h, the name blank-padded, then 10h
   to close it); "" deletes alone. FCB calls answer in AL (FFh: failed), not CF, so all of them run, and the answer
   is the last one that matters: 16h's (a new label), 13h's (none). The extended FCBs at PATH_AT and PATH2_AT
   (44 bytes each): FFh, five reserved, the attribute, the drive (1: A:), the name. GLOS's own DOS makes and deletes
   the boot sector's copy with the root's entry, as MS-DOS 7.1 does (ROSS's fsv_setlabel under 16h and 13h; DOSDIFF
   5's L lines). The shell has checked the label (LABEL's rules) and made it capitals. */
static int h_setlabel(void *ctx, int drive, const char *label)
{
    struct shsess *s = ctx;
    u32 i;
    u8 *f;
    if (drive < 0 || drive > 25 || paths(s, "", 0) != 0)
        return -1;
    for (i = 0; i < 2; i++) {
        f = s->xfer + (i ? PATH2_AT : PATH_AT);
        f[0] = 0xFF, f[6] = 0x08, f[7] = (u8)(drive + 1);
        memset(f + 8, i ? ' ' : '?', 11);
    }
    for (i = 0; label[i] && i < 11; i++)
        s->xfer[PATH2_AT + 8 + i] = (u8)label[i];
    call(s, 0, 0x1300, 0, 0, PATH_AT);
    if (label[0]) {
        call(s, 1, 0x1600, 0, 0, PATH2_AT);
        call(s, 2, 0x1000, 0, 0, PATH2_AT);
    }
    if (made(s) != 0)
        return -1;
    return (s->q.r[label[0] ? 1 : 0].ax & 0xFF) == 0 ? 0 : -1;
}

/* (C2) GLOS's own programs that take a DOS name, as the built-ins take theirs: EDIT is GLOS's editor
   (docs/v1/edit.md) wherever the DOS keeps its own (FreeDOS's EDIT.EXE, MS-DOS's EDIT.COM, on PATH); that one is
   still run by its path. EDIT.EXE in GLOS's folder. */
static int same_word(const char *a, const char *b);

static int h_own_program(void *ctx, const char *name, char *found, unsigned room)
{
    static const char *const own[] = { "EDIT", 0 };
    char home[SH_PATH];
    struct sh_dirent e;
    u32 i;
    for (i = 0; own[i] && !same_word(name, own[i]); i++)
        ;
    if (!own[i])
        return -1;
    vm_glos_home(home, sizeof home);
    sh_fmt(found, room, "%s%s%s.EXE", home, home[0] && home[strlen(home) - 1] != '\\' ? "\\" : "", own[i]);
    return h_stat(ctx, found, &e) == 0 && !e.dir ? 0 : -1;
}

/* (MODE CON) The terminal's size; -1 with none (a line run for SSH alone). */
static int h_term_size(void *ctx, int *cols, int *lines)
{
    struct shsess *s = ctx;
    if (!s->tty)
        return -1;
    *cols = (int)s->cols, *lines = (int)s->rows;
    return 0;
}

/* (KEYB, MODE CON RATE= DELAY=) A setting of GLOS.CFG's: read (as it applies now: [region] codepage "dos" is the
   session's page), or set at once and saved, as CONFIG SET does. */
static int h_setting(void *ctx, const char *section, const char *key, const char *value, char *out, unsigned room)
{
    struct shsess *s = ctx;
    if (value)
        return kcfg_set(section, key, value, out, room) < 0 ? -1 : 0;
    if (kcfg_get_file(section, key, out, room) < 0) {     /* (the file's: F8's set-aside values aren't saved) */
        sh_fmt(out, room, "no such setting: [%s] %s", section, key);
        return -1;
    }
    if (!strcmp(section, "region") && !strcmp(key, "codepage") && (out[0] < '0' || out[0] > '9'))
        sh_fmt(out, room, "%u", (unsigned)s->page);
    return 0;
}

static int h_rename(void *ctx, const char *from, const char *to)
{
    struct shsess *s = ctx;
    int l = dl(s, from);
    if (paths(s, from, to) != 0)
        return -1;
    call(s, 0, l ? 0x7156 : 0x5600, 0, 0, PATH_AT);
    s->q.r[0].di = (u16)P2(s);
    if (made(s) != 0)
        return l && refused(s, from) ? h_rename(ctx, from, to) : -1;
    return 0;
}

/* ---- programs: the agent's jobs */

static void folder(struct shsess *s);

static void job_notify(void *owner)             /* (the agent's: any thread, interrupts on or off) */
{
    struct shsess *s = owner;
    u32 f = irq_save();
    s->job_evt = 1;
    thread_wake(&s->wq);
    irq_restore(f);
}

static void mjob_kick(void *ctx) { job_notify(ctx); }     /* (a machine's job: N6c) */
static void mjob_term(struct shsess *s, void *m);

/* (S5) shsess.h: for DISK, which a COMMAND.COM's session asked the server for. */
void *shsess_dos_via(struct shsess *s, u32 *xfer, const volatile u8 **gone)
{
    *xfer = s->via ? s->cmd_xfer : dos_xfer_size();
    *gone = &s->closing;
    return s->via;
}

int shsess_cmd_env(struct shsess *s, const char *name, char *out, u32 room)
{
    const char *e;
    u32 n = (u32)strlen(name);

    for (e = s->cmd_env; e && *e; e += strlen(e) + 1)
        if (!strncmp(e, name, n) && e[n] == '=' && strlen(e + n + 1) < room) {
            strcpy(out, e + n + 1);
            return 1;
        }
    return 0;
}

/* (N6e) The machine the session runs (ndm_id), 0 if none: JOB's FRAME gives its picture only to this session's app.
   The test and the read with interrupts off: the session's own thread frees s->mjob at the machine's end (ROSS's
   review: a caller not in a trap path would otherwise read the freed struct). */
u32 shsess_machine_id(struct shsess *s)
{
    u32 f, id;
    if (!s)
        return 0;
    f = irq_save();
    id = s->mjob ? ndm_id(s->mjob) : 0;
    irq_restore(f);
    return id;
}

/* (N6g.5) What an EXE is by the mark in its .data (exe.c's dos_exe_glos_kind): 1 a GLOS app, 2 a program that may
   have a desktop window (DOS-GL's GLWIN), 0 neither (or not read: a .COM, a file not on a fixed drive). Read
   natively, its headers and .data alone. */
static long kind_rd(void *ctx, unsigned long off, void *buf, unsigned long n)
{
    struct fsv_file *f = ctx;
    return fsv_seek(f, off) != 0 ? -1 : fsv_read(f, buf, n);
}

/* (2026-12-14) The program's file is there. */
static int prog_there(const char *prog)
{
    const char *rest;
    struct fsv_vol *v = kfile_volume(prog, &rest);
    struct fsv_file *f;
    int there = 0;

    if (!v || !(f = kmalloc(sizeof *f)))
        return 0;
    if (fsv_open(v, rest, FSV_READ, FSV_DENY_NONE, f) == 0) {
        there = 1;
        fsv_close(f);
    }
    kfree(f);
    return there;
}

static int exe_kind(const char *prog)
{
    const char *rest;
    struct fsv_vol *v = kfile_volume(prog, &rest);
    struct fsv_file *f;
    unsigned char *buf;
    int k = 0;

    if (!v || !(f = kmalloc(sizeof *f)))
        return 0;
    if (!(buf = kmalloc(DOS_EXE_KIND_BUF))) {
        kfree(f);
        return 0;
    }
    if (fsv_open(v, rest, FSV_READ, FSV_DENY_NONE, f) == 0) {
        k = dos_exe_glos_kind(kind_rd, f, buf, DOS_EXE_KIND_BUF);
        fsv_close(f);
    }
    kfree(buf);
    kfree(f);
    return k < 0 ? 0 : k;
}

/* (N6g.5, the owner's choice of 2026-12-08: "Default on, checked first"; windowed DOS-GL: "Window on desktop, else
   machine") Whether a program runs in a machine of its own, natively. Its profile's `machine` says, 1 or 0 (the
   way back), where it is set. Else [dos] machines (on by default: every DOS program in a machine), but for what
   a machine can't be for yet: a profile's direct = 1 (the system VM's direct mode), a GLOS app (its mark: GLOS's
   API is the system VM's until N6g.6), and a program that may have a desktop window while the desktop is up
   (DOS-GL's GLWIN window, the system VM's). A name with no folder (as typed, not found yet) is answered by its
   profile and the setting alone. */
/* (N6g.6b's last step) [dos] apps_in_machines: off by default (the owner turns it on). On, a GLOS app (kind 1) is a
   program like the rest for machine_wanted: in a machine of its own, its API there (N6g.6). An app that links
   DOS-GL (kind 3) and DOS-GL's programs (2) stay the system VM's either way: the card's engine is its. */
static int apps_in_machines(void)
{
    char v[8] = "";

    return kcfg_get("dos", "apps_in_machines", v, sizeof v) >= 0 && !strcmp(v, "on");
}

static int kind_system_vm(int k) { return k == 2 || k == 3 || (k == 1 && !apps_in_machines()); }

static int machine_wanted(const char *prog)
{
    const char *b = strrchr(prog, '\\'), *name = b ? b + 1 : prog;
    char v[8];
    int k;

    if (kcfg_profile_key(name, "machine", v, sizeof v) == 1 && (v[0] == '1' || v[0] == '0'))
        return v[0] == '1';                     /* (auto: as below) */
    if (kcfg_profile_key(name, "direct", v, sizeof v) > 0 && session_direct_value(name, v))
        return 0;                               /* (direct mode is the system VM's: the user's 1, or GLOS's own learned
                                                   or library, which soft FM's music gives up: session.c) */
    if (kcfg_get("dos", "machines", v, sizeof v) >= 0 && !strcmp(v, "off"))
        return 0;
    if (!b)
        return 1;
    k = exe_kind(prog);
    return !kind_system_vm(k);                  /* (a GLOS app but with apps_in_machines on; a DOS-GL program, desktop
                                                   or not, and an app that links DOS-GL: the owner's of 2026-12-09, as
                                                   DOS-GL's cache and AGP requests are the GLOS API's, the system VM's
                                                   until N6g.6c: in a machine its rings ran cached and AGP off, FW1
                                                   -18.7%, GLQuake -3.4% on bench A's G400) */
}

/* (N6g.5) The environment a machine the shell starts is given: the session's whole one (the system VM's program had
   it from its parent: PATH, PROMPT, COMSPEC, AUTOEXEC.BAT's variables), not only what this shell has changed. A
   block of NAME=VALUE strings, a NUL after the last; kmalloc'd (kfree it), 0 without memory (then the changed
   ones alone, as before). */
static char *whole_env(struct shsess *s)
{
    u32 n = 1, e = 0;
    int i;
    char *b;

    for (i = 0; i < s->sh.nvars; i++)
        n += (u32)strlen(s->sh.vars[i]) + 1;
    if (n > 1200 || !(b = kmalloc(n)))
        return 0;
    for (i = 0; i < s->sh.nvars; i++) {
        u32 k = (u32)strlen(s->sh.vars[i]) + 1;
        memcpy(b + e, s->sh.vars[i], k);
        e += k;
    }
    b[e] = 0;
    return b;
}

/* ... and GLOS's COMMAND.COM run /C line in a machine of its own (part one's: the line's programs its children
   there, its redirection and pipes that machine's DOS's), with no terminal a stream, at one seamless; the line's
   exit code its. 1 started; 0 not (the tail doesn't fit DOS's 127 bytes, or the folder a machine's CDS): the
   system VM's then, as before. */
static int cmd_machine(struct shsess *s, const char *line, const char *cwd, const char *env, const char *profile)
{
    char tail[128], dir[SH_PATH], sd[SH_PATH];
    struct ndm *m;
    int e;

    if (strlen(line) + 4 >= sizeof tail)
        return 0;
    sh_fmt(tail, sizeof tail, " /C %s", line);
    if (cwd[0] && cwd[1] == ':')
        sh_fmt(dir, sizeof dir, "%s", cwd);
    else
        sh_fmt(dir, sizeof dir, "%c:%s%s", 'A' + s->sh.drive, cwd[0] == '\\' ? "" : "\\", cwd);
    if (s->sh.lfn && short_path(s, dir, sd, sizeof sd) == 0)
        sh_fmt(dir, sizeof dir, "%s", sd);
    if (strlen(dir) >= 64)
        return 0;
    {
        char *all = whole_env(s);
        m = ndm_start_dos(cmdcom_path(), "COMMAND.COM", profile, tail, mjob_kick, s,
                          s->tty ? NDM_SEAMLESS : NDM_SPLIT, dir, all ? all : env, &e);
        if (all)
            kfree(all);
    }
    if (!m) {
        kprintf("GLOS-SHELL machine refused prog=COMMAND.COM dos-error=%02x (the system VM's instead)\n", e);
        return 0;
    }
    ndm_job(m, agent_new_seq(), line);          /* (N6g.5: a job number, glos ps and glos kill N) */
    if (s->full_start)
        ndm_full(ndm_id(m), 1);                 /* (N6g.5 part two: on the PC's card from its start) */
    mjob_term(s, m);
    s->mjob = m;
    s->job_on = 1;
    s->job_esc = s->job_full = 0;
    return 1;
}

/* (N6g.5) A line run whole (with no terminal, the agent's way: as typed) in a machine, GLOS's COMMAND.COM /C there?
   As its first program's profile and kind say, its redirection and pipe or not (not DOS's own command nor a batch
   file): a GLOS app's line stays the system VM's, as typed to the agent (RUNTEST run ... > FILE: the console
   suite's watch). Else COMMAND.COM's profile and [dos] machines. */
/* (2026-12-10) A batch file one of whose lines starts a GLOS app or a DOS-GL program (its EXE's mark): its line the
   system VM's whole, as those programs' own lines are (the owner's "DOS-GL in system VM", 2026-12-09). DOS-GL's bench
   runner runs its programs from a RUN.BAT, which went into a COMMAND.COM machine with them inside: no write-combining,
   no AGP, a machine's clock (PilotIslands' PILOTIS on bench A, 2026-12-10: wc=-2 agp=0x). Each line's first word,
   after an @, beside the batch file first (C:\TEST\X.EXE, as the runner ships them), then in the folder the batch's
   own CD lines have gone to (CD \TEST, then FWHEEL.EXE: DOS-GL's t42pro runs, 2026-12-16), else where the shell finds
   it (DOS's own commands none); its first 4 KB, 64 lines. 1 if one is, else 0. (N6g.6b) Kinds as machine_wanted's:
   an app's (1) keeps the batch in a machine with [dos] apps_in_machines on, an app linking DOS-GL's (3) never. */
/* A batch line's CD (CD PATH, CHDIR PATH, CD\PATH): the folder it goes to, from cd (cl long: none yet 0) and the
   batch file's own drive, into cd as "X:\PATH\"; its new length, or cl as it was (not a CD, or a path not followed:
   another drive's relative one, a variable's) */
static u32 batch_cd(const char *bat, const char *l, u32 n, char *cd, u32 cl)
{
    char a[SH_PATH];
    u32 i = 0, k = 0, m;

    while (i < n && (l[i] == ' ' || l[i] == '\t' || l[i] == '@'))
        i++;
    if (i + 2 <= n && (l[i] | 0x20) == 'c' && (l[i + 1] | 0x20) == 'd')
        i += 2;
    else if (i + 5 <= n && (l[i] | 0x20) == 'c' && (l[i + 1] | 0x20) == 'h' && (l[i + 2] | 0x20) == 'd'
             && (l[i + 3] | 0x20) == 'i' && (l[i + 4] | 0x20) == 'r')
        i += 5;
    else
        return cl;
    if (i < n && l[i] != ' ' && l[i] != '\t' && l[i] != '\\' && l[i] != '.')
        return cl;                              /* (CDROM.EXE, a word that only starts so) */
    while (i < n && (l[i] == ' ' || l[i] == '\t'))
        i++;
    while (i < n && k < sizeof a - 2 && l[i] != ' ' && l[i] != '\t' && l[i] != '\r' && l[i] != '\n')
        a[k++] = l[i++];
    a[k] = 0;
    if (!k || strchr(a, '%') || !strcmp(a, ".") || bat[1] != ':')
        return cl;
    if (a[1] == ':' && a[2] == '\\')          /* (X:\PATH) */
        m = (u32)sh_fmt(cd, SH_PATH, "%s", a);
    else if (a[1] == ':')                       /* (another drive's own folder: not known here) */
        return cl;
    else if (a[0] == '\\')                    /* (\PATH: the batch's own drive) */
        m = (u32)sh_fmt(cd, SH_PATH, "%c:%s", bat[0], a);
    else if (cl && cl + k + 2 < SH_PATH && !strstr(a, ".."))
        m = (u32)sh_fmt(cd + cl, SH_PATH - cl, "%s", a) + cl;    /* (relative to where the last CD went) */
    else
        return cl;
    if (m + 2 >= SH_PATH)
        return 0;
    if (cd[m - 1] != '\\')
        cd[m++] = '\\', cd[m] = 0;
    return m;
}

static int batch_runs_glos(struct shsess *s, const char *bat)
{
    const char *rest, *b = strrchr(bat, '\\');
    struct fsv_vol *v = kfile_volume(bat, &rest);
    struct fsv_file *f;
    char *t, *w, *p;
    long n = -1;
    u32 i = 0, j, lines, dl = b ? (u32)(b - bat) + 1 : 0, cl = 0;
    int k = 0, sys = 0;
    char *cd;                                   /* (the folder the batch's CD lines went to, "X:\PATH\"; cl its length) */

    if (!v || !(f = kmalloc(sizeof *f)))
        return 0;
    if (!(t = kmalloc(4097 + 3 * SH_PATH))) {
        kfree(f);
        return 0;
    }
    w = t + 4097, p = w + SH_PATH, cd = p + SH_PATH;
    if (fsv_open(v, rest, FSV_READ, FSV_DENY_NONE, f) == 0) {
        n = fsv_read(f, t, 4096);
        fsv_close(f);
    }
    for (lines = 0; n > 0 && i < (u32)n && lines < 64 && !sys; lines++) {  /* (till a system VM's kind) */
        u32 e = i;

        k = 0;
        while (e < (u32)n && t[e] != '\n' && t[e] != '\r')
            e++;
        while (i < e && (t[i] == ' ' || t[i] == '\t' || t[i] == '@'))
            i++;
        for (j = 0; i + j < e && j < SH_PATH - 5 && !strchr(" \t/<>|=,;", t[i + j]); j++)
            w[j] = t[i + j];
        w[j] = 0;
        cl = batch_cd(bat, t + i, e - i, cd, cl);
        if (j && w[0] != ':' && !strchr(w, '%')) {
            if (!strchr(w, '\\') && !strchr(w, ':') && dl && dl + j + 5 < SH_PATH) {   /* (beside the batch file) */
                memcpy(p, bat, dl);
                memcpy(p + dl, w, j + 1);
                if (!strchr(w, '.'))
                    memcpy(p + dl + j, ".EXE", 5);
                k = exe_kind(p);
            }
            if (!k && !strchr(w, '\\') && !strchr(w, ':') && cl && cl + j + 5 < SH_PATH) {   /* (where its CD went) */
                memcpy(p, cd, cl);
                memcpy(p + cl, w, j + 1);
                if (!strchr(w, '.'))
                    memcpy(p + cl + j, ".EXE", 5);
                k = exe_kind(p);
            }
            if (!k && sh_line_program(&s->sh, w, p, SH_PATH) == 0)
                k = exe_kind(p);
            sys = kind_system_vm(k);
        }
        i = e;
        while (i < (u32)n && (t[i] == '\n' || t[i] == '\r'))
            i++;
    }
    kfree(t);
    kfree(f);
    return sys;
}

static int line_machine(struct shsess *s, const char *command, const char *name)
{
    char found[SH_PATH];
    size_t n;

    (void)command;
    if (sh_line_program(&s->sh, name, found, sizeof found) != 0)
        return machine_wanted("COMMAND.COM");
    if (!((n = strlen(found)) > 4 && found[n - 4] == '.' && (found[n - 3] | 0x20) == 'b'
          && (found[n - 2] | 0x20) == 'a' && (found[n - 1] | 0x20) == 't'))
        return machine_wanted(found);
    {                                           /* (a batch file: its own profile's machine first, then COMMAND.COM's
                                                   way; [program RUN.BAT] machine = 0 was never asked, and DOS-GL's
                                                   bench runner's jobs went into machines, bench A 2026-12-09) */
        const char *b = strrchr(found, '\\');
        char v[8];

        if (kcfg_profile_key(b ? b + 1 : found, "machine", v, sizeof v) == 1 && (v[0] == '1' || v[0] == '0'))
            return v[0] == '1';
        if (kcfg_profile_key(b ? b + 1 : found, "direct", v, sizeof v) > 0 && session_direct_value(b ? b + 1 : found, v))
            return 0;                           /* (direct mode is the system VM's: a batch pinned direct = 1, as a
                                                   program's, machine_wanted) */
        if (batch_runs_glos(s, found))
            return 0;                           /* (a GLOS app's or DOS-GL program's batch: the system VM's) */
    }
    return machine_wanted("COMMAND.COM");
}

static int h_run(void *ctx, const char *command, const char *prog, const char *name, const char *cwd, const char *env,
                 int detach)
{
    struct shsess *s = ctx;
    struct krun r;
    struct agent_opts o;
    char typed[1024], line_prog[128];
    u32 seq, i;
    int wait = detach == 2;                     /* (START /WAIT: run as any program, then waited for through an app) */
    if (wait)
        detach = 0;
    if (s->via)                                 /* (a COMMAND.COM's session: that program starts it, as its child;
                                                   START /WAIT there waits as its EXEC does) */
        return detach ? -1 : cmd_run(s, command, prog, cwd);
    if (!detach && !s->local && vdos_on() && cmdcom_path()
        && ((!prog && line_machine(s, command, name))
            || (prog && (s->io_in[0] || s->io_out[0]) && machine_wanted(prog)))) {
        /* (N6g.3 part two) A line run whole (with no terminal: a pipe, a redirection, a batch file), as
           COMMAND.COM's profile asks; or a program of its own machine's whose standard input or output is
           redirected, as its own asks (the system VM's until now): GLOS's COMMAND.COM /C in a machine */
        char line[160];                         /* (the shell's redirection with it, a pipe's stages' too: a
                                                   line run whole has it apart from its words, in io_in/io_out) */
        sh_fmt(line, sizeof line, "%s%s%s%s%s", command, s->io_in[0] ? " <" : "", s->io_in,
               s->io_out[0] ? (s->io_append ? " >>" : " >") : "", s->io_out);
        const char *src = prog, *pb, *pn = 0;   /* (2026-12-10) its profile the line's first program's, a batch
                                                   file's own too (as the system VM's: o.profile below) */
        if (!src && name && sh_line_program(&s->sh, name, line_prog, sizeof line_prog) == 0)
            src = line_prog;
        if (src) {
            pb = strrchr(src, '\\');
            pn = pb ? pb + 1 : strrchr(src, ':') ? strrchr(src, ':') + 1 : src;
            if (strlen(pn) > 12)
                pn = 0;
        }
        if (strlen(line) < sizeof line - 1 && cmd_machine(s, line, cwd, env, pn) == 1) {
            s->io_in[0] = s->io_out[0] = 0;
            return 1;
        }
    }
    if (!detach && !s->local && prog && !s->io_in[0] && !s->io_out[0] && vdos_on()) {
        /* N6c: a program of its own machine's, as its profile asks (machine = 1: DPMI, EMS and graphics modes
           are the system VM's yet, N6d-N6f), at a terminal: seamless, its output there as text until it takes
           its screen, then that screen (the owner's choice, 2026-11-29: as seamless as possible); with none
           (`ssh pc PROG`, N6g.1) a stream, stdout and stderr apart, its exit code the line's. Not at the
           PC's own console (lcon: no alternate screen there; the system VM gives it the PC's screen, as before),
           nor where the folder or the path doesn't fit a machine's DOS (its CDS holds 64 bytes, its EXEC's
           path 127: the system VM's then, as before) */
        const char *b = strrchr(prog, '\\'), *mp = prog;
        char v[8], dir[SH_PATH], sp[128], sd[SH_PATH];
        struct ndm *m;
        int e, want = 0;

        if (machine_wanted(prog)) {             /* (N6g.5: its profile, else [dos] machines and what it is) */
            want = 1;
            if (cwd[0] && cwd[1] == ':')        /* (the shell's folders have their drive: "C:\\GUI") */
                sh_fmt(dir, sizeof dir, "%s", cwd);
            else
                sh_fmt(dir, sizeof dir, "%c:%s%s", 'A' + s->sh.drive, cwd[0] == '\\' ? "" : "\\", cwd);
            /* (long names: the program and the folder always by their 8.3 forms, as MS-DOS 7.1's COMMAND.COM
               EXECs; where 7160h refuses, the long ones, and if those don't fit, the system VM's; the program's own
               name for its profile and its log) */
            if (s->sh.lfn && short_path(s, prog, sp, sizeof sp) == 0)
                mp = sp;
            if (s->sh.lfn && short_path(s, dir, sd, sizeof sd) == 0)
                sh_fmt(dir, sizeof dir, "%s", sd);
        }
        if (want && strlen(mp) < 127 && strlen(dir) < 64) {
            /* (N6g.1: with no terminal, as `ssh pc PROG` has it, a stream: what it writes to stderr apart, as an
               agent job's) */
            {
                char *all = whole_env(s);     /* (N6g.5: the session's whole environment) */
                m = ndm_start_dos(mp, b ? b + 1 : prog, 0, strlen(command) >= strlen(prog) ? command + strlen(prog) : "",
                                  mjob_kick, s, s->tty ? NDM_SEAMLESS : NDM_SPLIT, dir, all ? all : env, &e);
                if (all)
                    kfree(all);
            }
            if (m) {
                ndm_job(m, agent_new_seq(), command);   /* (N6g.5: a job number, as the system VM's) */
                mjob_term(s, m);
                s->mjob = m;
                s->job_on = 1;
                s->job_esc = s->job_full = 0;
                if (s->full_start || (kcfg_profile_key(b ? b + 1 : prog, "screen", v, sizeof v) == 1
                                      && !strcmp(v, "full")))
                    ndm_full(ndm_id(m), 1);     /* (screen = full: on the PC's card from its start, N6f.5; or the
                                                   session's own word, N6g.5 part two) */
                return 1;
            }
            kprintf("GLOS-SHELL machine refused prog=%s dos-error=%02x (the system VM's instead)\n", prog, e);
        }
    }
    memset(&r, 0, sizeof r);
    memset(&o, 0, sizeof o);
    r.size = sizeof r;
    r.flags = (s->tty ? KRUN_CONSOLE : 0) | (detach ? KRUN_DETACH : 0);    /* (at a terminal: typed to, its output
                                                   one stream; with none: nobody at it, what it writes as
                                                   errors kept apart) */
    if (s->local && !detach)
        r.flags |= KRUN_FULL;                   /* (at the PC itself: the screen and the keyboard are the program's) */
    /* the program as it was named, its arguments after: the agent finds it as it always has (a batch file
       through COMMAND.COM), and its log says what was asked. Not one of GLOS's own taking a DOS name (EDIT):
       by its path, the agent starting it itself (GLOS's apps must be the loader's children: GLOS-APP
       why=parent through COMMAND.COM) */
    if (prog && strlen(command) >= strlen(prog)
        && !(h_own_program(s, name, typed, sizeof typed) == 0 && !strcmp(typed, prog))) {
        char sp[128];
        /* (long names: a program whose path isn't 8.3 goes by its 8.3 one: the agent's line is split at its first
           space, and its search is DOS's short calls') */
        if (s->sh.lfn && short_path(s, prog, sp, sizeof sp) == 0 && strcmp(sp, prog))
            sh_fmt(typed, sizeof typed, "%s%s", sp, command + strlen(prog));
        else
            sh_fmt(typed, sizeof typed, "%s%s", name, command + strlen(prog));
        command = typed;
    }
    if (strlen(command) < sizeof r.command)
        strcpy(r.command, command);
    else
        o.command = command;
    if (s->folder && strlen(cwd) < sizeof r.dir)        /* (the folder not asked of DOS yet: DOS's own, as it is) */
        strcpy(r.dir, cwd);
    for (i = 0; i + 2 < sizeof r.env && (env[i] || (i && env[i - 1])); i++)
        r.env[i] = env[i];                      /* (NAME=VALUE strings, to their double NUL) */
    o.notify = job_notify;
    o.env_base = 1;                             /* (the session's environment: under the program's profile) */
    {                                           /* (2026-12-09, as ROSS's machine pins: a line's profile is its first
                                                   program's, a batch file's own too; the agent runs a batch through
                                                   COMMAND.COM, whose session took COMMAND.COM's profile before. A
                                                   line passed whole, the agent finding its program, by the shell's
                                                   own search, as machine_wanted's) */
        const char *src = prog, *pb, *pn;
        if (!src && name && sh_line_program(&s->sh, name, line_prog, sizeof line_prog) == 0)
            src = line_prog;
        if (src) {
            pb = strrchr(src, '\\');
            pn = pb ? pb + 1 : strrchr(src, ':') ? strrchr(src, ':') + 1 : src;
            if (strlen(pn) <= 12)
                o.profile = pn;
        }
    }
    if (s->io_in[0])                            /* (< and >, and a pipe's files: the shell's, h_io) */
        o.file[0] = s->io_in;
    if (s->io_out[0]) {
        o.file[1] = s->io_out;
        o.append = (u8)(s->io_append ? 2 : 0);
    }
    if (s->local && !detach) {
        lcon_settle(s);
        let_go(s);                              /* (the program has DOS's memory whole) */
    }
    i = agent_post_job(s, &r, &o, &seq) != 0;
    s->io_in[0] = s->io_out[0] = 0;             /* (this program's alone) */
    if (i)
        return -1;
    if (detach)
        return 0;
    s->job = seq;
    s->job_on = 1;
    s->job_wait = (u8)wait;
    s->job_esc = s->job_full = 0;
    s->job_how = 0, s->job_shown = 0;
    s->eat_lf = 0;
    return 1;
}

/* The app that has the terminal is told: more was typed, or the size changed. */
static void fg_tell(struct shsess *s)
{
    struct kevent e;
    struct app *a;
    u32 f = irq_save();
    if (s->fg && s->job_on && (a = s->mjob ? ndm_app(s->mjob) : app_of_job(s->job)) != 0) {     /* (#84) */
        memset(&e, 0, sizeof e);
        e.type = KEV_TERM;
        app_event(a, &e);
    }
    irq_restore(f);
}

static int fg_full(const struct shsess *s)
{
    return s->fg && s->job_on && s->ft - s->fh >= sizeof s->fgin;
}

static void fg_key(struct shsess *s, int c)
{
    if (s->ft - s->fh < sizeof s->fgin) {       /* (typed faster than it reads: lost past a kilobyte) */
        s->fgin[s->ft % sizeof s->fgin] = (u8)c;
        __asm__ volatile("" ::: "memory");
        s->ft++;
    }
    fg_tell(s);
}

/* What the program has written, to the terminal; its end, to the shell. */
/* A machine's job (N6c): what it sent, then its end, as an agent job's. (#84) An app in it run at a terminal
   (GLOS_INIT_TERMINAL) has this session's terminal while it runs (SYS TERMINAL: shsess_term_is with the machine's
   job number); when that app has gone and the machine goes on, what is typed is the machine's keyboard's again. */
static void mjob_turn(struct shsess *s)
{
    int code = 255, done = ndm_done(s->mjob, &code);
    u32 n, f;

    f = irq_save();
    if (s->fg && !ndm_app(s->mjob))
        s->fg = 0;
    irq_restore(f);

    while ((n = ndm_read(s->mjob, (char *)s->mbuf, sizeof s->mbuf)) != 0)
        term_bytes(s, s->mbuf, n);
    while (!s->tty && (n = ndm_read_err(s->mjob, (char *)s->mbuf, sizeof s->mbuf)) != 0)
        stream_bytes(s, 1, s->mbuf, n);         /* (no terminal: its stderr apart, N6g.1) */
    if (!done)
        return;
    s->nahead = (u8)ndm_unread(s->mjob, s->ahead, sizeof s->ahead);    /* (typed ahead and never read: the
                                                   shell's, as an agent job's are) */
    s->ahead_at = 0;
    s->was_app |= (u8)ndm_was_app(s->mjob);
    f = irq_save();
    ndm_set_term(s->mjob, 0);                   /* (#84: no app's TERMINAL reaches this session after this) */
    s->fg = 0;
    irq_restore(f);
    ndm_free(s->mjob);
    s->mjob = 0;
    s->job_on = 0;
    if (!s->folder && s->sh.rest[0])
        folder(s);
    sh_ended(&s->sh, code);
}

static void job_turn(struct shsess *s)
{
    u8 buf[512];
    u32 st, code, nout, nerr, ticks;
    int stream, n, gone;
    if (s->via) {
        cmd_job_turn(s);
        return;
    }
    if (s->mjob) {
        mjob_turn(s);
        return;
    }
    gone = agent_app_status(s, s->job, &st, &code, &nout, &nerr, &ticks) != 0;  /* (its state first: once it has
                                                   ended, what is read is all of it) */
    for (stream = 0; !gone && stream < 2; stream++)
        while ((n = agent_app_read1(s, s->job, stream, buf, sizeof buf)) > 0) {
            if (s->local && !agent_app_is_app(s, s->job))
                continue;                       /* (a DOS program at the PC: it wrote that on the screen itself) */
            s->job_shown += (u32)n;
            if (s->tty)
                term_text(s, (const char *)buf, n, 1);
            else
                stream_bytes(s, stream, buf, (u32)n);
        }
    if (!gone && (st == GLOS_JS_FULL || (st == GLOS_JS_DONE && agent_app_was_full(s, s->job))) && s->tty && !s->job_full
        && !s->local) {                         /* (a mode set, its drawing: nothing more of it comes here, and the
                                                   keys typed here are not its. A program that took the screen and
                                                   ended at once is said too: the session's thread may see only
                                                   its end, as ssh-shell-bf6 did one run in three, 2026-11-14) */
        static const char full[] = "(The program has the PC's own screen and keyboard now.)\r\n";
        s->job_full = 1;
        /* On a line of its own: the program's output may be part way along one ("MODE done(The program has...",
           native-486dx2's term-run in one gate, 2026-11-16). And a line it is part way along is not cut in two
           by the notice ("MODE do", the notice, "ne": the same script in another gate, 2026-11-18): the piece
           written is taken off the terminal, the notice written, and the piece again under it, for the program
           to go on from. A piece that can't be written again (control codes in it, or a long one) ends there. */
        if (s->out_mid && !s->mid_bad && s->nmid && s->nmid < s->cols) {
            char piece[sizeof s->mid];
            int k = s->nmid;
            memcpy(piece, s->mid, (size_t)k);
            s->job_how = 'A';
            term_text(s, "\r\x1b[K", 4, 0);
            term_text(s, full, (int)sizeof full - 1, 1);
            term_text(s, piece, k, 1);
        } else if (!s->out_mid && s->out_cr && s->out_text) {
            /* A line the program ended with its carriage return, its line feed not yet come: the notice under it,
               not over it ("MODE done\r", the notice, "\n": the line lost, native-bf6-g200's term-run in gate 68,
               2026-11-26). The program's line feed, when it comes, is that line's: not written again. */
            s->job_how = 'C';
            term_text(s, "\n", 1, 0);
            term_text(s, full, (int)sizeof full - 1, 1);
            s->eat_lf = 1;
        } else {
            s->job_how = s->out_mid ? 'B' : 'P';
            if (s->out_mid)
                term_text(s, "\r\n", 2, 1);
            term_text(s, full, (int)sizeof full - 1, 1);
        }
    }
    if (!gone && st == GLOS_JS_APP && s->tty && !s->fg) {     /* an app now: one run at a terminal has this one,
                                                   and the shell waits for its end as for a DOS program */
        u32 f = irq_save();
        struct app *a = app_of_job(s->job);
        if (a && app_terminal(a)) {
            s->fh = s->ft = 0;
            s->fg = 1;
        }
        irq_restore(f);
    }
    if (gone || st == GLOS_JS_DONE || (st == GLOS_JS_APP && s->tty && !s->fg && !s->job_wait)) {
        if (s->job_full)                        /* (the log's: with the agent's "full-out ... kept=", where a line
                                                   of such a program went missing is told apart) */
            kprintf("GLOS-SHELL full-job seq=%u shown=%u how=%c\n", s->job, s->job_shown, s->job_how ? s->job_how : '-');
        s->fg = 0;
        if (!gone && s->tty) {                  /* what was typed to it and it never read: the characters of it */
            u16 left[64];
            int i, k = agent_app_keys(s, s->job, left, 64);
            s->nahead = s->ahead_at = 0;
            for (i = 0; i < k; i++)
                if (left[i] & 0xFF)
                    s->ahead[s->nahead++] = (u8)left[i];
        }
        if (!gone && st == GLOS_JS_APP && s->nbeside < BESIDE)
            s->beside[s->nbeside++] = s->job;   /* an app: it goes on beside, and what it writes is still shown */
        else if (!gone)
            agent_app_forget(s, s->job);
        s->job_on = 0;
        s->job_wait = 0;
        if (!s->folder && s->sh.rest[0])        /* (more of the line to come, and it may be the shell's own) */
            folder(s);
        sh_ended(&s->sh, gone ? 1 : st == GLOS_JS_DONE ? (int)code : 0);
    }
}

/* The apps that run beside the session: what they have written since, a whole line at a time (it comes a
   character at a time), above what is being typed; one that has ended is let go, and what it left of a line
   is shown. */
static void beside_turn(struct shsess *s)
{
    u8 buf[128];
    u32 st, code, nout, nerr, ticks, i, k;
    int stream, n, wrote = 0, last;
    for (i = 0; i < s->nbeside; i++) {
        int gone = agent_app_status(s, s->beside[i], &st, &code, &nout, &nerr, &ticks) != 0;
        int ended = gone || st == GLOS_JS_DONE;
        for (stream = 0; !gone && stream < 2; stream++)
            while ((n = agent_app_read1(s, s->beside[i], stream, buf, sizeof buf)) > 0)
                for (k = 0; k < (u32)n; k++) {
                    s->held[s->nheld++] = (char)buf[k];
                    if (buf[k] != '\n' && s->nheld < sizeof s->held)
                        continue;
                    if (s->editing && !wrote)
                        ed_away(&s->ed), term_bytes(s, (const u8 *)"\r\n", 2);
                    wrote = 1;
                    term_text(s, s->held, (int)s->nheld, 1);
                    s->nheld = 0;
                }
        last = ended && s->nheld;               /* (its last words had no line's end) */
        if (last) {
            if (s->editing && !wrote)
                ed_away(&s->ed), term_bytes(s, (const u8 *)"\r\n", 2);
            wrote = 1;
            term_text(s, s->held, (int)s->nheld, 1);
            term_bytes(s, (const u8 *)"\r\n", 2);
            s->nheld = 0;
        }
        if (ended) {
            if (!gone)
                agent_app_forget(s, s->beside[i]);
            s->beside[i--] = s->beside[--s->nbeside];
        }
    }
    if (wrote && s->editing)
        ed_back(&s->ed);
}

/* (The agent's calls for a job's keys and its end wake the VM thread: interrupts off, as an app's thread has
   them there.) */
static void type_key(struct shsess *s, u16 k)
{
    u32 f = irq_save();
    agent_app_type(s, s->job, &k, 1);
    irq_restore(f);
}

/* (#84) A machine started for this session's line: its job's number the session's, and its app's terminal this
   session's where it has one (a terminal) */
static void mjob_term(struct shsess *s, void *m)
{
    u32 f = irq_save();

    s->job = ndm_job_seq(m);
    s->fg = 0;
    if (s->tty)
        ndm_set_term(m, s);
    irq_restore(f);
}

/* A byte typed while the program runs: its key, as the BIOS has keys (the character, and the scan code of the
   key that makes it on a US keyboard where that matters: letters, digits, Enter, Esc, Backspace, Tab, the
   arrows). Ctrl+C is the program's Ctrl+C. */
static void job_key(struct shsess *s, int c)
{
    static const char row1[] = "qwertyuiop", row2[] = "asdfghjkl", row3[] = "zxcvbnm", digits[] = "1234567890";
    const char *at;
    u16 k;
    if (s->mjob) {                              /* (a machine's: the terminal's bytes as they are, its sequences
                                                   and Ctrl+C GLOS's DOS's to make keys of: dos_type) */
        u8 b = (u8)c;

        if (c == 3)
            s->stopped = 1;
        ndm_type(s->mjob, &b, 1);
        return;
    }
    if (s->job_esc == 1) {
        s->job_esc = c == '[' || c == 'O' ? 2 : 0;
        if (s->job_esc)
            return;
        type_key(s, 0x011B);                    /* (Esc, then something else: Esc itself first) */
    } else if (s->job_esc == 2) {
        s->job_esc = 0;
        k = c == 'A' ? 0x4800 : c == 'B' ? 0x5000 : c == 'C' ? 0x4D00 : c == 'D' ? 0x4B00 : c == 'H' ? 0x4700
            : c == 'F' ? 0x4F00 : 0;
        if (k)
            type_key(s, k);
        return;
    }
    if (c == 27) {
        s->job_esc = 1;
        return;
    }
    if (c == 3) {
        u32 f = irq_save();
        agent_app_signal(s, s->job, 0);
        s->stopped = 1;                         /* (a batch file it was run from is asked about: sh's stop()) */
        irq_restore(f);
        return;
    }
    if (c == '\n')
        return;                                 /* (Enter is its CR) */
    if (c == 127)
        c = 8;
    k = (u16)c;
    if (c == '\r')
        k |= 0x1C00;
    else if (c == 8)
        k |= 0x0E00;
    else if (c == '\t')
        k |= 0x0F00;
    else if (c == ' ')
        k |= 0x3900;
    else if ((at = strchr(row1, c | 32)) != 0 && (c | 32) >= 'a')
        k |= (u16)((0x10 + (at - row1)) << 8);
    else if ((at = strchr(row2, c | 32)) != 0 && (c | 32) >= 'a')
        k |= (u16)((0x1E + (at - row2)) << 8);
    else if ((at = strchr(row3, c | 32)) != 0 && (c | 32) >= 'a')
        k |= (u16)((0x2C + (at - row3)) << 8);
    else if (c >= '0' && c <= '9' && (at = strchr(digits, c)) != 0)
        k |= (u16)((0x02 + (at - digits)) << 8);
    type_key(s, k);
}

/* ---- GLOS's own commands: the SSH server's (kernel/ssh/sshd.c: `glos NAME`), run there for the session.
   The names are DOS-style; where the server's word would be taken for a DOS command of another meaning it
   has a new one (the owner, 2026-11-12: docs/v1/shell.md). GLOS NAME is the old spelling, kept. */

static const struct {
    const char *name, *glos;
} own[] = {
    { "PS", "ps" }, { "KILL", "kill" }, { "LOG", "log" }, { "STAT", "stat" }, { "RUN", "run" }, { "CONFIG", "config" },
    { "DISPLAY", "display" }, { "DESK", "desk" }, { "SHOT", "shot" }, { "REC", "rec" }, { "SECRETS", "secrets" },
    { "USB", "usb" }, { "JOY", "joy" }, { "CLIP", "clip" }, { "AUDIO", "audio" }, { "CACHE", "cache" },
    { "IDLE", "idle" }, { "RESTART", "restart" }, { "REBOOT", "reboot" },
    { "SENDTEXT", "type" }, { "SENDKEYS", "key" }, { "SENDMOUSE", "mouse" }, { "SHUTDOWN", "poweroff" },
    { "CLOCK", "time" }, { "SYSMEM", "mem" }, { "NETWORK", "net" }, { "DISK", "disk" }, { "DD", "dd" }, { "PCI", "pci" },
    { "MTRR", "mtrr" }, { "SERVICES", "services" }, { "DEVICES", "devices" }, { "NDOS", "ndos" },
    { "CDROM", "cdrom" }, { "IPCONFIG", "ipconfig" }, { "IP", "ip" }, { "IFCONFIG", "ifconfig" },
    { "HOSTNAME", "hostname" }, { "PING", "ping" }, { "TRACERT", "tracert" }, { "TRACEROUTE", "traceroute" },
    { "ARP", "arp" }, { "NETSTAT", "netstat" }, { "SS", "ss" }, { "NSLOOKUP", "nslookup" }, { "HOST", "host" },
    { "DIG", "dig" }, { "ROUTE", "route" }, { "NC", "nc" }, { "DEFRAG", "defrag" }, { "EJECT", "eject" },
    { "MOUNT", "mount" }, { "UNMOUNT", "unmount" } };

static const char *const own_names[] = { "GLOS", "PS", "KILL", "LOG", "STAT", "RUN", "CONFIG", "DISPLAY", "DESK", "SHOT",
    "REC", "SECRETS", "USB", "JOY", "CLIP", "AUDIO", "CACHE", "IDLE", "RESTART", "REBOOT", "SENDTEXT", "SENDKEYS",
    "SENDMOUSE", "SHUTDOWN", "CLOCK", "SYSMEM", "NETWORK", "DISK", "DD", "PCI", "MTRR", "SERVICES", "DEVICES",
    "NDOS", "CDROM", "DATE", "TIME", "CHCP", "IPCONFIG", "IP", "IFCONFIG", "HOSTNAME", "PING", "TRACERT",
    "TRACEROUTE", "ARP", "NETSTAT", "SS", "NSLOOKUP", "HOST", "DIG", "ROUTE", "NC", "DEFRAG", "EJECT", "MOUNT",
    "UNMOUNT", 0 };

static const char *const own_help[] = {
    "PS, KILL [n], RUN [--exclusive|--app] program   what runs; one ended; a program started GLOS's way",
    "LOG, STAT, SYSMEM, NETWORK, CLOCK, USB, JOY, PCI   GLOS's log, figures, memory, network, time, devices",
    "DEVICES                                         every device, and whether a GLOS driver has it",
    "NDOS RUN HELLO                                  a native machine (GLOS's own DOS): its test program",
    "CDROM, CDROM MOUNT file.ISO, CDROM EJECT X:     the CD drives; an image as one (natively)",
    "EJECT X:, UNMOUNT X:, MOUNT [n]                 a removable drive (stick, CD) put away, or back",
    "NETWORK SERVER|CLIENT COMn [speed], NETWORK CABLE OFF   the network over a serial cable",
    "IPCONFIG [/ALL|/RENEW|/RELEASE|/SET ...], ip addr, ifconfig, HOSTNAME [name]   the address, live and saved",
    "PING host [-n N] [-l size] [-w ms] [-t], TRACERT host, traceroute host   echoes and the route (Ctrl+C stops)",
    "ARP -a [-d], ip neigh, NETSTAT [-a], ss [-tuln]   the address cache, the connections and listeners",
    "NSLOOKUP name [server], host name, dig name [+short]   a name's addresses, asked of the DNS server",
    "ROUTE PRINT|ADD|DELETE [-p], ip route, NETSTAT -r   the routes beyond this network (-p: kept)",
    "nc host port, nc -l port [-u] [-w s] [-z] [-v]  a connection's bytes both ways (netcat)",
    "MTRR, MTRR LFB ON|OFF, MTRR PAGE base [KB]|OFF  the video card's framebuffer, or a page of its own, write-combining",
    "CONFIG, DISPLAY, DESK, AUDIO, CACHE, IDLE, CLIP, SECRETS   settings and the desktop",
    "SENDTEXT text, SENDKEYS codes, SENDMOUSE ...    keys and the mouse, as if at the PC",
    "DISK [n [NEW | FORMAT [p] | BOOT [p]]]          the hard disks; one laid out anew, formatted, made to start",
    "DD IF=source OF=destination [SKIP= SEEK= COUNT=]   a raw copy: DISKn, DISKn:p, A:, a file, - (the connection)",
    "DEFRAG d: [/F | /U] [/H] [/Q]                   a drive's files each made one run (natively; Esc stops)",
    "SHOT, REC                                       the screen as a picture, a recording",
    "DATE [YYYY-MM-DD], TIME [HH:MM[:SS]], CHCP      GLOS's clock, shown or set (local time); the code page",
    "SHUTDOWN, RESTART, REBOOT                       the PC off (ACPI) or GLOS stopped; GLOS again; the PC restarted",
    "GLOS name ...       any of those by GLOS's own old name (GLOS TYPE, GLOS EXIT ...)",
    0 };

static int same_word(const char *a, const char *b)     /* (a: any case; b: capitals) */
{
    for (; *a && *b && (*a >= 'a' && *a <= 'z' ? *a - 32 : *a) == *b; a++, b++)
        ;
    return !*a && !*b;
}

/* Numbers with sep between them ("2026-11-16", "14:05"): how many there are, or -1. */
static int nums(const char *p, char sep, int *n, int max)
{
    int k = 0;
    for (;;) {
        if (*p < '0' || *p > '9' || k == max)
            return -1;
        n[k] = 0;
        while (*p >= '0' && *p <= '9')
            n[k] = n[k] * 10 + (*p++ - '0');
        k++;
        if (!*p)
            return k;
        if (*p++ != sep)
            return -1;
    }
}

/* DOS's DATE, TIME and CHCP (S4: the shell hands nothing to the DOS's COMMAND.COM): GLOS's clock in the region's
   format, shown as DOS shows it with Enter pressed at its question (nothing waits here); set with a date as
   YYYY-MM-DD or a time as HH:MM[:SS], local time. The code page is [region]'s: shown. */
static int own_clock(struct shsess *s, int argc, char **argv)
{
    static const char days[] = "SunMonTueWedThuFriSat";
    struct tz_tm tm;
    char t[96], v[40];
    int what = argv[0][0] == 'D' || argv[0][0] == 'd' ? 0 : argv[0][0] == 'T' || argv[0][0] == 't' ? 1 : 2;
    tz_split(clock_local(), &tm);
    if (what == 2) {
        if (argc > 1) {
            static const char m[] = "CHCP: the code page is the region's (CONFIG SET REGION CODEPAGE n)\r\n";
            h_write(s, SH_ERR, m, (int)sizeof m - 1);
            return 1;
        }
        sh_fmt(t, sizeof t, "Active code page: %u\r\n", (unsigned)s->page);
        h_write(s, SH_OUT, t, (int)strlen(t));
        return 0;
    }
    if (argc > 1) {
        int n[3] = { 0, 0, 0 }, k = nums(argv[1], what ? ':' : '-', n, 3);
        if ((what == 0 && (k != 3 || n[0] < 1980 || n[0] > 2105 || n[1] < 1 || n[1] > 12 || n[2] < 1 || n[2] > 31))
            || (what == 1 && (k < 2 || n[0] > 23 || n[1] > 59 || n[2] > 59))) {
            const char *m = what ? "Invalid time (TIME HH:MM[:SS])\r\n" : "Invalid date (DATE YYYY-MM-DD)\r\n";
            h_write(s, SH_ERR, m, (int)strlen(m));
            return 1;
        }
        if (what == 0)
            tm.year = n[0], tm.mon = n[1], tm.day = n[2];
        else
            tm.hour = n[0], tm.min = n[1], tm.sec = n[2];
        clock_set(clock_from_local(tz_join(&tm)), "hand");
        return 0;
    }
    if (what == 0) {
        region_date(kcfg_region(), v, sizeof v, tm.year, tm.mon, tm.day);
        sh_fmt(t, sizeof t, "Current date is %.3s %s\r\n", days + 3 * (tm.wday % 7), v);
    } else {
        region_time(kcfg_region(), v, sizeof v, tm.hour, tm.min, tm.sec);
        sh_fmt(t, sizeof t, "Current time is %s\r\n", v);
    }
    h_write(s, SH_OUT, t, (int)strlen(t));
    return 0;
}

static int h_extra(void *ctx, int argc, char **argv, const char *line)
{
    struct shsess *s = ctx;
    char ask[SH_LINE + 8];
    const char *word = 0, *rest = line;
    u32 i, n;
    if (same_word(argv[0], "DATE") || same_word(argv[0], "TIME") || same_word(argv[0], "CHCP"))
        return own_clock(s, argc, argv);
    while (*rest == ' ' || *rest == '\t')
        rest++;
    while (*rest && *rest != ' ' && *rest != '\t')      /* (past the command's own name) */
        rest++;
    if (same_word(argv[0], "GLOS")) {           /* GLOS NAME ...: the name as the server knows it, small */
        while (*rest == ' ' || *rest == '\t')
            rest++;
        for (n = 0; rest[n] && rest[n] != ' ' && rest[n] != '\t'; n++)
            ;
        memcpy(ask, "glos ", 5);
        for (i = 0; i < n && i < 32; i++)
            ask[5 + i] = (char)(rest[i] >= 'A' && rest[i] <= 'Z' ? rest[i] + 32 : rest[i]);
        sh_fmt(ask + 5 + i, (unsigned)sizeof ask - 5 - i, "%s", rest + n);
        if (!n)
            ask[4] = 0;                         /* ("glos" alone: its usage) */
    } else {
        for (i = 0; i < sizeof own / sizeof *own; i++)
            if (same_word(argv[0], own[i].name))
                word = own[i].glos;
        if (!word)
            return SH_NOT_MINE;
        sh_fmt(ask, sizeof ask, "glos %s%s", word, rest);
    }
    for (n = (u32)strlen(ask); n && (ask[n - 1] == ' ' || ask[n - 1] == '\t'); n--)
        ask[n - 1] = 0;
    s->xh[0] = s->xt[0] = s->xh[1] = s->xt[1] = 0;
    s->ext_done = 0, s->ext_evt = 0;
    s->fin_state = 0, s->fin_n = s->fin_at = 0;
    s->ext_on = 1;
    if (sshd_ask(s, ask) != 0) {
        s->ext_on = 0;
        return 1;
    }
    return SH_UNDER_WAY;
}

/* (C3d) The line's < file, given to the server's command as its input once it takes input (nc does; a command
   that takes none never has it read); its end said after the file's last byte. "NUL", or a file that isn't
   there: an input that ends at once. */
static void ext_feed(struct shsess *s)
{
    if (!s->sh.ext_in[0] || s->fin_state == 2 || !sshd_ask_wants(s))
        return;
    if (!s->fin_state) {
        s->fin_state = 1;
        s->fin = strcmp(s->sh.ext_in, "NUL") ? s->sh.h->open(s->sh.h->ctx, s->sh.ext_in, 'r') : 0;
    }
    for (;;) {
        u32 k;
        if (s->fin_at == s->fin_n) {
            s->fin_at = 0;
            s->fin_n = s->fin ? s->sh.h->read(s->sh.h->ctx, s->fin, s->fin_buf, (int)sizeof s->fin_buf) : 0;
            if (s->fin_n <= 0) {
                if (s->fin)
                    s->sh.h->close(s->sh.h->ctx, s->fin);
                s->fin = 0;
                s->fin_n = 0;
                s->fin_state = 2;
                sshd_ask_eof(s);
                return;
            }
        }
        if (!(k = sshd_ask_input(s, s->fin_buf + s->fin_at, (u32)(s->fin_n - s->fin_at), 0)))
            return;                             /* (no room: the server pokes the session once there is) */
        s->fin_at += (int)k;
    }
}

/* What the server's command has written, to the terminal (or the line's > file); its end, to the shell. */
static void ext_turn(struct shsess *s)
{
    u8 buf[256];
    int stream, done = s->ext_done;             /* (its end first: what is read after is all of it) */
    if (!done)
        ext_feed(s);
    for (stream = 0; stream < 2; stream++)
        for (;;) {
            u32 f = irq_save(), n = s->xt[stream] - s->xh[stream], i;
            if (n > sizeof buf)
                n = sizeof buf;
            for (i = 0; i < n; i++)
                buf[i] = s->ext[stream][(s->xh[stream] + i) % EXT_RING];
            s->xh[stream] += n;
            irq_restore(f);
            if (!n)
                break;
            if (!stream && sh_ext_out(&s->sh, buf, (int)n))
                continue;                       /* (C3d: > file, > NUL) */
            if (s->tty)
                term_text(s, (const char *)buf, (int)n, 1);
            else
                stream_bytes(s, stream, buf, n);
        }
    if (done) {
        if (s->fin) {                           /* (its input's file, not all read: closed) */
            s->sh.h->close(s->sh.h->ctx, s->fin);
            s->fin = 0;
        }
        s->ext_on = 0;
        sh_ended(&s->sh, s->ext_code);
    } else {
        s->kick(s->kick_arg);                              /* (room again for what the server has still to hand over) */
    }
}

/* With no terminal a program is the agent's to find, as it was before this shell: nothing is asked of DOS
   for it, so a line sent while a program runs is in the agent's queue at once (glos ps, glos kill). */
static int h_as_typed(void *ctx)
{
    struct shsess *s = ctx;
    return !s->tty && !s->via;                  /* (a COMMAND.COM's session finds its programs itself: there is no
                                                   queue of the agent's for it) */
}

/* (N6g.1) A line with no terminal (`ssh pc PROG`) goes to the agent as typed, but a program whose profile says
   machine = 1 is found here and given to h_run, which starts its machine. */
static int h_own_machine(void *ctx, const char *prog)
{
    struct shsess *s = ctx;
    const char *b = strrchr(prog, '\\'), *name = b ? b + 1 : strrchr(prog, ':') ? strrchr(prog, ':') + 1 : prog;
    char v[8], with[20];
    size_t n = strlen(name);
    int i;

    if (s->tty || s->local || s->via || !vdos_on() || !n || n > 12 || (n > 4 && !strcmp(name + n - 4, ".BAT")))
        return 0;
    if (strchr(name, '.'))                      /* (N6g.5: found, with its folder, its kind too: machine_wanted) */
        return machine_wanted(b ? prog : name);
    for (i = 0; i < 2; i++) {                   /* (a name typed with no extension: a .COM's profile, or an .EXE's) */
        memcpy(with, name, n);
        memcpy(with + n, i ? ".EXE" : ".COM", 5);
        if (kcfg_profile_key(with, "machine", v, sizeof v) == 1 && (v[0] == '1' || v[0] == '0'))
            return v[0] == '1';
    }
    return machine_wanted(name);                /* (no profile: [dos] machines; the file's kind once found) */
}

static void *h_alloc(void *ctx, unsigned n) { (void)ctx; return kmalloc(n); }
static void h_free(void *ctx, void *p) { (void)ctx; kfree(p); }

/* ---- from the terminal */

#define EV_GONE (-1)                    /* the terminal has gone */
#define EV_JOB  (-2)                    /* the program has written, or moved on */

/* The next byte typed, in the PC's code page; or EV_. */
static int key(struct shsess *s)
{
    for (;;) {
        u32 f, c;
        if (s->local && s->dos_held && s->editing && !s->job_on && !s->ext_on)
            let_go(s);                          /* (at its prompt: nothing of DOS's held) */
        f = irq_save();
        if (s->ahead_at < s->nahead && !s->ext_on && !s->closing) {
            c = s->ahead[s->ahead_at++];
            irq_restore(f);
            return (int)c;
        }
        /* (A terminal program that is behind with what was typed: no more is taken for it until it has read
           some. It was dropped past a kilobyte: a page pasted into a serial console lost its end.) */
        while ((s->ih == s->it || s->ext_on || fg_full(s)) && !s->closing && !s->resized
               && !((s->job_on || s->nbeside) && s->job_evt) && !(s->ext_on && s->ext_evt)   /* (while a command of the server's runs, what is typed waits) */
               && !((s->nnotes || s->redraw) && s->editing && !s->job_on && !s->ext_on))
            thread_block(waitq_named(&s->wq, "keys"));
        if (s->closing) {
            irq_restore(f);
            return EV_GONE;
        }
        if (((s->job_on || s->nbeside) && s->job_evt) || (s->ext_on && s->ext_evt)) {
            s->job_evt = s->ext_evt = 0;
            irq_restore(f);
            return EV_JOB;
        }
        if (s->resized) {
            s->resized = 0;
            irq_restore(f);
            if (s->editing)
                ed_size(&s->ed, (int)s->cols);
            fg_tell(s);
            continue;
        }
        if ((s->nnotes || s->redraw) && s->editing && !s->job_on && !s->ext_on) {
            char notes[4][128];                 /* at the prompt: the notices above the line being typed (never
                                                   in a program's output), or the line again where a program of
                                                   another session's has written over it */
            u32 k, nn = s->nnotes;
            int over = s->redraw;               /* (written over: the line as it was drawn is not there to leave) */
            memcpy(notes, s->notes, sizeof notes);
            s->nnotes = s->redraw = 0;
            irq_restore(f);
            if (!over) {
                ed_away(&s->ed);
                term_bytes(s, (const u8 *)"\r\n", 2);
            }
            for (k = 0; k < nn; k++) {
                term_text(s, notes[k], (int)strlen(notes[k]), 1);
                term_bytes(s, (const u8 *)"\r\n", 2);
            }
            ed_back(&s->ed);
            continue;
        }
        if (s->ih == s->it || s->ext_on || fg_full(s)) {        /* (woken for nothing of ours) */
            irq_restore(f);
            continue;
        }
        c = s->in[s->ih++ % IN_RING];
        irq_restore(f);
        if (s->fg && s->job_on) {               /* a terminal program's (GLOS_INIT_TERMINAL): the bytes as the
                                                   terminal sent them, UTF-8 and all, as SYS's TERMINAL says.
                                                   (They were turned into the PC's code page like the shell's
                                                   own: an e acute typed to SSH.EXE went to the far side as 82h.) */
            s->utf_left = 0;
            return (int)c;
        }
        if (s->utf_left) {                      /* more of a character */
            if ((c & 0xC0) == 0x80) {
                s->utf = s->utf << 6 | (c & 0x3F);
                if (--s->utf_left)
                    continue;
                c = (u32)cp_byte(s->page, s->utf);
                return (int)c < 0 ? '?' : (int)c;
            }
            s->utf_left = 0;                    /* (cut short: what came instead is taken as it is) */
        }
        if (c < 0x80)
            return (int)c;
        if ((c & 0xE0) == 0xC0)
            s->utf = c & 0x1F, s->utf_left = 1;
        else if ((c & 0xF0) == 0xE0)
            s->utf = c & 0x0F, s->utf_left = 2;
        else if ((c & 0xF8) == 0xF0)
            s->utf = c & 0x07, s->utf_left = 3;
    }
}

/* ---- the session's thread */

/* AUTOEXEC.BAT has ended in the session that ran it as DOS's shell (S4d): what it SET (PATH, BLASTER, TEMP ...)
   becomes the system's environment, the block the loader's PSP points at, which every program the agent starts
   is given and every session's variables start from. As far as that block holds ([shell] envsize). */
static void boot_done(struct shsess *s)
{
    u32 d = (u32)vm_rd16(((u32)vm.loader_psp << 4) + 0x2C) << 4, size, at = 0, f;
    int i, left = 0;
    s->boot = 0;
    if (d) {
        size = (u32)vm_rd16(d - 16 + 3) << 4;   /* the block, from its arena header */
        f = irq_save();                         /* (no program is started halfway through) */
        for (i = 0; i < s->sh.nvars; i++) {
            u32 n = (u32)strlen(s->sh.vars[i]) + 1;
            if (at + n + 3 > size) {
                left++;
                continue;
            }
            memcpy(vm_ptr(d + at), s->sh.vars[i], n);
            at += n;
        }
        vm_wr8(d + at, 0);                      /* the end of the strings, no program name */
        vm_wr8(d + at + 1, 0);
        vm_wr8(d + at + 2, 0);
        irq_restore(f);
        kprintf("GLOS-SHELL autoexec done code=%d env=%u of %u%s\n", s->sh.level, at + 1, size,
                left ? " full=1" : "");
        if (left) {
            static const char full[] = "The environment is full: [shell] envsize in GLOS.CFG makes it larger.\r\n";
            h_write(s, SH_ERR, full, (int)sizeof full - 1);
        }
    }
    vm.autoexec = 0;
}

/* The folder DOS is in: the shell's to start with. */
/* (long names) Does the DOS have them? INT 21h 71A0h for the drive's root: CF clear and BX's bit 14 (the 71xxh
   calls) say so (GLOS's own DOS; DOSLFN's); MS-DOS 7.1 with no Windows, or FreeDOS alone, refuse it
   (AX 7100h). Asked once a session, with its first folder. The answer is the shell's sh.lfn. */
static void lfn_probe(struct shsess *s, int drive)
{
    char root[4] = { (char)('A' + drive), ':', '\\', 0 };
    if (s->lfn_known)
        return;
    s->lfn_known = 1;
    if (paths(s, root, 0) != 0)
        return;
    call(s, 0, 0x71A0, 0, 32, PATH_AT);         /* (DS:DX the root; ES:DI 32 bytes for the file system's name) */
    s->q.r[0].di = PATH2_AT;
    if (made(s) == 0 && s->q.r[0].ax != 0x7100 && (s->q.r[0].bx & 0x4000)) {
        s->sh.lfn = 1;
    } else if (drive != 2) {
        /* (C:'s asked, where the DOS may have them: a CD's drive says 7100h; a drive with nothing in it can't say
           (not ready). Until 2026-12-02 only 7100h asked again: a session started on an empty A: or D: kept short
           names for good, natively too, as the current drive the scripts before it had left: term.txt's long
           names came and went with the order of a full run.) */
        if (s->q.error == 0x7100)
            s->nolfn |= 1u << drive;
        s->lfn_known = 0;
        lfn_probe(s, 2);
    }
}

static void folder(struct shsess *s)
{
    char at_dos[SH_PATH];
    int drive;
    req(s);
    call(s, 0, 0x1900, 0, 0, 0);
    if (made(s) != 0) {
        s->folder = 1;
        return;
    }
    drive = s->q.r[0].ax & 0xFF;
    lfn_probe(s, drive);
    {
        char root[4] = { (char)('A' + drive), ':', '\\', 0 };
        int l = dl(s, root), r;
        req(s);                                 /* (7147h: its long names, where the DOS has them) */
        call(s, 0, l ? 0x7147 : 0x4700, 0, 0, 0);
        s->q.r[0].si = DATA_AT;
        s->q.out = (u8 *)at_dos + 3, s->q.out_len = l ? SH_PATH - 4 : 64, s->q.out_at = DATA_AT;
        if ((r = made(s)) != 0 && l && refused(s, root)) {
            req(s);
            call(s, 0, 0x4700, 0, 0, 0);
            s->q.r[0].si = DATA_AT;
            s->q.out = (u8 *)at_dos + 3, s->q.out_len = 64, s->q.out_at = DATA_AT;
            r = made(s);
        }
        if (r != 0) {
            s->folder = 1;
            return;
        }
    }
    {
        at_dos[0] = (char)('A' + drive), at_dos[1] = ':', at_dos[2] = '\\';
        at_dos[SH_PATH - 1] = 0;
        sh_folder(&s->sh, at_dos);
    }
    s->folder = 1;
}

/* The line given to the shell, to its end: its programs, its keys (PAUSE through a COMMAND.COM: DOS's), its
   job's and extension's turns. */
static void line_to_end(struct shsess *s)
{
    while (s->sh.under_way && !s->quit) {
        if (s->via && s->want_key && !s->job_on) {     /* PAUSE, a batch file's question: a key by DOS
                                                           (INT 21h 08h), through its COMMAND.COM; where
                                                           its standard input is a file, a byte of that
                                                           (at its end: Enter, and no more keys) */
            u8 one = 13;
            u16 info;
            s->want_key = 0;
            req(s);
            call(s, 0, 0x4400, 0, 0, 0);
            if (made(s) != 0)
                break;
            /* (read before the next request clears it: tested after, the device bit was always 0, and
               the key was read by 3Fh, which on the console waits for a line, Enter and all: N7's
               sess-kill, "Terminate batch job (Y/N)?" answered N, waited for ever, 2026-11-29) */
            info = s->q.r[0].dx;
            req(s);
            if (info & 0x80) {
                call(s, 0, 0x0800, 0, 0, 0);
                if (made(s) != 0)
                    break;
                one = (u8)s->q.r[0].ax;
            } else {
                s->q.out = &one, s->q.out_len = 1, s->q.out_at = DATA_AT;
                call(s, 0, 0x3F00, 0, 1, DATA_AT);
                if (made(s) != 0)
                    break;
                if (!s->q.r[0].ax)
                    one = 13, s->cmd_dry = 1;
            }
            sh_key(&s->sh, one);
            continue;
        }
        if (key(s) == EV_GONE)
            break;
        if (s->job_on)
            job_turn(s);
        else if (s->ext_on)
            ext_turn(s);
    }
}

static void session(void *arg)
{
    struct shsess *s = arg;
    const char *env[SH_VARS + 1];
    char extra[3][72];
    void (*kick)(void *) = s->kick;
    void *kick_arg = s->kick_arg;
    u32 n = 0, at = (u32)vm_rd16(((u32)vm.loader_psp << 4) + 0x2C) << 4;
    int c;
    if (s->cmd_env) {                           /* (a COMMAND.COM's session: the environment that program had) */
        const char *e;
        for (e = s->cmd_env; *e && n < SH_VARS; e += strlen(e) + 1)
            env[n++] = e;
        at = 0;
    }
    while (at && n < SH_VARS && vm_rd8(at)) {   /* DOS's environment, the master one the loader's PSP has */
        const char *e = (const char *)vm_ptr(at);
        at += strlen(e) + 1;
        if (cmdcom_path() && !strncmp(e, "COMSPEC=", 8)) {      /* (COMSPEC is GLOS's own COMMAND.COM: S4c) */
            static char own[108];
            sh_fmt(own, sizeof own, "COMSPEC=%s", cmdcom_path());
            e = own;
        }
        env[n++] = e;
    }
    if (!s->cmd_env) {                                           /* ... and what GLOS gives a DOS program besides (vm/session.c): the
                                                   time zone, the code page, a Crystal chip's BLASTER */
        static const char *const names[] = { "TZ=", "GLOSCP=", "BLASTER=" };
        char value[64];
        u32 i, k, have;
        for (k = 0; k < 3 && n < SH_VARS; k++) {
            for (i = 0, have = 0; i < n; i++)
                have |= !strncmp(env[i], names[k], strlen(names[k]));
            value[0] = 0;
            if (k == 0 && kcfg_loaded())
                kcfg_get("time", "zone", value, sizeof value);
            else if (k == 1 && kcfg_loaded() && kcfg_get("region", "codepage", value, sizeof value) != 1)
                value[0] = 0;
            else if (k == 2 && mixer_blaster())
                sh_fmt(value, sizeof value, "%s", mixer_blaster());
            if (!have && value[0]) {
                sh_fmt(extra[k], sizeof extra[k], "%s%s", names[k], value);
                env[n++] = extra[k];
            }
        }
    }
    if (s->app_env) {                           /* (2.29) the starting app's variables: one of a name it has
                                                   already in its place, the others after */
        const char *e;
        u32 i;
        for (e = s->app_env; *e; e += strlen(e) + 1) {
            u32 len = (u32)(strchr(e, '=') - e) + 1;
            for (i = 0; i < n && strncmp(env[i], e, len); i++)
                ;
            if (i < n)
                env[i] = e;
            else if (n < SH_VARS)
                env[n++] = e;
            else                                /* (GLOS's review: never dropped unseen; the Terminal's pane then */
                kprintf("GLOS-SHELL env-dropped name=%.*s full=%u\n", (int)len - 1, e, SH_VARS);   /* fails safe) */
        }
    }
    env[n] = 0;
    hold(s);
    ed_init(&s->ed, ed_put, s, (int)s->cols);
    s->starting = 1;
    sh_start(&s->sh, &s->host, env);
    if (s->app_env) {                           /* (2.29) the starter's variables count as this shell's own changes:
                                                   every program it starts has them, a machine's too when the whole
                                                   environment is too big for one (whole_env: the changed alone) */
        const char *e;
        int i;
        for (e = s->app_env; *e; e += strlen(e) + 1) {
            u32 len = (u32)(strchr(e, '=') - e) + 1;
            for (i = 0; i < s->sh.nvars && strncmp(s->sh.vars[i], e, len); i++)
                ;
            if (i < s->sh.nvars)
                s->sh.changed[i] = 1;
            else
                kprintf("GLOS-SHELL env-dropped name=%.*s\n", (int)len - 1, e);
        }
    }
    {
        static u32 ids;                         /* (its pipes' temporary files: not another session's) */
        u32 f = irq_save();
        s->sh.id = ++ids;
        irq_restore(f);
    }
    s->starting = 0;
    if (!strcmp(s->dir, "\\")) {                /* "\": the root of the drive DOS started from (vm_boot_drive:
                                                   Loop A's machines start from a floppy, A: there) */
        s->dir[0] = vm_boot_drive();
        s->dir[1] = ':', s->dir[2] = '\\', s->dir[3] = 0;
    }
    if (s->dir[0]) {
        if (s->tty || s->via || sh_builtin(&s->sh, s->line))
            lfn_probe(s, (s->dir[0] | 32) - 'a');       /* (long names: before its first path is made) */
        sh_folder(&s->sh, s->dir);
        s->folder = 1;
    } else if (s->tty || s->via || sh_builtin(&s->sh, s->line))    /* (a line that is a program's alone asks DOS
                                                   nothing: it is queued behind the program that runs, not held up
                                                   by it; a COMMAND.COM's session is where that program was) */
        folder(s);
    else {                                      /* (N6g.5: ... but natively the system VM's folder is the kernel's to
                                                   read, with no DOS call: a machine started for that line starts
                                                   there, where the system VM's program did) */
        char at[SH_PATH];
        if (vdos_current_folder(at, sizeof at) == 0)
            sh_folder(&s->sh, at);
    }
    if (!s->tty) {                              /* the one line, to its end */
        int idle = 0;
        {                                       /* (N6g.4) a machine's AUTOEXECs first, each CALLed to its end:
                                                   their resident programs that machine's, their SETs the line's */
            const char *p = s->pre;
            while (p && *p && !s->quit && !s->closing) {
                char one[SH_LINE];
                u32 k = 0;
                while (*p && *p != '\n' && k < sizeof one - 1)
                    one[k++] = *p++;
                one[k] = 0;
                if (*p == '\n')
                    p++;
                if (one[0]) {
                    sh_line(&s->sh, one);
                    line_to_end(s);
                }
            }
        }
        sh_line(&s->sh, s->cmd_shell && !s->line[0] ? "VER" : s->line);    /* (COMMAND alone says what it is) */
        for (;;) {
            line_to_end(s);
            if (!s->cmd_shell || s->quit || s->closing || idle > 20)
                break;
            {                                   /* a COMMAND.COM started with no /C: the next line, through that
                                                   program, from its own standard input; until EXIT */
                u8 buf[130];
                u32 n, used;
                memset(buf, 0, sizeof buf);
                req(s);
                call(s, 0, 0x4400, 0, 0, 0);
                if (made(s) != 0)
                    break;
                if (s->q.r[0].dx & 0x80) {      /* a device (the keyboard): DOS's own line input (INT 21h 0Ah) */
                    buf[0] = 127;
                    req(s);
                    s->q.in = buf, s->q.in_len = 2, s->q.in_at = DATA_AT;
                    s->q.out = buf, s->q.out_len = sizeof buf, s->q.out_at = DATA_AT;
                    call(s, 0, 0x0A00, 0, 0, DATA_AT);
                    if (made(s) != 0)
                        break;
                    n = buf[1] < 127 ? buf[1] : 127;
                    buf[2 + n] = 0;
                    cmd_out(s, 0, (const u8 *)"\r\n", 2);
                    idle = n ? 0 : idle + 1;
                    sh_line(&s->sh, (const char *)buf + 2);
                    continue;
                }
                /* A file: a piece read, the line taken from it, and the file set back to the line's end (the
                   programs the line starts read on from there). Its end, or Ctrl+Z, is the shell's end: DOS's
                   line input says Ctrl+C at a file's end for ever (DOS's own COMMAND.COM hangs there). The line
                   is shown, as DOS's line input shows what it reads. */
                req(s);
                s->q.out = buf, s->q.out_len = 128, s->q.out_at = DATA_AT;
                call(s, 0, 0x3F00, 0, 128, DATA_AT);
                if (made(s) != 0 || !(n = s->q.r[0].ax) || n > 128 || buf[0] == 0x1A)
                    break;
                for (used = 0; used < n && buf[used] != '\r' && buf[used] != '\n' && buf[used] != 0x1A; used++)
                    ;
                buf[n] = 0;
                {
                    u32 len = used, back;
                    if (used < n && buf[used] == '\r' && buf[used + 1] == '\n')
                        used += 2;
                    else if (used < n && buf[used] != 0x1A)
                        used++;
                    back = n - used;
                    buf[len] = 0;
                    if (back) {
                        req(s);
                        call(s, 0, 0x4201, 0, 0xFFFF, (u16)(0u - back));
                        if (made(s) != 0)
                            break;
                    }
                    cmd_out(s, 0, buf, len);
                    cmd_out(s, 0, (const u8 *)"\r\n", 2);
                }
                sh_line(&s->sh, (const char *)buf);
            }
        }
        if (s->boot)                            /* (AUTOEXEC.BAT with no terminal: S4d) */
            boot_done(s);
        if (!s->quit)                           /* (a COMMAND.COM's: the last program's exit code, as COMMAND /C
                                                   leaves with under DOS; otherwise the line's own result) */
            s->code = s->via ? s->sh.level : s->sh.errorlevel;
        if (s->via && s->folder)
            cmd_folder(s, s->sh.cwd[s->sh.drive]);
        s->quit = 1;
    } else if (s->boot) {                       /* AUTOEXEC.BAT first, then the prompt (S4d) */
        s->editing = 0;
        sh_line(&s->sh, s->line);
    } else if (s->line && s->line[0]) {         /* (N6g.5) the line at the terminal, then the end */
        s->one = 1;
        s->editing = 0;
        sh_line(&s->sh, s->line);
    } else {
        sh_prompt(&s->sh);
    }
    for (;;) {
        if (s->boot && !s->sh.under_way && !s->job_on && !s->ext_on)
            boot_done(s);
        if (s->one && !s->sh.under_way && !s->job_on && !s->ext_on && !s->quit) {
            s->code = s->sh.errorlevel;         /* (N6g.5: its one line has ended) */
            s->quit = 1;
        }
        if (s->quit || (c = key(s)) == EV_GONE)
            break;
        if (c == EV_JOB && s->nbeside)
            beside_turn(s);
        if (s->job_on) {                        /* a program runs: what is typed is its; what it writes, ours */
            if (c >= 0 && s->fg)
                fg_key(s, c);
            else if (c >= 0)
                job_key(s, c);
            job_turn(s);
            continue;
        }
        if (s->ext_on) {                        /* a command of the server's runs: what is typed waits */
            ext_turn(s);
            continue;
        }
        if (c < 0)
            continue;
        if (s->want_key) {                      /* (PAUSE, "Terminate batch job (Y/N)?": this key is the shell's) */
            s->want_key = 0;
            sh_key(&s->sh, c);
            continue;
        }
        switch (ed_key(&s->ed, (unsigned char)c)) {
        case ED_ENTER:
            s->editing = 0;
            sh_line(&s->sh, s->ed.line);
            break;
        case ED_UP: sh_history(&s->sh, -1); break;
        case ED_DOWN: sh_history(&s->sh, 1); break;
        case ED_TAB: sh_complete(&s->sh, s->ed.line); break;
        case ED_BREAK:
            s->editing = 0;
            sh_prompt(&s->sh);
            break;
        case ED_END:
            s->quit = 1;
            s->code = s->sh.errorlevel;
            break;
        }
    }
    if (s->job_on && s->mjob) {                 /* (the terminal went from under its machine: it ends) */
        {
            u32 f_ = irq_save();

            ndm_set_term(s->mjob, 0);           /* (#84) */
            irq_restore(f_);
        }
        ndm_stop(s->mjob);
        ndm_free(s->mjob);
        s->mjob = 0;
    } else if (s->job_on) {                     /* (the terminal went from under its program) */
        u32 f = irq_save();
        agent_app_kill(s, s->job);
        agent_app_forget(s, s->job);
        irq_restore(f);
    }
    while (s->nbeside)                          /* (apps beside it go on: they are nobody's now) */
        agent_app_forget(s, s->beside[--s->nbeside]);
    if (s->ext_on)
        sshd_ask_gone(s);
    let_go(s);
    if (s->tty)
        kprintf(s->local ? "GLOS-CONSOLE end code=%d%s\n" : "GLOS-SHELL end code=%d%s\n", s->code,
                s->closing ? " terminal=gone" : "");
    s->ended = 1;                               /* (its memory is its terminal's side's from here) */
    kick(kick_arg);
    thread_exit();
}

/* ---- the terminal's side */

static void release(struct shsess *s)
{
    sh_free(&s->sh);                            /* (its shell's variables and history: they were never given back) */
    if (s->line)
        kfree(s->line);
    if (s->cmd_env)
        kfree(s->cmd_env);
    if (s->app_env)
        kfree(s->app_env);
    if (s->pre)
        kfree(s->pre);
    kfree(s);
}

static struct shsess *make(u32 cols, u32 rows, const char *line, const char *dir, void (*kick)(void *), void *arg);

static void *make_via;                  /* (the next session made is a COMMAND.COM's: cmdcom.c alone asks) */
static const char *make_env;
static u8 make_shell;
static u32 make_xfer;
static const char *make_pre;

struct shsess *shsess_cmd(void *via, const char *line, int shell, const char *env, u32 xfer, const char *pre,
                          void (*kick)(void *), void *arg)
{
    struct shsess *s;
    make_via = via, make_env = env, make_shell = (u8)(shell != 0), make_xfer = xfer, make_pre = pre;
    s = make(0, 0, line ? line : "", 0, kick, arg);
    make_via = 0, make_env = 0, make_shell = 0, make_pre = 0;
    return s;
}

struct shsess *shsess_new(u32 cols, u32 rows, void (*kick)(void *), void *arg) { return make(cols, rows, 0, 0, kick, arg); }

static u8 make_local;                   /* (the next session made is the PC's own: lcon's thread alone asks) */
static u8 make_boot;
static u8 make_full;                            /* (N6g.5 part two) shsess_app's full */
static const char *make_env;                    /* (2.29) shsess_app's env */

/* The session that runs AUTOEXEC.BAT as DOS's shell (S4d): the PC's own (cols, rows), or with no terminal
   (cols 0: the screen is not a text screen of ours); the line is the file's path. */
struct shsess *shsess_boot(u32 cols, u32 rows, const char *line, void (*kick)(void *), void *arg)
{
    struct shsess *s;
    make_local = cols != 0, make_boot = 1;
    s = make(cols, rows, line, "\\", kick, arg);
    make_local = make_boot = 0;
    return s;
}

struct shsess *shsess_local(u32 cols, u32 rows, void (*kick)(void *), void *arg)
{
    struct shsess *s;
    make_local = 1;
    s = make(cols, rows, 0, "\\", kick, arg);
    make_local = 0;
    return s;
}

void shsess_note(struct shsess *s, const char *text)
{
    u32 f = irq_save(), n = strlen(text);
    if (s->nnotes == 4) {                       /* (more than it holds: the oldest goes) */
        memmove(s->notes[0], s->notes[1], 3 * sizeof s->notes[0]);
        s->nnotes = 3;
    }
    if (n >= sizeof s->notes[0])
        n = sizeof s->notes[0] - 1;
    memcpy(s->notes[s->nnotes], text, n);
    s->notes[s->nnotes++][n] = 0;
    thread_wake(&s->wq);
    irq_restore(f);
}

void shsess_redraw(struct shsess *s)
{
    u32 f = irq_save();
    s->redraw = 1;
    thread_wake(&s->wq);
    irq_restore(f);
}

struct shsess *shsess_app(u32 cols, u32 rows, const char *line, const char *dir, int full, const char *env,
                          void (*kick)(void *), void *arg)
{
    struct shsess *s;
    u32 f = irq_save();                         /* (make_full and make_env are make()'s alone while it runs) */
    make_full = (u8)(full != 0);
    make_env = env;
    s = make(cols, rows, line, dir, kick, arg);
    make_full = 0, make_env = 0;
    irq_restore(f);
    return s;
}

/* (N6g.5 part two, the owner's choice of 2026-12-08: "Terminal window for desktop-launched DOS programs by default,
   but can be a launcher/shortcut configurable option to start it fullscreen. If launched from a fullscreen
   terminal/app then the DOS program should also start fullscreen.") A program the desktop starts (api2job's), by
   its whole path, that runs in a machine of its own (machine_wanted; a batch file as COMMAND.COM's): the line
   that runs it in a Terminal window of its own instead, TERM -close (its machine seamless there, N6c and N6e;
   planar and VESA modes take the card, N6f), with -full a full-screen machine from its start (full, or its
   profile's screen = full; Alt+Enter brings it to the window). 1 and the line in out; 0: the system VM's, as
   before (a GLOS app, DOS-GL's while the desktop is up, machine = 0, [dos] machines = off, a name with no
   folder, not native). */
int shsess_desktop_line(const char *command, const char *dir, int full, char *out, u32 room)
{
    char path[SH_PATH], home[SH_PATH], own[SH_PATH], v[8];
    const char *e, *b;
    u32 n;
    int bat;

    while (*command == ' ')
        command++;
    for (n = 0; command[n] && command[n] != ' ' && n < sizeof path - 1; n++)
        path[n] = command[n];
    path[n] = 0;
    if (!vdos_on() || !cmdcom_path() || path[0] == 0 || path[1] != ':'
        || path[2] != '\\' || !(b = strrchr(path, '\\')) || !(e = strrchr(b, '.')))
        return 0;
    b++;
    n = (u32)(b - path) > 3 ? (u32)(b - path) - 1 : (u32)(b - path);   /* (its own folder: "C:\\GAMES", "C:\\") */
    memcpy(own, path, n);
    own[n] = 0;
    if (!dir || !dir[0])                        /* (no folder asked: its own, as a profile's empty dir says) */
        dir = own;
    if (!prog_there(path))                      /* (a program that isn't there: no Terminal running it, but the job's
                                                   own "not found". Bench A, 2026-12-14: APITEST machine's m-job-run
                                                   with no JOBTOOL.EXE, taken for a plain DOS program (exe_kind's 0),
                                                   became TERM -close of nothing, whose stuck first call held the
                                                   system VM for an hour) */
        return 0;
    bat = same_word(e, ".BAT");
    if (!(bat ? machine_wanted("COMMAND.COM")
              : (same_word(e, ".EXE") || same_word(e, ".COM")) && machine_wanted(path)))
        return 0;
    if (!bat && kcfg_profile_key(b, "screen", v, sizeof v) == 1 && !strcmp(v, "full"))
        full = 1;
    vm_glos_home(home, sizeof home);
    n = (u32)strlen(home);
    sh_fmt(path, sizeof path, "%s%sTERM.EXE", home, n && home[n - 1] != '\\' ? "\\" : "");
    {                                           /* (no Terminal where GLOS is: the system VM's, as before) */
        const char *rest;
        struct fsv_vol *v = kfile_volume(path, &rest);
        struct fsv_file *f;
        int there = 0;

        if (v && (f = kmalloc(sizeof *f)) != 0) {
            if (fsv_open(v, rest, FSV_READ, FSV_DENY_NONE, f) == 0) {
                there = 1;
                fsv_close(f);
            }
            kfree(f);
        }
        if (!there)
            return 0;
    }
    sh_fmt(out, room, "%s%s%s%s -close %s", path, dir && dir[0] ? " -in " : "", dir && dir[0] ? dir : "",
           full ? " -full" : "", command);
    return strlen(out) < room - 1;
}

/* (N6g.6b's last step; GLOS's (a) of 2026-12-11) A GLOS app the desktop starts (api2job's), by its whole path, that
   runs in a machine of its own: [dos] apps_in_machines on, its EXE's kind 1 (an app linking DOS-GL, 3, stays the
   system VM's), and machine_wanted (its profile's machine = 0 and direct = 1, [dos] machines = off, keep it there).
   Its line is a session's with no terminal (shsess_app, cols 0): no Terminal window, the app's windows its own.
   1 and its folder in dir_out (dir, else its own folder, as shsess_desktop_line's); 0: as before. */
int shsess_desktop_app(const char *command, const char *dir, char *dir_out, u32 room)
{
    char path[SH_PATH];
    const char *e, *b;
    u32 n;

    while (*command == ' ')
        command++;
    for (n = 0; command[n] && command[n] != ' ' && n < sizeof path - 1; n++)
        path[n] = command[n];
    path[n] = 0;
    if (!vdos_on() || !cmdcom_path() || path[0] == 0 || path[1] != ':'
        || path[2] != '\\' || !(b = strrchr(path, '\\')) || !(e = strrchr(b, '.'))
        || !(same_word(e, ".EXE") || same_word(e, ".COM")) || !apps_in_machines() || exe_kind(path) != 1
        || !machine_wanted(path))
        return 0;
    if (dir && dir[0])
        sh_fmt(dir_out, room, "%s", dir);
    else {
        n = (u32)(b - path) > 2 ? (u32)(b - path) : 3;      /* (its own folder: "C:\\GLOS", "C:\\") */
        sh_fmt(dir_out, room, "%.*s", (int)n, path);
    }
    return strlen(dir_out) < room - 1;
}

struct shsess *shsess_exec(const char *line, void (*kick)(void *), void *arg) { return make(0, 0, line, 0, kick, arg); }

static struct shsess *make(u32 cols, u32 rows, const char *line, const char *dir, void (*kick)(void *), void *arg)
{
    static const struct sh_host host = { 0, h_write, h_clear, h_prompted, h_input, h_quit, h_dir_read, h_dir_free,
        h_is_dir, h_stat, h_open, h_read, h_put, h_close, h_mkdir, h_rmdir, h_unlink, h_rename, h_space,
        h_run, h_as_typed,
        own_names, own_help, h_extra, h_alloc, h_free, h_seek, h_key, h_stop, h_io, h_setattr, h_serial, h_setlabel, h_mem,
        h_mem_blocks, h_term_size, h_setting, h_fsinfo, h_own_program, h_check, h_own_machine };
    struct shsess *s;
    if (!(s = kmalloc(sizeof *s)))
        return 0;
    memset(s, 0, sizeof *s);
    if (line) {
        if (strlen(line) >= SH_LINE || !(s->line = kmalloc((u32)strlen(line) + 1))) {
            kfree(s);
            return 0;
        }
        strcpy(s->line, line);
    }
    s->host = host;
    s->host.ctx = s;
    s->via = make_via;
    if (make_pre && make_pre[0] && (s->pre = kmalloc((u32)strlen(make_pre) + 1)) != 0)
        strcpy(s->pre, make_pre);               /* (N6g.4: a machine's AUTOEXECs' CALLs, run first) */
    s->cmd_shell = make_shell;
    s->cmd_xfer = make_xfer;
    if (make_env) {                             /* (its COMMAND.COM's environment: strings to a second NUL) */
        u32 n = 0;
        while (make_env[n] || make_env[n + 1])
            n++;
        if ((s->cmd_env = kmalloc(n + 2)) != 0)
            memcpy(s->cmd_env, make_env, n + 2);
    }
    if (dir && strlen(dir) < sizeof s->dir)
        strcpy(s->dir, dir);
    s->kick = kick;
    s->kick_arg = arg;
    s->tty = cols != 0;
    s->local = make_local;
    s->boot = make_boot;
    s->full_start = make_full;
    if (make_env && *make_env) {                /* (2.29: its starter's variables, kept until the session starts) */
        u32 k = 0;
        while (make_env[k] || make_env[k + 1])
            k++;
        if ((s->app_env = kmalloc(k + 2)) != 0)
            memcpy(s->app_env, make_env, k + 2);
    }
    s->cols = cols ? cols : 80, s->rows = rows ? rows : 24;
    s->page = kcfg_region()->codepage ? kcfg_region()->codepage : 437;
    if (!thread_create_sized("shell", PRIO_NORMAL, session, s, SHELL_STACK)) {
        release(s);
        return 0;
    }
    if (!line)
        kprintf(s->local ? "GLOS-CONSOLE begin screen=%ux%u page=%d\n" : "GLOS-SHELL begin terminal=%ux%u page=%d\n", cols,
                rows, s->page);                 /* (the PC's own screen's session by another name: lcon.c) */
    return s;
}

u32 shsess_read(struct shsess *s, int stream, u8 *buf, u32 room)
{
    const u8 *ring = stream ? s->err : s->out;
    volatile u32 *head = stream ? &s->eh : &s->oh, *tail = stream ? &s->et : &s->ot;
    u32 size = stream ? ERR_RING : OUT_RING, f = irq_save(), n = *tail - *head, i;
    if (n > room)
        n = room;
    for (i = 0; i < n; i++)
        buf[i] = ring[(*head + i) % size];
    *head += n;
    if (n)
        thread_wake(&s->wq);
    irq_restore(f);
    return n;
}

u32 shsess_waiting(const struct shsess *s) { return (s->ot - s->oh) + (s->et - s->eh); }

u32 shsess_write(struct shsess *s, const u8 *d, u32 n)
{
    if (s->ext_on && !s->sh.ext_in[0] && sshd_ask_wants(s))
        return sshd_ask_input(s, d, n, 1);      /* (C3d) the server's command takes what is typed (nc) */
    u32 f = irq_save(), room = IN_RING - (s->it - s->ih), i, k = 0;
    if (n > room)
        n = room;
    for (i = 0; i < n; i++) {
        if (d[i] == 3 && s->ext_on) {           /* (C3b) Ctrl+C while a command of the server's runs (PING -t,
                                                   TRACERT): that command is told; in a batch file the shell asks
                                                   "Terminate batch job (Y/N)?" after it, as Windows' does */
            sshd_ask_break(s);
            if (s->sh.nbat)
                s->stopped = 1;
            continue;
        }
        s->in[(s->it + k++) % IN_RING] = d[i];
    }
    s->it += k;
    thread_wake(&s->wq);
    irq_restore(f);
    return n;
}

u32 shsess_feed(struct shsess *s, int stream, const u8 *d, u32 n)
{
    u32 f = irq_save(), room = EXT_RING - (s->xt[stream] - s->xh[stream]), i;
    if (n > room)
        n = room;
    for (i = 0; i < n; i++)
        s->ext[stream][(s->xt[stream] + i) % EXT_RING] = d[i];
    s->xt[stream] += n;
    s->ext_evt = 1;
    thread_wake(&s->wq);
    irq_restore(f);
    return n;
}

/* (C3d) The server's command has taken input: the session looks again (more of its < file, what was typed). */
void shsess_poke(struct shsess *s)
{
    u32 f = irq_save();
    s->ext_evt = 1;
    thread_wake(&s->wq);
    irq_restore(f);
}

int shsess_tty(const struct shsess *s) { return s->tty; }
int shsess_ext_in(const struct shsess *s) { return s->ext_on && s->sh.ext_in[0]; }

void shsess_fed(struct shsess *s, int code)
{
    u32 f = irq_save();
    s->ext_code = code;
    s->ext_done = 1;
    s->ext_evt = 1;
    thread_wake(&s->wq);
    irq_restore(f);
}

void shsess_size(const struct shsess *s, u32 *cols, u32 *rows)
{
    *cols = s->cols, *rows = s->rows;
}

void shsess_resize(struct shsess *s, u32 cols, u32 rows)
{
    u32 f = irq_save();
    s->cols = cols, s->rows = rows;
    s->resized = 1;
    thread_wake(&s->wq);
    irq_restore(f);
}

/* ---- a GLOS_INIT_TERMINAL app's side (SYS's TERMINAL: kernel/app/api2sys.c), interrupts off. s is the session
   the agent's job says; seq the job's number. 0 if the terminal isn't that app's (any more). */
int shsess_term_is(struct shsess *s, u32 seq, u32 *cols, u32 *rows)
{
    if (!s->tty || !s->job_on || s->job != seq || s->closing || s->ended)
        return 0;
    if (!s->fg) {                               /* (its first call comes before the session has seen that its
                                                   program is an app: the terminal is the app's from here) */
        s->fh = s->ft = 0;
        s->fg = 1;
    }
    *cols = s->cols, *rows = s->rows;
    return 1;
}

u32 shsess_term_read(struct shsess *s, u8 *buf, u32 room)
{
    u32 n = 0;
    int was_full = s->ft - s->fh >= sizeof s->fgin;
    while (n < room && s->fh != s->ft)
        buf[n++] = s->fgin[s->fh++ % sizeof s->fgin];
    if (was_full && n)
        thread_wake(&s->wq);                    /* (room again: the session's thread has more for it) */
    return n;
}

u32 shsess_term_write(struct shsess *s, const u8 *d, u32 n)    /* what there is room for: the bytes taken */
{
    u32 room = OUT_RING - (s->ot - s->oh), i;
    if (n > room)
        n = room;
    for (i = 0; i < n; i++)
        s->out[(s->ot + i) % OUT_RING] = d[i];
    s->ot += n;
    if (n) {
        s->out_cr = d[n - 1] == '\r';
        s->out_mid = d[n - 1] != '\r' && d[n - 1] != '\n';
        s->out_text = d[n - 1] != '\n';
        s->eat_lf = 0;
        s->nmid = 0;                            /* (an app's own bytes: a line of them is not written again) */
        s->mid_bad = s->out_mid;
        s->kick(s->kick_arg);
    }
    return n;
}

int shsess_was_app(const struct shsess *s) { return s->was_app; }

int shsess_ended(const struct shsess *s, int *code)
{
    if (!s->ended)
        return 0;
    *code = s->code;
    return 1;
}

/* (sshd's shell_drop, the terminal gone: a client's close, or `glos ssh reset`) The session's own end kills its
   program, but at its thread's next turn: the VM, done with the job before it, had begun a queued one by then, and
   a program its client had already left ran (sshreset's queued WAITSEC, 2026-12-05). Killed or taken off the queue
   here, at once; the end's kill after it finds it ended. A machine's job is the session's own to stop. */
void shsess_kill_job(struct shsess *s)
{
    u32 f = irq_save();
    if (!s->ended && s->job_on && !s->mjob)
        agent_app_kill(s, s->job);
    irq_restore(f);
}

void shsess_free(struct shsess *s)
{
    u32 f = irq_save();
    if (s->ended) {
        irq_restore(f);
        release(s);
        return;
    }
    s->closing = 1;
    s->next = leaving;
    leaving = s;
    thread_wake(&s->wq);
    irq_restore(f);
}

void shsess_turn(void)
{
    struct shsess **p = &leaving, *s;
    while ((s = *p) != 0) {
        if (s->ended) {
            *p = s->next;
            release(s);
        } else {
            p = &s->next;
        }
    }
}
