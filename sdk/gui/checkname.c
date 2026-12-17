/* The toolkit's checks of names and numbers (include/glos/gui.h; docs/v1/toolkit-parity-plan.md 3, steps V3 and V4):
 * a port's, a DOS name's, a path's and (V4) a server's, gui_check_fn's an app gives a widget by gui_set_check. Each
 * takes ctx NULL (a value is wanted: an empty one is wrong) or GUI_CHECK_OPTIONAL (an empty one is right). Apart from
 * checks.c, whose checks are the settings' (cfg_check, cfg_check_class): an app that uses only these, linked with
 * libgui.a, links nothing of the settings' code (cfg.o and tz.o, 40 KB; V4 split them so: the Terminal's, Chat's and
 * Files' forms). */
#include <stdio.h>

#include "guiint.h"

/* 1 if text is empty (right with GUI_CHECK_OPTIONAL, else wrong: the reason in why), 0 if it isn't */
static int empty(const char *text, char *why, int room, void *ctx)
{
    if (text[0])
        return 0;
    if (ctx != GUI_CHECK_OPTIONAL)
        snprintf(why, (size_t)room, "%s", GUI_T("Can't be empty"));
    return 1;
}

/* 1 if s is an IPv4 address: four numbers from 0 to 255 between dots, each of one to three digits */
static int ipv4(const char *s)
{
    int part;
    for (part = 0; part < 4; part++) {
        int n = 0, digits = 0;
        for (; *s >= '0' && *s <= '9' && digits < 4; s++, digits++)
            n = n * 10 + (*s - '0');
        if (!digits || digits > 3 || n > 255 || *s != (part < 3 ? '.' : 0))
            return 0;
        if (part < 3)
            s++;
    }
    return 1;
}

int gui_check_port(struct gui_widget *w, const char *text, char *why, int room, void *ctx)
{
    long port = 0;
    const char *p;
    (void)w;
    if (empty(text, why, room, ctx))
        return ctx == GUI_CHECK_OPTIONAL ? 0 : -1;
    for (p = text; *p >= '0' && *p <= '9' && port <= 65535; p++)
        port = port * 10 + (*p - '0');
    if (*p || port < 1 || port > 65535) {
        snprintf(why, (size_t)room, "%s", GUI_T("A port is a number from 1 to 65535"));
        return -1;
    }
    return 0;
}

/* A DOS name: up to eight characters, a dot and up to three more; letters, digits and DOS's ! # $ % & ' ( ) - @ ^ _
   ` { } ~ (and bytes from 128 up, a code page's letters). */
static int dos_char(unsigned char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c >= 128
           || (c && strchr("!#$%&'()-@^_`{}~", c));
}

static int dos_name(const char *s, int n)       /* s's first n bytes a DOS name */
{
    int i, base = 0, ext = -1;
    if (n <= 0 || (n == 1 && s[0] == '.') || (n == 2 && s[0] == '.' && s[1] == '.'))
        return n > 0;
    for (i = 0; i < n; i++) {
        if (s[i] == '.') {
            if (ext >= 0 || !base)
                return 0;
            ext = 0;
        } else if (!dos_char((unsigned char)s[i])) {
            return 0;
        } else if (ext >= 0) {
            if (++ext > 3)
                return 0;
        } else if (++base > 8) {
            return 0;
        }
    }
    return base > 0;
}

int gui_check_dosname(struct gui_widget *w, const char *text, char *why, int room, void *ctx)
{
    (void)w;
    if (empty(text, why, room, ctx))
        return ctx == GUI_CHECK_OPTIONAL ? 0 : -1;
    if (!dos_name(text, (int)strlen(text)) || !strcmp(text, ".") || !strcmp(text, "..")) {
        snprintf(why, (size_t)room, "%s", GUI_T("A DOS name: up to 8 letters or digits, a dot and 3 (NOTES.TXT)"));
        return -1;
    }
    return 0;
}

/* A DOS path: an optional drive (C:), then names (each a DOS name, or . or ..) between backslashes; at most 260
   characters. */
int gui_check_path(struct gui_widget *w, const char *text, char *why, int room, void *ctx)
{
    const char *p = text, *e;
    (void)w;
    if (empty(text, why, room, ctx))
        return ctx == GUI_CHECK_OPTIONAL ? 0 : -1;
    if (((p[0] | 0x20) >= 'a' && (p[0] | 0x20) <= 'z') && p[1] == ':')
        p += 2;
    if (*p == '\\')
        p++;
    for (; *p; p = *e ? e + 1 : e) {
        for (e = p; *e && *e != '\\'; e++)
            ;
        if (!dos_name(p, (int)(e - p)) && !(e == p && !*e))     /* (a backslash at the end: a folder) */
            break;
    }
    if (*p || strlen(text) > 260) {
        snprintf(why, (size_t)room, "%s", GUI_T("Not a DOS path (as C:\\GLOS\\NOTES.TXT)"));
        return -1;
    }
    return 0;
}

/* (V4) A server: a computer's name on the network, its parts between dots each letters, digits and hyphens (not at
   a part's ends), 63 characters a part and 253 in all (irc.libera.chat); or, all its parts numbers, an IPv4 address
   (192.168.1.5). No port, no user: a connection's host field (the Terminal's sessions, Chat's server, Files'
   computers). */
int gui_check_server(struct gui_widget *w, const char *text, char *why, int room, void *ctx)
{
    const char *p = text, *part = text;
    int digits = 1;
    (void)w;
    if (empty(text, why, room, ctx))
        return ctx == GUI_CHECK_OPTIONAL ? 0 : -1;
    for (;; p++) {
        unsigned char c = (unsigned char)*p;
        if (!c || c == '.') {
            if (p == part || p - part > 63 || part[0] == '-' || p[-1] == '-')
                break;
            if (!c)
                break;
            part = p + 1;
        } else if (c >= '0' && c <= '9') {
            continue;
        } else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-') {
            digits = 0;
        } else {
            break;
        }
    }
    if (*p || p == part || p - part > 63 || part[0] == '-' || p[-1] == '-' || p - text > 253) {
        snprintf(why, (size_t)room, "%s", GUI_T("A computer's name or address (irc.libera.chat, 192.168.1.5)"));
        return -1;
    }
    if (digits && !ipv4(text)) {                /* (numbers alone: an address, a.b.c.d) */
        snprintf(why, (size_t)room, "%s", GUI_T("An address is four numbers from 0 to 255 (192.168.1.5)"));
        return -1;
    }
    return 0;
}
