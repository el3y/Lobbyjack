/* For tests: buttons come from a script on stdin, pictures go to files.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "plat.h"
#include "draw.h"
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
const char *plat_assets; int plat_menu_port, plat_loader_port, plat_nexhen_port;
static uint32_t last[W * H];
const char *plat_open(void) { plat_assets = getenv("APP_ASSETS"); plat_menu_port = atoi(getenv("APP_MENU")); plat_loader_port = atoi(getenv("APP_LOADER")); plat_nexhen_port = getenv("APP_NEXHEN") ? atoi(getenv("APP_NEXHEN")) : 0; return NULL; }
void plat_show(const uint32_t *c) { memcpy(last, c, sizeof last); }
uint64_t plat_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000; }
void plat_exit(void) { puts("EXIT"); fflush(stdout); }
/* one line each: "b HEX" presses, "shot FILE" saves */
uint32_t plat_buttons(void)
{
    static int gap; struct pollfd p = {0, POLLIN, 0}; char line[300]; size_t n = 0;
    if (gap) { gap = 0; return 0; }
    if (poll(&p, 1, 0) <= 0) return 0;
    while (n + 1 < sizeof line && read(0, line + n, 1) == 1 && line[n] != '\n') n++;
    if (!n) exit(3);
    line[n] = 0;
    if (line[0] == 'b') { gap = 1; return (uint32_t)strtoul(line + 2, NULL, 16); }
    if (!strncmp(line, "shot ", 5)) {
        FILE *f = fopen(line + 5, "wb"); fprintf(f, "P6 %d %d 255\n", W, H); static uint8_t o[W * H * 3];
        for (int i = 0; i < W * H; i++) { o[i * 3] = (uint8_t)(last[i] >> 16); o[i * 3 + 1] = (uint8_t)(last[i] >> 8); o[i * 3 + 2] = (uint8_t)last[i]; }
        fwrite(o, 1, sizeof o, f); fclose(f); puts("SHOT"); fflush(stdout); }
    return 0;
}
