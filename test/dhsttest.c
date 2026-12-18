/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * DHSTTEST.PRG - test client for GoMiNT's Documents list (test builds only).
 *
 * Reads C:\GOMINT\DHST.TXT, one command per line:
 *   add <document>          send DHST_ADD to the server named by the 'DHST'
 *                           cookie, as QED or CAB do when they open a file
 *   run <program> <doc>     start <program> with <doc> as its command line,
 *                           as a desktop does when a document is opened
 * and writes what happened to C:\GOMINT\DHST.LOG.
 */
#include <gem.h>
#include <mint/osbind.h>
#include <mint/cookie.h>
#include <stdio.h>
#include <string.h>

#define DHST_ADD 0xdadd
#define DHST_ACK 0xdade
#define C_DHST_  0x44485354L

typedef struct { char *appname, *apppath, *docname, *docpath; } DHSTINFO;

static short ap_id;
static FILE *lg;

static void dhst_add(const char *doc)
{
    long v, mem;
    DHSTINFO *d;
    char *s;
    short msg[8], ev, d1, i;

    if (Getcookie(C_DHST_, &v) != C_FOUND) { fprintf(lg, "add: no DHST cookie\n"); return; }
    fprintf(lg, "add: cookie -> AES id %d\n", (short)v);
    mem = Mxalloc(sizeof(DHSTINFO) + 600, 0x4B);   /* readable by others */
    if (mem <= 0) mem = (long)Malloc(sizeof(DHSTINFO) + 600);
    if (mem <= 0) { fprintf(lg, "add: no memory\n"); return; }
    d = (DHSTINFO *)mem;
    s = (char *)(d + 1);
    d->appname = s; strcpy(s, "DHSTTEST"); s += strlen(s) + 1;
    d->apppath = s; strcpy(s, "C:\\GOMINT\\DHSTTEST.PRG"); s += strlen(s) + 1;
    d->docpath = s; strcpy(s, doc); s += strlen(s) + 1;
    d->docname = strrchr(d->docpath, '\\') ? strrchr(d->docpath, '\\') + 1 : d->docpath;

    memset(msg, 0, sizeof msg);
    msg[0] = (short)DHST_ADD; msg[1] = ap_id;
    *(DHSTINFO **)&msg[3] = d;
    appl_write((short)v, 16, msg);

    for (i = 0; i < 30; i++) {                     /* up to 3 seconds */
        ev = evnt_multi(MU_MESAG | MU_TIMER, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                        msg, 100L, &d1, &d1, &d1, &d1, &d1, &d1);
        if ((ev & MU_MESAG) && msg[0] == (short)DHST_ACK) {
            fprintf(lg, "add: ACK ok=%d same pointer=%d\n", msg[7],
                    *(DHSTINFO **)&msg[3] == d);
            Mfree(d);
            return;
        }
    }
    fprintf(lg, "add: no ACK\n");
    Mfree(d);
}

static void run(char *line)
{
    char *doc = strchr(line, ' '), tail[128];
    short r;
    if (!doc) return;
    *doc++ = 0;
    tail[0] = (char)strlen(doc);
    strcpy(tail + 1, doc);
    r = shel_write(SWM_LAUNCH, 1, 0, line, tail);
    fprintf(lg, "run: %s %s -> %d\n", line, doc, r);
}

int main(void)
{
    FILE *f;
    char line[300];

    ap_id = appl_init();
    lg = fopen("c:\\gomint\\dhst.log", "a");
    if (!lg) lg = stderr;
    if ((f = fopen("c:\\gomint\\dhst.txt", "r")) != NULL) {
        while (fgets(line, sizeof line, f)) {
            char *e = line + strlen(line);
            while (e > line && (e[-1] == '\n' || e[-1] == '\r')) *--e = 0;
            if (!strncmp(line, "add ", 4)) dhst_add(line + 4);
            else if (!strncmp(line, "run ", 4)) run(line + 4);
        }
        fclose(f);
    } else
        fprintf(lg, "no c:\\gomint\\dhst.txt\n");
    fclose(lg);
    appl_exit();
    return 0;
}
