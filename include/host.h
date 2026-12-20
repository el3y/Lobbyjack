/* Friends only: a room hosted on a player's own console, with no server.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LP_HOST_H
#define LP_HOST_H
#include <stddef.h>
#include <stdint.h>

void fr_start(uint32_t home_ip);                   /* this console's LAN address, network order */
const char *fr_host(int max, const char *address); /* address: typed in by hand, or "" */
const char *fr_join(const char *code);
void fr_stop(void);                                /* closes the room, and the router's port */
size_t fr_json(char *out, size_t size);

/* relay/relay.c, built into the app */
int host_relay_open(int port, const uint8_t owner_key[32], uint8_t key[32]);
void host_relay_run(volatile int *stop);

/* source/router.c. All return 0 when it worked. */
int router_find(uint32_t home_ip);
int router_open(uint32_t home_ip, int port);
int router_close(int port);
int router_address(char out[16]);

extern int router_test_port; /* changed by the tests */
extern int fr_port;
#endif
