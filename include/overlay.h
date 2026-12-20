/* The menu over any game, and the controller buttons that open it.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LP_OVERLAY_H
#define LP_OVERLAY_H
const char *lp_show_menu(void); /* on the TV, in the console's own browser. NULL, or what went wrong */
void *ov_thread(void *quit);
#endif
