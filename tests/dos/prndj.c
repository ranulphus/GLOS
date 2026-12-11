/* PRNDJ (2026-12-11, GLOS's printing): a DJGPP program printing as the toolkit's job does (sdk/gui/print.c): the
 * device opened by stdio ("wb"), unbuffered, the text and a CR LF written, closed. In the system VM, as apps are.
 *
 *   PRNDJ DEV TEXT     "PRNDJ DEV wrote=N close=0|-1 errno=E"; the exit code is 0 when it all went. */
#include <errno.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    char text[200];
    size_t n, put = 0;
    int shut = -1, e = 0;
    FILE *f;
    if (argc < 3) {
        printf("PRNDJ DEV TEXT\n");
        return 2;
    }
    snprintf(text, sizeof text, "%s\r\n", argv[2]);
    n = strlen(text);
    if ((f = fopen(argv[1], "wb")) != NULL) {
        setvbuf(f, NULL, _IONBF, 0);
        put = fwrite(text, 1, n, f);
        if (put < n)
            e = errno;
        shut = fclose(f);
    } else {
        e = errno;
    }
    printf("PRNDJ %s wrote=%u close=%d errno=%d\n", argv[1], (unsigned)put, shut, e);
    return put == n && shut == 0 ? 0 : 1;
}
