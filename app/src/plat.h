/* What the program needs from the machine it runs on.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef PLAT_H
#define PLAT_H
#include <stdint.h>
#define W 1920
#define H 1080
enum { B_UP = 0x10, B_RIGHT = 0x20, B_DOWN = 0x40, B_LEFT = 0x80, B_L2 = 0x100, B_R2 = 0x200, B_L1 = 0x400, B_R1 = 0x800,
       B_TRIANGLE = 0x1000, B_CIRCLE = 0x2000, B_CROSS = 0x4000, B_SQUARE = 0x8000, B_OPTIONS = 8 };

const char *plat_open(void);             /* NULL, or what went wrong */
void plat_show(const uint32_t *canvas);  /* 0xAARRGGBB, W by H */
uint32_t plat_buttons(void);             /* held down now */
uint64_t plat_ms(void);
void plat_exit(void);
extern const char *plat_assets;
extern int plat_menu_port, plat_loader_port, plat_nexhen_port;
#endif
