/* Has nexHEN load the right plugin with each Call of Duty.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LP_AUTOLOAD_H
#define LP_AUTOLOAD_H
#include <stddef.h>

/* The plugin for a game by its name, or NULL. */
const char *al_plugin(const char *game);
/* Asks nexHEN to load plugin with title from now on. 0 done, 1 refused, -1 no nexHEN. */
int al_ask(int port, const char *plugin, const char *title, char *why, size_t size);
void *al_thread(void *unused);
/* Where consoles list what is installed, ending in NULL. The first is the full list; the rest are for
 * consoles that keep some of it elsewhere. */
/* Asks nexHEN to load a plugin with a title from now on, or to stop. 0 when it did, 1 when it said no. */
int al_rule(int port, const char *plugin, const char *title, int on, char *why, size_t size);
/* nexHEN's plugins as XML, with which are loaded in the open game. 0 when it answered. */
int al_list(int port, char *out, size_t size);
extern const char *const al_folders[];
/* The name of an installed game. Ghosts and Advanced Warfare are known by their ids, in case their
 * details can't be read. */
int al_name(const char *id, char *name, size_t size);
void al_version(const char *id, char *version, size_t size); /* "01.21", or "" */
/* Makes sure the plugin for an installed game ("Ghosts") is on before it starts. Every copy of it, every
 * time, even when switched off in the toolbox since: the player just picked a room that needs it.
 * NULL when ready, or what to tell them. */
const char *al_prepare(const char *word);
#endif
