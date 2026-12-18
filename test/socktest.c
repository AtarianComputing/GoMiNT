/* SPDX-License-Identifier: GPL-3.0-or-later */
/* socktest: pushes data through a Unix-domain socket pair for a while, so
 * the Task Manager's Network column has something to show without a
 * network.  Half the traffic goes through write()/read() (Fwrite/Fread on
 * the socket), half through send()/recv() (Fsendto/Frecvfrom).
 *     socktest [seconds] [KB per second]          default 60 s, 64 KB/s */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/time.h>

static long ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_sec * 1000L + tv.tv_usec / 1000;
}

int main(int argc, char **argv)
{
    int sv[2], secs = argc > 1 ? atoi(argv[1]) : 60, kbs = argc > 2 ? atoi(argv[2]) : 64;
    static char buf[4096];
    long t0, end, sent = 0, got = 0, n;
    int odd = 0;

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0) { perror("socketpair"); return 1; }
    memset(buf, 'x', sizeof buf);
    t0 = ms(); end = t0 + secs * 1000L;
    while (ms() < end) {
        /* keep to kbs: 4 KB at a time */
        if (sent / 1024 * 1000 > (ms() - t0) * kbs) { usleep(20000); continue; }
        n = odd ? send(sv[0], buf, sizeof buf, 0) : write(sv[0], buf, sizeof buf);
        if (n > 0) sent += n;
        n = odd ? recv(sv[1], buf, sizeof buf, 0) : read(sv[1], buf, sizeof buf);
        if (n > 0) got += n;
        odd = !odd;
    }
    printf("socktest: sent %ld, received %ld bytes in %d s\n", sent, got, secs);
    return 0;
}
