/* Friends only: a room hosted on a player's own console, with no server.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The host's console runs the relay itself. A friend code holds the host's home
 * address, the port and the relay's key, so anyone with the code can find the
 * host's address, and the host can see theirs. Friends still can't see each
 * other's. The key is new every time, so an old code stops working.
 */
#include "host.h"
#include "link.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define RENEW_SECS 7200

enum { NONE, STARTING, HOSTING, JOINED };

int fr_port = LP_PORT;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER; /* the state */
static pthread_mutex_t turn = PTHREAD_MUTEX_INITIALIZER; /* one change at a time */
static int mode, seats, opened, need_address, running;
static volatile int stopping;
static uint32_t home;
static char code[64], note[160], typed[16];
static pthread_t worker, relay;

static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

static void pack(char *out, const uint8_t *in, int n)
{
    uint32_t v = 0;
    int bits = 0;

    while (n-- > 0)
    {
        v = v << 8 | *in++;

        for (bits += 8; bits >= 6; bits -= 6)
            *out++ = letters[v >> (bits - 6) & 63];
    }

    if (bits)
        *out++ = letters[v << (6 - bits) & 63];

    *out = 0;
}

static int unpack(uint8_t *out, int n, const char *in)
{
    uint32_t v = 0;
    int bits = 0, got = 0;

    for (; *in; in++)
    {
        const char *at = strchr(letters, *in);

        if (!at)
            return -1;

        v = v << 6 | (uint32_t)(at - letters);
        bits += 6;

        if (bits >= 8)
        {
            if (got == n)
                return -1;

            bits -= 8;
            out[got++] = (uint8_t)(v >> bits);
        }
    }

    return got == n ? 0 : -1;
}

static int public_ip(const char *text, uint32_t *be)
{
    struct in_addr a;

    if (inet_pton(AF_INET, text, &a) != 1)
        return 0;

    uint32_t h = ntohl(a.s_addr);

    *be = a.s_addr;

    if (router_test_port && h >> 24 == 127)
        return 1;

    return !(h >> 24 == 0 || h >> 24 == 10 || h >> 24 == 127 || h >> 28 >= 14 || h >> 20 == 0xac1 || h >> 16 == 0xc0a8 ||
             h >> 16 == 0xa9fe || h >> 22 == 0x191);
}

static void tell(const char *text, int address)
{
    pthread_mutex_lock(&lock);
    snprintf(note, sizeof note, "%s", text);
    need_address = address;
    pthread_mutex_unlock(&lock);
}

static void *relay_thread(void *unused)
{
    (void)unused;
    host_relay_run(&stopping);

    return NULL;
}

static void *host_thread(void *unused)
{
    uint8_t key[32], mine[32], raw[38];
    char seen[16] = "", text[64];
    uint32_t ip = 0;

    (void)unused;
    lp_my_key(mine);

    if (host_relay_open(fr_port, mine, key))
    {
        lp_log("[friends] the port is in use");
        tell("Couldn't start. Restart Lobbyjack and try again", 0);
        pthread_mutex_lock(&lock);
        mode = NONE;
        pthread_mutex_unlock(&lock);

        return NULL;
    }

    if (pthread_create(&relay, NULL, relay_thread, NULL))
    {
        stopping = 1;
        host_relay_run(&stopping);
        tell("Couldn't start. Restart Lobbyjack and try again", 0);
        pthread_mutex_lock(&lock);
        mode = NONE;
        pthread_mutex_unlock(&lock);

        return NULL;
    }

    lp_direct("127.0.0.1", fr_port, key, 1, seats);

    int open = !router_find(home) && !router_open(home, fr_port), told = open && !router_address(seen);

    opened = open;
    lp_log("[friends] router: port %s, address %s", open ? "opened" : "not opened", told ? "known" : "not known");

    const char *use = typed[0] ? typed : seen;
    int good = public_ip(use, &ip);

    if (good)
    {
        memcpy(raw, &ip, 4);
        lp_put16(raw + 4, (uint16_t)fr_port);
        memcpy(raw + 6, key, 32);
        pack(text, raw, sizeof raw);
    }

    pthread_mutex_lock(&lock);

    if (good)
        snprintf(code, sizeof code, "friend-%s", text);

    if (!stopping)
        mode = HOSTING;

    pthread_mutex_unlock(&lock);

    if (told && !typed[0] && !good)
        tell("Your internet provider shares one address between homes, so friends can't reach you. Ask a friend to host instead", 0);
    else if (!open && good)
        tell("Your router didn't open the port by itself. In its settings, forward UDP port 34510 to this PS5", 0);
    else if (!good)
        tell("Your router didn't answer. In its settings, forward UDP port 34510 to this PS5, then enter your home IP below", 1);
    else
        tell("", 0);

    time_t renewed = time(NULL);

    while (!stopping)
    {
        usleep(200000);

        if (open && time(NULL) - renewed > RENEW_SECS)
        {
            renewed = time(NULL);
            router_open(home, fr_port);
        }
    }

    pthread_join(relay, NULL);

    if (opened && router_close(fr_port))
        lp_log("[friends] the router didn't confirm that the port is closed");

    opened = 0;

    return NULL;
}

void fr_start(uint32_t home_ip)
{
    home = home_ip;
}

/* Call with turn held. */
static void end(void)
{
    stopping = 1;
    lp_direct_end();

    if (running)
        pthread_join(worker, NULL);

    running = 0;
    pthread_mutex_lock(&lock);
    mode = NONE;
    code[0] = note[0] = 0;
    need_address = 0;
    pthread_mutex_unlock(&lock);
    stopping = 0;
}

const char *fr_host(int max, const char *address)
{
    uint32_t ip;
    const char *wrong = NULL;

    if (address[0] && !public_ip(address, &ip))
        return "That isn't a home IP address. It looks like 81.2.69.142";

    pthread_mutex_lock(&turn);
    end();
    snprintf(typed, sizeof typed, "%s", address);
    seats = max < 2 ? 2 : max > LP_ROOM_MAX ? LP_ROOM_MAX : max;
    pthread_mutex_lock(&lock);
    mode = STARTING;
    pthread_mutex_unlock(&lock);
    running = !pthread_create(&worker, NULL, host_thread, NULL);

    if (!running)
    {
        end();
        wrong = "Couldn't start. Restart Lobbyjack and try again";
    }

    pthread_mutex_unlock(&turn);

    return wrong;
}

const char *fr_join(const char *text)
{
    uint8_t raw[38];
    char ip[16];
    uint32_t be;

    text += strspn(text, " ");

    if (!strncasecmp(text, "lanparty:", 9))
        return "That's a relay code. Friend codes start with friend-";

    char clean[64];

    snprintf(clean, sizeof clean, "%s", text);
    clean[strcspn(clean, " ")] = 0;

    if (strncasecmp(clean, "friend-", 7) || unpack(raw, sizeof raw, clean + 7) || !lp_get16(raw + 4) ||
        !inet_ntop(AF_INET, raw, ip, sizeof ip) || !public_ip(ip, &be))
        return "That friend code isn't right. Copy all of it and try again";

    pthread_mutex_lock(&turn);
    end();
    lp_direct(ip, lp_get16(raw + 4), raw + 6, 0, LP_ROOM_MAX);
    pthread_mutex_lock(&lock);
    mode = JOINED;
    pthread_mutex_unlock(&lock);
    pthread_mutex_unlock(&turn);

    return NULL;
}

void fr_stop(void)
{
    pthread_mutex_lock(&turn);
    end();
    pthread_mutex_unlock(&turn);
}

size_t fr_json(char *out, size_t size)
{
    pthread_mutex_lock(&lock);

    int n = snprintf(out, size, "{\"mode\":%d,\"code\":\"%s\",\"note\":\"%s\",\"address\":%d}", mode, code, note, need_address);

    pthread_mutex_unlock(&lock);

    return n > 0 && (size_t)n < size ? (size_t)n : 0;
}
