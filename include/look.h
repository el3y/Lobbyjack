/* How a player looks: theme, icon and picture, and friends' pictures as they arrive.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LP_LOOK_H
#define LP_LOOK_H
#include <stddef.h>
#include <stdint.h>

#define LK_SIDE   120
#define LK_SIZE   (LK_SIDE * LK_SIDE * 2) /* red 5 bits, green 6, blue 5; low byte first */
#define LK_PIECE  1200
#define LK_PIECES (LK_SIZE / LK_PIECE)
#define LK_STAMP  8 /* the start of the picture's BLAKE2b hash; all zero for no picture */
#define LK_THEMES 8

void lk_start(const char *dir);
int lk_theme(void);
int lk_icon(void); /* 0: chosen from the name. Otherwise 1 + shape + 32 * colour */
void lk_stamp(uint8_t out[LK_STAMP]);
const char *lk_set(const char *theme, const char *icon); /* empty: leave as it is */
const char *lk_set_picture(const uint8_t *data, size_t n);
const char *lk_no_picture(void);

int lk_mine(const uint8_t stamp[LK_STAMP], int piece, uint8_t out[LK_PIECE]); /* 0 when sent */
int lk_wanted(const uint8_t stamp[LK_STAMP]); /* the next missing piece, or -1 when it's all here */
void lk_got(const uint8_t stamp[LK_STAMP], int piece, const uint8_t *data, size_t n);
int lk_copy(const char *hex, uint8_t out[LK_SIZE]); /* 0 when found, complete and genuine */
void lk_hex(const uint8_t stamp[LK_STAMP], char out[17]);
#endif
