/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * filetest - steady file traffic for the Task Manager's Disk and Network
 * columns: writes a file and reads it back, KB/s each way.
 *
 * usage: filetest [file] [seconds] [KB/s]   default ftest.tmp 60 64
 * Put the file on a network drive (NFS) to see it under Network.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#ifndef FTEST_FILE
#define FTEST_FILE "ftest.tmp"
#endif

static char buf[8192];

int main(int argc, char **argv)
{
    const char *name = argc > 1 ? argv[1] : FTEST_FILE;
    long secs = argc > 2 ? atol(argv[2]) : 60;
    long kbs = argc > 3 ? atol(argv[3]) : 64;
    long per = kbs * 1024 / 4, done, n;     /* 4 rounds a second */
    time_t end = time(NULL) + secs;
    int fd;

    memset(buf, 0x5a, sizeof buf);
    while (time(NULL) < end) {
        fd = open(name, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd < 0) { perror(name); return 1; }
        for (done = 0; done < per; done += n) {
            n = per - done > (long)sizeof buf ? (long)sizeof buf : per - done;
            if (write(fd, buf, n) != n) { perror("write"); return 1; }
        }
        close(fd);
        fd = open(name, O_RDONLY);
        if (fd < 0) { perror(name); return 1; }
        while (read(fd, buf, sizeof buf) > 0)
            ;
        close(fd);
        usleep(250000);
    }
    unlink(name);
    return 0;
}
