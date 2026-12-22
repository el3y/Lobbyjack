/* Starts a game for the Lobbyjack program.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LP_LAUNCH_H
#define LP_LAUNCH_H
#define LP_RELEASE "0.9.43"
#define LP_APP_ID  "PPSA98510" /* the program's title id, as in app/sce_sys/param.json */

/* Where auto-update looks. LP_UPDATE_URL is a plain text file holding the latest
 * released version (e.g. "0.9.20"); on boot the app reads it and, if it names a
 * newer version than LP_RELEASE, shows one notification. It never downloads or
 * installs anything -- the player updates from GitHub by hand (check-and-notify). */
#define LP_REPO       "https://github.com/el3y/Lobbyjack"
#define LP_UPDATE_URL "https://raw.githubusercontent.com/el3y/Lobbyjack/main/VERSION"

const char *lp_launch(const char *game);
void up_check(void); /* in update.c: check GitHub for a newer release, notify once */
#endif
