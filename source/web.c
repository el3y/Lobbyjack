/* The menu: a small page served to browsers on the home network.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Only private addresses are answered. Changes need a header that other web
 * sites cannot add, and the Host must be a plain address, so a page open in the
 * same browser cannot control this one.
 */
#ifdef __linux__
#define _GNU_SOURCE
#endif
#include "web.h"
#include "link.h"
#include "servers.h"
#include "host.h"
#include "rooms.h"
#include "autoload.h"
#include "launch.h"
#include "look.h"
#include "online.h"
#include "overlay.h"

#pragma weak lp_show_menu
#include "lanlist.h"
#include "psxnet.h"
#include "rpcn.h"

/* In log.c on the payload; the host-side simulator (test/simcon.c) provides its own.
 * Declared here so web.c needn't pull in log.h (which drags in payload-only headers). */
size_t log_recent(char *out, size_t cap);

#ifdef __PROSPERO__
/* Defined in process.c; declared here directly so this file doesn't pull in the payload-only
 * process headers (which the host-side simulator build can't compile). */
void bl_end_older_instances(void);
void bl_end_other_copies(void);
#endif

#include <arpa/inet.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

int lp_web_port = LP_WEB_PORT;
char up_latest[32]; /* the newest release the update check saw, or "" when it hasn't answered */
const char *lp_port_file = "/data/LANParty/port.txt"; /* where we record the menu port the app should use */
uint32_t lp_home_ip;
volatile int lp_tv_views; /* how often the TV has loaded the menu */
volatile time_t lp_web_busy; /* when the request being answered came in, 0 when none is */
char lp_web_busy_what[48];  /* its first line, for the log if it never finishes */

static const char page[] =
#include "page.h"
    ;

static int home_address(uint32_t be)
{
    uint32_t a = ntohl(be);

    if (a >> 16 == 0x0a0d) /* 10.13.x.x are other players */
        return 0;

    return a >> 24 == 127 || a >> 24 == 10 || a >> 20 == 0xac1 || a >> 16 == 0xc0a8 || a >> 16 == 0xa9fe;
}

static void send_all(int c, const char *b, size_t n)
{
    while (n)
    {
        ssize_t k = send(c, b, n, MSG_NOSIGNAL);

        if (k <= 0)
            return;

        b += k;
        n -= (size_t)k;
    }
}

static void reply(int c, const char *status, const char *type, const char *body, size_t n)
{
    char head[512];
    int k = snprintf(head, sizeof head,
                     "HTTP/1.1 %s\r\nContent-Type: %s; charset=utf-8\r\nContent-Length: %zu\r\n"
                     "Connection: close\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n"
                     "X-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\n"
                     "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; "
                     "script-src 'unsafe-inline'; img-src blob:; connect-src 'self'; form-action 'none'\r\n\r\n",
                     status, type, n);

    send_all(c, head, (size_t)k);
    send_all(c, body, n);
}

const char *lp_log_dir = "/data/LANParty";

/* The end of each log, one after the other. The caller frees it. */
static char *logs(size_t *n)
{
    static const struct { const char *file, *what; } all[] = {{"xemonet-crash.txt", "XeMoNet crash"}, {"LANParty.log", "Log"}, {"LANParty.log.prev", "Log from the time before"}};
    const size_t each = 200 << 10;
    char *out = malloc(3 * (each + 100)), path[160];

    *n = 0;

    for (size_t i = 0; out && i < 3; i++)
    {
        snprintf(path, sizeof path, "%s/%s", lp_log_dir, all[i].file);

        FILE *f = fopen(path, "rb");

        *n += (size_t)sprintf(out + *n, "===== %s =====\n", all[i].what);

        if (!f)
        {
            *n += (size_t)sprintf(out + *n, "None\n");
            continue;
        }

        if (!fseek(f, 0, SEEK_END) && ftell(f) > (long)each)
            fseek(f, -(long)each, SEEK_END);
        else
            rewind(f);

        *n += fread(out + *n, 1, each, f);
        fclose(f);
        out[(*n)++] = '\n';
    }

    return out;
}

static const char *header(const char *req, const char *name)
{
    size_t n = strlen(name);

    for (const char *p = strstr(req, "\r\n"); p && strncmp(p, "\r\n\r\n", 4); p = strstr(p + 2, "\r\n"))
        if (!strncasecmp(p + 2, name, n) && p[2 + n] == ':')
        {
            p += 3 + n;

            while (*p == ' ')
                p++;

            return p;
        }

    return NULL;
}

static int host_ok(const char *req)
{
    const char *h = header(req, "Host");
    char ip[16];
    size_t n = h ? strspn(h, "0123456789.") : 0;
    struct in_addr a;

    if (!n || n >= sizeof ip || (h[n] != ':' && h[n] != '\r'))
        return h && !strncmp(h, "localhost", 9) && (h[9] == ':' || h[9] == '\r');

    memcpy(ip, h, n);
    ip[n] = 0;

    return inet_pton(AF_INET, ip, &a) == 1;
}

static int hex(char c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

static void field(const char *body, const char *name, char *out, size_t size)
{
    size_t n = strlen(name), k = 0;

    out[0] = 0;

    for (const char *p = body; p && *p; p = strchr(p, '&'), p = p ? p + 1 : NULL)
    {
        if (strncmp(p, name, n) || p[n] != '=')
            continue;

        for (p += n + 1; *p && *p != '&' && k + 1 < size; p++)
        {
            char c = *p == '+' ? ' ' : *p;

            if (c == '%' && hex(p[1]) >= 0 && hex(p[2]) >= 0)
            {
                c = (char)(hex(p[1]) * 16 + hex(p[2]));
                p += 2;
            }

            if ((unsigned char)c >= 0x20)
                out[k++] = c;
        }

        out[k] = 0;

        return;
    }
}

static void command(int c, const char *what, const char *body)
{
    char name[128], pass[128], code[256], num[8], flag[8], game[8], addr[32], out[200];
    const char *wrong = NULL;

    field(body, "name", name, sizeof name);
    field(body, "pass", pass, sizeof pass);
    field(body, "game", game, sizeof game);

    if (!strcmp(what, "join"))
        wrong = lp_cmd_join(LP_JOIN, name, pass, 0, LP_ROOM_MAX);
    else if (!strcmp(what, "create"))
    {
        field(body, "max", num, sizeof num);
        field(body, "public", flag, sizeof flag);
        wrong = lp_cmd_join(LP_CREATE, name, pass, atoi(flag), atoi(num));
    }
    else if (!strcmp(what, "leave"))
        wrong = lp_cmd_leave();
    else if (!strcmp(what, "kick"))
    {
        field(body, "id", num, sizeof num);
        field(body, "ban", flag, sizeof flag);
        wrong = lp_cmd_kick(atoi(num), atoi(flag));
    }
    else if (!strcmp(what, "nick"))
        wrong = lp_cmd_nick(name);
    else if (!strcmp(what, "look"))
    {
        field(body, "theme", num, sizeof num);
        field(body, "icon", flag, sizeof flag);
        field(body, "picture", addr, sizeof addr);
        wrong = lk_set(num, flag);

        if (!wrong && !strcmp(addr, "none"))
            wrong = lk_no_picture();

        lp_look_changed();
    }
    else if (!strcmp(what, "relay"))
    {
        field(body, "code", code, sizeof code);
        wrong = lp_cmd_relay(code);
    }
    else if (!strcmp(what, "servers"))
        wrong = sv_refresh(game);
    else if (!strcmp(what, "favourite"))
    {
        field(body, "addr", addr, sizeof addr);
        field(body, "on", flag, sizeof flag);
        wrong = sv_favourite(game, addr, !strcmp(flag, "1"));
    }
    else if (!strcmp(what, "rooms"))
        wrong = rm_refresh(game);
    else if (!strcmp(what, "joinroom"))
    {
        field(body, "addr", addr, sizeof addr);
        wrong = rm_join(addr, pass);
    }
    else if (!strcmp(what, "play"))
    {
        field(body, "addr", addr, sizeof addr);
        wrong = !strcmp(game, "iw6") ? al_prepare("Ghosts") : !strcmp(game, "s1") ? al_prepare("Advanced Warfare") : NULL;

        if (!wrong)
            wrong = sv_join(game, addr, pass);
    }
    else if (!strcmp(what, "host") || !strcmp(what, "friend"))
    {
        /* the page asks first; nothing here starts without that answer */
        field(body, "agreed", flag, sizeof flag);
        field(body, "max", num, sizeof num);
        field(body, "ip", addr, sizeof addr);
        field(body, "code", code, sizeof code);
        wrong = strcmp(flag, "1") ? "Read the warning and tick the box first"
              : what[0] == 'h' ? fr_host(atoi(num), addr) : fr_join(code);
    }
    else if (!strcmp(what, "launch"))
        wrong = lp_launch(game);
    else if (!strcmp(what, "psxnet"))
        wrong = !strcmp(game, "start") ? px_start() : !strcmp(game, "stop") ? px_stop() : px_refresh();
    else if (!strcmp(what, "serviceoff"))
        wrong = ol_service_off(name); /* manual switch-off for a stuck network (XeMoNet) */
    else if (!strcmp(what, "tv"))
        wrong = lp_show_menu ? lp_show_menu() : "Not on this console";
    else if (!strcmp(what, "say"))
    {
        char text[200] = "", line[260];

        field(body, "text", text, sizeof text);
        field(body, "addr", addr, sizeof addr);

        if (addr[0]) /* an invitation to a server */
        {
            snprintf(line, sizeof line, "%s %s %s", game, addr, text);
            wrong = strchr(addr, ' ') || !game[0] ? "Pick a server first" : lp_cmd_say(1, line);
        }
        else
            wrong = lp_cmd_say(0, text);
    }
    else if (!strcmp(what, "endfriends"))
        fr_stop();
    else if (!strcmp(what, "forget"))
        sv_forget();
    else if (!strcmp(what, "list"))
        lp_cmd_list();
    else
        wrong = "Unknown request";

    int n = wrong ? snprintf(out, sizeof out, "{\"error\":\"%s\"}", wrong) : snprintf(out, sizeof out, "{}");

    reply(c, "200 OK", "application/json", out, (size_t)n);
}

static void serve(int c)
{
    static char req[LK_SIZE + 4096], json[LK_SIZE];
    size_t n = 0;
    char *body = NULL;
    time_t began = time(NULL);

    while (n + 1 < sizeof req && time(NULL) - began < 4)
    {
        ssize_t k = recv(c, req + n, sizeof req - 1 - n, 0);

        if (k <= 0)
            break;

        n += (size_t)k;
        req[n] = 0;
        body = strstr(req, "\r\n\r\n");

        if (body && !lp_web_busy_what[0])
            snprintf(lp_web_busy_what, sizeof lp_web_busy_what, "%.*s", (int)strcspn(req, "\r\n"), req);

        if (body)
        {
            const char *len = header(req, "Content-Length");
            long want = len ? atol(len) : 0;

            body += 4;

            if (want < 0 || want > (strncmp(req, "POST /api/picture ", 18) ? 2048 : LK_SIZE))
                return;

            if ((size_t)(req + n - body) >= (size_t)want)
                break;

            body = NULL;
        }
    }

    if (!body)
        return;

    if (!host_ok(req))
        reply(c, "403 Forbidden", "text/plain", "Use the console's address", 25);
    else if (!strncmp(req, "GET / ", 6) || !strncmp(req, "GET /?tv ", 9))
    {
        if (req[5] == '?')
            lp_tv_views++;

        reply(c, "200 OK", "text/html", page, sizeof page - 1);
    }
    else if (!strncmp(req, "GET /api/state ", 15))
    {
        size_t k = lp_json(json, sizeof json);

        reply(c, k ? "200 OK" : "500 Error", "application/json", json, k);
    }
    else if (!strncmp(req, "GET /api/version ", 17))
        reply(c, "200 OK", "text/plain", LP_RELEASE, sizeof LP_RELEASE - 1);
    else if (!strncmp(req, "GET /api/address ", 17))
    {
        struct in_addr a = {lp_home_ip};
        char ip[16] = "";

        inet_ntop(AF_INET, &a, ip, sizeof ip);
        reply(c, "200 OK", "text/plain", ip, strlen(ip));
    }
    else if (!strncmp(req, "GET /api/id ", 12))
    {
        /* PSXNet writes the console's own 32-char ID here on its first run; we only read it
         * so the page can show it. Empty if PSXNet hasn't been started yet. */
        char id[64] = "";
        FILE *f = fopen("/data/psxnet/psxnet-console-id.txt", "r");

        if (f)
        {
            if (fgets(id, sizeof id, f))
            {
                size_t e = strlen(id);

                while (e && (id[e - 1] == '\n' || id[e - 1] == '\r' || id[e - 1] == ' ' || id[e - 1] == '\t'))
                    id[--e] = 0;
            }

            fclose(f);
        }

        reply(c, "200 OK", "text/plain", id, strlen(id));
    }
    else if (!strncmp(req, "GET /api/pic?s=", 15))
    {
        char hex[17] = "";
        size_t k = strcspn(req + 15, " ");

        if (k == 16)
            memcpy(hex, req + 15, 16);

        if (hex[0] && !lk_copy(hex, (uint8_t *)json))
            reply(c, "200 OK", "application/octet-stream", json, LK_SIZE);
        else
            reply(c, "404 Not Found", "text/plain", "Not found", 9);
    }
    else if (!strncmp(req, "POST /api/picture ", 18) && header(req, "X-LAN-Party"))
    {
        const char *wrong = lk_set_picture((const uint8_t *)body, (size_t)(req + n - body));
        int k = wrong ? snprintf(json, sizeof json, "{\"error\":\"%s\"}", wrong) : snprintf(json, sizeof json, "{}");

        lp_look_changed();
        reply(c, "200 OK", "application/json", json, (size_t)k);
    }
    else if (!strncmp(req, "GET /api/log ", 13) && header(req, "X-LAN-Party"))
    {
        size_t k;
        char *text = logs(&k);

        reply(c, text ? "200 OK" : "500 Error", "text/plain", text ? text : "", k);
        free(text);
    }
    else if (!strncmp(req, "GET /api/logtail ", 17) && header(req, "X-LAN-Party"))
    {
        /* Just the most recent lines, small enough for the on-console app to show at a glance. */
        char tail[4000];
        size_t k = log_recent(tail, sizeof tail);

        reply(c, "200 OK", "text/plain", tail, k);
    }
    else if (!strncmp(req, "GET /api/latest ", 16))
        reply(c, "200 OK", "text/plain", up_latest, strlen(up_latest));
    else if (!strncmp(req, "GET /log ", 9))
    {
        /* The full log as plain text, so it can be opened and copied from a phone browser on the
         * same Wi-Fi. host_ok() already limits this to the console's own LAN address. */
        size_t k;
        char *text = logs(&k);

        reply(c, text ? "200 OK" : "500 Error", "text/plain", text ? text : "", text ? k : 0);
        free(text);
    }
    else if (!strncmp(req, "GET /api/lan ", 13))
    {
        size_t k = ll_json(json, sizeof json);

        reply(c, k ? "200 OK" : "500 Error", "application/json", json, k);
    }
    else if (!strncmp(req, "GET /api/online ", 16))
    {
        size_t k = ol_json(json, sizeof json);

        reply(c, k ? "200 OK" : "500 Error", "application/json", json, k);
    }
    else if (!strncmp(req, "GET /api/psxnet ", 16))
    {
        size_t k = px_json(json, sizeof json);

        reply(c, k ? "200 OK" : "500 Error", "application/json", json, k);
    }
    else if (!strncmp(req, "GET /api/rpcn ", 14))
    {
        size_t k = rpcn_json(json, sizeof json);

        reply(c, k ? "200 OK" : "500 Error", "application/json", json, k);
    }
    else if (!strncmp(req, "GET /api/friends ", 17))
    {
        size_t k = fr_json(json, sizeof json);

        reply(c, k ? "200 OK" : "500 Error", "application/json", json, k);
    }
    else if (!strncmp(req, "GET /api/summary ", 17))
    {
        size_t k = sv_summary(json, sizeof json);

        reply(c, k ? "200 OK" : "500 Error", "application/json", json, k);
    }
    else if (!strncmp(req, "GET /api/servers?game=", 22) || !strncmp(req, "GET /api/rooms?which=", 21))
    {
        char game[8];
        const char *at = strchr(req, '=') + 1;
        int rooms = req[9] == 'r';
        size_t k = strcspn(at, " &");

        if (k >= sizeof game)
            return;

        memcpy(game, at, k);
        game[k] = 0;
        k = rooms ? rm_json(json, sizeof json, game) : sv_json(json, sizeof json, game);
        reply(c, k ? "200 OK" : "404 Not Found", "application/json", json, k);
    }
    else if (!strncmp(req, "POST /api/", 10) && header(req, "X-LAN-Party"))
    {
        char what[16];
        size_t k = strcspn(req + 10, " ");

        if (k >= sizeof what)
            return;

        memcpy(what, req + 10, k);
        what[k] = 0;
        command(c, what, body);
    }
    else
        reply(c, "404 Not Found", "text/plain", "Not found", 9);
}

/* Record the menu port we actually took, so the app can follow us to a fallback port. */
static void lp_port_write(void)
{
    FILE *f = fopen(lp_port_file, "w");

    if (!f)
        return;

    fprintf(f, "%d\n", lp_web_port);
    fclose(f);
}

void *lp_web_thread(void *arg)
{
    volatile int *quit = arg;
    int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;
    struct sockaddr_in a;

    memset(&a, 0, sizeof a);
#ifndef __linux__
    a.sin_len = sizeof a;
#endif
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)lp_web_port);

    if (s < 0)
        return NULL;

    /* SO_REUSEADDR only. SO_REUSEPORT used to be set too, but it let us "take" the port while a
     * stuck old copy was still listening on it -- and the PS5 kept handing every connection to the
     * old one, so the program never got an answer and sat on "Starting". Without it the port shows
     * as busy, and the loop below ends the stuck copy. */
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);

    /* An instance we just replaced may still be letting go of the port
     * (boot asks the old one to exit). SO_REUSEADDR only covers a socket
     * in TIME_WAIT, not a still-live listener, so wait a few seconds for
     * the handoff instead of leaving the menu dead for the whole session. */
    {
        int base = lp_web_port, ok = 0;

        /* Take the menu port. A copy we just replaced may still be letting go, so give the real port
         * a few seconds and end a stale one that won't quit. But a copy wedged by a game launch can
         * hold the port and ignore even SIGKILL forever -- the "reopen after a game and the menu never
         * comes up, restart needed" case. So don't fight it to the death: after a fair wait, move to a
         * free port nearby and serve there, then record the port so the app follows us to it. */
        for (int port = base; port <= base + 12 && !ok && !*quit; port += 2)
        {
            int span = port == base ? 12 : 3; /* ~6s on the real port, ~1.5s probing each spare */

            lp_web_port = port;
            a.sin_port = htons((uint16_t)port);

            for (int tries = 0; tries < span && !*quit; tries++)
            {
                if (!bind(s, (struct sockaddr *)&a, sizeof a) && !listen(s, 8))
                {
                    ok = 1;
                    break;
                }
                if (errno != EADDRINUSE)
                {
                    lp_log("[menu] could not take port %d, errno=%d", port, errno);
                    close(s);
                    return NULL;
                }
                if (port == base && tries == 0)
                    lp_log("[menu] port %d busy, waiting for the old instance to let go", port);
#ifdef __PROSPERO__
                if (port == base && (tries == 4 || tries == 8))
                {
                    lp_log("[menu] port %d still held; ending any stale instance", port);
                    if (tries == 4)
                        bl_end_older_instances();
                    else
                        bl_end_other_copies(); /* whatever holds it is stuck; try to end it */
                }
#endif
                usleep(500000);
            }

            if (!ok && port == base)
                lp_log("[menu] port %d wouldn't free; moving to a spare port so the menu still comes up", base);
        }

        if (!ok)
        {
            lp_log("[menu] could not take any menu port from %d to %d, errno=%d", base, base + 12, errno);
            lp_toast("Lobbyjack: the menu couldn't start. Restart the console, then load it again");
            close(s);
            return NULL;
        }
        if (lp_web_port != base)
            lp_log("[menu] serving on %d because a stuck copy is holding %d", lp_web_port, base);

        lp_port_write();

        /* told only now, so the address has the port the menu really took */
        char home[INET_ADDRSTRLEN] = "?";
        struct in_addr h = {lp_home_ip};

        inet_ntop(AF_INET, &h, home, sizeof home);
        lp_toast("Lobbyjack menu: http://%s:%d", home, lp_web_port);
    }

    while (!*quit)
    {
        fd_set r;
        struct timeval tv = {0, 250000}, slow = {2, 0};
        struct sockaddr_in from;
        socklen_t len = sizeof from;

        FD_ZERO(&r);
        FD_SET(s, &r);

        if (select(s + 1, &r, NULL, NULL, &tv) <= 0)
            continue;

        int c = accept(s, (struct sockaddr *)&from, &len);

        if (c < 0)
            continue;

        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &slow, sizeof slow);
        setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &slow, sizeof slow);

        if (home_address(from.sin_addr.s_addr))
        {
            lp_web_busy_what[0] = 0;
            lp_web_busy = time(NULL);
            serve(c);
            lp_web_busy = 0;
        }

        close(c);
    }

    close(s);

    return NULL;
}
