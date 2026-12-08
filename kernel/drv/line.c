/* The PC's COM1-COM4 as GLOS sees them (line.h): the BIOS's list, the Devices page's turned-off ports, the USB
 * adapters' settings, put together by lineassign.c each time it is asked (a plug, a setting changed: no state). */
#include <string.h>

#include "glos/bootinfo.h"
#include "kcfg.h"
#include "kprintf.h"
#include "types.h"
#include "line.h"
#include "usbline.h"
#include "vm.h"

/* (whether [devices] off, as GLOS started (the loader's copy, as the drivers have it), names comN: its words split
   by spaces or commas, case aside) */
static int com_off(u32 com)
{
    char v[sizeof vm.bi->dev_off + 1], id[5] = { 'c', 'o', 'm', (char)('0' + com), 0 };
    u32 at = 0, n;

    if (!vm.bi)
        return 0;
    memcpy(v, vm.bi->dev_off, sizeof vm.bi->dev_off);
    v[sizeof v - 1] = 0;
    while (v[at]) {
        while (v[at] == ' ' || v[at] == ',')
            at++;
        for (n = 0; v[at + n] && v[at + n] != ' ' && v[at + n] != ','; n++)
            ;
        if (n == 4) {
            u32 k;

            for (k = 0; k < 4 && (v[at + k] | 0x20) == id[k]; k++)
                ;
            if (k == 4)
                return 1;
        }
        at += n;
    }
    return 0;
}

static void assign(int com_of[LINE_USB], int line_of[4])
{
    int real[4], want[LINE_USB], present[LINE_USB];
    char key[8], v[8];
    u32 k;

    for (k = 0; k < 4; k++)                     /* (the BIOS's ports: 40:00h, a word each) */
        real[k] = (vm_rd8(0x400 + 2 * k) | vm_rd8(0x401 + 2 * k)) != 0 && !com_off(k + 1);
    for (k = 0; k < LINE_USB; k++) {
        present[k] = usb_line_present(k + 1);
        want[k] = LINE_AUTO;
        memcpy(key, "serial", 6), key[6] = (char)('1' + k), key[7] = 0;
        if (kcfg_get("usb", key, v, sizeof v) >= 0) {
            if ((v[0] | 0x20) == 'n')
                want[k] = LINE_NONE;
            else if ((v[0] | 0x20) == 'c' && v[3] >= '1' && v[3] <= '4' && !v[4])
                want[k] = v[3] - '0';
        }
    }
    line_assign(real, want, present, com_of, line_of);
}

int line_com(u32 com)
{
    int com_of[LINE_USB], line_of[4];

    if (com < 1 || com > 4)
        return 0;
    assign(com_of, line_of);
    if (line_of[com - 1])
        return line_of[com - 1];
    return (vm_rd8(0x400 + 2 * (com - 1)) | vm_rd8(0x401 + 2 * (com - 1))) && !com_off(com) ? -1 : 0;
}

u32 line_com_of(u32 n)
{
    int com_of[LINE_USB], line_of[4];

    if (n < 1 || n > LINE_USB)
        return 0;
    assign(com_of, line_of);
    return (u32)com_of[n - 1];
}

u32 line_stat(char *b, u32 room)
{
    u32 n = 0, k;
    int r;

    for (k = 1; k <= 4 && n < room; k++)
        if ((r = line_com(k)) != 0)
            n += (u32)ksnprintf(b + n, room - n, "COM%u is %s%s\n", k, r < 0 ? "the PC's own" : "USB",
                                r < 0 ? "" : (char[]){ (char)('0' + r), 0 });
    return n < room ? n : room;
}
