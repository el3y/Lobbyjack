/* ElysiumNet: a fan-run online service for PS4 games. Its own shell (elysium-ps5.elf) finds
 * the game in the foreground and loads ElysiumNet.prx into it, and its server decides the
 * games and lobbies. Lobbyjack can't drive its matchmaking (that lives in its own Guide, held
 * on Mic Mute), but it can start the shell for you through the ELF loader, the way it starts
 * PSXNet. Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#include "ely.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

void dbg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

int ely_loader_port = 9021;
const char *ely_files[3] = {"/data/nexHEN/payloads/elysium-ps5.elf",
                            "/data/homebrew/PPSA98510/assets/elysium-ps5.elf",
                            "/data/OnionHEN/payloads/elysium-ps5.elf"};
static time_t started;

static int dial(int port, int secs)
{
    struct sockaddr_in a;
    struct timeval tv = {secs, 0};
    int s = socket(AF_INET, SOCK_STREAM, 0);

    if (s < 0)
        return -1;

    memset(&a, 0, sizeof a);
#ifndef __linux__
    a.sin_len = sizeof a;
#endif
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);

    if (connect(s, (struct sockaddr *)&a, sizeof a))
    {
        close(s);
        return -1;
    }

    return s;
}

const char *ely_file(void)
{
    for (int i = 0; i < 3; i++)
        if (!access(ely_files[i], R_OK))
            return ely_files[i];

    return NULL;
}

int ely_installed(void)
{
    return ely_file() != NULL;
}

/* Sends the shell to the ELF loader. NULL on success, else what to tell the player. */
const char *ely_start(void)
{
    static char b[16384];
    const char *path = ely_file();
    size_t k;
    int ok, s;

    if (!path)
        return "Copy elysium-ps5.elf to /data/nexHEN/payloads first";

    if (started && time(NULL) - started < 20)
        return "ElysiumNet is already starting";

    FILE *f = fopen(path, "rb");

    s = dial(ely_loader_port, 5);
    ok = f && s >= 0;

    while (ok && (k = fread(b, 1, sizeof b, f)) > 0)
        for (size_t done = 0; ok && done < k;)
        {
            ssize_t w = send(s, b + done, k - done, MSG_NOSIGNAL);

            ok = w > 0;
            done += ok ? (size_t)w : 0;
        }

    if (f)
        fclose(f);

    if (s >= 0)
        close(s);

    if (!ok)
        return "Couldn't start it from here. Use nexHEN Toolbox, Payloads";

    started = time(NULL);
    dbg("[elysium] started the shell from %s", path);

    return NULL;
}
