/* Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#include "net.h"
#include "json.h"
#include "plat.h"
#include "../../include/launch.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0x20000
#endif

pthread_mutex_t net_lock = PTHREAD_MUTEX_INITIALIZER;
char net_state[32768], net_friends[512], net_address[20], net_list[32768], net_list_id[12];
char net_log[4096]; /* the payload's most recent log lines, for the Settings "View log" row */
char net_latest[32]; /* the newest release the payload has seen, "" if it doesn't know */
static volatile int want_log; /* set while the Settings tab is open, so work() fetches the log */
static volatile int want_summary; /* set on the tabs that show how busy each game is */
char net_summary[512]; /* {"iw6":{"players":23,"servers":9,"known":1},...}, or "" */
int net_link = LINK_STARTING;
volatile unsigned net_changes = 1;

static struct { int kind; char what[16], body[480]; } queue[8];
static int queued;
static struct { int kind; char error[200]; } results[8];
static int nresults;
static char want[12];
static int want_refresh;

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

    /* Connect with a time limit. A stuck Lobbyjack can leave the port open with nobody taking
     * calls; once its queue fills, a plain connect() waits over a minute, and the whole
     * start-up (including pushing a fresh payload to replace the stuck one) waited with it. */
    int flags = fcntl(s, F_GETFL, 0), err = 0;
    socklen_t elen = sizeof err;

    fcntl(s, F_SETFL, flags | O_NONBLOCK);

    if (connect(s, (struct sockaddr *)&a, sizeof a))
    {
        fd_set w;
        struct timeval limit = {secs < 3 ? secs : 3, 0};

        FD_ZERO(&w);
        FD_SET(s, &w);

        if (errno != EINPROGRESS || select(s + 1, NULL, &w, NULL, &limit) != 1 ||
            getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &elen) || err)
        {
            close(s);
            return -1;
        }
    }

    fcntl(s, F_SETFL, flags);

    return s;
}

static const char *reply_at;
static size_t reply_size;

/* Returns the HTTP status, or -1. out gets the body. */
static int ask(const char *path, const char *body, char *out, size_t size)
{
    static char buf[40000];
    char head[320];
    size_t n = 0, len = body ? strlen(body) : 0;
    int s = dial(plat_menu_port, body ? 25 : 4), status = -1;

    out[0] = 0;

    if (s < 0)
        return -1;

    int h = snprintf(head, sizeof head, "%s /api/%s HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nX-LAN-Party: 1\r\nContent-Length: %zu\r\n\r\n",
                     body ? "POST" : "GET", path, plat_menu_port, len);

    if (send(s, head, (size_t)h, MSG_NOSIGNAL) == h && (!len || send(s, body, len, MSG_NOSIGNAL) == (ssize_t)len))
        while (n + 1 < sizeof buf)
        {
            ssize_t k = recv(s, buf + n, sizeof buf - 1 - n, 0);

            if (k <= 0)
                break;

            n += (size_t)k;
        }

    close(s);
    buf[n] = 0;

    char *at = strstr(buf, "\r\n\r\n");

    if (at && !strncmp(buf, "HTTP/1.", 7))
    {
        status = atoi(buf + 9);
        reply_at = at + 4;
        reply_size = n - (size_t)(at + 4 - buf);
        snprintf(out, size, "%s", at + 4);
    }

    return status;
}

/* Talk to nexHEN directly -- NOT the payload -- to switch a game's network plugin off. This is
 * the whole point of doing it here in the app: the app is alive even when Lobbyjack won't start,
 * so a network left stuck on after a game (XeMoNet keeping its connection alive, say) can be
 * cleared before we try to start Lobbyjack again. Mirrors the payload's SET_PLUGIN message. */
static void nexhen_off(const char *plugin, const char *title)
{
    uint8_t b[256];
    uint32_t word = htonl(5); /* SET_PLUGIN */
    size_t sp = strlen(plugin), st = strlen(title), n = 4;
    uint32_t lp = htonl((uint32_t)sp), lt = htonl((uint32_t)st);
    int s;

    if (sp > 64 || st > 16)
        return;

    memcpy(b, &word, 4);
    b[n++] = 0;
    memset(b + n, 0xff, 4);
    n += 4;
    b[n++] = 3; /* text arg: plugin */
    memcpy(b + n, &lp, 4);
    n += 4;
    memcpy(b + n, plugin, sp);
    n += sp;
    b[n++] = 2; /* yes/no */
    b[n++] = 0; /* off */
    b[n++] = 3; /* text arg: title */
    memcpy(b + n, &lt, 4);
    n += 4;
    memcpy(b + n, title, st);
    n += st;

    if (plat_nexhen_port <= 0)
        return;

    s = dial(plat_nexhen_port, 8);

    if (s >= 0)
    {
        char r[64];

        if (send(s, b, n, MSG_NOSIGNAL) == (ssize_t)n)
            recv(s, r, sizeof r, 0);

        close(s);
    }
}

/* Clear anything a game left running that can stop Lobbyjack coming back: the network plugin that
 * was left on for the last game, and a PSXNet payload that didn't close itself. Safe to run before
 * every start attempt -- it does nothing if nothing was left stuck. */
/* A small log the app keeps across restarts, so what happens when the payload won't come back after
 * a game is recorded even though the payload's own log can't be (it may be dead). Append-only, kept
 * small. The path can be overridden for testing. */
static const char *events_path(void)
{
    const char *p = getenv("APP_EVENTS");

    return p ? p : "/data/LANParty/app-events.log";
}

static void app_event(const char *fmt, ...)
{
    const char *path = events_path();
    FILE *f = fopen(path, "a");

    if (!f)
        return;

    /* UTC time of day, worked out by hand so it builds on the console's libc (no gmtime_r there) */
    long secs = (long)time(NULL);
    int tod = (int)(secs % 86400);
    char when[16];

    snprintf(when, sizeof when, "%02d:%02d:%02d", tod / 3600, (tod % 3600) / 60, tod % 60);
    fprintf(f, "%s ", when);

    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);

    fputc('\n', f);

    long size = ftell(f);

    fclose(f);

    if (size <= 65536)
        return;

    /* keep the last 32 KB so it never grows without bound */
    f = fopen(path, "r");

    if (!f)
        return;

    char *buf = malloc(32768);

    if (buf && !fseek(f, size - 32768, SEEK_SET))
    {
        size_t n = fread(buf, 1, 32768, f);
        FILE *w = fopen(path, "w");

        if (w)
        {
            fwrite(buf, 1, n, w);
            fclose(w);
        }
    }

    free(buf);
    fclose(f);
}

/* The payload records the menu port it actually took (it moves to a spare one when a stuck copy is
 * holding 9040). Read it so we connect wherever the live payload is, not where a dead copy sits. */
static int read_menu_port(void)
{
    const char *path = getenv("APP_PORT_FILE");
    FILE *f = fopen(path ? path : "/data/LANParty/port.txt", "r");
    int port = 0;

    if (!f)
        return 0;

    if (fscanf(f, "%d", &port) != 1)
        port = 0;

    fclose(f);

    return port > 0 && port < 65536 ? port : 0;
}

static void clear_stuck_networks(void)
{
    char id[16] = "";
    const char *note = getenv("APP_NOTE");
    FILE *f = fopen(note ? note : "/data/LANParty/xemonet.txt", "r");

    if (f)
    {
        if (fgets(id, sizeof id, f))
            id[strcspn(id, "\r\n")] = 0;

        fclose(f);
    }

    if (strlen(id) == 9 && !strncmp(id, "CUSA", 4))
    {
        app_event("clear: last game %s left a plugin on; switching XeMoNet off", id);
        nexhen_off("XeMo.prx", id);
    }

    f = fopen("/data/nexHEN/psxnet.pid", "r");

    if (f)
    {
        char pbuf[16] = "";
        long pid = fgets(pbuf, sizeof pbuf, f) ? atol(pbuf) : 0;

        fclose(f);

        if (pid > 1)
            kill((pid_t)pid, SIGTERM);
    }
}

/* Remove a leftover Quake "+connect <server>" file. The payload normally deletes it once the game
 * has read it, but a game launch can kill the payload before that runs, so the file lingers and Quake
 * rejoins the same server on every launch. Only our own one-line +connect file is touched, never a
 * cmdline.txt the player wrote themselves. The folder can be overridden for testing. */
static void clear_game_connect(void)
{
    const char *dir = getenv("APP_QUAKE_DIR");
    char path[256];

    snprintf(path, sizeof path, "%s/cmdline.txt", dir ? dir : "/data/homebrew/PPSA99319");

    FILE *f = fopen(path, "r");

    if (!f)
        return;

    char line[96] = "", rest[4];
    unsigned a, b, c, d, port;
    int ours = fgets(line, sizeof line, f) &&
               sscanf(line, "+connect %3u.%3u.%3u.%3u:%5u%3s", &a, &b, &c, &d, &port, rest) == 5 && fgetc(f) == EOF;

    fclose(f);

    if (ours && !unlink(path))
        app_event("clear: removed leftover Quake connect to %u.%u.%u.%u:%u so it won't rejoin it", a, b, c, d, port);
}

static int load_payload(void)
{
    static char b[16384];
    char path[256];
    size_t k;
    int s, ok = 1;

    snprintf(path, sizeof path, "%s/lanparty-ps5.elf", plat_assets);

    FILE *f = fopen(path, "rb");

    if (!f)
        return -1;

    clear_stuck_networks(); /* un-stick a network from the last game before starting Lobbyjack */

    s = dial(plat_loader_port, 10);

    if (s < 0)
        app_event("restart: loader on %d unreachable -- can't relaunch the payload (nexHEN reload needed)", plat_loader_port);

    while (s >= 0 && ok && (k = fread(b, 1, sizeof b, f)) > 0)
        for (size_t done = 0; ok && done < k;)
        {
            ssize_t w = send(s, b + done, k - done, MSG_NOSIGNAL);

            ok = w > 0;
            done += ok ? (size_t)w : 0;
        }

    fclose(f);

    if (s >= 0)
    {
        close(s);
        app_event("restart: %s the payload to the loader", ok ? "pushed" : "failed sending");
    }

    return s >= 0 && ok ? 0 : -1;
}

static void keep(char *to, size_t size, const char *from)
{
    pthread_mutex_lock(&net_lock);

    if (strcmp(to, from))
    {
        size_t n = strlen(from);

        n = n < size ? n : size - 1;
        memcpy(to, from, n);
        to[n] = 0;
        net_changes++;
    }

    pthread_mutex_unlock(&net_lock);
}

static void link_is(int now)
{
    int changed = 0;

    pthread_mutex_lock(&net_lock);

    if (net_link != now)
    {
        net_link = now;
        net_changes++;
        changed = 1;
    }

    pthread_mutex_unlock(&net_lock);

    if (changed)
    {
        static const char *const name[] = {"starting", "connected", "loader-failed", "older-running"};

        app_event("state: %s", now >= 0 && now <= LINK_OLD ? name[now] : "?");
    }
}

#define PICTURE (120 * 120 * 2)
static struct { char stamp[17]; unsigned used; uint16_t data[120 * 120]; } pictures[18];
static unsigned picture_clock;

const uint16_t *net_picture(const char *stamp)
{
    for (int i = 0; stamp[0] && i < 18; i++)
        if (!strcmp(pictures[i].stamp, stamp))
            return pictures[i].data;

    return NULL;
}

static void fetch_picture(const char *stamp)
{
    char path[32], none[4];
    int at = 0;

    if (strlen(stamp) != 16)
        return;

    for (int i = 0; i < 18; i++)
    {
        if (!strcmp(pictures[i].stamp, stamp))
        {
            pictures[i].used = ++picture_clock;
            return;
        }

        if (pictures[i].used < pictures[at].used)
            at = i;
    }

    snprintf(path, sizeof path, "pic?s=%s", stamp);

    if (ask(path, NULL, none, sizeof none) != 200 || reply_size != PICTURE)
        return;

    pthread_mutex_lock(&net_lock);
    memcpy(pictures[at].data, reply_at, PICTURE);
    memcpy(pictures[at].stamp, stamp, 17);
    pictures[at].used = ++picture_clock;
    net_changes++;
    pthread_mutex_unlock(&net_lock);
}

static void fetch_pictures(const char *state)
{
    char stamps[17][17];
    int n = 1;

    js_text(state, "pic", stamps[0], 17);

    for (const char *p = js_first(js_get(js_get(state, "room"), "players")); p && n < 17; p = js_next(p))
        js_text(p, "pic", stamps[n++], 17);

    for (int i = 0; i < n; i++)
        fetch_picture(stamps[i]);
}

/* How much of a version string covers the major.minor (e.g. "0.9" in "0.9.28"): up to and
 * including the second dot, or the whole string if it has fewer than two dots. */
static size_t minor_len(const char *v)
{
    size_t i = 0;
    int dots = 0;

    for (; v[i]; i++)
        if (v[i] == '.' && ++dots == 2)
            return i + 1;

    return i;
}

/* True when two versions share a major.minor line, e.g. 0.9.28 and 0.9.29. The app and the
 * payload are installed and updated separately, so a patch-level skew must not be treated as
 * a different program. */
static int same_minor(const char *a, const char *b)
{
    size_t la = minor_len(a), lb = minor_len(b);

    return la == lb && !strncmp(a, b, la);
}

static void *work(void *unused)
{
    static char page[40000];
    uint64_t next_state = 0, next_list = 0, next_log = 0, next_summary = 0, sent = 0, first = 0;
    int sends = 0, checked = 0;

    (void)unused;

    app_event("open: app build %s", LP_RELEASE);

    /* Every time the app opens, switch off any service plugin the last game left on, before we even
     * try to connect. A game launch can kill the payload, so the plugin's own switch-off may never
     * have run -- and a stuck plugin keeps the next game (and the payload) from starting clean. The
     * app is alive here even when the payload isn't, so this is the one place that always runs. */
    clear_stuck_networks();
    clear_game_connect();

    for (;;)
    {
        uint64_t now = plat_ms();
        int mp = read_menu_port();

        if (mp > 0)
            plat_menu_port = mp;

        if (!checked)
        {
            int status = ask("version", NULL, page, sizeof page);

            /* Accept any payload on the same major.minor line (e.g. 0.9.x). An exact match was
             * too strict: the app and the payload are installed and updated separately, so a
             * patch-level skew (app 0.9.30 vs an autoloaded 0.9.28) would otherwise hard-lock
             * the app into a restart loop it cannot escape, since a running payload won't close
             * to make way for the bundled one. Only a different major.minor still gets replaced. */
            if (status == 200 && same_minor(page, LP_RELEASE))
            {
                checked = 1;
                next_state = next_list = 0;
                link_is(LINK_OK);
                continue;
            }

            /* A payload may be autoloaded and still coming up, so wait a few seconds before
             * pushing our own, and push at most twice with a long gap. This stops instances
             * piling up and killing a running one, which would drop a game's plugin widen and
             * watch mid-launch and leave the game crashing or stuck. */
            /* Counted in time, not tries: against a stuck copy each try waits out its own
             * time limit, and eight of them kept "Starting" up for over half a minute. */
            if (!first)
                first = now;

            if ((!sent && now - first >= 3200) || (sent && now - sent > 25000 && sends < 2))
            {
                sends++;
                sent = now;

                if (load_payload())
                    link_is(status < 0 ? LINK_LOADER : LINK_OLD);
                else
                    link_is(LINK_STARTING);
            }
            else if (!sent)
                link_is(LINK_STARTING); /* giving an autoloaded payload time to answer first */
            else if (now - sent > 25000)
                link_is(status < 0 ? LINK_LOADER : LINK_OLD);

            usleep(400000);
            continue;
        }

        pthread_mutex_lock(&net_lock);

        int have = queued > 0, kind = 0, refresh = want_refresh;
        char what[16], body[480], id[12];

        if (have)
        {
            kind = queue[0].kind;
            memcpy(what, queue[0].what, sizeof what);
            memcpy(body, queue[0].body, sizeof body);
            memmove(queue, queue + 1, (size_t)--queued * sizeof queue[0]);
        }

        memcpy(id, want, sizeof id);
        want_refresh = 0;
        pthread_mutex_unlock(&net_lock);

        if (have)
        {
            char error[200] = "";
            int status = ask(what, body, page, sizeof page);

            if (status != 200)
                snprintf(error, sizeof error, "Lobbyjack isn't answering");
            else
                js_text(page, "error", error, sizeof error);

            pthread_mutex_lock(&net_lock);

            if (kind != R_QUIET && nresults < 8)
            {
                results[nresults].kind = kind;
                memcpy(results[nresults++].error, error, sizeof error);
                net_changes++;
            }

            pthread_mutex_unlock(&net_lock);
            next_state = next_list = 0;
            continue;
        }

        if (refresh && id[0])
        {
            if (id[0] != 'l' && id[0] != 'o' && id[0] != 'n') /* those lists need no asking, only reading */
            {
                char b[24];

                snprintf(b, sizeof b, "game=%s", id + 2);
                ask(id[0] == 's' ? "servers" : id[0] == 'p' ? "psxnet" : "rooms", b, page, sizeof page);
            }

            next_list = 0; /* read it now: a list just switched to used to wait out the old one's timer */
        }

        if (now >= next_state)
        {
            if (ask("state", NULL, page, sizeof page) == 200)
            {
                keep(net_state, sizeof net_state, page);
                fetch_pictures(page);
            }
            else
            {
                checked = 0;
                sent = 0;
                sends = 0;
                first = plat_ms() - 3200; /* it was up and has gone: no need to wait for an autoload */
                continue;
            }

            if (ask("friends", NULL, page, sizeof page) == 200)
                keep(net_friends, sizeof net_friends, page);

            if (!net_address[0] && ask("address", NULL, page, sizeof page) == 200)
                keep(net_address, sizeof net_address, page);

            next_state = now + 1500;
        }

        if (want_summary && now >= next_summary)
        {
            if (ask("summary", NULL, page, sizeof page) == 200 && strlen(page) < sizeof net_summary)
            {
                pthread_mutex_lock(&net_lock);

                if (strcmp(net_summary, page))
                    net_changes++;

                snprintf(net_summary, sizeof net_summary, "%s", page);
                pthread_mutex_unlock(&net_lock);
            }

            next_summary = now + 10000;
        }

        if (want_log && now >= next_log)
        {
            if (ask("logtail", NULL, page, sizeof page) == 200)
            {
                pthread_mutex_lock(&net_lock);
                snprintf(net_log, sizeof net_log, "%s", page);
                net_changes++;
                pthread_mutex_unlock(&net_lock);
            }

            if (ask("latest", NULL, page, sizeof page) == 200 && strlen(page) < sizeof net_latest && strspn(page, "0123456789.") == strlen(page))
            {
                pthread_mutex_lock(&net_lock);

                if (strcmp(net_latest, page))
                    net_changes++;

                snprintf(net_latest, sizeof net_latest, "%s", page);
                pthread_mutex_unlock(&net_lock);
            }

            next_log = now + 2500;
        }

        if (id[0] && now >= next_list)
        {
            char path[40];

            snprintf(path, sizeof path, id[0] == 's' ? "servers?game=%s" : id[0] == 'p' ? "psxnet%s" : id[0] == 'l' ? "lan%s" : id[0] == 'o' ? "online%s" : id[0] == 'n' ? "rpcn%s" : "rooms?which=%s", id + 2);

            if (ask(path, NULL, page, sizeof page) == 200)
            {
                pthread_mutex_lock(&net_lock);

                if (strcmp(net_list_id, id))
                {
                    snprintf(net_list_id, sizeof net_list_id, "%s", id);
                    net_changes++;
                }

                pthread_mutex_unlock(&net_lock);
                keep(net_list, sizeof net_list, page);
            }

            next_list = now + (js_int(page, "busy") ? 500 : 4000);
        }

        usleep(40000);
    }

    return NULL;
}

void net_start(void)
{
    pthread_t t;

    if (!pthread_create(&t, NULL, work, NULL))
        pthread_detach(t);
}

void net_log_watch(int on)
{
    want_log = on;
}

void net_summary_watch(int on)
{
    want_summary = on;
}

void net_watch(const char *id, int refresh)
{
    pthread_mutex_lock(&net_lock);

    if (strcmp(want, id))
    {
        snprintf(want, sizeof want, "%s", id);
        net_list[0] = net_list_id[0] = 0;
    }

    want_refresh |= refresh;
    net_changes++;
    pthread_mutex_unlock(&net_lock);
}

void net_post(int kind, const char *what, const char *body)
{
    pthread_mutex_lock(&net_lock);

    if (queued < 8)
    {
        queue[queued].kind = kind;
        snprintf(queue[queued].what, sizeof queue[0].what, "%s", what);
        snprintf(queue[queued++].body, sizeof queue[0].body, "%s", body);
    }

    pthread_mutex_unlock(&net_lock);
}

void net_field(char *body, size_t size, const char *name, const char *value)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t n = strlen(body);

    n += (size_t)snprintf(body + n, size - n, "%s%s=", n ? "&" : "", name);

    for (; *value && n + 4 < size; value++)
    {
        unsigned char c = (unsigned char)*value;

        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_' || c == '.')
            body[n++] = (char)c;
        else
        {
            body[n++] = '%';
            body[n++] = hex[c >> 4];
            body[n++] = hex[c & 15];
        }
    }

    body[n] = 0;
}

int net_result(int *kind, char *error, size_t size)
{
    int got = 0;

    pthread_mutex_lock(&net_lock);

    if (nresults)
    {
        *kind = results[0].kind;
        snprintf(error, size, "%s", results[0].error);
        memmove(results, results + 1, (size_t)--nresults * sizeof results[0]);
        got = 1;
    }

    pthread_mutex_unlock(&net_lock);

    return got;
}
