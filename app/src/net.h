/* Talks to Lobbyjack's payload on this console, on a thread of its own.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef NET_H
#define NET_H
#include <pthread.h>
#include <stdint.h>

enum { LINK_STARTING, LINK_OK, LINK_LOADER, LINK_OLD };
enum { R_QUIET, R_PLAY, R_ROOM, R_LAUNCH, R_SAY };

extern pthread_mutex_t net_lock;
/* Read these with net_lock held. Each is the payload's own JSON. */
extern char net_state[32768], net_friends[512], net_address[20], net_list[32768];
extern char net_list_id[12];
extern char net_log[4096];
extern char net_latest[32];
extern char net_summary[512];
void net_summary_watch(int on);
extern int net_link;
extern volatile unsigned net_changes;

/* A player's picture by its stamp, once it's here. NULL for "" or not yet. */
const uint16_t *net_picture(const char *stamp);

void net_start(void);
/* What to keep reading: "s:iw6" for servers, "r:nx" for rooms, "p:" for PSXNet, "l:" for the list of LAN games, "o:" for games with their own servers, or "". */
void net_watch(const char *id, int refresh);
/* Turn on while the Settings tab is open: work() then keeps net_log fresh with the payload's log. */
void net_log_watch(int on);
/* body is already encoded with net_field. kind comes back in net_result. */
void net_post(int kind, const char *what, const char *body);
void net_field(char *body, size_t size, const char *name, const char *value);
/* 1 when a request has finished; error is "" when it worked. */
int net_result(int *kind, char *error, size_t size);
#endif
