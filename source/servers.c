/* Public PC servers that a jailbroken PS5 can join: finding and joining them.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Asks the same public lists that the games' own server browsers use, then asks
 * each server for its name, map and players. Nothing is sent until someone
 * presses Refresh, and only public addresses are ever contacted.
 *
 * Joining:
 *  - Ghosts and Advanced Warfare: CoD-x's web console on this console is given
 *    its own "connect" command.
 *  - Quake III Arena: PS5_Quake3e reads a start-up command from cmdline.txt.
 */
#ifdef __linux__
#define _GNU_SOURCE
#endif
#include "servers.h"
#include "link.h"

#include <arpa/inet.h>
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define MOST   400 /* servers asked per refresh */
#define SHOWN  60
#define WAIT_MS 2500
#define AGAIN_SECS 8

const char *sv_quake_dir = "/data/homebrew/PPSA99319";
int sv_codx_port = 8080;
int sv_allow_private;
const char *sv_master_override;

/* In https.c on the payload; test/simcon.c provides its own. Used only as a
 * fallback, when a game's own master gives us nothing (see from_gameserve). */
int lp_fetch(const char *url, const char *header, char *out, size_t size);
/* gameserve.rs aggregates the same public server lists over a plain JSON API,
 * refreshed every 20s. It's reached only after the UDP master comes up empty,
 * so when it works it fills a list that would otherwise be blank, and when it
 * doesn't the screen is exactly as it was. Off in tests unless SV_HTTP is set. */
#define GS_HOST "gameserve.rs"
#define GS_HEADER "User-Agent: Lobbyjack\r\nAccept: application/json"

struct server
{
    uint32_t ip;
    uint16_t port;
    uint32_t sent;
    int answered, ping, players, bots, max, locked;
    char name[64], map[32], mode[24];
};

static struct game
{
    const char *id, *code, *title;
    const char *masters[3];
    int port, protocol;
    int busy, count;
    time_t asked;
    char trouble[80];
    struct server list[MOST];
} games[] = {
    {.id = "iw6", .code = "IW6", .title = "Ghosts", .masters = {"server.alterware.dev"}, .port = 20810, .protocol = 1},
    {.id = "s1", .code = "S1", .title = "Advanced Warfare", .masters = {"server.alterware.dev"}, .port = 20810, .protocol = 1},
    {.id = "h1", .code = "H1", .title = "Modern Warfare Remastered", .masters = {"h1.auroramod.dev", "master.ezz.lol", "m.ezz.lol"}, .port = 20810, .protocol = 2},
    {.id = "t7", .code = "T7", .title = "Black Ops III", .masters = {"server.alterware.dev"}, .port = 20810, .protocol = 1},
    {.id = "q3", .code = "", .title = "Quake III Arena",
     .masters = {"master.quake3arena.com", "master.ioquake3.org", "master.maverickservers.com"}, .port = 27950, .protocol = 68},
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static uint32_t ticks(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);

    return (uint32_t)((uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000);
}

static struct game *find(const char *id)
{
    for (size_t i = 0; i < sizeof games / sizeof *games; i++)
        if (!strcmp(games[i].id, id))
            return &games[i];

    return NULL;
}

/* A list must not be able to point this console at devices on the home network. */
static int public_address(uint32_t be)
{
    uint32_t a = ntohl(be);

    if (sv_allow_private)
        return 1;

    return !(a >> 24 == 0 || a >> 24 == 10 || a >> 24 == 127 || a >> 28 >= 14 || a >> 20 == 0xac1 ||
             a >> 16 == 0xc0a8 || a >> 16 == 0xa9fe || a >> 22 == 0x191);
}

static struct sockaddr_in address(uint32_t ip, int port)
{
    struct sockaddr_in a;

    memset(&a, 0, sizeof a);
#ifndef __linux__
    a.sin_len = sizeof a;
#endif
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = ip;

    return a;
}

/* Reads \key\value\key\value */
static int info(const char *text, const char *key, char *out, size_t size)
{
    size_t k = strlen(key);

    out[0] = 0;
    text = strchr(text, '\\');

    while (text)
    {
        const char *name = text + 1, *sep = strchr(name, '\\');

        if (!sep)
            return 0;

        const char *value = sep + 1, *end = strchr(value, '\\');
        size_t n = end ? (size_t)(end - value) : strlen(value);

        if ((size_t)(sep - name) == k && !strncasecmp(name, key, k))
        {
            char raw[200];
            size_t w = 0;

            for (size_t i = 0; i < n && w + 1 < sizeof raw; i++)
            {
                if (value[i] == '^' && i + 1 < n) /* colour codes */
                {
                    i++;
                    continue;
                }

                raw[w++] = value[i];
            }

            raw[w] = 0;
            lp_clean(out, size, raw, w);

            return 1;
        }

        text = end;
    }

    return 0;
}

static int number(const char *text, const char *key)
{
    char v[12];

    info(text, key, v, sizeof v);

    int n = atoi(v);

    return n < 0 ? 0 : n > 999 ? 999 : n;
}

static const char *quake_mode(int n)
{
    static const char *modes[] = {"Free for all", "Tournament", "Single player", "Team deathmatch", "Capture the flag"};

    return n >= 0 && n < 5 ? modes[n] : "Other";
}

static int take_list(struct server *list, int count, const uint8_t *b, int n)
{
    /* records of "\" ip4 port2, after the reply's name */
    int at = 22;

    while (at < n && b[at] != '\\')
        at++;

    while (at + 7 <= n && b[at] == '\\' && count < MOST)
    {
        struct server s;

        memset(&s, 0, sizeof s);
        memcpy(&s.ip, b + at + 1, 4);
        s.port = (uint16_t)(b[at + 5] << 8 | b[at + 6]);
        at += 7;

        if (!memcmp(&s.ip, "EOT", 3) || !s.port || !public_address(s.ip))
            continue;

        int have = 0;

        for (int i = 0; i < count && !have; i++)
            have = list[i].ip == s.ip && list[i].port == s.port;

        if (!have)
            list[count++] = s;
    }

    return count;
}

static int by_players(const void *a, const void *b)
{
    const struct server *x = a, *y = b;

    if (x->players != y->players)
        return y->players - x->players;

    return x->ping - y->ping;
}

/* Ghosts and Advanced Warfare servers send short names. Unknown ones stay as they are. */
static void readable(char *s, size_t size)
{
    static const struct { const char *code, *name; } names[] = {
        {"mp_prisonbreak", "Prison Break"},
        {"mp_dart", "Octane"},
        {"mp_lonestar", "Tremor"},
        {"mp_frag", "Freight"},
        {"mp_snow", "Whiteout"},
        {"mp_fahrenheit", "Stormfront"},
        {"mp_hashima", "Siege"},
        {"mp_warhawk", "Warhawk"},
        {"mp_sovereign", "Sovereign"},
        {"mp_zebra", "Overlord"},
        {"mp_skeleton", "Stonehaven"},
        {"mp_chasm", "Chasm"},
        {"mp_flooded", "Flooded"},
        {"mp_strikezone", "Strikezone"},
        {"mp_descent_new", "Free Fall"},
        {"mp_ca_red_river", "Containment"},
        {"mp_ca_rumble", "BayView"},
        {"mp_swamp", "Fog"},
        {"mp_boneyard_ns", "Ignition"},
        {"mp_dome_ns", "Unearthed"},
        {"mp_battery3", "Ruins"},
        {"mp_ca_impact", "Collision"},
        {"mp_ca_behemoth", "Behemoth"},
        {"mp_dig", "Pharaoh"},
        {"mp_favela_iw6", "Favela"},
        {"mp_pirate", "Mutiny"},
        {"mp_zulu", "Departed"},
        {"mp_conflict", "Dynasty"},
        {"mp_mine", "Goldrush"},
        {"mp_shipment_ns", "Showtime"},
        {"mp_zerosub", "Subzero"},
        {"mp_refraction", "Ascend"},
        {"mp_lab2", "Bio Lab"},
        {"mp_comeback", "Comeback"},
        {"mp_laser2", "Defender"},
        {"mp_detroit", "Detroit"},
        {"mp_greenband", "Greenband"},
        {"mp_levity", "Horizon"},
        {"mp_instinct", "Instinct"},
        {"mp_recovery", "Recovery"},
        {"mp_venus", "Retreat"},
        {"mp_prison", "Riot"},
        {"mp_solar", "Solar"},
        {"mp_terrace", "Terrace"},
        {"mp_dam", "Atlas Gorge"},
        {"mp_spark", "Chop Shop"},
        {"mp_climate_3", "Climate"},
        {"mp_sector17", "Compound"},
        {"mp_lost", "Core"},
        {"mp_torqued", "Drift"},
        {"mp_fracture", "Fracture"},
        {"mp_kremlin", "Kremlin"},
        {"mp_lair", "Overload"},
        {"mp_bigben2", "Parliament"},
        {"mp_perplex_1", "Perplex"},
        {"mp_liberty", "Quarantine"},
        {"mp_clowntown3", "Sideshow"},
        {"mp_blackbox", "Site 244"},
        {"mp_highrise2", "Skyrise"},
        {"mp_seoul2", "Swarm"},
        {"mp_urban", "Urban"},
        {"war", "Team Deathmatch"},
        {"dm", "Free-for-all"},
        {"dom", "Domination"},
        {"sd", "Search and Destroy"},
        {"sr", "Search and Rescue"},
        {"conf", "Kill Confirmed"},
        {"blitz", "Blitz"},
        {"cranked", "Cranked"},
        {"infect", "Infected"},
        {"sotf", "Hunt"},
        {"sotf_ffa", "Hunt"},
        {"grind", "Grind"},
        {"gun", "Gun Game"},
        {"hp", "Hardpoint"},
        {"ctf", "Capture the Flag"},
        {"ball", "Uplink"},
        {"twar", "Momentum"},
        {"horde", "Safeguard"},
    };

    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        if (!strcmp(s, names[i].code))
        {
            snprintf(s, size, "%s", names[i].name);
            return;
        }
}

/* --- minimal JSON reader, enough for the gameserve.rs fallback below --------
 * It skips whole string and object tokens as it goes, so a server name that
 * contains a brace can't throw the structure off. Only the handful of fields
 * the list needs are read; everything else is skipped. */
static const char *j_ws(const char *p, const char *e)
{
    while (p < e && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r'))
        p++;

    return p;
}

static const char *j_skip_string(const char *p, const char *e)
{
    for (p++; p < e; p++)
        if (*p == '\\')
            p++;
        else if (*p == '"')
            return p + 1;

    return e;
}

/* Copies the string literal at p (opening quote) into out, decoding the escapes
 * that turn up in server names. Returns the char after the closing quote. */
static const char *j_string(const char *p, const char *e, char *out, size_t size)
{
    size_t k = 0;

    if (p >= e || *p != '"')
        return NULL;

    for (p++; p < e && *p != '"'; p++)
    {
        char c = *p;

        if (c == '\\' && p + 1 < e)
        {
            p++;
            c = *p == 'n' ? '\n' : *p == 't' ? '\t' : *p == 'u' ? '?' : *p;

            if (*p == 'u')
                p += 4;
        }

        if (size && k + 1 < size)
            out[k++] = c;
    }

    if (size)
        out[k < size ? k : size - 1] = 0;

    return p < e ? p + 1 : NULL;
}

static const char *j_skip_value(const char *p, const char *e)
{
    p = j_ws(p, e);

    if (p >= e)
        return p;

    if (*p == '"')
        return j_skip_string(p, e);

    if (*p == '{' || *p == '[')
    {
        char open = *p, close = open == '{' ? '}' : ']';
        int depth = 0;

        for (; p < e; p++)
            if (*p == '"')
                p = j_skip_string(p, e) - 1;
            else if (*p == open)
                depth++;
            else if (*p == close && --depth == 0)
                return p + 1;

        return e;
    }

    while (p < e && *p != ',' && *p != '}' && *p != ']')
        p++;

    return p;
}

/* Returns a pointer to the value of a top-level key inside the object at o, or
 * NULL. String and object values are skipped whole, so only real top-level keys
 * match -- a "name" nested inside "map" won't be mistaken for the server's. */
static const char *j_value(const char *o, const char *e, const char *key)
{
    const char *p = o;

    while (p < e && *p != '{')
        p++;

    for (p++; p < e;)
    {
        char k[24];

        p = j_ws(p, e);

        if (p >= e || *p == '}')
            break;

        if (*p != '"')
        {
            p++;
            continue;
        }

        const char *after = j_string(p, e, k, sizeof k);

        if (!after)
            break;

        p = j_ws(after, e);

        if (p < e && *p == ':')
            p = j_ws(p + 1, e);

        if (!strcmp(k, key))
            return p;

        p = j_skip_value(p, e);
        p = j_ws(p, e);

        if (p < e && *p == ',')
            p++;
    }

    return NULL;
}

/* Text from the web list is cleaned before it's kept: colour codes out, and only plain
 * characters that are safe inside our own JSON and on the screen (a quote becomes ', a
 * backslash /). Without this a name holding a quote or backslash broke the list the menu reads. */
static void j_tidy(char *s, size_t size)
{
    char raw[200];
    size_t w = 0;

    for (size_t i = 0; s[i] && w + 1 < sizeof raw; i++)
    {
        if (s[i] == '^' && s[i + 1]) /* colour codes */
        {
            i++;
            continue;
        }

        raw[w++] = s[i];
    }

    raw[w] = 0;
    lp_clean_text(s, size, raw, w);
}

static int j_count(const char *v)
{
    int n = v ? atoi(v) : 0;

    return n < 0 ? 0 : n > 999 ? 999 : n;
}

/* Fallback when a game's own master gave us nothing: ask gameserve.rs, which
 * aggregates the same public lists over HTTPS, and fill the list from its JSON.
 * Returns how many servers it found (0 on any trouble -- the caller then just
 * shows what it had, which is nothing, exactly as before). */
static int from_gameserve(struct game *g, struct server *list, int cap)
{
    char url[128];
    char *page = malloc(96 << 10);
    int count = 0;

    if (!page)
        return 0;

    snprintf(url, sizeof url, "https://%s/api/v1/servers?game=%s&limit=%d", GS_HOST, g->code, SHOWN);

    if (lp_fetch(url, GS_HEADER, page, 96 << 10) != 200)
    {
        free(page);
        return 0;
    }

    const char *e = page + strlen(page), *arr = strstr(page, "\"servers\"");

    if (arr)
        arr = strchr(arr, '[');

    for (const char *p = arr ? arr + 1 : e; count < cap;)
    {
        p = j_ws(p, e);

        if (p >= e || *p == ']')
            break;

        if (*p != '{')
        {
            p++;
            continue;
        }

        const char *end = j_skip_value(p, e), *v;
        struct server *s = &list[count];
        char addr[80] = "";

        memset(s, 0, sizeof *s);

        if ((v = j_value(p, end, "address")))
            j_string(v, end, addr, sizeof addr);

        if ((v = j_value(p, end, "name")))
            j_string(v, end, s->name, sizeof s->name);

        if ((v = j_value(p, end, "players")))
        {
            const char *pe = j_skip_value(v, end), *c = j_value(v, pe, "current"), *m = j_value(v, pe, "max");

            s->players = j_count(c);
            s->max = j_count(m);
        }

        if ((v = j_value(p, end, "map")))
        {
            const char *me = j_skip_value(v, end), *d = j_value(v, me, "display");

            if (d)
                j_string(d, me, s->map, sizeof s->map);
        }

        char *colon = strrchr(addr, ':');

        if (colon)
        {
            struct in_addr ia;

            *colon = 0;

            int port = atoi(colon + 1);

            j_tidy(s->name, sizeof s->name);
            j_tidy(s->map, sizeof s->map);

            if (inet_pton(AF_INET, addr, &ia) == 1 && public_address(ia.s_addr) && port > 0 && port < 65536 && s->name[0])
            {
                s->ip = ia.s_addr;
                s->port = (uint16_t)port;
                s->answered = 1;
                count++;
            }
        }

        p = j_ws(end, e);

        if (p < e && *p == ',')
            p++;
    }

    free(page);

    return count;
}

static void *look(void *arg)
{
    struct game *g = arg;
    struct server *list = calloc(MOST, sizeof *list);
    int s = socket(AF_INET, SOCK_DGRAM, 0), count = 0, good = 0;
    const char *why = NULL;
    uint8_t b[4096];
    struct sockaddr_in masters[3];
    int nm = 0;

    if (!list || s < 0)
        why = "No network connection";

    for (int i = 0; i < 3 && !why; i++)
    {
        const char *host = sv_master_override && i == 0 ? sv_master_override : sv_master_override ? NULL : g->masters[i];
        struct in_addr ip;

        if (!host || lp_resolve(host, &ip))
            continue;

        masters[nm++] = address(ip.s_addr, g->port);
    }

    if (!why && !nm)
        why = "Can't find the public server list";

    if (!why)
    {
        struct timeval tv = {0, 20000};
        char ask[96], challenge[12];
        uint8_t r[4] = {0};
        uint32_t began = ticks();
        int size = 256 << 10;

        setsockopt(s, SOL_SOCKET, SO_RCVBUF, &size, sizeof size);
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);

        int n = g->code[0] ? snprintf(ask, sizeof ask, "\xff\xff\xff\xffgetservers %s %d full empty", g->code, g->protocol)
                           : snprintf(ask, sizeof ask, "\xff\xff\xff\xffgetservers %d full empty", g->protocol);

        for (int i = 0; i < nm; i++)
            (void)!sendto(s, ask, (size_t)n, 0, (struct sockaddr *)&masters[i], sizeof masters[i]);

        while (ticks() - began < WAIT_MS && count < MOST)
        {
            struct sockaddr_in from;
            socklen_t len = sizeof from;
            ssize_t got = recvfrom(s, b, sizeof b, 0, (struct sockaddr *)&from, &len);
            int known = 0;

            for (int i = 0; i < nm; i++)
                known |= from.sin_addr.s_addr == masters[i].sin_addr.s_addr && from.sin_port == masters[i].sin_port;

            if (got > 22 && known && !strncasecmp((char *)b + 4, "getserversResponse", 18))
            {
                count = take_list(list, count, b, (int)got);
                /* a long list comes in several parts; wait briefly for the next */
                if (WAIT_MS - (ticks() - began) > 600)
                    began = ticks() - (WAIT_MS - 600);
            }
        }

        if (!count)
            why = "The public server list isn't answering";

        lp_random(r, sizeof r);
        snprintf(challenge, sizeof challenge, "%08x", (unsigned)lp_get32(r));

        n = snprintf(ask, sizeof ask, "\xff\xff\xff\xff%s %s", g->code[0] ? "getInfo" : "getinfo", challenge);

        int sent = 0;
        uint32_t last = ticks();

        while (count && (sent < count || ticks() - last < WAIT_MS))
        {
            if (sent < count)
            {
                struct sockaddr_in to = address(list[sent].ip, list[sent].port);

                list[sent].sent = last = ticks();
                (void)!sendto(s, ask, (size_t)n, 0, (struct sockaddr *)&to, sizeof to);
                sent++;
            }

            for (;;)
            {
                struct sockaddr_in from;
                socklen_t len = sizeof from;
                ssize_t got = recvfrom(s, b, sizeof b - 1, sent < count ? MSG_DONTWAIT : 0, (struct sockaddr *)&from, &len);

                if (got < 0)
                    break;

                char echo[16], game[16];

                b[got] = 0;

                if (got < 18 || memcmp(b, "\xff\xff\xff\xffinfoResponse", 16))
                    continue;

                const char *t = (char *)b + 16;

                info(t, "challenge", echo, sizeof echo);
                info(t, "gamename", game, sizeof game);

                if (strcmp(echo, challenge) || (g->code[0] && strcmp(game, g->code)))
                    continue;

                for (int i = 0; i < sent; i++)
                {
                    struct server *v = &list[i];

                    if (v->ip != from.sin_addr.s_addr || v->port != ntohs(from.sin_port) || v->answered)
                        continue;

                    v->answered = 1;
                    v->ping = (int)(ticks() - v->sent);
                    info(t, "hostname", v->name, sizeof v->name);
                    info(t, "mapname", v->map, sizeof v->map);

                    if (g->code[0])
                        readable(v->map, sizeof v->map);

                    v->max = number(t, "sv_maxclients");
                    v->players = number(t, "clients");
                    v->bots = number(t, "bots");

                    if (g->code[0])
                    {
                        info(t, "gametype", v->mode, sizeof v->mode);
                        readable(v->mode, sizeof v->mode);
                        v->players = v->players > v->bots ? v->players - v->bots : 0;
                        v->locked = number(t, "isPrivate") > 0;
                    }
                    else
                    {
                        char humans[8];

                        snprintf(v->mode, sizeof v->mode, "%s", quake_mode(number(t, "gametype")));
                        v->locked = number(t, "g_needpass") > 0;

                        if (info(t, "g_humanplayers", humans, sizeof humans))
                            v->players = atoi(humans);
                    }

                    if (!v->name[0])
                        snprintf(v->name, sizeof v->name, "Unnamed server");

                    break;
                }
            }

            if (sent < count)
                usleep(4000);
        }

        for (int i = 0; i < count; i++)
            if (list[i].answered)
                list[good++] = list[i];

        if (!why && !good)
            why = "No servers answered";

        qsort(list, (size_t)good, sizeof *list, by_players);
    }

    /* The game's own master gave us nothing. Try the HTTPS aggregator, which may
     * answer where a UDP master was down, blocked or slow to resolve. */
    if (!good && g->code[0])
    {
        int c = from_gameserve(g, list, MOST);

        if (c > 0)
        {
            good = c;
            why = NULL;
            qsort(list, (size_t)good, sizeof *list, by_players);
            lp_log("[servers] %s: %d from gameserve.rs", g->title, good);
        }
    }

    pthread_mutex_lock(&lock);

    if (good)
        memcpy(g->list, list, (size_t)good * sizeof *list);

    if (good || !why)
        g->count = good;

    snprintf(g->trouble, sizeof g->trouble, "%s", why ? why : "");
    g->busy = 0;
    pthread_mutex_unlock(&lock);
    lp_log("[servers] %s: %d listed, %d answered%s%s", g->title, count, good, why ? ", " : "", why ? why : "");

    if (s >= 0)
        close(s);

    free(list);

    return NULL;
}

const char *sv_refresh(const char *id)
{
    struct game *g = find(id);
    pthread_t t;
    time_t now = time(NULL);

    if (!g)
        return "Unknown game";

    pthread_mutex_lock(&lock);

    if (g->busy || (g->asked && now - g->asked < AGAIN_SECS))
    {
        pthread_mutex_unlock(&lock);
        return NULL; /* the last answer is still fresh */
    }

    g->busy = 1;
    g->asked = now;
    g->trouble[0] = 0;

    int bad = pthread_create(&t, NULL, look, g);

    if (bad)
        g->busy = 0;
    else
        pthread_detach(t);

    pthread_mutex_unlock(&lock);

    return bad ? "Couldn't start looking for servers" : NULL;
}

/* One short request to CoD-x on this console. Returns the HTTP status or -1. */
static int codx(int port, const char *method, const char *path, const char *body, char *out, size_t size)
{
    char req[400];
    int s = socket(AF_INET, SOCK_STREAM, 0), status = -1;
    struct sockaddr_in a = address(htonl(INADDR_LOOPBACK), port);
    struct timeval tv = {2, 0};
    size_t n = 0;

    if (s < 0)
        return -1;

    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);

    int k = snprintf(req, sizeof req, "%s %s HTTP/1.1\r\nHost: 127.0.0.1:%d\r\nX-CoD-X: 1\r\nContent-Length: %zu\r\n"
                                      "Connection: close\r\n\r\n%s", method, path, port, strlen(body), body);

    if (k > 0 && k < (int)sizeof req && !connect(s, (struct sockaddr *)&a, sizeof a) &&
        send(s, req, (size_t)k, MSG_NOSIGNAL) == k)
        while (n + 1 < size)
        {
            ssize_t got = recv(s, out + n, size - 1 - n, 0);

            if (got <= 0)
                break;

            n += (size_t)got;
        }

    out[n] = 0;
    close(s);

    if (!strncmp(out, "HTTP/1.", 7) && n > 12)
        status = atoi(out + 9);

    char *text = strstr(out, "\r\n\r\n");

    if (text)
        memmove(out, text + 4, strlen(text + 4) + 1);
    else
        out[0] = 0;

    return status;
}

#define NOT_RUNNING "The game isn't running"

static const char *join_cod(const char *addr, const char *pass)
{
    char out[1024], line[96];

    snprintf(line, sizeof line, "connect %s%s%s", addr, pass[0] ? " " : "", pass);

    /* other tools use 8080 too, and CoD-x then takes the next free port */
    for (int p = sv_codx_port; p < sv_codx_port + 10; p++)
    {
        int major, minor;

        if (codx(p, "GET", "/api/version", "", out, sizeof out) != 200 || sscanf(out, "%d.%d", &major, &minor) != 2 ||
            !strchr(out, '\n'))
            continue;

        if (codx(p, "POST", "/api/run", line, out, sizeof out) == 200 && !strncmp(out, "ok", 2))
            return NULL;

        return "CoD-x didn't accept the join. Try again at the main menu";
    }

    return NOT_RUNNING;
}

/* A server picked before its game was started. It is joined once CoD-x says the
 * game has reached its menus, and forgotten after a while or when replaced. */
#define WAIT_PICK_SECS 900

int sv_settle_ms = 8000; /* the menus need a moment after the first frame */

static struct
{
    char game[8], addr[32], pass[40], name[64];
    unsigned ticket;
    int on;
} picked;

/* 1 when this game's menus are up, 0 when they are not, -1 for no CoD-x at all */
static int at_menus(const char *code)
{
    const size_t size = 256 << 10;
    char *text = malloc(size), mine[16];
    int ready = -1;

    if (!text)
        return -1;

    snprintf(mine, sizeof mine, "%s (", code);

    for (int p = sv_codx_port; p < sv_codx_port + 10 && ready < 0; p++)
    {
        int major, minor;

        if (codx(p, "GET", "/api/version", "", text, size) != 200 || sscanf(text, "%d.%d", &major, &minor) != 2 ||
            !strchr(text, '\n'))
            continue;

        ready = 0;

        if (codx(p, "GET", "/api/log?since=0", "", text, size) != 200)
            continue;

        /* the other Call of Duty must not be sent this game's server */
        char *found = strstr(text, " detected");

        while (found && found > text && found[-1] != '\n')
            found--;

        if (found && !strstr(found, mine))
            continue;

        ready = strstr(text, "first game frame") != NULL;
    }

    free(text);

    return ready;
}

static void *wait_for_game(void *arg)
{
    unsigned ticket = (unsigned)(uintptr_t)arg;
    time_t began = time(NULL);

    for (;;)
    {
        char id[8], addr[32], pass[40];

        usleep(sv_settle_ms > 2000 ? 2000000 : 200000);
        pthread_mutex_lock(&lock);

        int mine = picked.on && picked.ticket == ticket;

        if (mine && time(NULL) - began > WAIT_PICK_SECS)
            mine = picked.on = 0;

        memcpy(id, picked.game, sizeof id);
        memcpy(addr, picked.addr, sizeof addr);
        memcpy(pass, picked.pass, sizeof pass);
        pthread_mutex_unlock(&lock);

        if (!mine)
            return NULL;

        struct game *g = find(id);
        int ready = g ? at_menus(g->code) : -1;

        if (ready != 1)
            continue;

        usleep((useconds_t)sv_settle_ms * 1000);
        pthread_mutex_lock(&lock);
        mine = picked.on && picked.ticket == ticket;

        if (mine)
            picked.on = 0;

        pthread_mutex_unlock(&lock);

        if (mine)
        {
            const char *wrong = join_cod(addr, pass);

            lp_log("[servers] joining the picked %s server%s%s", g->title, wrong ? ": " : "", wrong ? wrong : "");
        }

        return NULL;
    }
}

static const char *keep_pick(const struct game *g, const char *addr, const char *pass, const char *name)
{
    pthread_t t;

    pthread_mutex_lock(&lock);
    snprintf(picked.game, sizeof picked.game, "%s", g->id);
    snprintf(picked.addr, sizeof picked.addr, "%s", addr);
    snprintf(picked.pass, sizeof picked.pass, "%s", pass);
    snprintf(picked.name, sizeof picked.name, "%s", name);
    picked.on = 1;

    unsigned ticket = ++picked.ticket;

    if (pthread_create(&t, NULL, wait_for_game, (void *)(uintptr_t)ticket))
        picked.on = 0;
    else
        pthread_detach(t);

    int on = picked.on;

    pthread_mutex_unlock(&lock);

    return on ? NULL : "Start the game with CoD-x first, then press Join at its main menu";
}

void sv_forget(void)
{
    pthread_mutex_lock(&lock);
    picked.on = 0;
    picked.ticket++;
    pthread_mutex_unlock(&lock);
}

static int ours(const char *path)
{
    char line[96] = "", rest[4];
    unsigned a, b, c, d, port;
    FILE *f = fopen(path, "r");

    if (!f)
        return errno == ENOENT;

    int ok = fgets(line, sizeof line, f) &&
             sscanf(line, "+connect %3u.%3u.%3u.%3u:%5u%3s", &a, &b, &c, &d, &port, rest) == 5 && fgetc(f) == EOF;

    fclose(f);

    return ok;
}

static const char *join_quake(const char *addr)
{
    char path[200];
    struct stat st;

    if (stat(sv_quake_dir, &st))
        return "Install PS5_Quake3e 1.4.0 or newer first";

    snprintf(path, sizeof path, "%s/cmdline.txt", sv_quake_dir);

    if (!ours(path))
        return "Quake already has its own cmdline.txt. Move that file first";

    FILE *f = fopen(path, "w");

    if (!f)
        return "Couldn't write to the Quake folder";

    int ok = fprintf(f, "+connect %s\n", addr) > 0;

    ok &= !fclose(f);

    return ok ? NULL : "Couldn't write to the Quake folder";
}

void sv_running(const char *title_id)
{
    char path[200];
    struct stat st;

    if (strcmp(title_id, "PPSA99319"))
        return;

    /* it has read the command by now, so the next start is a normal one */
    snprintf(path, sizeof path, "%s/cmdline.txt", sv_quake_dir);

    if (!stat(path, &st) && ours(path))
        unlink(path);
}

const char *sv_join(const char *id, const char *addr, const char *pass)
{
    struct game *g = find(id);
    char mine[32], name[sizeof picked.name] = "";
    int listed = 0, locked = 0;

    if (!g)
        return "Unknown game";

    if (strlen(pass) > 32 || strspn(pass, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.") != strlen(pass))
        return "Use only letters, numbers, dots, dashes and underscores in the password";

    pthread_mutex_lock(&lock);

    for (int i = 0; i < g->count && !listed; i++)
    {
        struct in_addr a = {.s_addr = g->list[i].ip};
        char ip[INET_ADDRSTRLEN] = "";

        inet_ntop(AF_INET, &a, ip, sizeof ip);
        snprintf(mine, sizeof mine, "%s:%u", ip, g->list[i].port);
        listed = !strcmp(mine, addr);
        locked = g->list[i].locked;

        if (listed)
            snprintf(name, sizeof name, "%s", g->list[i].name);
    }

    pthread_mutex_unlock(&lock);

    /* only addresses from our own list, so nothing else can be slipped in */
    if (!listed)
        return "That server isn't in the list any more. Refresh it";

    if (locked && !strcmp(id, "q3"))
        return "Passworded Quake servers have to be joined inside the game";

    if (locked && !pass[0])
        return "That server needs a password";

    sv_forget();

    if (!strcmp(id, "q3"))
        return join_quake(mine);

    const char *wrong = join_cod(mine, pass);

    return wrong && !strcmp(wrong, NOT_RUNNING) ? keep_pick(g, mine, pass, name) : wrong;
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

size_t sv_json(char *out, size_t size, const char *id)
{
    struct game *g = find(id);
    size_t n = 0;

    if (!g)
        return 0;

    pthread_mutex_lock(&lock);

    int shown = g->count < SHOWN ? g->count : SHOWN;

    add(out, size, &n, "{\"busy\":%d,\"total\":%d,\"trouble\":\"%s\",\"waiting\":\"%s\",\"servers\":[", g->busy,
        g->count, g->trouble, picked.on && !strcmp(picked.game, g->id) ? picked.name : "");

    for (int i = 0; i < shown; i++)
    {
        const struct server *v = &g->list[i];
        struct in_addr a = {.s_addr = v->ip};
        char ip[INET_ADDRSTRLEN] = "";

        inet_ntop(AF_INET, &a, ip, sizeof ip);
        add(out, size, &n, "%s{\"addr\":\"%s:%u\",\"name\":\"%s\",\"map\":\"%s\",\"mode\":\"%s\",\"players\":%d,"
                           "\"bots\":%d,\"max\":%d,\"ping\":%d,\"locked\":%d}",
            i ? "," : "", ip, v->port, v->name, v->map, v->mode, v->players, v->bots, v->max, v->ping, v->locked);
    }

    add(out, size, &n, "]}");
    pthread_mutex_unlock(&lock);

    return n < size ? n : 0;
}
