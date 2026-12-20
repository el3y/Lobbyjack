/* Public rooms of emulators that run on a jailbroken PS5.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Three projects publish the rooms that are open right now, for anyone to read:
 *  - RetroArch's netplay lobby
 *  - Xenia's netplay server, which the Xbox 360 emulators use
 *  - the Eden lobby, which the Switch emulators use
 * The first two can only be joined from inside the emulator. Playtendoh keeps the
 * Switch room it joins in its settings file, so that one can be picked here.
 */
#ifdef __linux__
#define _GNU_SOURCE
#endif
#include "rooms.h"
#include "link.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define MOST  200
#define SHOWN 50
#define PAGE  (3 << 20)
#define AGAIN_SECS 15

const char *rm_playtendoh = "/data/ps5cemu/ps5cemu.json";

struct open_room
{
    char name[64], game[64], host[40], addr[24];
    int players, max, locked;
};

static struct list
{
    const char *id, *url, *header;
    int count, busy;
    time_t asked;
    char trouble[80];
    struct open_room rooms[MOST];
} lists[] = {
    {.id = "ra", .url = "http://lobby.libretro.com/list/"},
    {.id = "x360", .url = "https://xenia-netplay-2a0298c0e3f4.herokuapp.com/v1/sessions"},
    {.id = "nx", .url = "https://api.ynet-fun.xyz/lobby", .header = "api-version: 1"},
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static struct list *find(const char *id)
{
    for (size_t i = 0; i < sizeof lists / sizeof *lists; i++)
        if (!strcmp(lists[i].id, id))
            return &lists[i];

    return NULL;
}

/* ---- just enough JSON: every function stops at the closing zero ---- */

static const char *space(const char *p)
{
    return p + strspn(p, " \t\r\n");
}

static const char *past_text(const char *p)
{
    for (p++; *p && *p != '"'; p++)
        if (*p == '\\' && p[1])
            p++;

    return *p ? p + 1 : p;
}

/* left: how many brackets were still open when the text ran out */
static const char *past_count(const char *p, int *left)
{
    int depth = 0;

    p = space(p);

    do
    {
        if (*p == '"')
        {
            p = past_text(p);
            continue;
        }

        if (*p == '{' || *p == '[')
            depth++;
        else if (*p == '}' || *p == ']')
            depth--;
        else if (!depth)
        {
            p += strcspn(p, ",]} \t\r\n");
            break;
        }

        if (*p)
            p++;
    } while (*p && depth > 0);

    *left = depth;

    return p;
}

static const char *past(const char *p)
{
    int left;

    return past_count(p, &left);
}

/* the value of a key directly inside the object at p */
static const char *get(const char *p, const char *key)
{
    size_t n = strlen(key);

    if (!p || *(p = space(p)) != '{')
        return NULL;

    for (p = space(p + 1); *p == '"';)
    {
        const char *name = p + 1, *end = past_text(p);
        int same = (size_t)(end - name) == n + 1 && !memcmp(name, key, n);

        p = space(end);

        if (*p != ':')
            return NULL;

        p = space(p + 1);

        if (same)
            return p;

        p = space(past(p));

        if (*p != ',')
            return NULL;

        p = space(p + 1);
    }

    return NULL;
}

static const char *first(const char *p)
{
    if (!p || *(p = space(p)) != '[')
        return NULL;

    p = space(p + 1);

    return *p && *p != ']' ? p : NULL;
}

static const char *next(const char *p)
{
    p = space(past(p));

    if (*p != ',')
        return NULL;

    p = space(p + 1);

    return *p ? p : NULL;
}

static int count(const char *list)
{
    int n = 0;

    for (const char *p = first(list); p && n < 999; p = next(p))
        n++;

    return n;
}

static int number(const char *p)
{
    long n = p ? strtol(p, NULL, 10) : 0;

    return n < 0 ? 0 : n > 99999 ? 99999 : (int)n;
}

static int yes(const char *p)
{
    return p && !strncmp(p, "true", 4);
}

static void text(const char *p, char *out, size_t size)
{
    char raw[200];
    size_t n = 0;

    out[0] = 0;

    if (!p || *p != '"')
        return;

    for (p++; *p && *p != '"' && n + 1 < sizeof raw; p++)
    {
        if (*p != '\\')
            raw[n++] = *p;
        else if (!*++p)
            break;
        else if (*p == 'u')
        {
            char hex[5] = "";

            for (int i = 0; i < 4 && p[1] && p[1] != '"'; i++)
                hex[i] = *++p;

            long c = strtol(hex, NULL, 16);

            raw[n++] = c >= 32 && c < 127 ? (char)c : ' ';
        }
        else
            raw[n++] = strchr("\"\\/", *p) ? *p : ' ';
    }

    lp_clean(out, size, raw, n);
}

/* ---- the three lists ---- */

static int public_address(const char *ip)
{
    struct in_addr a;

    if (inet_pton(AF_INET, ip, &a) != 1)
        return 0;

    uint32_t h = ntohl(a.s_addr);

    return !(h >> 24 == 0 || h >> 24 == 10 || h >> 24 == 127 || h >> 28 >= 14 || h >> 20 == 0xac1 || h >> 16 == 0xc0a8 ||
             h >> 16 == 0xa9fe || h >> 22 == 0x191);
}

static int read_retroarch(const char *page, struct open_room *r)
{
    int n = 0;

    for (const char *p = first(page); p && n < MOST; p = next(p))
    {
        const char *f = get(p, "fields");
        char core[40];

        if (!f || !yes(get(f, "connectable")))
            continue;

        memset(r, 0, sizeof *r);
        text(get(f, "game_name"), r->name, sizeof r->name);
        text(get(f, "core_name"), core, sizeof core);
        text(get(f, "username"), r->host, sizeof r->host);

        if (!r->name[0] || !strcmp(r->name, "NA"))
            continue;

        snprintf(r->game, sizeof r->game, "%s", core);
        r->players = number(get(f, "player_count"));
        r->locked = yes(get(f, "has_password"));
        r++;
        n++;
    }

    return n;
}

static int read_x360(const char *page, struct open_room *r)
{
    int n = 0;

    for (const char *t = first(get(page, "Titles")); t; t = next(t))
        for (const char *s = first(get(t, "sessions")); s && n < MOST; s = next(s))
        {
            memset(r, 0, sizeof *r);
            text(get(t, "name"), r->name, sizeof r->name);
            text(get(s, "host_gamertag"), r->host, sizeof r->host);
            text(get(s, "host_presence"), r->game, sizeof r->game);
            r->players = count(get(s, "players"));
            r->max = number(get(s, "total"));

            if (!r->name[0])
                snprintf(r->name, sizeof r->name, "Unknown game");

            if (!r->players)
                r->players = 1;

            r++;
            n++;
        }

    return n;
}

static int read_switch(const char *page, struct open_room *r)
{
    int n = 0;

    for (const char *p = first(get(page, "rooms")); p && n < MOST; p = next(p))
    {
        char ip[20];
        int port = number(get(p, "port"));

        memset(r, 0, sizeof *r);
        text(get(p, "address"), ip, sizeof ip);
        text(get(p, "name"), r->name, sizeof r->name);
        text(get(p, "preferredGameName"), r->game, sizeof r->game);
        r->players = count(get(p, "players"));
        r->max = number(get(p, "maxPlayers"));
        r->locked = yes(get(p, "hasPassword"));

        /* 1 is the only room version the emulators on PS5 speak */
        if (!public_address(ip) || port < 1 || port > 65535 || !r->name[0] || number(get(p, "netVersion")) != 1)
            continue;

        snprintf(r->addr, sizeof r->addr, "%s:%d", ip, port);
        r++;
        n++;
    }

    return n;
}

static int by_players(const void *a, const void *b)
{
    const struct open_room *x = a, *y = b;

    return x->players != y->players ? y->players - x->players : strcmp(x->name, y->name);
}

static void *look(void *arg)
{
    struct list *l = arg;
    char *page = malloc(PAGE);
    struct open_room *r = calloc(MOST, sizeof *r);
    const char *why = NULL;
    int status = page && r ? lp_fetch(l->url, l->header, page, PAGE) : -1, n = 0;

    if (status != 200)
        why = "The room list isn't answering. Try again in a minute";
    else if (*space(page) != (l->id[0] == 'r' ? '[' : '{'))
        why = "The room list couldn't be read";
    else
        n = l->id[0] == 'r' ? read_retroarch(page, r) : l->id[0] == 'x' ? read_x360(page, r) : read_switch(page, r);

    if (r)
        qsort(r, (size_t)n, sizeof *r, by_players);

    pthread_mutex_lock(&lock);

    if (!why)
    {
        memcpy(l->rooms, r, (size_t)n * sizeof *r);
        l->count = n;
    }

    snprintf(l->trouble, sizeof l->trouble, "%s", why ? why : "");
    l->busy = 0;
    pthread_mutex_unlock(&lock);
    lp_log("[rooms] %s: status %d, %d room(s)", l->id, status, n);
    free(page);
    free(r);

    return NULL;
}

const char *rm_refresh(const char *which)
{
    struct list *l = find(which);
    time_t now = time(NULL);
    pthread_t t;
    int bad = 0;

    if (!l)
        return "Unknown list";

    pthread_mutex_lock(&lock);

    if (!l->busy && (!l->asked || now - l->asked >= AGAIN_SECS))
    {
        l->busy = 1;
        l->asked = now;
        l->trouble[0] = 0;
        bad = pthread_create(&t, NULL, look, l);

        if (bad)
            l->busy = 0;
        else
            pthread_detach(t);
    }

    pthread_mutex_unlock(&lock);

    return bad ? "Couldn't start looking for rooms" : NULL;
}

/* ---- joining a Switch room ---- */

/* Replaces one value inside the object at p. The text has to be there already. */
static int put(char *page, size_t size, const char *object, const char *key, const char *value)
{
    char *at = (char *)get(object, key);

    if (!at)
        return -1;

    char *end = (char *)past(at);
    size_t old = (size_t)(end - at), new = strlen(value), rest = strlen(end) + 1;

    if (strlen(page) - old + new + 1 > size)
        return -1;

    memmove(at + new, end, rest);
    memcpy(at, value, new);

    return 0;
}

static const char *give_playtendoh(const struct open_room *r, const char *pass)
{
    const size_t size = 512 << 10;
    char *page = malloc(size), path[160], host[32], port[12], word[48], name[72];
    const char *wrong = NULL;
    FILE *f = fopen(rm_playtendoh, "r");
    size_t n = f && page ? fread(page, 1, size - 1024, f) : 0;

    if (f)
        fclose(f);

    if (!n)
    {
        free(page);
        return "Install Playtendoh and open it once first";
    }

    page[n] = 0;
    snprintf(host, sizeof host, "\"%.*s\"", (int)strcspn(r->addr, ":"), r->addr);
    snprintf(port, sizeof port, "%s", strchr(r->addr, ':') + 1);
    snprintf(word, sizeof word, "\"%s\"", pass);
    snprintf(name, sizeof name, "\"%s\"", r->name); /* lp_clean leaves no quotes or slashes */

    /* the whole file has to make sense, or it is left alone */
    int left;
    const char *end = space(past_count(page, &left));

    if (n >= size - 1024 || left || *space(page) != '{' || *end || put(page, size, get(page, "switch"), "nxRoomHost", host) ||
        put(page, size, get(page, "switch"), "nxRoomPort", port) || put(page, size, get(page, "switch"), "nxRoomName", name) ||
        put(page, size, get(page, "switch"), "nxRoomPassword", word))
        wrong = "This Playtendoh version is too old or too new. Pick the room in its own Multiplayer page";

    if (!wrong)
    {
        snprintf(path, sizeof path, "%s.lanparty", rm_playtendoh);
        f = fopen(path, "w");

        int ok = f && fputs(page, f) >= 0 && !fflush(f) && !fsync(fileno(f));

        if (f)
            ok &= !fclose(f);

        struct stat st;

        if (ok && !stat(rm_playtendoh, &st))
            chmod(path, st.st_mode & 0777);

        if (!ok || rename(path, rm_playtendoh))
        {
            unlink(path);
            wrong = "Couldn't change Playtendoh's settings";
        }
    }

    free(page);

    return wrong;
}

const char *rm_join(const char *addr, const char *pass)
{
    struct list *l = find("nx");
    struct open_room r;
    int listed = 0;

    if (strlen(pass) > 32 || strspn(pass, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-. !?") != strlen(pass))
        return "That password has characters Lobbyjack can't pass on. Pick the room in Playtendoh instead";

    pthread_mutex_lock(&lock);

    for (int i = 0; i < l->count && !listed; i++)
        if (!strcmp(l->rooms[i].addr, addr))
        {
            r = l->rooms[i];
            listed = 1;
        }

    pthread_mutex_unlock(&lock);

    if (!listed)
        return "That room isn't in the list any more. Refresh it";

    if (r.locked && !pass[0])
        return "That room needs a password";

    /* it would write its own settings back over ours */
    if (lp_title_open("PPSA99360"))
        return "Close Playtendoh first, then press Join again";

    return give_playtendoh(&r, pass);
}

__attribute__((format(printf, 4, 5))) static void add(char *out, size_t size, size_t *n, const char *fmt, ...)
{
    va_list ap;

    if (*n >= size)
        return;

    va_start(ap, fmt);

    int k = vsnprintf(out + *n, size - *n, fmt, ap);

    va_end(ap);
    *n = k < 0 || (size_t)k >= size - *n ? size : *n + (size_t)k;
}

size_t rm_json(char *out, size_t size, const char *which)
{
    struct list *l = find(which);
    size_t n = 0;

    if (!l)
        return 0;

    pthread_mutex_lock(&lock);
    add(out, size, &n, "{\"busy\":%d,\"total\":%d,\"trouble\":\"%s\",\"rooms\":[", l->busy, l->count, l->trouble);

    for (int i = 0; i < l->count && i < SHOWN; i++)
    {
        const struct open_room *r = &l->rooms[i];

        add(out, size, &n, "%s{\"name\":\"%s\",\"game\":\"%s\",\"host\":\"%s\",\"addr\":\"%s\",\"players\":%d,\"max\":%d,"
                           "\"locked\":%d}", i ? "," : "", r->name, r->game, r->host, r->addr, r->players, r->max, r->locked);
    }

    add(out, size, &n, "]}");
    pthread_mutex_unlock(&lock);

    return n < size ? n : 0;
}
