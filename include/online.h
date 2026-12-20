/* PS4 games that play online through fan-run servers, and starting them with what they need.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LP_ONLINE_H
#define LP_ONLINE_H
#include <stddef.h>

extern int ol_port;                /* nexHEN's, changed by the tests */
extern const char *const *ol_apps; /* where installed games are listed, NULL at the end */
extern const char *ol_home;        /* where nexHEN looks for plugins */
extern const char *ol_places[];    /* where the XeMoNet plugin may be, NULL at the end */
size_t ol_json(char *out, size_t size);
/* which: "o12", as in the list. Sets up its plugin and gives the title to start.
 * NULL when ready, or what to tell the player. */
int ol_same(const char *title, const char *game);
/* XeMoNet is on only while its game is: this waits for the game, says whether the plugin got in,
 * and switches it off once the game has closed. wait: seconds for the game to open. */
void ol_watch(const char *id, int wait);
void ol_resume(void); /* after a restart: carries on with a game left open, or switches off what was left on */
const char *ol_service_off(const char *service); /* the manual "switch off" button: clears a stuck service */
extern int (*ol_open_game)(char id[10]);
extern const char *ol_note; /* the game it's on for */
extern int ol_klog;         /* the port nexHEN shows the console's log on */
extern const char *ol_crash; /* what that log said when a game was stopped */
extern const char *ol_hidden; /* title IDs or names the player has taken out of the menu */
int ol_blocked(const char *line);
void *ol_klog_thread(void *quit); /* copies crash lines from nexHEN's kernel log into our log */ /* the system call a game was stopped for, or -1 */
extern int ol_second;       /* a second, in ms, shorter in the tests */
int ol_xemo(const char *which);
int ol_plugin(const char *which); /* XeMoNet: needs widening + watching */
int ol_loaded(const char *list, const char *file);
int ol_clash(const char *list, const char *id, char *name, size_t size);
const char *ol_prepare(const char *which, char id[10]);
#endif
