/* The toolkit's checks of settings (include/glos/gui.h; docs/v1/toolkit-parity-plan.md 3, step V3): gui_check_fn's an
 * app gives a widget by gui_set_check. A setting's (cfg_check, so that a field checks exactly as SET will), the
 * settings' classes' (cfg_check_class: a host's name, an address, a host and port). Each takes ctx NULL (a value is
 * wanted: an empty one is wrong) or GUI_CHECK_OPTIONAL (an empty one is right). A setting's is given by name
 * (gui_check_setting(w, section, key)): the toolkit finds it in its own schema (cfg_find; in GUI.SHL its private copy,
 * the running GLOS's), so struct cfg_key never crosses the toolkit's ABI (the shared toolkit plan's As built (S3)).
 * Their own file: an app that gives none links nothing of the settings' code. The checks of names and numbers that
 * need none of it (a port, a DOS name, a path, a server) are checkname.c's (V4). */
#include <stdio.h>

#include "glos/config.h"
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

static int said(char *why)                      /* -1, cfg's reason (a line's end: "letters, digits ...") begun with
                                                   a capital, as a mark shows a sentence */
{
    if (why[0] >= 'a' && why[0] <= 'z')
        why[0] = (char)(why[0] - 0x20);
    return -1;
}

static int by_class(const char *cls, const char *text, char *why, int room, void *ctx)
{
    if (empty(text, why, room, ctx))
        return ctx == GUI_CHECK_OPTIONAL ? 0 : -1;
    return cfg_check_class(cls, text, why, room) == 0 ? 0 : said(why);
}

/* As SET checks it: a setting of lines (CFG_ENV: an editor's) line by line, as the Control Panel and a binding give
   them to SET (no CRs, no empty lines: parity plan V4); any other as it is. */
static int setting_check(struct gui_widget *w, const char *text, char *why, int room, void *ctx)
{
    const struct cfg_key *k = ctx;
    const char *p, *e;
    (void)w;
    if (k->type != CFG_ENV)
        return cfg_check(k, text, why, room) == 0 ? 0 : said(why);
    for (p = text; *p; p = *e ? e + 1 : e) {
        char one[512];
        int n;
        for (e = p; *e && *e != '\n'; e++)
            ;
        for (n = 0; p + n < e && n < (int)sizeof one - 1; n++)
            one[n] = p[n];
        while (n && one[n - 1] == '\r')
            n--;
        one[n] = 0;
        if (n && cfg_check(k, one, why, room) != 0)
            return said(why);
    }
    return 0;
}

int gui_check_setting(struct gui_widget *w, const char *section, const char *key)
{
    const struct cfg_key *k = section && key ? cfg_find(section, key) : NULL;
    if (!w || !k)
        return -1;
    gui_set_check(w, setting_check, (void *)k);
    return 0;
}

int gui_check_host(struct gui_widget *w, const char *text, char *why, int room, void *ctx)
{
    (void)w;
    return by_class("host", text, why, room, ctx);
}

int gui_check_hostport(struct gui_widget *w, const char *text, char *why, int room, void *ctx)
{
    (void)w;
    return by_class("hostport", text, why, room, ctx);
}

int gui_check_ipv4(struct gui_widget *w, const char *text, char *why, int room, void *ctx)
{
    (void)w;
    return by_class("ipaddr", text, why, room, ctx);
}
