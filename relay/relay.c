/* Lobbyjack relay.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Passes LAN traffic between players in the same room. Players never learn each
 * other's addresses: everyone gets a made-up MAC and a 10.13.x.x address, and
 * messages that pretend to come from anyone else are dropped. Nothing about
 * players is written to disk, and addresses are never logged.
 */
#define _GNU_SOURCE
#include "monocypher.h"
#include "proto.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#ifdef LP_EMBEDDED
#include "host.h"
#include "link.h"
#endif

#define MAX_PLAYERS 512
#define MAX_ROOMS   128
#define MAX_BANS    64
#define MAX_PER_IP  8
#define TRACKED     4096

#define SILENT_MS     30000
#define PENDING_MS    10000
#define EMPTY_ROOM_MS 60000
#define HOST_AWAY_MS  30000
#define STATE_MS      2000

#define AUTHS_PER_MIN   20
#define PASSWORD_TRIES  8
#define TRY_WINDOW_MS   600000

typedef struct {
    int used, live;
    uint32_t sid;
    uint16_t id;
    struct sockaddr_in addr;
    uint8_t who[32];
    uint8_t ip_hash[16];
    uint8_t rx[32], tx[32];
    uint64_t counter;
    lp_window window;
    uint64_t heard, joined, told;
    int room;
    uint16_t ping;
    char nick[LP_NICK + 1];
    char game[LP_GAME + 1];
    uint16_t icon;
    uint8_t stamp[8]; /* their picture, in a friends room only */
    double frames, bytes, casts, asks, pics, says;
    uint64_t filled;
    uint8_t eph_c[32], welcome[LP_WELCOME_LEN]; /* to repeat a lost WELCOME */
} player;

typedef struct {
    int used, public, max, count, locked;
    char name[LP_ROOM + 1];
    uint8_t pass[32];
    uint8_t host[32];
    uint64_t empty_at, host_gone;
    struct { uint8_t who[32], ip[16]; } bans[MAX_BANS];
    int nbans;
} room;

typedef struct {
    uint8_t ip[16];
    uint64_t auth_at, pass_at;
    int auths, tries;
} tracked;

static player players[MAX_PLAYERS];
static room rooms[MAX_ROOMS];
static tracked track[TRACKED];
static uint8_t secret[32], public_key[32], boot[32];
static int sock = -1, max_players = 200;
#ifndef LP_EMBEDDED
static volatile sig_atomic_t stop;
#endif
/* Set when this runs on one player's console: only that player may make a room. */
static const uint8_t *owner;
static uint64_t now_ms;
static unsigned long passed, refused, limited;

static uint64_t clock_ms(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);

    return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}

#ifdef LP_EMBEDDED
#define say(...) lp_log("[host] " __VA_ARGS__)
#else
__attribute__((format(printf, 1, 2))) static void say(const char *fmt, ...)
{
    char at[32];
    time_t t = time(NULL);
    struct tm tm;
    va_list ap;

    gmtime_r(&t, &tm);
    strftime(at, sizeof at, "%Y-%m-%d %H:%M:%S", &tm);
    printf("%s ", at);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    fflush(stdout);
}
#endif

static void hash_ip(uint8_t out[16], const struct sockaddr_in *a)
{
    crypto_blake2b_keyed(out, 16, boot, 32, (const uint8_t *)&a->sin_addr, 4);
}

/* Fixed-size table: an address can only ever push out another's old entry. */
static tracked *track_ip(const uint8_t ip[16])
{
    uint32_t at = lp_get32(ip);
    tracked *oldest = NULL;

    for (int i = 0; i < 8; i++)
    {
        tracked *t = &track[(at + (uint32_t)i) % TRACKED];
        uint64_t used = t->auth_at > t->pass_at ? t->auth_at : t->pass_at;

        if (used && !memcmp(t->ip, ip, 16))
            return t;

        if (!oldest || used < (oldest->auth_at > oldest->pass_at ? oldest->auth_at : oldest->pass_at))
            oldest = t;
    }

    memset(oldest, 0, sizeof *oldest);
    memcpy(oldest->ip, ip, 16);

    return oldest;
}

static void send_raw(const struct sockaddr_in *to, const void *p, size_t n)
{
    (void)!sendto(sock, p, n, MSG_DONTWAIT, (const struct sockaddr *)to, sizeof *to);
}

static void send_kind(player *p, uint8_t kind, const void *body, size_t n)
{
    uint8_t out[LP_MAX_PKT];
    size_t size = lp_seal(out, p->tx, p->sid, ++p->counter, kind, body, n);

    if (size)
        send_raw(&p->addr, out, size);
}

static void send_error(player *p, uint8_t why) { send_kind(p, LP_K_ERROR, &why, 1); }

static size_t put_text(uint8_t *to, const char *s)
{
    size_t n = strlen(s);

    to[0] = (uint8_t)n;
    memcpy(to + 1, s, n);

    return n + 1;
}

static int same_room(const player *p, int r) { return p->used && p->live && p->room == r; }

/* Pictures only travel in a friends room, hosted on a console. On a relay, where strangers
 * meet, nobody is told there is one and nothing is passed on. */
static void send_icons(player *p)
{
    uint8_t out[LP_ROOM_MAX * 12];
    size_t n = 0;

    for (int i = 0; i < MAX_PLAYERS && n < sizeof out; i++)
        if (same_room(&players[i], p->room))
        {
            lp_put16(out + n, players[i].id);
            lp_put16(out + n + 2, players[i].icon);
            memcpy(out + n + 4, players[i].stamp, 8);
            n += 12;
        }

    send_kind(p, LP_K_ICONS, out, n);
}

static void picture(player *p, uint8_t kind, uint8_t *b, int n)
{
#ifdef LP_EMBEDDED
    if (p->room < 0 || p->pics < 1 || n < 11 || n > 11 + 1200 || (kind == LP_K_ASK && n != 11))
        return;

    p->pics--;

    for (int i = 0; i < MAX_PLAYERS; i++)
        if (same_room(&players[i], p->room) && &players[i] != p && players[i].id == lp_get16(b))
        {
            lp_put16(b, p->id);
            send_kind(&players[i], kind, b, (size_t)n);
            return;
        }
#else
    (void)p, (void)kind, (void)b, (void)n;
#endif
}

/* Only where a friend's own console is the relay: ours never carries messages. */
static void said(player *p, const uint8_t *b, int n)
{
#ifdef LP_EMBEDDED
    uint8_t out[3 + LP_SAY + 1];
    char text[LP_SAY + 1];

    if (p->room < 0 || p->says < 1 || n < 2 || n > 1 + LP_SAY || b[0] > 1)
        return;

    lp_clean_text(text, sizeof text, (const char *)b + 1, (size_t)n - 1);

    if (!text[0])
        return;

    p->says--;
    lp_put16(out, p->id);
    out[2] = b[0];
    memcpy(out + 3, text, strlen(text));

    for (int i = 0; i < MAX_PLAYERS; i++)
        if (same_room(&players[i], p->room))
            send_kind(&players[i], LP_K_SAY, out, 3 + strlen(text));
#else
    (void)p, (void)b, (void)n;
#endif
}

static void send_state(player *p)
{
    uint8_t out[LP_MAX_BODY];
    size_t n = 0;

    p->told = now_ms;

    if (p->room < 0)
    {
        send_kind(p, LP_K_STATE, NULL, 0);
        return;
    }

    const room *r = &rooms[p->room];

    out[n++] = (uint8_t)((r->locked ? LP_F_LOCK : 0) | (r->public ? LP_F_PUB : 0));
    out[n++] = (uint8_t)r->max;
    n += put_text(out + n, r->name);
    out[n++] = (uint8_t)r->count;

    for (int i = 0; i < MAX_PLAYERS; i++)
    {
        const player *q = &players[i];

        if (!same_room(q, p->room))
            continue;

        lp_put16(out + n, q->id);
        n += 2;
        out[n++] = (uint8_t)((!memcmp(q->who, r->host, 32) ? LP_F_HOST : 0) | (q == p ? LP_F_YOU : 0));
        lp_put16(out + n, q->ping);
        n += 2;
        n += put_text(out + n, q->nick);
        n += put_text(out + n, q->game);
    }

    send_kind(p, LP_K_STATE, out, n);
    send_icons(p);
}

static void tell_room(int r)
{
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (same_room(&players[i], r))
            send_state(&players[i]);
}

static void leave_room(player *p)
{
    int at = p->room;

    if (at < 0)
        return;

    room *r = &rooms[at];

    p->room = -1;
    r->count--;

    if (!r->count)
        r->empty_at = now_ms;
    if (!memcmp(p->who, r->host, 32))
        r->host_gone = now_ms;

    tell_room(at);
}

static void drop(player *p)
{
    leave_room(p);
    crypto_wipe(p, sizeof *p);
    p->room = -1;
}

static void pass_hash(uint8_t out[32], const room *r, const char *pass)
{
    crypto_blake2b_ctx c;

    crypto_blake2b_keyed_init(&c, 32, boot, 32);
    crypto_blake2b_update(&c, (const uint8_t *)r->name, sizeof r->name);
    crypto_blake2b_update(&c, (const uint8_t *)pass, strlen(pass));
    crypto_blake2b_final(&c, out);
}

static int get_text(const uint8_t *b, int n, int *at, char *out, int max)
{
    if (*at >= n || b[*at] > max || *at + 1 + b[*at] > n)
        return -1;

    int len = b[*at];

    memcpy(out, b + *at + 1, (size_t)len);
    out[len] = 0;
    *at += 1 + len;

    return len;
}

static void join(player *p, const uint8_t *b, int n)
{
    char raw[LP_ROOM + 1], name[LP_ROOM + 1], pass[LP_PASS + 1];
    int at = 3;

    if (n < 5 || get_text(b, n, &at, raw, LP_ROOM) < 0 || get_text(b, n, &at, pass, LP_PASS) < 0)
        return;

    lp_clean(name, sizeof name, raw, strlen(raw));

    if (strlen(name) < 2)
    {
        send_error(p, LP_E_NAME);
        return;
    }

    int found = -1, spare = -1;

    for (int i = 0; i < MAX_ROOMS; i++)
        if (rooms[i].used && !strcasecmp(rooms[i].name, name))
            found = i;
        else if (!rooms[i].used && spare < 0)
            spare = i;

    /* a repeat of a request that already worked */
    if (found >= 0 && p->room == found)
    {
        send_state(p);
        return;
    }

    if (found < 0 && (b[0] == LP_JOIN || (owner && memcmp(p->who, owner, 32))))
    {
        send_error(p, LP_E_NOROOM);
        return;
    }

    if (found >= 0 && b[0] == LP_CREATE)
    {
        send_error(p, LP_E_TAKEN);
        return;
    }

    if (found < 0)
    {
        if (spare < 0)
        {
            send_error(p, LP_E_BUSY);
            return;
        }

        room *r = &rooms[spare];

        memset(r, 0, sizeof *r);
        r->used = 1;
        r->public = b[1] != 0;
        r->max = b[2] < 2 ? 2 : b[2] > LP_ROOM_MAX ? LP_ROOM_MAX : b[2];
        memcpy(r->name, name, sizeof name);
        r->locked = pass[0] != 0;
        pass_hash(r->pass, r, pass);
        memcpy(r->host, p->who, 32);
        found = spare;
    }
    else
    {
        room *r = &rooms[found];
        int host = !memcmp(r->host, p->who, 32);

        for (int i = 0; i < r->nbans && !host; i++)
            if (!memcmp(r->bans[i].who, p->who, 32) || !memcmp(r->bans[i].ip, p->ip_hash, 16))
            {
                send_error(p, LP_E_BANNED);
                return;
            }

        if (r->locked && !host)
        {
            tracked *t = track_ip(p->ip_hash);
            uint8_t h[32];

            if (now_ms - t->pass_at > TRY_WINDOW_MS)
                t->tries = 0;

            if (t->tries >= PASSWORD_TRIES)
            {
                send_error(p, LP_E_TRIES);
                return;
            }

            pass_hash(h, r, pass);

            if (crypto_verify32(h, r->pass))
            {
                if (!t->tries++)
                    t->pass_at = now_ms;

                send_error(p, LP_E_PASSWORD);
                return;
            }
        }

        if (r->count >= r->max)
        {
            send_error(p, LP_E_FULL);
            return;
        }
    }

    leave_room(p);
    p->room = found;
    p->joined = now_ms;
    rooms[found].count++;

    if (!memcmp(rooms[found].host, p->who, 32))
        rooms[found].host_gone = 0;

    tell_room(found);
}

static void kick(player *p, uint16_t id, int ban)
{
    if (p->room < 0 || memcmp(rooms[p->room].host, p->who, 32))
        return;

    room *r = &rooms[p->room];

    for (int i = 0; i < MAX_PLAYERS; i++)
    {
        player *q = &players[i];

        if (!same_room(q, p->room) || q->id != id || q == p)
            continue;

        if (ban)
        {
            int slot = r->nbans < MAX_BANS ? r->nbans++ : (int)(now_ms % MAX_BANS);

            memcpy(r->bans[slot].who, q->who, 32);
            memcpy(r->bans[slot].ip, q->ip_hash, 16);
        }

        leave_room(q);
        send_error(q, ban ? LP_E_BANNED : LP_E_KICKED);
        send_state(q);

        return;
    }
}

static int by_size(const void *a, const void *b)
{
    const room *x = &rooms[*(const int *)a], *y = &rooms[*(const int *)b];

    return x->count != y->count ? y->count - x->count : strcmp(x->name, y->name);
}

static void list(player *p, uint16_t from)
{
    uint8_t out[1200];
    int order[MAX_ROOMS], total = 0;
    size_t n = 5;

    for (int i = 0; i < MAX_ROOMS; i++)
        if (rooms[i].used && rooms[i].public && rooms[i].count)
            order[total++] = i;

    qsort(order, (size_t)total, sizeof *order, by_size);
    lp_put16(out, (uint16_t)total);
    lp_put16(out + 2, from);
    out[4] = 0;

    for (int i = from; i < total && n + 4 + LP_ROOM + LP_GAME + 2 < sizeof out; i++)
    {
        const room *r = &rooms[order[i]];
        const char *game = "";

        for (int j = 0; j < MAX_PLAYERS && !game[0]; j++)
            if (same_room(&players[j], order[i]))
                game = players[j].game;

        out[n++] = r->locked ? LP_F_LOCK : 0;
        out[n++] = (uint8_t)r->count;
        out[n++] = (uint8_t)r->max;
        n += put_text(out + n, r->name);
        n += put_text(out + n, game);
        out[4]++;
    }

    send_kind(p, LP_K_LIST, out, n);
}

static void refill(player *p)
{
    double s = (double)(now_ms - p->filled) / 1000.0;

    p->filled = now_ms;
#define FILL(field, rate, most) if ((p->field += s * (rate)) > (most)) p->field = (most)
    FILL(frames, 2500, 5000);
    FILL(bytes, 1500000, 3000000);
    FILL(casts, 100, 300);
    FILL(asks, 5, 20);
    FILL(pics, 400, 400);
    FILL(says, 1, 5);
#undef FILL
}

/* Only LAN game traffic may pass, and only under the sender's own identity. */
static int frame_ok(const player *p, uint8_t *f, int n)
{
    uint8_t mac[6], ip[4] = {10, 13};

    if (n < 42 && !(n >= 24 && f[12] == 0x88 && f[13] == 0xb5))
        return 0;
    if (n > LP_MAX_FRAME)
        return 0;

    lp_mac(mac, p->id);
    lp_put16(ip + 2, p->id);

    if (memcmp(f + 6, mac, 6))
        return 0;

    uint16_t type = lp_get16(f + 12);

    if (type == 0x88b5)
    {
        if (memcmp(f + 14, "BLP2", 4))
            return 0;

        memset(f + 20, 0, 4); /* where BetterLAN puts the console's LAN address */
        return 1;
    }

    if (type == 0x0806)
        return lp_get16(f + 14) == 1 && lp_get16(f + 16) == 0x0800 && f[18] == 6 && f[19] == 4 &&
               !memcmp(f + 22, mac, 6) && !memcmp(f + 28, ip, 4);

    if (type != 0x0800)
        return 0;

    int head = (f[14] & 15) * 4, total = lp_get16(f + 16);

    if (f[14] >> 4 != 4 || head < 20 || total < head + 8 || 14 + total > n || f[23] != 17)
        return 0;
    if ((f[20] & 0x3f) || f[21] || memcmp(f + 26, ip, 4))
        return 0;

    int udp = lp_get16(f + 14 + head + 4);

    return udp >= 8 && head + udp <= total;
}

static void frame(player *p, uint8_t *f, int n)
{
    if (p->room < 0)
        return;

    if (!frame_ok(p, f, n))
    {
        refused++;
        return;
    }

    int cast = f[0] & 1;

    if (p->frames < 1 || p->bytes < n || (cast && p->casts < 1))
    {
        limited++;
        return;
    }

    p->frames--;
    p->bytes -= n;

    if (cast)
        p->casts--;

    uint16_t to = cast ? 0 : lp_mac_id(f);

    if (!cast && !to)
    {
        refused++;
        return;
    }

    for (int i = 0; i < MAX_PLAYERS; i++)
    {
        player *q = &players[i];

        if (q == p || !same_room(q, p->room) || (to && q->id != to))
            continue;

        send_kind(q, LP_K_FRAME, f, (size_t)n);
        passed++;
    }
}

static void cookie_for(uint8_t out[16], const struct sockaddr_in *from, const uint8_t eph[32], uint64_t slot)
{
    uint8_t in[4 + 2 + 32 + 8];

    memcpy(in, &from->sin_addr, 4);
    memcpy(in + 4, &from->sin_port, 2);
    memcpy(in + 6, eph, 32);
    memcpy(in + 38, &slot, 8);
    crypto_blake2b_keyed(out, 16, boot, 32, in, sizeof in);
}

static uint16_t pick_id(const uint8_t who[32])
{
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (players[i].used && !memcmp(players[i].who, who, 32))
            return players[i].id;

    for (int tries = 0; tries < 10000; tries++)
    {
        uint8_t r[2];
        int taken = 0;

        if (lp_random(r, 2))
            return 0;

        uint16_t id = (uint16_t)((1 + r[0] % 254) << 8 | (1 + r[1] % 254));

        for (int i = 0; i < MAX_PLAYERS && !taken; i++)
            taken = players[i].used && players[i].id == id;

        if (!taken)
            return id;
    }

    return 0;
}

static void auth(const uint8_t *b, int n, const struct sockaddr_in *from)
{
    if (n != LP_AUTH_LEN || b[1] != LP_VERSION)
        return;

    const uint8_t *eph_c = b + 2, *given = b + 34, *mac = b + 50, *sealed = b + 66;
    uint8_t want[16], prev[16], ip[16];
    uint64_t slot = now_ms / 10000;

    cookie_for(want, from, eph_c, slot);
    cookie_for(prev, from, eph_c, slot ? slot - 1 : 0);

    if (crypto_verify16(want, given) && crypto_verify16(prev, given))
        return;

    hash_ip(ip, from);

    tracked *t = track_ip(ip);

    if (!t->auth_at || now_ms - t->auth_at > 60000)
    {
        t->auth_at = now_ms;
        t->auths = 0;
    }

    if (++t->auths > AUTHS_PER_MIN)
    {
        limited++;
        return;
    }

    uint8_t es[32], ss[32], ee[32], key[32], proof[32], welcome[32], plain[LP_AUTH_BODY], zero[24] = {0};

    if (lp_dh(es, secret, eph_c))
        return;

    lp_auth_key(key, es, eph_c, public_key);

    if (crypto_aead_unlock(plain, mac, key, zero, b, 50, sealed, LP_AUTH_BODY) || lp_dh(ss, secret, plain))
        return;

    lp_proof(proof, ss, eph_c);

    if (crypto_verify32(proof, plain + 32))
        return;

    int spare = -1, used = 0, here = 0;

    for (int i = 0; i < MAX_PLAYERS; i++)
    {
        player *p = &players[i];

        /* the same request again: our answer was lost or is still on its way */
        if (p->used && !memcmp(p->who, plain, 32) && !memcmp(p->eph_c, eph_c, 32))
        {
            if (!p->live)
                send_raw(from, p->welcome, sizeof p->welcome);
            return;
        }

        /* an unanswered earlier attempt by the same console */
        if (p->used && !p->live && !memcmp(p->who, plain, 32))
            drop(p);

        if (!p->used)
        {
            if (spare < 0)
                spare = i;
            continue;
        }

        used++;

        if (!memcmp(p->ip_hash, ip, 16) && memcmp(p->who, plain, 32))
            here++;
    }

    uint16_t id = spare < 0 || used >= max_players || here >= MAX_PER_IP ? 0 : pick_id(plain);

    if (!id)
    {
        limited++;
        return;
    }

    uint8_t eph_secret[32], out[LP_WELCOME_LEN], body[LP_WELCOME_BODY], sid[4];
    player *p = &players[spare];

    memset(p, 0, sizeof *p);
    p->room = -1;

    if (lp_random(eph_secret, 32) || lp_random(sid, 4))
        return;

    out[0] = LP_WELCOME;
    crypto_x25519_public_key(out + 1, eph_secret);

    if (lp_dh(ee, eph_secret, eph_c))
        return;

    lp_session_keys(p->rx, p->tx, welcome, es, ee, ss, eph_c, out + 1);
    p->sid = lp_get32(sid) & ~511u;
    p->sid |= (uint32_t)spare; /* finds the player without a search */
    p->id = id;
    p->addr = *from;
    p->heard = p->filled = now_ms;
    p->frames = 2500;
    p->bytes = 1500000;
    p->casts = p->asks = 20;
    p->pics = 100;
    p->says = 5;
    memcpy(p->who, plain, 32);
    memcpy(p->ip_hash, ip, 16);
    plain[LP_AUTH_BODY - 1] = 0;
    lp_clean(p->nick, sizeof p->nick, (char *)plain + 64, LP_NICK);

    if (!p->nick[0])
        strcpy(p->nick, "Player");

    p->used = 1;

    lp_put32(body, p->sid);
    lp_mac(body + 4, id);
    body[10] = 10;
    body[11] = 13;
    lp_put16(body + 12, id);
    crypto_aead_lock(out + 49, out + 33, welcome, zero, out, 33, body, sizeof body);
    memcpy(p->eph_c, eph_c, 32);
    memcpy(p->welcome, out, sizeof out);
    send_raw(from, out, sizeof out);

    crypto_wipe(eph_secret, 32);
    crypto_wipe(es, 32);
    crypto_wipe(ee, 32);
    crypto_wipe(ss, 32);
}

static void data(const uint8_t *b, int n, const struct sockaddr_in *from)
{
    uint8_t body[LP_MAX_BODY], kind;

    if (n < LP_DATA_OVER)
        return;

    uint32_t sid = lp_get32(b + 1);
    player *p = &players[sid & 511];

    if (!p->used || p->sid != sid)
        return;

    uint64_t top = p->window.top;
    int size = lp_open(b, (size_t)n, p->rx, &p->window, &kind, body);

    if (size < 0)
        return;

    if (!p->live)
    {
        /* now proven: any older session of the same console ends */
        for (int i = 0; i < MAX_PLAYERS; i++)
            if (&players[i] != p && players[i].used && !memcmp(players[i].who, p->who, 32))
                drop(&players[i]);

        p->live = 1;
    }

    p->heard = now_ms;

    /* follow a player whose router changed their port, newest message only */
    if (p->window.top > top)
        p->addr = *from;

    refill(p);

    if (kind == LP_K_FRAME)
    {
        frame(p, body, size);
        return;
    }

    if (kind == LP_K_BYE)
    {
        drop(p);
        return;
    }

    if (kind == LP_K_ASK || kind == LP_K_PIC)
    {
        picture(p, kind, body, size);
        return;
    }

    if (p->asks < 1)
    {
        limited++;
        return;
    }

    p->asks--;

    switch (kind)
    {
        case LP_K_PING:
            if (size == 6)
            {
                p->ping = lp_get16(body + 4);
                send_kind(p, LP_K_PING, body, 4);
            }
            break;
        case LP_K_GAME:
            lp_clean(p->game, sizeof p->game, (char *)body, (size_t)size);
            break;
        case LP_K_NICK:
        {
            char nick[LP_NICK + 1];

            lp_clean(nick, sizeof nick, (char *)body, (size_t)size);

            if (nick[0])
                strcpy(p->nick, nick);
            break;
        }
        case LP_K_ICON:
            if (size == 10)
            {
                p->icon = lp_get16(body);
#ifdef LP_EMBEDDED
                memcpy(p->stamp, body + 2, 8);
#endif
            }
            break;
        case LP_K_SAY:
            said(p, body, size);
            break;
        case LP_K_LIST:
            if (size == 2)
                list(p, lp_get16(body));
            break;
        case LP_K_JOIN:
            join(p, body, size);
            break;
        case LP_K_LEAVE:
            leave_room(p);
            send_state(p);
            break;
        case LP_K_KICK:
            if (size == 3)
                kick(p, lp_get16(body), body[2]);
            break;
        default:
            break;
    }
}

static void tick(void)
{
    static int last_players = -1, last_rooms = -1;
    static uint64_t said;
    int np = 0, nr = 0;

    for (int i = 0; i < MAX_PLAYERS; i++)
    {
        player *p = &players[i];

        if (!p->used)
            continue;

        if (now_ms - p->heard > (p->live ? SILENT_MS : PENDING_MS))
        {
            drop(p);
            continue;
        }

        np += p->live;

        if (p->live && p->room >= 0 && now_ms - p->told >= STATE_MS)
            send_state(p);
    }

    for (int i = 0; i < MAX_ROOMS; i++)
    {
        room *r = &rooms[i];

        if (!r->used)
            continue;

        if (!r->count && now_ms - r->empty_at > EMPTY_ROOM_MS)
        {
            crypto_wipe(r, sizeof *r);
            continue;
        }

        nr++;

        /* the host left: the longest-standing player takes over */
        if (r->count && r->host_gone && now_ms - r->host_gone > HOST_AWAY_MS)
        {
            const player *best = NULL;

            for (int j = 0; j < MAX_PLAYERS; j++)
                if (same_room(&players[j], i) && (!best || players[j].joined < best->joined))
                    best = &players[j];

            if (best)
                memcpy(r->host, best->who, 32);

            r->host_gone = 0;
            tell_room(i);
        }
    }

    if ((np != last_players || nr != last_rooms) && now_ms - said > 10000)
    {
        say("%d player(s), %d room(s); %lu frames passed, %lu refused, %lu over limit", np, nr, passed, refused,
            limited);
        last_players = np;
        last_rooms = nr;
        said = now_ms;
    }
}

static int open_port(int port, int size)
{
    struct sockaddr_in a;

    memset(&a, 0, sizeof a);
#ifndef __linux__
    a.sin_len = sizeof a;
#endif
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    sock = socket(AF_INET, SOCK_DGRAM, 0);

    if (sock < 0)
        return -1;

    setsockopt(sock, SOL_SOCKET, SO_RCVBUF, &size, sizeof size);
    setsockopt(sock, SOL_SOCKET, SO_SNDBUF, &size, sizeof size);

    return bind(sock, (struct sockaddr *)&a, sizeof a);
}

#ifdef LP_EMBEDDED
typedef volatile int stop_flag;
#else
typedef volatile sig_atomic_t stop_flag;
#endif

static void serve(stop_flag *stop)
{
    uint64_t last = 0;

    while (!*stop)
    {
        struct pollfd pf = {sock, POLLIN, 0};

        poll(&pf, 1, 250);
        now_ms = clock_ms();

        for (int i = 0; i < 512; i++)
        {
            uint8_t in[LP_MAX_PKT + 1];
            struct sockaddr_in from;
            socklen_t len = sizeof from;
            ssize_t n = recvfrom(sock, in, sizeof in, MSG_DONTWAIT, (struct sockaddr *)&from, &len);

            if (n < 0)
                break;

            if (n == 0 || n > LP_MAX_PKT)
                continue;

            if (in[0] == LP_DATA)
                data(in, (int)n, &from);
            else if (in[0] == LP_HELLO && n == LP_HELLO_LEN && in[1] == LP_VERSION)
            {
                uint8_t out[LP_COOKIE_LEN] = {LP_COOKIE};

                cookie_for(out + 1, &from, in + 2, now_ms / 10000);
                send_raw(&from, out, sizeof out);
            }
            else if (in[0] == LP_AUTH)
                auth(in, (int)n, &from);
        }

        if (now_ms - last >= 250)
        {
            last = now_ms;
            tick();
        }
    }
}

#ifndef LP_EMBEDDED
static int load_key(const char *path)
{
    int fd = open(path, O_RDONLY);

    if (fd >= 0)
    {
        int ok = read(fd, secret, 32) == 32;

        close(fd);

        return ok ? 0 : -1;
    }

    if (errno != ENOENT || lp_random(secret, 32))
        return -1;

    fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);

    if (fd < 0)
        return -1;

    int ok = write(fd, secret, 32) == 32 && !fsync(fd);

    close(fd);

    return ok ? 0 : -1;
}

static void on_signal(int s)
{
    (void)s;
    stop = 1;
}

int main(int argc, char **argv)
{
    const char *key = "relay.key", *host = NULL;
    int port = LP_PORT, opt;

    while ((opt = getopt(argc, argv, "p:k:a:m:h")) != -1)
        switch (opt)
        {
            case 'p': port = atoi(optarg); break;
            case 'k': key = optarg; break;
            case 'a': host = optarg; break;
            case 'm': max_players = atoi(optarg); break;
            default:
                fprintf(stderr, "usage: %s [-a public address] [-p udp port] [-k key file] [-m most players]\n", argv[0]);
                return 2;
        }

    if (max_players < 2 || max_players > MAX_PLAYERS)
        max_players = MAX_PLAYERS;

    if (port < 1 || port > 65535 || load_key(key) || lp_random(boot, 32))
    {
        fprintf(stderr, "cannot start: check the port and that %s can be read or created\n", key);
        return 1;
    }

    crypto_x25519_public_key(public_key, secret);

    for (int i = 0; i < MAX_PLAYERS; i++)
        players[i].room = -1;

    if (open_port(port, 4 << 20))
    {
        perror("cannot open the UDP port");
        return 1;
    }

    struct sigaction sa = {.sa_handler = on_signal};

    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    char hex[65];

    for (int i = 0; i < 32; i++)
        sprintf(hex + i * 2, "%02x", public_key[i]);

    say("Lobbyjack relay on UDP %d, up to %d players", port, max_players);
    say("connection code: lanparty:%s:%d:%s", host ? host : "YOUR-SERVER-ADDRESS", port, hex);

    serve(&stop);

    for (int i = 0; i < MAX_PLAYERS; i++)
        if (players[i].used && players[i].live)
            send_kind(&players[i], LP_K_BYE, NULL, 0);

    say("stopped");
    crypto_wipe(secret, 32);

    return 0;
}
#else
/* The same relay for one room of friends, with a new key every time. */
int host_relay_open(int port, const uint8_t owner_key[32], uint8_t key[32])
{
    static uint8_t mine[32];

    memcpy(mine, owner_key, 32);
    owner = mine;
    memset(players, 0, sizeof players);
    memset(rooms, 0, sizeof rooms);
    memset(track, 0, sizeof track);
    max_players = LP_ROOM_MAX;
    passed = refused = limited = 0;

    for (int i = 0; i < MAX_PLAYERS; i++)
        players[i].room = -1;

    if (lp_random(secret, 32) || lp_random(boot, 32))
        return -1;

    crypto_x25519_public_key(public_key, secret);
    memcpy(key, public_key, 32);

    if (open_port(port, 512 << 10))
    {
        if (sock >= 0)
            close(sock);

        sock = -1;
        return -1;
    }

    return 0;
}

void host_relay_run(volatile int *stop)
{
    serve(stop);

    for (int i = 0; i < MAX_PLAYERS; i++)
        if (players[i].used && players[i].live)
            send_kind(&players[i], LP_K_BYE, NULL, 0);

    close(sock);
    sock = -1;
    crypto_wipe(secret, 32);
}
#endif
