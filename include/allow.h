/* Lets a plugin made for PS4 make its system calls in a PS5's PS4 game.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LP_ALLOW_H
#define LP_ALLOW_H
#include <stddef.h>
#include <stdint.h>
/* Does this look like the range the console gives a game: one small library in its own memory? */
int aw_sane(uint64_t low, uint64_t high);
void aw_start(const char *id); /* call before starting the game; works on its own thread */
void aw_folder(const char *dir, char *what, size_t size); /* makes sure we can write there; what: for the log */
void aw_root(void);            /* the same owner for our files however we were started */
#endif
