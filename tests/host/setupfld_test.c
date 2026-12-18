/* setupfld_test.c - SETUP's typed fields' checks on the host (setup/fields.c; parity plan V5; make host-test). Built
 * twice: with sdk/config/cfg.c, and with the copy of it that SETUP links (its schema's rows of SETUP_CFG_KEEP alone,
 * its labels left out: tools/cfgstrip.py --keep), argv[1] naming which:
 *
 *   - the PC's name: names SETUP took before taken, wrong ones refused, each with the reason SET gives
 *     (cfg_check against [net] hostname) begun with a capital, as the Control Panel's field shows it
 *     (gui_check_setting); every byte after a letter taken exactly when SETUP's own rule before V5 took it;
 *   - the password: 6 characters at least;
 *   - a reason cut to the room given, nothing written past it. */
#include <stdio.h>
#include <string.h>

#include "glos/config.h"
#include "../../setup/fields.h"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("setupfld_test: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

/* SETUP's own rule before V5 (setup.c's ask_name): letters, digits and hyphens, not empty, no hyphen first */
static int old_rule(const char *v)
{
    unsigned i;
    for (i = 0; v[i] && ((v[i] >= 'a' && v[i] <= 'z') || (v[i] >= 'A' && v[i] <= 'Z') || (v[i] >= '0' && v[i] <= '9')
                         || v[i] == '-'); i++)
        ;
    return i && !v[i] && v[0] != '-';
}

int main(int argc, char **argv)
{
    static const struct { const char *v; const char *why; } names[] = {
        { "glos", 0 }, { "setuppc", 0 }, { "a", 0 }, { "PC-1", 0 }, { "abcdefghijklmno", 0 }, { "x-", 0 },
        { "", "Empty" },
        { "setup.pc", "Letters, digits and hyphens only" },
        { "my pc", "Letters, digits and hyphens only" },
        { "pc_1", "Letters, digits and hyphens only" },
        { "-pc", "Can't begin with a hyphen" },
        { "abcdefghijklmnop", "Too long" },
    };
    const char *which = argc > 1 ? argv[1] : "cfg.c";
    const struct cfg_key *k = cfg_find("net", "hostname");
    char why[64], set[64], v[3];
    unsigned i;
    int c;

    CHECK(k != NULL, "%s: no [net] hostname", which);
    for (i = 0; k && i < sizeof names / sizeof names[0]; i++) {
        int r = field_name(names[i].v, why, sizeof why), s = cfg_check(k, names[i].v, set, sizeof set);
        if (!names[i].why) {
            CHECK(r == 0 && s == 0, "%s: name \"%s\" refused (%s)", which, names[i].v, why);
            continue;
        }
        CHECK(r == -1 && !strcmp(why, names[i].why), "%s: name \"%s\": %d \"%s\", not \"%s\"", which, names[i].v, r,
              r ? why : "", names[i].why);
        if (s != 0 && set[0] >= 'a' && set[0] <= 'z')
            set[0] = (char)(set[0] - 0x20);
        CHECK(s != 0 && !strcmp(why, set), "%s: name \"%s\": \"%s\", SET's \"%s\"", which, names[i].v, why, set);
    }
    for (c = 1; c < 256; c++) {                 /* (each byte after a letter, and alone) */
        v[0] = 'a', v[1] = (char)c, v[2] = 0;
        CHECK((field_name(v, why, sizeof why) == 0) == old_rule(v), "%s: name a\\x%02x: %s", which, c, why);
        v[0] = (char)c, v[1] = 0;
        CHECK((field_name(v, why, sizeof why) == 0) == old_rule(v), "%s: name \\x%02x: %s", which, c, why);
    }
    memset(why, 'Z', sizeof why);               /* (a reason cut to the room) */
    CHECK(field_name("a b", why, 4) == -1 && !strcmp(why, "Let") && why[4] == 'Z', "%s: room 4: \"%.8s\"", which, why);
    CHECK(field_name("a b", why, 0) == -1 && why[0] == 'L', "%s: room 0 wrote", which);

    CHECK(field_password("secret12", why, sizeof why) == 0, "%s: password secret12 refused", which);
    CHECK(field_password("123456", why, sizeof why) == 0, "%s: password of 6 refused", which);
    CHECK(field_password("12345", why, sizeof why) == -1 && !strcmp(why, "Too short: at least 6 characters"),
          "%s: password of 5: %s", which, why);
    CHECK(field_password("", why, sizeof why) == -1 && !strcmp(why, "Too short: at least 6 characters"),
          "%s: empty password: %s", which, why);
    memset(why, 'Z', sizeof why);
    CHECK(field_password("", why, 5) == -1 && !strcmp(why, "Too ") && why[5] == 'Z', "%s: password room 5: \"%.8s\"",
          which, why);

    printf("setupfld_test (%s): %d failures\n", which, fails);
    return fails != 0;
}
