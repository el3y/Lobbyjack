/* The console's side of the relay connection: sign-in, rooms, settings.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifdef __linux__
#define _GNU_SOURCE
#endif
#include "link.h"
#include "look.h"
#include "monocypher.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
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

#define TRY_MS  700
#define TRIES   8
#define ROOMS   60
#define SILENT_SECS 20

uint8_t lp_my_mac[6];
uint32_t lp_my_ip;

struct seat { uint16_t id, ping; uint8_t flags; char nick[LP_NICK + 1], game[LP_GAME + 1]; };
struct open_room { uint8_t flags, count, max; char name[LP_ROOM + 1], game[LP_GAME + 1]; };

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; /* everything below */

static char folder[128];
static char host[128], nick[LP_NICK + 1], game[LP_GAME + 1];
static int port = LP_PORT;
static uint8_t relay_pub[32], my_secret[32], my_pub[32];
static int have_relay;
static struct { int on, hosting; char host[128]; int port, have; uint8_t key[32]; } direct; /* host.. = the saved relay */

static int fd = -1, up;
static uint32_t sid;
static uint64_t counter;
static uint8_t tx[32], rx[32];
static lp_window window;
static time_t heard, pinged, gamed, stated;
static uint16_t ping_ms;

/* the room we want, kept across reconnects */
static struct { int on, op, public, max, was_in; time_t asked, give_up; char name[LP_ROOM + 1], pass[LP_PASS + 1]; } want;
static struct { int in, locked, public, max, count; char name[LP_ROOM + 1]; struct seat seats[LP_ROOM_MAX]; } now;
static struct open_room found[ROOMS];
static int nfound, total_found, restart;
static char trouble[96];
static struct { uint16_t id, icon; uint8_t stamp[LK_STAMP]; } looks[LP_ROOM_MAX];
static int nlooks, answers; /* answers: pieces of our picture we may still send this second */
static time_t iconed;

static uint32_t ms_clock(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);

    return (uint32_t)((uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000);
}

static time_t secs(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);

    return t.tv_sec;
}

static const char *reason(int code)
{
    switch (code)
    {
        case LP_E_NOROOM: return "That room doesn't exist any more";
        case LP_E_PASSWORD: return "Wrong password";
        case LP_E_FULL: return "That room is full";
        case LP_E_BANNED: return "You are banned from that room";
        case LP_E_TAKEN: return "That room name is taken";
        case LP_E_KICKED: return "The host removed you from the room";
        case LP_E_TRIES: return "Too many wrong passwords, try again in 10 minutes";
        case LP_E_BUSY: return "The relay has no space for another room";
        case LP_E_NAME: return "Use 2 to 24 letters or numbers for the room name";
        default: return "The relay refused the request";
    }
}

/* ---- settings ---- */

static int parse_code(const char *code, char *h, size_t hs, int *p, uint8_t key[32])
{
    const char *prefix = "lanparty:";

    while (*code == ' ')
        code++;

    if (strncasecmp(code, prefix, strlen(prefix)))
        return -1;

    code += strlen(prefix);

    const char *a = strchr(code, ':'), *b = a ? strchr(a + 1, ':') : NULL;

    if (!b || a == code || (size_t)(a - code) >= hs)
        return -1;

    for (const char *c = code; c < a; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '.' ||
              *c == '-'))
            return -1;

    int number = atoi(a + 1);
    uint8_t k[32];

    if (number < 1 || number > 65535)
        return -1;

    for (int i = 0; i < 32; i++)
    {
        int v = 0;

        for (int j = 1; j <= 2; j++)
        {
            char c = b[i * 2 + j];
            int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                  : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;

            if (d < 0)
                return -1;

            v = v * 16 + d;
        }

        k[i] = (uint8_t)v;
    }

    memcpy(h, code, (size_t)(a - code));
    h[a - code] = 0;
    *p = number;
    memcpy(key, k, 32);

    return 0;
}

static void save_settings(void)
{
    char path[160], tmp[168], hex[65];

    snprintf(path, sizeof path, "%s/config.ini", folder);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);

    FILE *f = fopen(tmp, "w");

    if (f)
        fchmod(fileno(f), 0600); /* it can hold a room's password */

    if (!f)
        return;

    int have = direct.on ? direct.have : have_relay;

    for (int i = 0; i < 32; i++)
        sprintf(hex + i * 2, "%02x", (direct.on ? direct.key : relay_pub)[i]);

    fprintf(f, "; Lobbyjack settings. Easiest to change from the menu page.\n"
               "; relay: the connection code your relay prints when it starts\n"
               "; room and password: optional, joined or created on start\n\n");
    fprintf(f, "nickname=%s\n", nick);

    if (have)
        fprintf(f, "relay=lanparty:%s:%d:%s\n", direct.on ? direct.host : host, direct.on ? direct.port : port, hex);
    else
        fprintf(f, "relay=\n");

    if (want.on == 2)
        fprintf(f, "room=%s\npassword=%s\npublic=%d\nmax=%d\n", want.name, want.pass, want.public, want.max);
    else
        fprintf(f, "room=\npassword=\npublic=0\nmax=8\n");

    int ok = !fflush(f) && !fsync(fileno(f));

    fclose(f);

    if (!ok || rename(tmp, path))
        unlink(tmp);
}

static void load_settings(void)
{
    char path[160], line[320];

    snprintf(path, sizeof path, "%s/config.ini", folder);

    FILE *f = fopen(path, "r");

    want.max = 8;

    while (f && fgets(line, sizeof line, f))
    {
        line[strcspn(line, "\r\n")] = 0;

        char *value = strchr(line, '=');

        if (line[0] == ';' || line[0] == '#' || !value)
            continue;

        *value++ = 0;

        if (!strcmp(line, "nickname"))
            lp_clean(nick, sizeof nick, value, strlen(value));
        else if (!strcmp(line, "relay") && *value)
        {
            have_relay = !parse_code(value, host, sizeof host, &port, relay_pub);

            if (!have_relay)
                lp_log("[settings] the relay code in config.ini is not valid");
        }
        else if (!strcmp(line, "room"))
            lp_clean(want.name, sizeof want.name, value, strlen(value));
        else if (!strcmp(line, "password"))
            snprintf(want.pass, sizeof want.pass, "%.32s", value);
        else if (!strcmp(line, "public"))
            want.public = atoi(value) != 0;
        else if (!strcmp(line, "max"))
            want.max = atoi(value);
    }

    if (f)
        fclose(f);

    if (want.name[0])
    {
        want.on = 2; /* 2: comes from the file, so it stays there */
        want.op = LP_JOIN_OR_CREATE;
    }

    if (!nick[0])
    {
        uint8_t r[2] = {0};

        lp_random(r, 2);
        snprintf(nick, sizeof nick, "Player%04u", (unsigned)(lp_get16(r) % 10000));
    }
}

int lp_start(const char *dir)
{
    char path[160];

    snprintf(folder, sizeof folder, "%s", dir);
    mkdir(folder, 0755);
    snprintf(path, sizeof path, "%s/config.ini", folder);
    chmod(path, 0600);
    lk_start(dir);
    pthread_mutex_lock(&lock);
    load_settings();
    save_settings();
    snprintf(path, sizeof path, "%s/identity.key", folder);

    int f = open(path, O_RDONLY), ok = 0;

    if (f >= 0)
    {
        ok = read(f, my_secret, 32) == 32;
        close(f);
    }

    if (!ok && !lp_random(my_secret, 32))
    {
        ok = 1;
        unlink(path); /* one left by another user can't be written to */
        errno = 0;
        f = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);

        if (f < 0 || write(f, my_secret, 32) != 32)
            lp_log("[settings] could not save this console's key, errno=%d; a new one is made each time", errno);

        if (f >= 0)
            close(f);
    }

    if (ok)
        crypto_x25519_public_key(my_pub, my_secret);

    pthread_mutex_unlock(&lock);

    return ok ? 0 : -1;
}

int lp_ready(void)
{
    pthread_mutex_lock(&lock);

    int r = have_relay;

    pthread_mutex_unlock(&lock);

    return r;
}

/* ---- connection ---- */

/* Sends a request until an answer of the right type and size arrives. */
static int ask(int s, const void *out, size_t n, uint8_t type, size_t size, uint8_t *in, volatile int *quit)
{
    for (int i = 0; i < TRIES && !(quit && *quit); i++)
    {
        uint32_t began = ms_clock();

        (void)!send(s, out, n, 0);

        while (ms_clock() - began < TRY_MS)
        {
            ssize_t got = recv(s, in, LP_MAX_PKT, 0);

            if (got == (ssize_t)size && in[0] == type)
                return 0;

            if (got < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)
                usleep(100000);
        }
    }

    return -1;
}

int lp_connect(volatile int *quit)
{
    char to[128], name[LP_NICK + 1];
    uint8_t relay_key[32], eph[32], in[LP_MAX_PKT], hello[LP_HELLO_LEN] = {LP_HELLO, LP_VERSION}, auth[LP_AUTH_LEN];
    int number;

    pthread_mutex_lock(&lock);

    int ready = have_relay;

    snprintf(to, sizeof to, "%s", host);
    snprintf(name, sizeof name, "%s", nick);
    memcpy(relay_key, relay_pub, 32);
    number = port;
    restart = 0;
    pthread_mutex_unlock(&lock);

    if (!ready || lp_random(eph, 32))
        return -1;

    struct sockaddr_in a;

    memset(&a, 0, sizeof a);
#ifndef __linux__
    a.sin_len = sizeof a;
#endif
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)number);

    const char *why = NULL;
    int s = -1;

    if (lp_resolve(to, &a.sin_addr))
        why = "Can't find the relay's address";
    else if ((s = socket(AF_INET, SOCK_DGRAM, 0)) < 0 || connect(s, (struct sockaddr *)&a, sizeof a))
        why = "No network connection";

    if (!why)
    {
        int size = 256 << 10;
        struct timeval tv = {0, 100000};

        setsockopt(s, SOL_SOCKET, SO_RCVBUF, &size, sizeof size);
        setsockopt(s, SOL_SOCKET, SO_SNDBUF, &size, sizeof size);
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        crypto_x25519_public_key(hello + 2, eph);

        if (ask(s, hello, sizeof hello, LP_COOKIE, LP_COOKIE_LEN, in, quit))
            why = "The relay isn't answering";
    }

    uint8_t es[32], ee[32], ss[32], key[32], welcome[32], c2s[32], s2c[32], zero[24] = {0}, body[LP_WELCOME_BODY];

    if (!why)
    {
        uint8_t plain[LP_AUTH_BODY] = {0};

        auth[0] = LP_AUTH;
        auth[1] = LP_VERSION;
        memcpy(auth + 2, hello + 2, 32);
        memcpy(auth + 34, in + 1, 16);

        if (lp_dh(es, eph, relay_key) || lp_dh(ss, my_secret, relay_key))
            why = "The relay's connection code is wrong";
        else
        {
            memcpy(plain, my_pub, 32);
            lp_proof(plain + 32, ss, hello + 2);
            memcpy(plain + 64, name, sizeof name);
            lp_auth_key(key, es, hello + 2, relay_key);
            crypto_aead_lock(auth + 66, auth + 50, key, zero, auth, 50, plain, sizeof plain);

            if (ask(s, auth, sizeof auth, LP_WELCOME, LP_WELCOME_LEN, in, quit))
                why = "The relay is full, or its connection code is wrong";
        }
    }

    if (!why)
    {
        if (lp_dh(ee, eph, in + 1))
            why = "The relay sent a bad answer";
        else
        {
            lp_session_keys(c2s, s2c, welcome, es, ee, ss, hello + 2, in + 1);

            if (crypto_aead_unlock(body, in + 33, welcome, zero, in, 33, in + 49, sizeof body))
                why = "This isn't the relay from your connection code";
        }
    }

    pthread_mutex_lock(&lock);

    if (why && direct.on)
        why = direct.hosting ? "Starting your room" : !strncmp(why, "The relay isn't", 15) ?
              "Your friend's console isn't answering. Check they are still hosting" : "That code doesn't match your friend's room. Ask for a new one";

    if (why)
    {
        if (strcmp(trouble, why))
            lp_log("[link] %s", why);

        snprintf(trouble, sizeof trouble, "%s", why);

        if (s >= 0)
            close(s);

        s = -1;
    }
    else
    {
        struct timeval tv = {1, 0};

        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        trouble[0] = 0;
        memcpy(tx, c2s, 32);
        memcpy(rx, s2c, 32);
        sid = lp_get32(body);
        memcpy(lp_my_mac, body + 4, 6);
        memcpy(&lp_my_ip, body + 10, 4);
        counter = 0;
        memset(&window, 0, sizeof window);
        memset(&now, 0, sizeof now);
        fd = s;
        up = 1;
        heard = secs();
        pinged = gamed = iconed = want.asked = 0;
        nlooks = 0;
        nfound = total_found = 0;

        if (want.on && want.was_in)
            want.give_up = secs() + 60;

        lp_log("[link] signed in to the relay");
    }

    pthread_mutex_unlock(&lock);
    crypto_wipe(eph, 32);
    crypto_wipe(es, 32);
    crypto_wipe(ee, 32);
    crypto_wipe(ss, 32);
    crypto_wipe(c2s, 32);
    crypto_wipe(s2c, 32);

    if (!why)
    {
        uint8_t from[2] = {0};

        lp_send(LP_K_LIST, from, 2); /* also confirms the session */
        lp_tick();
    }

    return s;
}

static int send_locked(uint8_t kind, const void *body, size_t n)
{
    uint8_t out[LP_MAX_PKT];

    if (!up)
        return -1;

    size_t size = lp_seal(out, tx, sid, ++counter, kind, body, n);

    return size && send(fd, out, size, MSG_DONTWAIT | MSG_NOSIGNAL) == (ssize_t)size ? 0 : -1;
}

int lp_send(uint8_t kind, const void *body, size_t n)
{
    pthread_mutex_lock(&lock);

    int r = kind == LP_K_FRAME && !now.in ? -1 : send_locked(kind, body, n);

    pthread_mutex_unlock(&lock);

    return r;
}

void lp_disconnect(void)
{
    pthread_mutex_lock(&lock);

    if (up)
        send_locked(LP_K_BYE, NULL, 0);

    up = 0;
    fd = -1;
    memset(&now, 0, sizeof now);
    crypto_wipe(tx, 32);
    crypto_wipe(rx, 32);
    pthread_mutex_unlock(&lock);
}

int lp_in_room(void)
{
    pthread_mutex_lock(&lock);

    int r = up && now.in;

    pthread_mutex_unlock(&lock);

    return r;
}

static int take_text(const uint8_t *b, int n, int *at, char *out, int max)
{
    if (*at >= n || b[*at] > max || *at + 1 + b[*at] > n)
        return -1;

    lp_clean(out, (size_t)max + 1, (const char *)b + *at + 1, b[*at]);
    *at += 1 + b[*at];

    return 0;
}

/* The last messages of the room, oldest first. */
#define SAYS 24
static struct { uint32_t n; uint8_t kind, you; char nick[LP_NICK + 1], text[LP_SAY + 1]; } says[SAYS];
static int nsays;
static uint32_t said_count;

static void got_state(const uint8_t *b, int n)
{
    int was = now.in, count, at = 2;

    stated = secs();
    char old[LP_ROOM + 1];

    memcpy(old, now.name, sizeof old);

    if (!n)
    {
        memset(&now, 0, sizeof now);
        return;
    }

    if (n < 5)
        return;

    char name[LP_ROOM + 1];
    struct seat seats[LP_ROOM_MAX];

    memset(seats, 0, sizeof seats);

    if (take_text(b, n, &at, name, LP_ROOM) || at >= n)
        return;

    count = b[at++];

    if (count > LP_ROOM_MAX)
        return;

    for (int i = 0; i < count; i++)
    {
        if (at + 5 > n)
            return;

        seats[i].id = lp_get16(b + at);
        seats[i].flags = b[at + 2];
        seats[i].ping = lp_get16(b + at + 3);
        at += 5;

        if (take_text(b, n, &at, seats[i].nick, LP_NICK) || take_text(b, n, &at, seats[i].game, LP_GAME))
            return;

        if ((seats[i].flags & (LP_F_YOU | LP_F_HOST)) == (LP_F_YOU | LP_F_HOST))
            want.op = LP_JOIN_OR_CREATE;
        else if (seats[i].flags & LP_F_YOU)
            want.op = LP_JOIN;
    }

    /* Say who came and went, so a friend arriving isn't missed while a game is on screen.
     * Only inside a room you were already in: walking into a full room isn't news. */
    if (was && !strcmp(old, name))
    {
        int told = 0;

        for (int i = 0; i < count && told < 2; i++)
        {
            int before = 0;

            for (int k = 0; k < now.count; k++)
                before |= now.seats[k].id == seats[i].id;

            if (!before && !(seats[i].flags & LP_F_YOU) && seats[i].nick[0] && ++told)
                lp_toast("\001%s joined %s", seats[i].nick, name);
        }

        for (int k = 0; k < now.count && told < 2; k++)
        {
            int still = 0;

            for (int i = 0; i < count; i++)
                still |= now.seats[k].id == seats[i].id;

            if (!still && !(now.seats[k].flags & LP_F_YOU) && now.seats[k].nick[0] && ++told)
                lp_toast("\001%s left %s", now.seats[k].nick, name);
        }
    }

    now.in = 1;
    now.locked = !!(b[0] & LP_F_LOCK);
    now.public = !!(b[0] & LP_F_PUB);
    now.max = b[1];
    now.count = count;
    memcpy(now.name, name, sizeof name);
    memcpy(now.seats, seats, sizeof seats);
    want.was_in = 1;

    if (!was || strcmp(old, name))
    {
        trouble[0] = 0;
        nsays = 0;
        lp_log("[room] in a room with %d player(s)", count);
        lp_toast("Lobbyjack: you're in %s", name);
    }
}

static uint16_t my_seat(void)
{
    for (int i = 0; i < now.count; i++)
        if (now.seats[i].flags & LP_F_YOU)
            return now.seats[i].id;

    return 0;
}

/* Asks for the next piece of somebody's picture. Each piece that arrives asks for the one after. */
static void ask_picture(int i)
{
    int piece = direct.on ? lk_wanted(looks[i].stamp) : -1;
    uint8_t b[11];

    if (piece < 0 || looks[i].id == my_seat())
        return;

    lp_put16(b, looks[i].id);
    memcpy(b + 2, looks[i].stamp, LK_STAMP);
    b[10] = (uint8_t)piece;
    send_locked(LP_K_ASK, b, sizeof b);
}

static void got_icons(const uint8_t *b, int n)
{
    nlooks = n % 12 || n / 12 > LP_ROOM_MAX ? 0 : n / 12;

    for (int i = 0; i < nlooks; i++, b += 12)
    {
        looks[i].id = lp_get16(b);
        looks[i].icon = lp_get16(b + 2);
        memcpy(looks[i].stamp, b + 4, LK_STAMP);
    }
}

static void got_say(const uint8_t *b, int n)
{
    char text[LP_SAY + 1];
    const char *who = NULL;
    int you = 0;

    if (!direct.on || !now.in || n < 4 || n > 3 + LP_SAY || b[2] > 1)
        return;

    lp_clean_text(text, sizeof text, (const char *)b + 3, (size_t)n - 3);

    for (int i = 0; i < now.count; i++)
        if (now.seats[i].id == lp_get16(b))
        {
            who = now.seats[i].nick;
            you = !!(now.seats[i].flags & LP_F_YOU);
        }

    if (!who || !text[0])
        return;

    if (nsays == SAYS)
        memmove(says, says + 1, sizeof *says * (size_t)--nsays);

    says[nsays].n = ++said_count;
    says[nsays].kind = b[2];
    says[nsays].you = (uint8_t)you;
    snprintf(says[nsays].nick, sizeof says->nick, "%s", who);
    snprintf(says[nsays++].text, sizeof says->text, "%s", text);

    if (!you && b[2] == 0)
        lp_toast("\001%s: %s", who, text); /* \001: not for the log */
    else if (!you)
    {
        const char *name = strchr(text, ' ');

        name = name ? strchr(name + 1, ' ') : NULL;
        lp_toast("\001%s wants you to join them on %s", who, name ? name + 1 : "a server");
    }
}

const char *lp_cmd_say(int kind, const char *text)
{
    uint8_t b[2 + LP_SAY];
    char clean[LP_SAY + 1];
    const char *wrong = NULL;

    lp_clean_text(clean, sizeof clean, text, strlen(text));

    if (!clean[0])
        return "Type a message first";

    b[0] = kind == 1;
    memcpy(b + 1, clean, strlen(clean));
    pthread_mutex_lock(&lock);

    if (!direct.on || !now.in)
        wrong = "Messages need a Friends room. Host one or join one first";
    else if (send_locked(LP_K_SAY, b, 1 + strlen(clean)) < 0)
        wrong = "It couldn't be sent. Try again";

    pthread_mutex_unlock(&lock);

    return wrong;
}

static void got_ask(const uint8_t *b, int n)
{
    uint8_t out[11 + LK_PIECE];

    if (!direct.on || n != 11 || answers < 1 || lk_mine(b + 2, b[10], out + 11))
        return;

    answers--;
    memcpy(out, b, 11);
    send_locked(LP_K_PIC, out, sizeof out);
}

static void got_picture(const uint8_t *b, int n)
{
    if (!direct.on || n != 11 + LK_PIECE)
        return;

    for (int i = 0; i < nlooks; i++)
        if (looks[i].id == lp_get16(b) && !memcmp(looks[i].stamp, b + 2, LK_STAMP))
        {
            lk_got(b + 2, b[10], b + 11, LK_PIECE);
            ask_picture(i);
        }
}

static void got_error(int code)
{
    /* after a relay restart the host may not be back yet, so keep asking */
    if (code == LP_E_NOROOM && want.on && want.was_in && secs() < want.give_up)
        return;

    snprintf(trouble, sizeof trouble, "%s", reason(code));
    lp_log("[room] %s", trouble);
    lp_toast("Lobbyjack: %s", trouble);
    want.on = 0;
    want.was_in = 0;
}

static void got_list(const uint8_t *b, int n)
{
    if (n < 5)
        return;

    int total = lp_get16(b), from = lp_get16(b + 2), count = b[4], at = 5;

    if (from > nfound || from + count > ROOMS)
        return;

    for (int i = 0; i < count; i++)
    {
        struct open_room r;

        memset(&r, 0, sizeof r);

        if (at + 3 > n)
            return;

        r.flags = b[at];
        r.count = b[at + 1];
        r.max = b[at + 2];
        at += 3;

        if (take_text(b, n, &at, r.name, LP_ROOM) || take_text(b, n, &at, r.game, LP_GAME))
            return;

        found[from + i] = r;
    }

    nfound = from + count;
    total_found = total;

    if (count && nfound < total && nfound < ROOMS - 20)
    {
        uint8_t next[2];

        lp_put16(next, (uint16_t)nfound);
        send_locked(LP_K_LIST, next, 2);
    }
}

int lp_receive(const uint8_t *pkt, size_t n, uint8_t *body)
{
    uint8_t kind;
    int out = 0;

    pthread_mutex_lock(&lock);

    int size = up && n >= LP_DATA_OVER && lp_get32(pkt + 1) == sid ? lp_open(pkt, n, rx, &window, &kind, body) : -1;

    if (size < 0)
    {
        pthread_mutex_unlock(&lock);
        return -1;
    }

    heard = secs();

    switch (kind)
    {
        case LP_K_FRAME: out = now.in ? size : 0; break;
        case LP_K_PING:
            if (size == 4)
            {
                uint32_t took = ms_clock() - lp_get32(body);

                ping_ms = took > 9999 ? 9999 : took ? (uint16_t)took : 1;
            }
            break;
        case LP_K_STATE: got_state(body, size); break;
        case LP_K_ERROR:
            if (size == 1)
                got_error(body[0]);
            break;
        case LP_K_LIST: got_list(body, size); break;
        case LP_K_ICONS: got_icons(body, size); break;
        case LP_K_ASK: got_ask(body, size); break;
        case LP_K_PIC: got_picture(body, size); break;
        case LP_K_SAY: got_say(body, size); break;
        case LP_K_BYE: out = -2; break;
        default: break;
    }

    pthread_mutex_unlock(&lock);

    return out;
}

void lp_tick(void)
{
    time_t t = secs();

    pthread_mutex_lock(&lock);

    if (!up)
    {
        pthread_mutex_unlock(&lock);
        return;
    }

    if (t - heard > SILENT_SECS)
    {
        lp_log("[link] the relay went quiet, reconnecting");
        restart = 1;
    }

    if (!pinged || t - pinged >= 5)
    {
        uint8_t b[6];

        pinged = t;
        lp_put32(b, ms_clock());
        lp_put16(b + 4, ping_ms);
        send_locked(LP_K_PING, b, 6);
    }

    if (!gamed || t - gamed >= 15)
    {
        gamed = t;
        send_locked(LP_K_GAME, game, strlen(game));
    }

    if (!iconed || t - iconed >= 15)
    {
        uint8_t b[2 + LK_STAMP] = {0};

        iconed = t;
        lp_put16(b, (uint16_t)lk_icon());

        if (direct.on) /* only friends get to see a picture */
            lk_stamp(b + 2);

        send_locked(LP_K_ICON, b, sizeof b);
    }

    answers = 200;

    for (int i = 0; now.in && i < nlooks; i++)
        ask_picture(i);

    /* the relay repeats the room's state every 2 seconds while we are in it */
    if (now.in && t - stated > 10)
        memset(&now, 0, sizeof now);

    if (want.on && !now.in && !restart && t - want.asked >= (want.was_in ? 3 : 1))
    {
        uint8_t b[3 + 2 + LP_ROOM + LP_PASS];
        size_t n = 3, k = strlen(want.name);

        want.asked = t;
        b[0] = (uint8_t)want.op;
        b[1] = (uint8_t)want.public;
        b[2] = (uint8_t)want.max;
        b[n++] = (uint8_t)k;
        memcpy(b + n, want.name, k);
        n += k;
        k = strlen(want.pass);
        b[n++] = (uint8_t)k;
        memcpy(b + n, want.pass, k);
        n += k;
        send_locked(LP_K_JOIN, b, n);
    }

    pthread_mutex_unlock(&lock);
}

int lp_restart_wanted(void)
{
    pthread_mutex_lock(&lock);

    int r = restart;

    pthread_mutex_unlock(&lock);

    return r;
}

void lp_set_game(const char *name)
{
    char clean[LP_GAME + 1];

    lp_clean(clean, sizeof clean, name, strlen(name));
    pthread_mutex_lock(&lock);

    if (strcmp(clean, game))
    {
        memcpy(game, clean, sizeof game);
        gamed = 0;
    }

    pthread_mutex_unlock(&lock);
}

/* ---- menu commands ---- */

const char *lp_cmd_join(int op, const char *room, const char *pass, int public, int max)
{
    char name[LP_ROOM + 1];

    lp_clean(name, sizeof name, room, strlen(room));

    if (strlen(name) < 2)
        return reason(LP_E_NAME);

    if (strlen(pass) > LP_PASS)
        return "Use a password of up to 32 characters";

    pthread_mutex_lock(&lock);

    if (now.in)
        restart = 1; /* a clean start, so nothing from the old room lingers */

    want.on = 1;
    want.op = op == LP_CREATE ? LP_CREATE : LP_JOIN;
    want.was_in = 0;
    want.asked = 0;
    want.public = !!public;
    want.max = max < 2 ? 2 : max > LP_ROOM_MAX ? LP_ROOM_MAX : max;
    memcpy(want.name, name, sizeof name);
    snprintf(want.pass, sizeof want.pass, "%s", pass);
    trouble[0] = 0;
    pthread_mutex_unlock(&lock);

    return NULL;
}

const char *lp_cmd_leave(void)
{
    pthread_mutex_lock(&lock);

    want.on = want.was_in = 0;

    if (now.in)
        restart = 1;

    pthread_mutex_unlock(&lock);

    return NULL;
}

const char *lp_cmd_kick(int id, int ban)
{
    uint8_t b[3];

    lp_put16(b, (uint16_t)id);
    b[2] = ban != 0;

    return lp_send(LP_K_KICK, b, 3) ? "Not connected" : NULL;
}

const char *lp_cmd_nick(const char *name)
{
    char clean[LP_NICK + 1];

    lp_clean(clean, sizeof clean, name, strlen(name));

    if (strlen(clean) < 2)
        return "Use 2 to 16 letters or numbers for your name";

    pthread_mutex_lock(&lock);
    memcpy(nick, clean, sizeof nick);
    save_settings();
    send_locked(LP_K_NICK, nick, strlen(nick));
    pthread_mutex_unlock(&lock);

    return NULL;
}

void lp_look_changed(void)
{
    pthread_mutex_lock(&lock);
    iconed = 0;
    pthread_mutex_unlock(&lock);
}

void lp_my_key(uint8_t out[32])
{
    pthread_mutex_lock(&lock);
    memcpy(out, my_pub, 32);
    pthread_mutex_unlock(&lock);
}

void lp_direct(const char *address, int number, const uint8_t key[32], int hosting, int max)
{
    pthread_mutex_lock(&lock);

    if (!direct.on)
    {
        memcpy(direct.host, host, sizeof host);
        memcpy(direct.key, relay_pub, 32);
        direct.port = port;
        direct.have = have_relay;
    }

    direct.on = 1;
    direct.hosting = hosting;
    snprintf(host, sizeof host, "%s", address);
    port = number;
    memcpy(relay_pub, key, 32);
    have_relay = restart = 1;
    want.on = 1;
    want.op = hosting ? LP_CREATE : LP_JOIN;
    want.was_in = !hosting; /* a friend may get there before the host's own room is up */
    want.give_up = secs() + 60;
    want.asked = 0;
    want.public = 0;
    want.max = max;
    want.pass[0] = 0;
    snprintf(want.name, sizeof want.name, "Friends");
    trouble[0] = 0;
    pthread_mutex_unlock(&lock);
}

void lp_direct_end(void)
{
    pthread_mutex_lock(&lock);

    if (direct.on)
    {
        memcpy(host, direct.host, sizeof host);
        memcpy(relay_pub, direct.key, 32);
        port = direct.port;
        have_relay = direct.have;
        direct.on = 0;
        restart = 1;
        want.on = want.was_in = 0;
        trouble[0] = 0;
    }

    pthread_mutex_unlock(&lock);
}

const char *lp_cmd_relay(const char *code)
{
    char h[128];
    uint8_t key[32];
    int p;

    if (parse_code(code, h, sizeof h, &p, key))
        return "That isn't a valid connection code";

    pthread_mutex_lock(&lock);

    if (direct.on)
    {
        pthread_mutex_unlock(&lock);
        return "Leave your friends room first";
    }

    memcpy(host, h, sizeof host);
    memcpy(relay_pub, key, 32);
    port = p;
    have_relay = restart = 1;
    want.on = want.was_in = 0;
    trouble[0] = 0;
    save_settings();
    pthread_mutex_unlock(&lock);

    return NULL;
}

void lp_cmd_list(void)
{
    uint8_t from[2] = {0};

    lp_send(LP_K_LIST, from, 2);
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

/* Every name has been through lp_clean, so none can break out of its quotes. */
size_t lp_json(char *out, size_t size)
{
    size_t n = 0;
    uint8_t stamp[LK_STAMP];
    char mine[17], pic[17];

    lk_stamp(stamp);
    lk_hex(stamp, mine);
    pthread_mutex_lock(&lock);
    add(out, size, &n, "{\"relay\":%d,\"online\":%d,\"nick\":\"%s\",\"theme\":%d,\"icon\":%d,\"pic\":\"%s\",\"game\":\"%s\",\"ping\":%u,\"trouble\":\"",
        have_relay, up, nick, lk_theme(), lk_icon(), mine, game, ping_ms);

    for (const char *c = trouble; *c; c++)
        if (*c != '"' && *c != '\\')
            add(out, size, &n, "%c", *c);

    add(out, size, &n, "\",\"joining\":%d,\"room\":", want.on && !now.in);

    if (now.in)
    {
        add(out, size, &n, "{\"name\":\"%s\",\"locked\":%d,\"public\":%d,\"max\":%d,\"players\":[", now.name,
            now.locked, now.public, now.max);

        for (int i = 0; i < now.count; i++)
        {
            int you = !!(now.seats[i].flags & LP_F_YOU), wears = you ? lk_icon() : 0;

            snprintf(pic, sizeof pic, "%s", you ? mine : "");

            for (int j = 0; j < nlooks && !you; j++)
                if (looks[j].id == now.seats[i].id)
                {
                    wears = looks[j].icon;

                    if (direct.on && lk_wanted(looks[j].stamp) < 0)
                        lk_hex(looks[j].stamp, pic);
                }

            add(out, size, &n, "%s{\"id\":%u,\"nick\":\"%s\",\"game\":\"%s\",\"ping\":%u,\"host\":%d,\"you\":%d,\"icon\":%d,\"pic\":\"%s\"}",
                i ? "," : "", now.seats[i].id, now.seats[i].nick, now.seats[i].game, now.seats[i].ping,
                !!(now.seats[i].flags & LP_F_HOST), you, wears, pic);
        }

        add(out, size, &n, "]}");
    }
    else
        add(out, size, &n, "null");

    add(out, size, &n, ",\"says\":[");

    for (int i = 0; now.in && direct.on && i < nsays; i++)
        add(out, size, &n, "%s{\"n\":%u,\"kind\":%d,\"you\":%d,\"nick\":\"%s\",\"text\":\"%s\"}", i ? "," : "", says[i].n, says[i].kind, says[i].you, says[i].nick, says[i].text);

    add(out, size, &n, "]");
    add(out, size, &n, ",\"total\":%d,\"rooms\":[", total_found);

    for (int i = 0; i < nfound; i++)
        add(out, size, &n, "%s{\"name\":\"%s\",\"game\":\"%s\",\"count\":%u,\"max\":%u,\"locked\":%d}", i ? "," : "",
            found[i].name, found[i].game, found[i].count, found[i].max, !!(found[i].flags & LP_F_LOCK));

    add(out, size, &n, "]}");
    pthread_mutex_unlock(&lock);

    return n < size ? n : 0;
}
