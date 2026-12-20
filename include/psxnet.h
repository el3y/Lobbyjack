/* Lists PSXNet's rooms and starts it. PSXNet is a separate project, under the MIT licence.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LP_PSXNET_H
#define LP_PSXNET_H
#include <stddef.h>

extern int px_port, px_loader_port;
extern const char *px_files[3]; /* changed by the tests */
size_t px_json(char *out, size_t size);
const char *px_refresh(void);
const char *px_start(void);
int px_running(void);
int px_ready(int secs);          /* waits for it to start. 0 once it's running */
const char *px_stop(void);       /* asks it to close, the way its own newer copies do */
void *px_watch(void *quit);      /* closes it after GTA VI, when Lobbyjack was what started it */
extern const char *px_pid_file;
extern int (*px_open_game)(char title[10]);
extern int px_tick_ms, px_grace_s;
#endif
