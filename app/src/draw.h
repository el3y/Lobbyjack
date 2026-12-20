/* Drawing into an ordinary picture in memory.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DRAW_H
#define DRAW_H
#include <stdint.h>
#include "plat.h"
enum { F_SMALL, F_TEXT, F_BOLD, F_TITLE, F_LIGHT };
enum { I_PAD, I_PEOPLE, I_CHIP, I_HOME, I_DISC, I_COG, I_HEART, I_WARN, I_LOCK, I_CROSS, I_CIRCLE, I_TRIANGLE, I_SQUARE, I_FACE, I_FACE_BIG = I_FACE + 5, I_GLOBE = I_FACE_BIG + 5, I_BADGE, I_OPEN = I_BADGE + 11, I_SHUT, I_LOGO, I_YOU };

extern uint32_t canvas[W * H];
int draw_load(const char *folder);
void draw_back(void);
/* colours are 0xAARRGGBB, with AA how solid it is */
void box(int x, int y, int w, int h, int round, uint32_t from, uint32_t to);
void mask(int x, int y, int icon, int size, uint32_t colour);
void draw_wordmark(int x, int y);
int text_width(int font, const char *s);
int text_height(int font);
/* y is the top of the line; stops with ".." at max pixels when max is not 0. Returns the width. */
int text(int x, int y, int font, uint32_t colour, const char *s, int max);
/* returns the y below the last line */
int paragraph(int x, int y, int w, int font, uint32_t colour, const char *s, int lines);
/* look: 0 to go by the name, otherwise 1 + shape + 32 * colour. pic: 120 by 120 pixels, or NULL. */
enum { SHAPES = 16, COLOURS = 10, THEMES = 8 };
void face(int x, int y, int size, const char *name, int faded, int look, const uint16_t *pic);

/* Every colour handed to the functions above is a blue; the theme turns it into its own. */
extern const char *const theme_names[THEMES];
void draw_theme(int theme);
void draw_swatch(int x, int y, int w, int h, int round, int theme, uint32_t from, uint32_t to);
#endif
