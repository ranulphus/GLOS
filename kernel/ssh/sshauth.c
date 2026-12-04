/* Password logins and the host key made at first start (the owner, 2026-12-03, by the question tool: "Yes, build
 * it"; ROSS's SETUP.EXE writes KEYS\PASSWD and KEYS\SEED.BIN and no host key).
 *
 * - KEYS\PASSWD (beside GLOS's files): one line, glos:pbkdf2-sha256:ITERATIONS:SALT:HASH (kernel/ssh/sshbuf.h),
 *   read by the config thread as GLOS starts. Password logins as glos are taken while it was read and [ssh]
 *   passwords isn't off; keys go on as before.
 * - Guessing slowed: a wrong password is answered a second late and three end a connection (kernel/ssh/ssh.c);
 *   an address with nine wrong ones in ten minutes is refused for 30 s (sshd.c's accept asks sshauth_held).
 * - With no KEYS\HOSTKEY, SSH starts off and, once there is a network (sshd_net_start wakes it), the config
 *   thread makes an ed25519 key when there is randomness enough (KEYS\SEED.BIN's, which SETUP fills from the typing's timing, and the interrupts' since): KEYS\HOSTKEY
 *   in OpenSSH's format and KEYS\HOSTKEY.PUB, then SSH takes connections. Every install is a host of its own. */
#include <string.h>
#include "types.h"
#include "kprintf.h"
#include "sched.h"
#include "timer.h"
#include "dos.h"
#include "kcfg.h"
#include "random.h"
#include "randombytes.h"
#include "crypto_sign_ed25519.h"
#include "sshbuf.h"
#include "ssh.h"
#include "sshauth.h"

static struct waitq q;
static struct ssh_passwd pw;
static volatile u8 pw_have;

/* ---- files, through the DOS server (the config thread's, as secrets.c's) */

static int dos_wait(struct dos_req *r)
{
    if (dos_post(r) != 0)
        return -1;
    while (r->state != DR_DONE)
        thread_wait(&q, timer_ticks() + 64);
    return r->error ? -1 : 0;
}

static int file_read(const char *path, u8 *out, u32 room)
{
    struct dos_req r;
    u16 h;
    memset(&r, 0, sizeof r);
    r.n = 1;
    r.r[0].ax = 0x3D00, r.r[0].ds = DOS_XFER;
    r.in = (const u8 *)path, r.in_len = strlen(path) + 1;
    if (dos_wait(&r) != 0)
        return -1;
    h = r.r[0].ax;
    memset(&r, 0, sizeof r);
    r.n = 2;
    r.r[0].ax = 0x3F00, r.r[0].bx = h, r.r[0].cx = (u16)room, r.r[0].ds = DOS_XFER;
    r.r[1].ax = 0x3E00, r.r[1].bx = h;
    r.out = out, r.out_len = room;
    if (dos_wait(&r) != 0 && r.ran < 1)
        return -1;
    return r.r[0].ax;
}

static int file_write(const char *path, const void *data, u32 n)
{
    struct dos_req r;
    u16 h;
    memset(&r, 0, sizeof r);
    r.n = 1;
    r.r[0].ax = 0x3C00, r.r[0].ds = DOS_XFER;
    r.in = (const u8 *)path, r.in_len = strlen(path) + 1;
    if (dos_wait(&r) != 0)
        return -1;
    h = r.r[0].ax;
    memset(&r, 0, sizeof r);
    r.n = 2;
    r.r[0].ax = 0x4000, r.r[0].bx = h, r.r[0].cx = (u16)n, r.r[0].ds = DOS_XFER;
    r.r[1].ax = 0x3E00, r.r[1].bx = h;
    r.in = data, r.in_len = n;
    return dos_wait(&r) == 0 && r.r[0].ax == n ? 0 : -1;
}

static void keys_path(char *out, u32 room, const char *name)
{
    char dir[96];
    kcfg_dir(dir, sizeof dir);
    ksnprintf(out, room, "%s\\KEYS%s%s", dir, name[0] ? "\\" : "", name);
}

/* ---- passwords */

void sshauth_load(void)
{
    char path[128];
    u8 text[256];
    struct ssh_passwd p;
    int n;
    keys_path(path, sizeof path, "PASSWD");
    n = file_read(path, text, sizeof text);
    if (n <= 0) {
        pw_have = 0;
        return;                                 /* (none: keys alone, as before) */
    }
    if (ssh_parse_passwd((const char *)text, (u32)n, &p) != 0) {
        pw_have = 0;
        kprintf("GLOS-WARN ssh-passwd unreadable file=\"%s\": keys alone\n", path);
    } else {
        pw = p;
        pw_have = 1;
        kprintf("GLOS-SSH password set iterations=%u\n", p.iters);
    }
    memset(text, 0, sizeof text);
    memset(&p, 0, sizeof p);
}

/* (an address's wrong passwords: nine in ten minutes, then 30 s refused) */
#define SRC_N     8
#define SRC_FAILS 9
#define SRC_SPAN  (600u * 1024)
#define SRC_HOLD  (30u * 1024)
static struct { u32 ip, fails, first, held_until; } src[SRC_N];

int sshauth_held(u32 ip)
{
    u32 i, now = timer_ticks();
    for (i = 0; i < SRC_N; i++)
        if (src[i].ip == ip && src[i].held_until && (s32)(src[i].held_until - now) > 0)
            return 1;
    return 0;
}

static void failed(u32 ip)
{
    u32 i, now = timer_ticks(), old = 0;
    for (i = 0; i < SRC_N && src[i].ip != ip; i++)
        ;
    if (i == SRC_N) {                           /* (a new address: the slot longest unused) */
        for (i = 0; i < SRC_N; i++)
            if (!src[i].ip || (s32)(src[old].first - src[i].first) > 0)
                old = i;
        i = old;
        memset(&src[i], 0, sizeof src[i]);
        src[i].ip = ip;
    }
    if (!src[i].fails || now - src[i].first > SRC_SPAN)
        src[i].fails = 0, src[i].first = now;
    if (++src[i].fails >= SRC_FAILS) {
        src[i].fails = 0;
        src[i].held_until = (now + SRC_HOLD) | 1;
        kprintf("GLOS-SSH hold ip=%u.%u.%u.%u seconds=30 why=passwords\n", ip & 0xFF, (ip >> 8) & 0xFF,
                (ip >> 16) & 0xFF, ip >> 24);
    }
}

int sshauth_password(u32 ip, const u8 *p, u32 len)
{
    char v[8];
    int ok;
    if (!pw_have || (kcfg_get("ssh", "passwords", v, sizeof v) >= 0 && !strcmp(v, "off")))
        return -1;
    if (!p)
        return 1;
    ok = ssh_passwd_check(&pw, p, len);
    if (!ok)
        failed(ip);
    return ok;
}

/* ---- the host key made at first start */

#define EVENTS_SEEDED 64                        /* (interrupts' timing on top of SETUP's seed) */
#define EVENTS_ALONE  1024                      /* (with no seed: a 486's timing is the tick's alone, coarse) */
#define EVENTS_WAIT   (30u * 1024)              /* (ticks to wait for them at most) */

int sshauth_due(void)
{
    int seeded;
    return sshd_hostkey_wanted(&seeded);
}

void sshauth_hostkey_first(void)
{
    static char text[1024], pub[160];
    char path[128], host[24], comment[32], fp[48];
    u8 sk[64], pk[32];
    u32 since = timer_ticks(), check, n, m;
    int seeded, e1, e2;
    if (!sshd_hostkey_wanted(&seeded))
        return;
    while (random_events() < (u32)(seeded ? EVENTS_SEEDED : EVENTS_ALONE) && timer_ticks() - since < EVENTS_WAIT)
        thread_wait(&q, timer_ticks() + 256);
    if (!seeded || random_events() < EVENTS_SEEDED)
        kprintf("GLOS-WARN ssh-hostkey-thin seeded=%d events=%u: made all the same\n", seeded, random_events());
    crypto_sign_ed25519_keypair(pk, sk);
    randombytes(&check, sizeof check);
    if (kcfg_get("net", "hostname", host, sizeof host) < 0 || !host[0])
        strcpy(host, "glos");
    ksnprintf(comment, sizeof comment, "glos@%s", host);
    n = ssh_format_privkey(text, sizeof text, sk, pk, check, comment);
    m = ssh_format_pubkey(pub, sizeof pub, pk, comment);
    /* (in use at once, saved after: the save waits for DOS, which a full-screen program the start's AUTOEXEC.BAT
       runs holds until it ends; SSH refused every connection meanwhile, "no-hostkey-yet": ROSS's SETUP case,
       2026-12-04. A start that ends before the save makes another key at the next) */
    ssh_key_fingerprint(fp, pk);
    sshd_hostkey(sk, pk);                       /* (in use before it is said: a client that connects on the line was
                                                   refused, no-hostkey-yet, in the moment between: sshbusy on
                                                   devserver, 2026-12-04) */
    memset(sk, 0, sizeof sk);
    kprintf("GLOS-SSH hostkey made key=SHA256:%s seeded=%d events=%u ticks=%u\n", fp, seeded, random_events(),
            timer_ticks() - since);
    dos_hold();
    keys_path(path, sizeof path, "");
    {
        struct dos_req r;                       /* (KEYS\ made if it isn't there: its failure is nothing) */
        memset(&r, 0, sizeof r);
        r.n = 1;
        r.r[0].ax = 0x3900, r.r[0].ds = DOS_XFER;
        r.in = (const u8 *)path, r.in_len = strlen(path) + 1;
        dos_wait(&r);
    }
    keys_path(path, sizeof path, "HOSTKEY");
    e1 = n ? file_write(path, text, n) : -1;
    keys_path(path, sizeof path, "HOSTKEY.PUB");
    e2 = m ? file_write(path, pub, m) : -1;
    dos_release();
    memset(text, 0, sizeof text);
    if (e1 || e2)
        kprintf("GLOS-WARN ssh-hostkey-unsaved hostkey=%d pub=%d: this start's alone\n", e1, e2);
    else
        kprintf("GLOS-SSH hostkey saved ticks=%u\n", timer_ticks() - since);
}
