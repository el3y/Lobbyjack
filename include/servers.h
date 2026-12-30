/* Public PC servers that a jailbroken PS5 can join: finding and joining them.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LP_SERVERS_H
#define LP_SERVERS_H
#include <stddef.h>

/* game: "iw6", "s1" or "q3". Each returns NULL or what went wrong. */
const char *sv_refresh(const char *game);
const char *sv_join(const char *game, const char *addr, const char *pass);
/* Drops a server that was picked before its game was started. */
void sv_forget(void);
size_t sv_json(char *out, size_t size, const char *game);
/* Call with the running game's title ID; tidies up after a Quake join. */
void sv_running(const char *title_id);

extern const char *sv_quake_dir; /* changed by the tests */
extern const char *sv_wop_dir;
extern const char *sv_xash_dir;
extern const char *sv_xash_master;
extern const char *sv_ioq3_dir;
extern int sv_late_secs;
extern const char *sv_saved_path;
const char *sv_favourite(const char *game, const char *addr, int on);
size_t sv_summary(char *out, size_t size);
extern int sv_codx_port;
extern int sv_settle_ms;
extern int sv_allow_private;
extern const char *sv_master_override;
#endif
