/* Gemini's and Gopher's pages for the Web Reader (phase F; docs/v1/apps/web-reader.md): text/gemini and Gopher's
   menus made into the small HTML the Web Reader's reader (html.c) already shows, so that a capsule's page, a
   Gopher hole's menu and a web page are one kind of page to the program: its view, its reader view, its Find and
   WEB -dump. One code for the app and for the host's tests (tests/host/gemtext_test.c); the network's side is
   smallweb.c. */
#ifndef GEMTEXT_H
#define GEMTEXT_H

#include <stddef.h>

/* text/gemini (Gemini's own: gemtext) as HTML, UTF-8: a line "=> URL label" a link (its label, or the URL when it
   has none), "#", "##" and "###" headings (the first the page's title), "* " list items, ">" quotes, "```" round
   preformatted lines (kept as they are), every other line a paragraph of its own; blank lines are nothing. The
   links are left as they are written: the reader makes them whole against the page's address. malloc'd, ended by
   a NUL, *out_n its length; NULL: no memory. */
char *gemtext_html(const char *text, unsigned long n, unsigned long *out_n);

/* A Gemini response's header, its first line ("20 text/gemini\r\n"): its status (10 to 69) and its meta (cut to
   room). 0, or -1 when it is no header (two digits, then a blank or the line's end). */
int gemini_header(const char *line, unsigned long n, int *status, char *meta, size_t room);

/* A gopher: URL's path and query as RFC 4266 has them: the item's type (its path's first character after "/";
   '1', a menu, when there is none) and its selector, escapes undone. A search's words: after a "%09" in the path,
   or the URL's query. selector and words cut to room. */
void gopher_split(const char *path, const char *query, int has_query, char *type, char *selector, char *words,
                  size_t room);

/* A Gopher menu (RFC 1436: lines "Tdisplay<tab>selector<tab>host<tab>port", "." alone at the end) as HTML in one
   preformatted block, a line an item: an information line ('i') as text, an error ('3') said so, each other item a
   link to gopher://host:port/Tselector after a word for its kind (DIR, TXT, ASK, PIC, BIN, WEB), a Web item ('h'
   with a "URL:" selector) linked to its URL, a Telnet one named and not linked. title: the page's title. malloc'd,
   NUL-ended; NULL: no memory. */
char *gopher_menu_html(const char *text, unsigned long n, const char *title, unsigned long *out_n);

/* Text for a URL's query or a Gopher selector: every byte but letters, digits and -._~/ as %XX (a blank %20, never
   "+", which Gemini and Gopher would take as it is). Cut to room. */
void gemini_escape(const char *text, char *out, size_t room);

#endif
