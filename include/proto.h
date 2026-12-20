/* Lobbyjack protocol, shared by the relay and the console app.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Handshake (all UDP):
 *   1 HELLO    client -> relay   version, client one-time key
 *   2 COOKIE   relay -> client   proves the client's address, relay keeps nothing
 *   3 AUTH     client -> relay   cookie + encrypted long-term key and nickname
 *   4 WELCOME  relay -> client   relay one-time key + encrypted session details
 * then every message is DATA, encrypted with a fresh key for each direction.
 * The relay's long-term public key is part of the connection code, so a fake
 * relay cannot complete the handshake.
 */
#ifndef LP_PROTO_H
#define LP_PROTO_H

#include <stddef.h>
#include <stdint.h>

#define LP_VERSION 1
#define LP_PORT    34510

#define LP_MAX_FRAME 2048
#define LP_MAX_BODY  (LP_MAX_FRAME + 64)
#define LP_MAX_PKT   (LP_MAX_BODY + 64)

#define LP_NICK 16
#define LP_ROOM 24
#define LP_PASS 32
#define LP_GAME 47
#define LP_ROOM_MAX 16

#define LP_SAY 160 /* longest message */
enum { LP_HELLO = 1, LP_COOKIE, LP_AUTH, LP_WELCOME, LP_DATA };

#define LP_HELLO_LEN   64
#define LP_COOKIE_LEN  17
#define LP_AUTH_BODY   (32 + 32 + LP_NICK + 1)
#define LP_AUTH_LEN    (2 + 32 + 16 + 16 + LP_AUTH_BODY)
#define LP_WELCOME_BODY 14
#define LP_WELCOME_LEN (1 + 32 + 16 + LP_WELCOME_BODY)
#define LP_DATA_HEAD   13
#define LP_DATA_OVER   (LP_DATA_HEAD + 16 + 1)

/* first byte inside an encrypted message */
enum {
    LP_K_FRAME = 1, /* both ways: an Ethernet frame */
    LP_K_PING,      /* client: time4, last round trip 2; relay echoes the time */
    LP_K_GAME,      /* client: the game's name */
    LP_K_NICK,      /* client: new nickname */
    LP_K_LIST,      /* client: offset 2; relay: total 2, count 1, rooms */
    LP_K_JOIN,      /* client: op, public, max, name, password */
    LP_K_LEAVE,     /* client */
    LP_K_KICK,      /* client: player id 2, ban 1 */
    LP_K_STATE,     /* relay: the room you are in, or none */
    LP_K_ERROR,     /* relay: reason code 1 */
    LP_K_BYE,       /* both ways */
    /* added in 0.9; older copies ignore them */
    LP_K_ICON,      /* client: icon 2, picture stamp 8 */
    LP_K_ICONS,     /* relay: per player in the room: id 2, icon 2, stamp 8 */
    LP_K_ASK,       /* client: whose 2, stamp 8, piece 1; passed on with who is asking */
    LP_K_PIC,       /* the answer, back the same way: who 2, stamp 8, piece 1, pixels */
    LP_K_SAY        /* client: kind 1, text; relay: who 2, kind 1, text, to everyone in a Friends room */
};

enum { LP_JOIN, LP_CREATE, LP_JOIN_OR_CREATE };

enum {
    LP_E_NONE, LP_E_NOROOM, LP_E_PASSWORD, LP_E_FULL, LP_E_BANNED, LP_E_TAKEN,
    LP_E_KICKED, LP_E_TRIES, LP_E_BUSY, LP_E_NAME
};

#define LP_F_HOST 1
#define LP_F_YOU  2
#define LP_F_LOCK 4
#define LP_F_PUB  8

typedef struct {
    uint64_t top;
    uint64_t seen[8];
} lp_window;

int lp_random(void *out, size_t n);
int lp_dh(uint8_t out[32], const uint8_t secret[32], const uint8_t pub[32]);
void lp_auth_key(uint8_t key[32], const uint8_t es[32], const uint8_t eph_c[32], const uint8_t relay_pub[32]);
void lp_proof(uint8_t out[32], const uint8_t ss[32], const uint8_t eph_c[32]);
void lp_session_keys(uint8_t c2s[32], uint8_t s2c[32], uint8_t welcome[32], const uint8_t es[32],
                     const uint8_t ee[32], const uint8_t ss[32], const uint8_t eph_c[32], const uint8_t eph_s[32]);

/* Builds a DATA message; returns its length. */
size_t lp_seal(uint8_t *out, const uint8_t key[32], uint32_t sid, uint64_t counter, uint8_t kind,
               const void *body, size_t n);
/* Opens one; returns the body length or -1. kind and body are only set on success. */
int lp_open(const uint8_t *pkt, size_t n, const uint8_t key[32], lp_window *w, uint8_t *kind, uint8_t *body);

/* Keeps a safe set of printable characters and trims spaces. */
/* Anything printable that is safe inside quotes. */
void lp_clean_text(char *out, size_t size, const char *in, size_t n);
void lp_clean(char *out, size_t size, const char *in, size_t n);

void lp_put16(uint8_t *p, uint16_t v);
void lp_put32(uint8_t *p, uint32_t v);
uint16_t lp_get16(const uint8_t *p);
uint32_t lp_get32(const uint8_t *p);

/* Virtual network: player id -> 10.13.hi.lo and a made-up MAC. */
void lp_mac(uint8_t mac[6], uint16_t id);
uint16_t lp_mac_id(const uint8_t mac[6]); /* 0 when it is not one of ours */

#endif
