/* Public rooms of emulators that run on a jailbroken PS5.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LP_ROOMS_H
#define LP_ROOMS_H
#include <stddef.h>

/* which: "ra", "x360" or "nx". Each returns NULL or what went wrong. */
const char *rm_refresh(const char *which);
const char *rm_join(const char *addr, const char *pass); /* Switch rooms, through Playtendoh */
size_t rm_json(char *out, size_t size, const char *which);

/* Supplied by the platform. Returns the HTTP status, or -1. header: "Name: value" or NULL. */
int lp_fetch(const char *url, const char *header, char *out, size_t size);
int lp_title_open(const char *title_id);

extern const char *rm_playtendoh; /* its settings file; changed by the tests */
#endif
