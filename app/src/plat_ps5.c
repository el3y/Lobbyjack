/* The PS5 side: one screen, one controller. Follows Mihawk's PS5_RetroArch and
 * BlackBearReloaded's native app boilerplate, both GPL-3.0.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#include "plat.h"

#include <immintrin.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

int sceUserServiceInitialize(void *);
int sceUserServiceGetInitialUser(int *);
int scePadInit(void);
int scePadOpen(int user, int type, int index, void *);
int scePadRead(int handle, void *samples, int count);
int sceSystemServiceHideSplashScreen(void);
int sceSystemServiceLoadExec(const char *, char *const *);
int sceVideoOutOpen(int user, int bus, int index, const void *);
int sceVideoOutSetFlipRate(int handle, int rate);
void sceVideoOutSetBufferAttribute2(void *attr, uint64_t format, uint32_t tiling, uint32_t w, uint32_t h, uint64_t option, uint32_t dcc, uint64_t clear);
int sceVideoOutRegisterBuffers2(int handle, int set, int start, const void *buffers, int count, const void *attr, int category, void *option);
int sceVideoOutSubmitFlip(int handle, int index, uint32_t mode, int64_t arg);
int sceVideoOutWaitVblank(int handle);
size_t sceKernelGetDirectMemorySize(void);
int sceKernelAllocateDirectMemory(int64_t from, int64_t to, size_t size, size_t align, int type, int64_t *at);
int sceKernelMapDirectMemory(void **addr, size_t size, int protection, int flags, int64_t at, size_t align);

#define FRAME 0x1000000u

const char *plat_assets = "/app0/assets";
int plat_menu_port = 9040, plat_loader_port = 9021, plat_nexhen_port = 9030;

static int video = -1, pad = -1, shown, user;
static uint8_t *frames[2];
static struct { void *data, *meta, *a, *b; } buffers[2];

const char *plat_open(void)
{
    void *map = NULL;
    int64_t at = 0;
    uint8_t attr[80] = {0};

    sceSystemServiceHideSplashScreen();
    video = sceVideoOutOpen(0xff, 0, 0, NULL);

    if (video < 0)
        return "screen";

    if (sceKernelAllocateDirectMemory(0, (int64_t)sceKernelGetDirectMemorySize(), 2 * FRAME, 0x200000, 3, &at) < 0 ||
        sceKernelMapDirectMemory(&map, 2 * FRAME, 0x33, 0, at, 0x200000) < 0)
        return "memory";

    memset(map, 0, 2 * FRAME);
    frames[0] = map;
    frames[1] = frames[0] + FRAME;
    buffers[0].data = frames[0];
    buffers[1].data = frames[1];
    sceVideoOutSetFlipRate(video, 0);
    sceVideoOutSetBufferAttribute2(attr, 0x8000000022000000ull, 0, W, H, 0, 0, 0);

    if (sceVideoOutRegisterBuffers2(video, 0, 0, buffers, 2, attr, 0, NULL) < 0)
        return "picture";

    sceUserServiceInitialize(NULL);
    sceUserServiceGetInitialUser(&user);
    scePadInit();

    for (int i = 0; i < 10 && pad < 0; i++)
    {
        pad = scePadOpen(user, 0, 0, NULL);

        if (pad < 0)
            usleep(100000);
    }

    return NULL;
}

/* The screen memory is in 128 by 128 tiles; four pixels in a row always sit together. */
void plat_show(const uint32_t *c)
{
    uint8_t *to = frames[shown];
    /* our colours are blue, green, red, solid in memory. This screen format wants red first: seen on a
     * real console, where blue came out orange. */
    const __m128i swap = _mm_setr_epi8(2, 1, 0, 3, 6, 5, 4, 7, 10, 9, 8, 11, 14, 13, 12, 15);

    for (unsigned y = 0; y < H; y++)
    {
        unsigned yo = ((y << 4) & 0x70) ^ ((y << 5) & 0xf00) ^ ((y << 9) & 0x1000) ^ ((y << 8) & 0x4000), row = (y >> 7) * ((W + 127) >> 7);

        for (unsigned x = 0; x < W; x += 4)
        {
            unsigned off = yo ^ ((x << 5) & 0x380) ^ ((x << 4) & 0x400) ^ ((x << 6) & 0x800) ^ ((x << 9) & 0xa000);

            __m128i four = _mm_loadu_si128((const __m128i *)(const void *)(c + y * W + x));

            _mm_storeu_si128((__m128i *)(void *)(to + (((size_t)(row + (x >> 7))) << 16) + off), _mm_shuffle_epi8(four, swap));
        }
    }

    for (size_t i = 0; i < FRAME; i += 64)
        _mm_clflush(to + i);

    _mm_mfence();
    sceVideoOutSubmitFlip(video, shown, 1, 1);
    sceVideoOutWaitVblank(video);
    sceVideoOutWaitVblank(video);
    shown = !shown;
}

uint32_t plat_buttons(void)
{
    static uint8_t s[64][120];
    static uint32_t held;
    int n;

    if (pad < 0)
    {
        pad = scePadOpen(user, 0, 0, NULL);
        return 0;
    }

    n = scePadRead(pad, s, 64);

    if (n > 0)
    {
        const uint8_t *p = s[n > 64 ? 63 : n - 1];
        uint32_t b;

        memcpy(&b, p, 4);

        /* not ours while the system has the controller, or with it turned off */
        if (b & 0x80000000u || !p[0x4c])
            return held = 0;

        held = b;

        if (p[5] < 40)
            held |= B_UP;
        else if (p[5] > 216)
            held |= B_DOWN;
        else if (p[4] < 40)
            held |= B_LEFT;
        else if (p[4] > 216)
            held |= B_RIGHT;
    }

    return held;
}

uint64_t plat_ms(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);

    return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}

void plat_exit(void)
{
    sceSystemServiceLoadExec("exit", NULL);

    for (;;)
        sleep(1);
}
