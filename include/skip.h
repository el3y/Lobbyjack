/* Takes Ghosts and Advanced Warfare straight to Multiplayer.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LP_SKIP_H
#define LP_SKIP_H
#include <stddef.h>
/* Is this the program of a game's multiplayer, such as default_mp.elf? */
int sk_is_mp(const char *program);
void sk_start(const char *id); /* after starting the game; works on its own thread */
#endif
