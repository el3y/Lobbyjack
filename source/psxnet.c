/* Lists PSXNet's rooms and starts it.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * PSXNet runs on the console and lets game adapters talk to it on a local port,
 * one line of JSON at a time. This asks it for its room list the same way its own
 * plugin does, then hangs up. It never reads PSXNet's settings, which hold the
 * console's private identity, and it never talks to PSXNet's server itself.
 */
#include "psxnet.h"
#include "../app/src/json.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define ROOMS 40

enum { NOT_RUNNING, OFFLINE, READY };

int px_port = 19050, px_loader_port = 9021;
const char *px_files[3] = {"/data/nexHEN/payloads/psxnet.elf", "/data/homebrew/PPSA98510/assets/psxnet.elf",
                           "/data/etaHEN/payloads/psxnet.elf"};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct { char id[40], game[12], name[40]; int count, max; } rooms[ROOMS];
static int total, status, busy, looked;
static time_t started;
static volatile int ours; /* Lobbyjack started it, so Lobbyjack closes it */
const char *px_pid_file = "/data/nexHEN/psxnet.pid";
int (*px_open_game)(char title[10]);
int px_tick_ms = 3000, px_grace_s = 60;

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

/* Names come from other players: keep what can be drawn and quoted. */
static void tidy(char *s)
{
    char *to = s;

    for (; *s; s++)
        if ((unsigned char)*s >= 0x20 && (unsigned char)*s != 0x7f && *s != '"' && *s != '\\')
            *to++ = *s;

    *to = 0;
}

static void keep_rooms(const char *line)
{
    pthread_mutex_lock(&lock);
    total = 0;

    for (const char *r = js_first(js_get(line, "rooms")); r && total < ROOMS; r = js_next(r))
    {
        js_text(r, "id", rooms[total].id, sizeof rooms[0].id);
        js_text(r, "game_id", rooms[total].game, sizeof rooms[0].game);
        js_text(r, "name", rooms[total].name, sizeof rooms[0].name);
        rooms[total].count = js_int(r, "member_count");
        rooms[total].max = js_int(r, "max_members");
        tidy(rooms[total].id);
        tidy(rooms[total].game);
        tidy(rooms[total].name);

        if (rooms[total].id[0])
            total++;
    }

    pthread_mutex_unlock(&lock);
}

static int look(void)
{
    static const char list[] = "{\"type\":\"room_list\",\"id\":\"lanparty-1\"}\n";
    static char b[65536];
    size_t n = 0;
    int s = dial(px_port, 1), found = OFFLINE, asked = 0, skip = 0;
    time_t end = time(NULL) + 7;

    if (s < 0)
        return NOT_RUNNING;

    /* Everything PSXNet hears goes to every adapter, so most lines aren't for us. */
    while (time(NULL) < end && found != READY)
    {
        ssize_t k = recv(s, b + n, sizeof b - 1 - n, 0);
        char *line = b, *stop;

        if (k == 0)
            break;

        if (k < 0)
            continue;

        n += (size_t)k;
        b[n] = 0;

        while ((stop = memchr(line, '\n', n - (size_t)(line - b))) != NULL)
        {
            char type[24], id[24];

            *stop = 0;

            if (!skip)
            {
                js_text(line, "type", type, sizeof type);
                js_text(line, "id", id, sizeof id);

                if (!asked && !strcmp(type, "adapter_ready"))
                    asked = send(s, list, sizeof list - 1, MSG_NOSIGNAL) == (ssize_t)sizeof list - 1;
                else if (asked && !strcmp(id, "lanparty-1") && js_get(line, "rooms"))
                {
                    keep_rooms(line);
                    found = READY;
                    break;
                }
            }

            skip = 0;
            line = stop + 1;
        }

        n -= (size_t)(line - b);
        memmove(b, line, n);

        if (n >= sizeof b - 1)
        {
            n = 0;
            skip = 1; /* longer than any real line: drop the rest of it */
        }
    }

    close(s);

    return found;
}

static void *look_thread(void *unused)
{
    int found = look();

    (void)unused;
    pthread_mutex_lock(&lock);
    status = found;
    total = found == READY ? total : 0;
    looked = 1;
    busy = 0;
    pthread_mutex_unlock(&lock);

    return NULL;
}

const char *px_refresh(void)
{
    pthread_t t;
    int go;

    pthread_mutex_lock(&lock);
    go = !busy;
    busy = 1;
    pthread_mutex_unlock(&lock);

    if (!go)
        return NULL;

    if (pthread_create(&t, NULL, look_thread, NULL))
    {
        busy = 0;
        return "Couldn't look for rooms";
    }

    pthread_detach(t);

    return NULL;
}

static const char *file(void)
{
    for (int i = 0; i < 3; i++)
        if (!access(px_files[i], R_OK))
            return px_files[i];

    return NULL;
}

size_t px_json(char *out, size_t size)
{
    pthread_mutex_lock(&lock);

    char cid[40] = "";
    FILE *idf = fopen("/data/psxnet/psxnet-console-id.txt", "r");

    if (idf)
    {
        if (fgets(cid, sizeof cid, idf))
            cid[strcspn(cid, "\r\n")] = 0;

        fclose(idf);
    }

    int n = snprintf(out, size, "{\"busy\":%d,\"looked\":%d,\"installed\":%d,\"status\":%d,\"starting\":%d,\"id\":\"%s\",\"rooms\":[", busy,
                     looked, file() != NULL, status, status == NOT_RUNNING && started && time(NULL) - started < 40, cid);

    for (int i = 0; i < total && n > 0 && (size_t)n < size; i++)
        n += snprintf(out + n, size - (size_t)n, "%s{\"id\":\"%s\",\"game\":\"%s\",\"name\":\"%s\",\"players\":%d,\"max\":%d}", i ? "," : "",
                      rooms[i].id, !strcmp(rooms[i].game, "PPSA38500") ? "GTA VI" : rooms[i].game, rooms[i].name, rooms[i].count,
                      rooms[i].max);

    if (n > 0 && (size_t)n < size)
        n += snprintf(out + n, size - (size_t)n, "]}");

    pthread_mutex_unlock(&lock);

    return n > 0 && (size_t)n < size ? (size_t)n : 0;
}

const char *px_start(void)
{
    static char b[16384];
    const char *path = file();
    size_t k;
    int ok, s = dial(px_port, 1);

    if (s >= 0)
    {
        close(s);
        return "PSXNet is already running";
    }

    if (!path)
        return "Copy psxnet.elf to /data/nexHEN/payloads first";

    if (started && time(NULL) - started < 20)
        return "PSXNet is already starting";

    FILE *f = fopen(path, "rb");

    s = dial(px_loader_port, 5);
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
    ours = 1;

    return NULL;
}

int px_running(void)
{
    int s = dial(px_port, 1);

    if (s >= 0)
        close(s);

    return s >= 0;
}

int px_ready(int secs)
{
    for (int i = 0; i < secs * 2; i++)
    {
        if (px_running())
            return 0;

        usleep(500000);
    }

    return -1;
}

/* PSXNet keeps its number in this file and holds a lock on it while it runs, so a
 * number left behind by a crash, which another program may have by now, isn't locked. */
const char *px_stop(void)
{
    char b[16] = "";
    int f = open(px_pid_file, O_RDWR), held;

    if (f < 0)
        return "PSXNet isn't running";

    held = flock(f, LOCK_EX | LOCK_NB) && (errno == EWOULDBLOCK || errno == EAGAIN);

    ssize_t n = pread(f, b, sizeof b - 1, 0);
    long pid = n > 0 ? strtol(b, NULL, 10) : 0;

    close(f);

    if (!held || pid < 2 || pid == getpid())
        return "PSXNet isn't running";

    if (kill((pid_t)pid, SIGTERM))
        return "Couldn't close PSXNet";

    ours = 0;
    started = 0;

    return NULL;
}

void *px_watch(void *arg)
{
    volatile int *quit = arg;
    time_t closed = 0;
    int played = 0;

    while (!*quit)
    {
        char title[10] = "";

        usleep((useconds_t)px_tick_ms * 1000);

        if (!ours || !px_open_game)
        {
            played = 0;
            continue;
        }

        if (px_open_game(title) && !strcmp(title, "PPSA38500"))
        {
            played = 1;
            closed = 0;
        }
        else if (played && !closed)
            closed = time(NULL);
        else if (played && time(NULL) - closed >= px_grace_s) /* it installs its updates just after the game */
        {
            px_stop();
            ours = played = 0;
        }
    }

    return NULL;
}
