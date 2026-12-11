/* Gemini's and Gopher's pages as HTML (gemtext.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gemtext.h"

struct out {
    char *b;
    unsigned long n, room;
    int failed;
};

static void put(struct out *o, const char *s, unsigned long n)
{
    if (o->failed)
        return;
    if (o->n + n + 1 > o->room) {
        unsigned long room = o->room ? o->room : 4096;
        char *b;
        while (room < o->n + n + 1)
            room *= 2;
        if (!(b = realloc(o->b, room))) {
            o->failed = 1;
            return;
        }
        o->b = b, o->room = room;
    }
    memcpy(o->b + o->n, s, n);
    o->n += n;
    o->b[o->n] = 0;
}

static void puts_(struct out *o, const char *s) { put(o, s, strlen(s)); }

static void esc(struct out *o, const char *s, unsigned long n)       /* text or an attribute's value, escaped */
{
    unsigned long i, from = 0;
    for (i = 0; i < n; i++) {
        const char *e = s[i] == '&' ? "&amp;" : s[i] == '<' ? "&lt;" : s[i] == '>' ? "&gt;" : s[i] == '"' ? "&quot;"
                      : s[i] == 0 ? " " : NULL;
        if (e) {
            put(o, s + from, i - from);
            puts_(o, e);
            from = i + 1;
        }
    }
    put(o, s + from, n - from);
}

static char *done(struct out *o, unsigned long *out_n)
{
    if (o->failed || !o->b) {
        free(o->b);
        return NULL;
    }
    if (out_n)
        *out_n = o->n;
    return o->b;
}

static int blank(char c) { return c == ' ' || c == '\t'; }

/* ---- text/gemini */

char *gemtext_html(const char *text, unsigned long n, unsigned long *out_n)
{
    struct out o = { 0, 0, 0, 0 };
    unsigned long at = 0;
    int pre = 0, list = 0, titled = 0;
    puts_(&o, "<!DOCTYPE html><html><head><meta charset=\"utf-8\"></head><body>\n");
    while (at < n) {
        unsigned long end = at, len;
        const char *l = text + at;
        while (end < n && text[end] != '\n')
            end++;
        len = end - at;
        if (len && l[len - 1] == '\r')
            len--;
        at = end < n ? end + 1 : end;
        if (len >= 3 && !strncmp(l, "```", 3)) {        /* preformatted, on or off (the rest of the line is its alt) */
            if (list)
                puts_(&o, "</ul>\n"), list = 0;
            puts_(&o, pre ? "</pre>\n" : "<pre>");
            pre = !pre;
            continue;
        }
        if (pre) {
            esc(&o, l, len);
            puts_(&o, "\n");
            continue;
        }
        if (len >= 2 && l[0] == '*' && l[1] == ' ') {
            if (!list)
                puts_(&o, "<ul>\n"), list = 1;
            puts_(&o, "<li>");
            esc(&o, l + 2, len - 2);
            puts_(&o, "</li>\n");
            continue;
        }
        if (list)
            puts_(&o, "</ul>\n"), list = 0;
        if (len >= 2 && l[0] == '=' && l[1] == '>') {
            unsigned long u = 2, ue, lb;
            while (u < len && blank(l[u]))
                u++;
            ue = u;
            while (ue < len && !blank(l[ue]))
                ue++;
            lb = ue;
            while (lb < len && blank(l[lb]))
                lb++;
            if (ue == u) {                      /* ("=>" and nothing: a line as it is) */
                puts_(&o, "<p>");
                esc(&o, l, len);
                puts_(&o, "</p>\n");
                continue;
            }
            puts_(&o, "<p><a href=\"");
            esc(&o, l + u, ue - u);
            puts_(&o, "\">");
            if (lb < len)
                esc(&o, l + lb, len - lb);
            else
                esc(&o, l + u, ue - u);
            puts_(&o, "</a></p>\n");
            continue;
        }
        if (len && l[0] == '#') {
            int level = 1;
            unsigned long s = 1;
            char tag[8];
            while (s < len && l[s] == '#' && level < 3)
                level++, s++;
            while (s < len && blank(l[s]))
                s++;
            if (!titled && s < len) {
                puts_(&o, "<title>");
                esc(&o, l + s, len - s);
                puts_(&o, "</title>\n");
                titled = 1;
            }
            snprintf(tag, sizeof tag, "<h%d>", level);
            puts_(&o, tag);
            esc(&o, l + s, len - s);
            snprintf(tag, sizeof tag, "</h%d>\n", level);
            puts_(&o, tag);
            continue;
        }
        if (len && l[0] == '>') {
            unsigned long s = 1;
            while (s < len && blank(l[s]))
                s++;
            puts_(&o, "<blockquote>");
            esc(&o, l + s, len - s);
            puts_(&o, "</blockquote>\n");
            continue;
        }
        if (!len)
            continue;
        puts_(&o, "<p>");
        esc(&o, l, len);
        puts_(&o, "</p>\n");
    }
    if (pre)
        puts_(&o, "</pre>\n");
    if (list)
        puts_(&o, "</ul>\n");
    puts_(&o, "</body></html>\n");
    return done(&o, out_n);
}

int gemini_header(const char *line, unsigned long n, int *status, char *meta, size_t room)
{
    unsigned long i = 2, end;
    if (n < 2 || line[0] < '1' || line[0] > '6' || line[1] < '0' || line[1] > '9')
        return -1;
    if (n > 2 && line[2] != ' ' && line[2] != '\r' && line[2] != '\n')
        return -1;
    *status = (line[0] - '0') * 10 + (line[1] - '0');
    while (i < n && line[i] == ' ')
        i++;
    end = i;
    while (end < n && line[end] != '\r' && line[end] != '\n')
        end++;
    if (room) {
        size_t k = end - i < room - 1 ? end - i : room - 1;
        memcpy(meta, line + i, k);
        meta[k] = 0;
    }
    return 0;
}

/* ---- Gopher */

static int hexv(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static void unescape(const char *s, size_t n, char *out, size_t room)
{
    size_t i, k = 0;
    if (!room)
        return;
    for (i = 0; i < n && k + 1 < room; i++) {
        if (s[i] == '%' && i + 2 < n && hexv(s[i + 1]) >= 0 && hexv(s[i + 2]) >= 0) {
            out[k++] = (char)(hexv(s[i + 1]) * 16 + hexv(s[i + 2]));
            i += 2;
        } else {
            out[k++] = s[i];
        }
    }
    out[k] = 0;
}

void gopher_split(const char *path, const char *query, int has_query, char *type, char *selector, char *words,
                  size_t room)
{
    const char *p = path, *tab;
    size_t n;
    *type = '1';
    if (room)
        selector[0] = words[0] = 0;
    if (*p == '/')
        p++;
    if (!*p)
        return;
    *type = *p++;
    n = strlen(p);
    tab = strstr(p, "%09");
    if (tab) {                                  /* (a search's words in the path, after an escaped tab) */
        unescape(p, (size_t)(tab - p), selector, room);
        unescape(tab + 3, strlen(tab + 3), words, room);
        return;
    }
    unescape(p, n, selector, room);
    if (has_query && query)
        unescape(query, strlen(query), words, room);
}

void gemini_escape(const char *text, char *out, size_t room)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t k = 0;
    const unsigned char *s = (const unsigned char *)text;
    if (!room)
        return;
    for (; *s; s++) {
        int plain = (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '-'
                    || *s == '.' || *s == '_' || *s == '~' || *s == '/';
        if (plain) {
            if (k + 1 >= room)
                break;
            out[k++] = (char)*s;
        } else {
            if (k + 3 >= room)
                break;
            out[k++] = '%', out[k++] = hex[*s >> 4], out[k++] = hex[*s & 15];
        }
    }
    out[k] = 0;
}

/* A menu line's fields, split at its tabs (at most 4: what Gopher+ adds after them is left). */
static int fields(const char *l, unsigned long len, const char **f, unsigned long *fl)
{
    int k = 0;
    unsigned long i, from = 0;
    for (i = 0; i <= len && k < 4; i++)
        if (i == len || l[i] == '\t') {
            f[k] = l + from, fl[k] = i - from, k++;
            from = i + 1;
        }
    return k;
}

char *gopher_menu_html(const char *text, unsigned long n, const char *title, unsigned long *out_n)
{
    struct out o = { 0, 0, 0, 0 };
    unsigned long at = 0;
    puts_(&o, "<!DOCTYPE html><html><head><meta charset=\"utf-8\"><title>");
    esc(&o, title, strlen(title));
    puts_(&o, "</title></head><body><pre>");
    while (at < n) {
        unsigned long end = at, len;
        const char *l = text + at, *f[4];
        unsigned long fl[4];
        int k;
        char t;
        while (end < n && text[end] != '\n')
            end++;
        len = end - at;
        if (len && l[len - 1] == '\r')
            len--;
        at = end < n ? end + 1 : end;
        if (len == 1 && l[0] == '.')            /* (the menu's end) */
            break;
        if (!len)
            continue;
        t = l[0];
        k = fields(l + 1, len - 1, f, fl);
        if (t == 'i' || k < 4) {                /* information, or a line that isn't an item: its text */
            esc(&o, f[0], fl[0]);
            puts_(&o, "\n");
            continue;
        }
        if (t == '3') {
            puts_(&o, "(error) ");
            esc(&o, f[0], fl[0]);
            puts_(&o, "\n");
            continue;
        }
        if (t == '8' || t == 'T') {
            puts_(&o, "TEL ");
            esc(&o, f[0], fl[0]);
            puts_(&o, " (Telnet to ");
            esc(&o, f[2], fl[2]);
            puts_(&o, ", not opened here)\n");
            continue;
        }
        {
            const char *word = t == '1' || t == '+' ? "DIR" : t == '0' ? "TXT" : t == '7' ? "ASK"
                             : t == 'g' || t == 'I' || t == 'p' || t == ':' ? "PIC" : t == 'h' ? "WEB" : "BIN";
            char head[24], port[8], sel[1024], selx[3200];
            unsigned long pl = fl[3] < sizeof port - 1 ? fl[3] : sizeof port - 1;
            snprintf(head, sizeof head, "%s ", word);
            puts_(&o, head);
            puts_(&o, "<a href=\"");
            if (t == 'h' && fl[1] > 4 && !strncmp(f[1], "URL:", 4)) {
                esc(&o, f[1] + 4, fl[1] - 4);
            } else {
                memcpy(port, f[3], pl);
                port[pl] = 0;
                while (pl && (port[pl - 1] == ' ' || port[pl - 1] == '\r'))
                    port[--pl] = 0;
                snprintf(sel, sizeof sel, "%.*s", (int)(fl[1] < sizeof sel - 1 ? fl[1] : sizeof sel - 1), f[1]);
                gemini_escape(sel, selx, sizeof selx);
                puts_(&o, "gopher://");
                esc(&o, f[2], fl[2]);
                if (pl && strcmp(port, "70")) {
                    puts_(&o, ":");
                    esc(&o, port, pl);
                }
                puts_(&o, "/");
                esc(&o, &t, 1);
                esc(&o, selx, strlen(selx));
            }
            puts_(&o, "\">");
            esc(&o, f[0], fl[0]);
            puts_(&o, "</a>\n");
        }
    }
    puts_(&o, "</pre></body></html>\n");
    return done(&o, out_n);
}
