/* Which PS4 and PS5 games have a LAN mode, and which of them are on this console.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LP_LANLIST_H
#define LP_LANLIST_H
#include <stddef.h>
size_t ll_json(char *out, size_t size);
/* For the tests: a game as if it were installed. */
void ll_found(const char *name, const char *version);
#endif
