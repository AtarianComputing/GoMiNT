/* SPDX-License-Identifier: GPL-3.0-or-later */
/* PALDUMP.PRG - write the VDI's 256 pen colours (vq_color, 0..1000) to
 * C:\GOMINT\PAL.TXT, one "pen r g b" line each.  Test tool. */
#include <gem.h>
#include <stdio.h>

int main(void)
{
    short work_in[11] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2 }, work_out[57], d, vh, rgb[3], i;
    FILE *f;
    appl_init();
    vh = graf_handle(&d, &d, &d, &d);
    v_opnvwk(work_in, &vh, work_out);
    vq_extnd(vh, 1, work_out);
    if ((f = fopen("c:\\gomint\\pal.txt", "w")) != NULL) {
        fprintf(f, "planes %d\n", work_out[4]);
        for (i = 0; i < 256; i++) {
            vq_color(vh, i, 1, rgb);
            fprintf(f, "%d %d %d %d\n", i, rgb[0], rgb[1], rgb[2]);
        }
        fclose(f);
    }
    v_clsvwk(vh);
    appl_exit();
    return 0;
}
