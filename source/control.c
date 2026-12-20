/*
Copyright (C) 2026 ItsJokerZz

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the
Free Software Foundation; either version 3, or (at your option) any
later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; see the file LICENSE. If not, see
<http://www.gnu.org/licenses/>.
*/
/*
Modified in December 2026 for Lobbyjack, which is built on BetterLAN.
*/

#include "betterlan.h"
#include "control.h"
#include "notify.h"
#include "log.h"
#include "link.h"
#include "process.h"

/* Asked to stop, but something (a thread stuck on a game that crashed, say) keeps us from
 * getting there: go anyway, so the copy that asked can start. Only with a process of our own --
 * inside a system process, leaving would end that process too. */
static void *leave_soon(void *unused)
{
    (void)unused;

    for (int i = 0; i < 15; i++)
        sleep(1);

    if (bl_own_process)
    {
        dbg("[ctl] asked to stop 15s ago and still here; leaving now");
        log_flush();
        _exit(0);
    }

    return NULL;
}

// listens on the control port; a new build connects here and sends 'kill' to take over
void *control_thread(void *arg)
{
    (void)arg;

    int ls = socket(AF_INET, SOCK_STREAM, 0);

    if (ls < 0)
        return NULL;

    int one = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);

    struct sockaddr_in sa;
    bzero(&sa, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_len = sizeof sa;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sa.sin_port = htons(CONTROL_PORT);

    if (bind(ls, (struct sockaddr *)&sa, sizeof sa) < 0 || listen(ls, 4) < 0)
    {
        close(ls);
        return NULL;
    }

    dbg("[ctl] control on %d (send 'kill')", CONTROL_PORT);

    while (!quit)
    {
        fd_set ready;
        FD_ZERO(&ready);

        FD_SET(ls, &ready);

        struct timeval wait = {0, 250000};
        int available = select(ls + 1, &ready, NULL, NULL, &wait);

        if (available < 0 && errno != EINTR)
            break;

        if (available <= 0)
            continue;

        int cs = accept(ls, NULL, NULL);

        if (cs < 0)
        {
            if (errno == EINTR)
                continue;

            break;
        }

        struct timeval timeout = {2, 0};
        setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof timeout);

        char cmd[32];
        bzero(cmd, sizeof cmd);

        ssize_t n = recv(cs, cmd, sizeof cmd - 1, 0);

        if (n > 0)
        {
            for (ssize_t i = n - 1; i >= 0 && (cmd[i] == '\n' || cmd[i] == '\r' || cmd[i] == ' '); i--)
                cmd[i] = 0;

            if (!strcmp(cmd, "kill") || !strcmp(cmd, "stop") || !strcmp(cmd, "quit"))
            {
                (void)!send(cs, "stopping\n", 9, 0);
                close(cs);

                notify(BL_NOTIFY_STOPPED);
                quit = 1;

                pthread_t t;

                if (pthread_create(&t, NULL, leave_soon, NULL) == 0)
                    pthread_detach(t);

                link_up = 0;

                lp_disconnect();

                if (sock_fd >= 0)
                    shutdown(sock_fd, SHUT_RDWR);

                break;
            }
            else if (!strcmp(cmd, "ping"))
                (void)!send(cs, "pong\n", 5, MSG_NOSIGNAL);
            else if (!strcmp(cmd, "status"))
            {
                char status[160];
                int len = snprintf(status, sizeof status, "link=%d tx=%lu rx=%lu reconn=%lu\n", link_up, stat_cap,
                                   stat_inj, stat_reconnects);

                (void)!send(cs, status, (size_t)len, MSG_NOSIGNAL);
            }
            else
            {
                const char *help = "commands: ping status kill\n";
                (void)!send(cs, help, strlen(help), MSG_NOSIGNAL);
            }
        }

        close(cs);
    }

    close(ls);

    return NULL;
}
