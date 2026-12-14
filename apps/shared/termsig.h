/* The Terminal's tab secret and SSH.EXE's signed word (2026-12-14; docs/v1/apps/term.md, "The SFTP pane").
 * Each tab's shell has a 16-byte secret in GLOS_TERM_KEY (32 hex digits; API 2.29's shell variables). SSH.EXE says
 * where it logged in, and that it ended, as ESC ] 7801 ; FIELDS ; mac=M BEL, M = HMAC-SHA256(key, FIELDS) cut to
 * 16 bytes in hex, FIELDS beginning "ssh;" or "ssh-end;" and carrying n=N (8 random bytes in hex: this word's own).
 * The Terminal believes one only with a right M (compared in constant time) and an n it hasn't accepted before in
 * that tab: forged without the key, or replayed, it is nothing. */
#ifndef TERMSIG_H
#define TERMSIG_H

#define TERMSIG_KEY_HEX 32              /* the secret: 16 bytes in hex */
#define TERMSIG_MAC_HEX 32              /* M: 16 bytes of the HMAC in hex */

/* HMAC-SHA256 (RFC 2104) of data with key; out: 32 bytes. */
void termsig_hmac(const unsigned char *key, unsigned keylen, const void *data, unsigned n, unsigned char out[32]);
/* M for FIELDS under a key in hex: 0, or -1 (not 32 hex digits). */
int termsig_mac(const char *key_hex, const char *fields, char out[TERMSIG_MAC_HEX + 1]);
/* The word as sent (what follows "ESC ] 7801 ;"): 1 if its mac= is FIELDS' under the key, else 0. The fields
   then end where ";mac=" began (*fields_len). */
int termsig_check(const char *key_hex, const char *word, unsigned *fields_len);
/* A field's value from FIELDS ("host" from "ssh;n=..;host=pc;..."): its length copied (room at most), -1 if none. */
int termsig_field(const char *fields, unsigned fields_len, const char *name, char *out, unsigned room);

#endif
