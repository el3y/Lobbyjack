/* The console's side of the relay connection: sign-in, rooms, settings.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef LP_LINK_H
#define LP_LINK_H

#include "proto.h"
#include <netinet/in.h>

extern uint8_t lp_my_mac[6]; /* made up by the relay for this session */
extern uint32_t lp_my_ip;    /* 10.13.x.x, network byte order */

/* Supplied by the platform. */
int lp_resolve(const char *host, struct in_addr *out);
void lp_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
const char *lp_cmd_say(int kind, const char *text); /* to a Friends room; kind 1: "iw6 1.2.3.4:27016 its name" */
void lp_toast(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

int lp_start(const char *dir);      /* loads or creates settings */
int lp_ready(void);                 /* a relay has been set */
int lp_connect(volatile int *quit); /* signs in; returns a socket or -1 */
void lp_disconnect(void);           /* forgets the session, not the room */

int lp_send(uint8_t kind, const void *body, size_t n);
int lp_in_room(void);
/* Decrypts a datagram. Returns its size for a FRAME, otherwise handles it and
 * returns 0, or -1 when it is not genuine, or -2 when the relay said goodbye. */
int lp_receive(const uint8_t *pkt, size_t n, uint8_t *body);
void lp_tick(void);          /* once a second while connected */
int lp_restart_wanted(void); /* a new room or relay needs a fresh connection */
void lp_set_game(const char *name);

/* Used by the menu. Each returns NULL or what went wrong. */
const char *lp_cmd_join(int op, const char *room, const char *pass, int public, int max);
const char *lp_cmd_leave(void);
const char *lp_cmd_kick(int id, int ban);
const char *lp_cmd_nick(const char *nick);
const char *lp_cmd_relay(const char *code);
void lp_cmd_list(void);
void lp_look_changed(void);

/* A room on a friend's console, or our own. The saved relay comes back at the end. */
void lp_my_key(uint8_t out[32]);
void lp_direct(const char *address, int port, const uint8_t key[32], int hosting, int max);
void lp_direct_end(void);
size_t lp_json(char *out, size_t size);

#endif
