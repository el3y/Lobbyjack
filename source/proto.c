/* Lobbyjack protocol, shared by the relay and the console app.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "proto.h"
#include "monocypher.h"

#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#ifndef __linux__
#include <sys/types.h>
#include <sys/sysctl.h>
#endif

/* Uses the system's own random sources, and fails rather than guess. The SDK's
 * arc4random is avoided because it quietly falls back to the clock. */
int lp_random(void *out, size_t n)
{
    uint8_t a[64], b[64], *to = out;
    int fd = open("/dev/urandom", O_RDONLY);

    if (fd < 0)
        fd = open("/dev/random", O_RDONLY);

    while (n)
    {
        size_t k = n < 64 ? n : 64;
        int good = 0;

        memset(a, 0, sizeof a);
        memset(b, 0, sizeof b);

        if (fd >= 0 && read(fd, a, sizeof a) == (ssize_t)sizeof a)
            good = 1;

#ifndef __linux__
        int mib[2] = {CTL_KERN, KERN_ARND};
        size_t got = sizeof b;

        if (!sysctl(mib, 2, b, &got, NULL, 0) && got == sizeof b)
            good = 1;
#endif

        if (!good)
            break;

        crypto_blake2b_keyed(b, 64, a, 64, b, 64);
        memcpy(to, b, k);
        to += k;
        n -= k;
    }

    if (fd >= 0)
        close(fd);

    crypto_wipe(a, sizeof a);
    crypto_wipe(b, sizeof b);

    return n ? -1 : 0;
}

int lp_dh(uint8_t out[32], const uint8_t secret[32], const uint8_t pub[32])
{
    static const uint8_t zero[32];

    crypto_x25519(out, secret, pub);

    return crypto_verify32(out, zero) ? 0 : -1;
}

static void mix(uint8_t *out, size_t size, const char *label, const uint8_t *const *parts, int count)
{
    crypto_blake2b_ctx c;

    crypto_blake2b_init(&c, size);
    crypto_blake2b_update(&c, (const uint8_t *)label, strlen(label) + 1);

    for (int i = 0; i < count; i++)
        crypto_blake2b_update(&c, parts[i], 32);

    crypto_blake2b_final(&c, out);
}

void lp_auth_key(uint8_t key[32], const uint8_t es[32], const uint8_t eph_c[32], const uint8_t relay_pub[32])
{
    const uint8_t *parts[] = {es, eph_c, relay_pub};

    mix(key, 32, "LANParty-1 auth", parts, 3);
}

void lp_proof(uint8_t out[32], const uint8_t ss[32], const uint8_t eph_c[32])
{
    const uint8_t *parts[] = {ss, eph_c};

    mix(out, 32, "LANParty-1 proof", parts, 2);
}

void lp_session_keys(uint8_t c2s[32], uint8_t s2c[32], uint8_t welcome[32], const uint8_t es[32],
                     const uint8_t ee[32], const uint8_t ss[32], const uint8_t eph_c[32], const uint8_t eph_s[32])
{
    const uint8_t *parts[] = {es, ee, ss, eph_c, eph_s};

    mix(c2s, 32, "LANParty-1 to relay", parts, 5);
    mix(s2c, 32, "LANParty-1 to player", parts, 5);
    mix(welcome, 32, "LANParty-1 welcome", parts, 5);
}

void lp_put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

void lp_put32(uint8_t *p, uint32_t v)
{
    lp_put16(p, (uint16_t)(v >> 16));
    lp_put16(p + 2, (uint16_t)v);
}

uint16_t lp_get16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
uint32_t lp_get32(const uint8_t *p) { return (uint32_t)lp_get16(p) << 16 | lp_get16(p + 2); }

size_t lp_seal(uint8_t *out, const uint8_t key[32], uint32_t sid, uint64_t counter, uint8_t kind,
               const void *body, size_t n)
{
    uint8_t nonce[24] = {0}, plain[1 + LP_MAX_BODY];

    if (n > LP_MAX_BODY)
        return 0;

    plain[0] = kind;

    if (n)
        memcpy(plain + 1, body, n);

    out[0] = LP_DATA;
    lp_put32(out + 1, sid);
    lp_put32(out + 5, (uint32_t)(counter >> 32));
    lp_put32(out + 9, (uint32_t)counter);
    memcpy(nonce, out + 5, 8);

    crypto_aead_lock(out + LP_DATA_HEAD + 16, out + LP_DATA_HEAD, key, nonce, out, LP_DATA_HEAD, plain, n + 1);

    return LP_DATA_HEAD + 16 + n + 1;
}

#define WINDOW 512

static int window_ok(const lp_window *w, uint64_t c)
{
    if (!c)
        return 0;

    if (c > w->top)
        return 1;

    if (w->top - c >= WINDOW)
        return 0;

    return !(w->seen[(c % WINDOW) / 64] >> (c % 64) & 1);
}

static void window_mark(lp_window *w, uint64_t c)
{
    if (c > w->top)
    {
        if (c - w->top >= WINDOW)
            memset(w->seen, 0, sizeof w->seen);
        else
            for (uint64_t i = w->top + 1; i <= c; i++)
                w->seen[(i % WINDOW) / 64] &= ~(1ull << (i % 64));

        w->top = c;
    }

    w->seen[(c % WINDOW) / 64] |= 1ull << (c % 64);
}

int lp_open(const uint8_t *pkt, size_t n, const uint8_t key[32], lp_window *w, uint8_t *kind, uint8_t *body)
{
    uint8_t nonce[24] = {0}, plain[1 + LP_MAX_BODY];

    if (n < LP_DATA_OVER || n > LP_DATA_OVER + LP_MAX_BODY || pkt[0] != LP_DATA)
        return -1;

    uint64_t counter = (uint64_t)lp_get32(pkt + 5) << 32 | lp_get32(pkt + 9);
    size_t size = n - LP_DATA_HEAD - 16;

    if (!window_ok(w, counter))
        return -1;

    memcpy(nonce, pkt + 5, 8);

    if (crypto_aead_unlock(plain, pkt + LP_DATA_HEAD, key, nonce, pkt, LP_DATA_HEAD, pkt + LP_DATA_HEAD + 16, size))
        return -1;

    window_mark(w, counter);
    *kind = plain[0];
    memcpy(body, plain + 1, size - 1);

    return (int)(size - 1);
}

void lp_clean(char *out, size_t size, const char *in, size_t n)
{
    size_t k = 0;

    for (size_t i = 0; i < n && in[i] && k + 1 < size; i++)
    {
        char c = in[i];
        int fine = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                   (c && strchr("-_.!()[]#+:,'", c)) || (c == ' ' && k && out[k - 1] != ' ');

        if (fine)
            out[k++] = c;
    }

    while (k && out[k - 1] == ' ')
        k--;

    out[k] = 0;
}

void lp_clean_text(char *out, size_t size, const char *in, size_t n)
{
    size_t k = 0;

    for (size_t i = 0; i < n && in[i] && k + 1 < size; i++)
        if (in[i] >= ' ' && in[i] < 127 && (in[i] != ' ' || (k && out[k - 1] != ' ')))
            out[k++] = in[i] == '"' ? '\'' : in[i] == '\\' ? '/' : in[i];

    while (k && out[k - 1] == ' ')
        k--;

    out[k] = 0;
}

void lp_mac(uint8_t mac[6], uint16_t id)
{
    mac[0] = 0x02; /* locally administered, so never a real device's */
    mac[1] = 'L';
    mac[2] = 'P';
    mac[3] = 0;
    lp_put16(mac + 4, id);
}

uint16_t lp_mac_id(const uint8_t mac[6])
{
    return mac[0] == 0x02 && mac[1] == 'L' && mac[2] == 'P' && !mac[3] ? lp_get16(mac + 4) : 0;
}
