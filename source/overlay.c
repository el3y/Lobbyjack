/* The menu over any game, and the controller buttons that open it.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The console's own browser can sit over or beside a game, so nothing of ours is
 * put inside one. Holding the touchpad and pressing D-pad down opens it, where the
 * console lets a program in the background see the controller. This only ever looks:
 * it never opens the controller, as that takes it away from the game.
 */
#include "betterlan.h"
#include "log.h"
#include "notify.h"
#include "overlay.h"
#include "process.h"
#include "web.h"

int sceSystemServiceLaunchWebBrowser(const char *uri, void *);
int sceUserServiceGetForegroundUser(int *);
#ifdef __PROSPERO__
#include <ps5/kernel.h>
#endif

const char *lp_show_menu(void)
{
    char url[48];

    if (bl_app_open())
        return "Lobbyjack is already on the TV";

    sceUserServiceInitialize(NULL);
    snprintf(url, sizeof url, "http://127.0.0.1:%d/?tv", LP_WEB_PORT);

    int r = sceSystemServiceLaunchWebBrowser(url, NULL);

    dbg("[menu] asked for the menu on the TV: %#x", (unsigned)r);

    return r < 0 ? "The console didn't open it" : NULL;
}

#ifdef __PROSPERO__
#define PAD_DOWN 0x40u
#define PAD_TOUCH 0x100000u

typedef int (*get_handle)(int user, int type, int index);
typedef int (*read_state)(int handle, void *data);

/* 1 while both are held, 0 not, -1 when the console won't say */
static int combo_held(void)
{
    static get_handle handle;
    static read_state state;
    static int tried, told;
    uint8_t data[512] = {0};
    int user = -1;

    if (!tried)
    {
        int lib = sceKernelLoadStartModule("/system/common/lib/libScePad.sprx", 0, NULL, 0, NULL, NULL);

        tried = 1;

        if (lib > 0)
        {
            int (*init)(void) = (int (*)(void))kernel_dynlib_dlsym(-1, (uint32_t)lib, "scePadInit");

            handle = (get_handle)kernel_dynlib_dlsym(-1, (uint32_t)lib, "scePadGetHandle");
            state = (read_state)kernel_dynlib_dlsym(-1, (uint32_t)lib, "scePadReadState");
            sceUserServiceInitialize(NULL);

            if (init && handle && state)
                dbg("[pad] started: %#x", (unsigned)init());
        }

        dbg("[pad] library %#x, %s", (unsigned)lib, handle && state ? "ready" : "not usable");
    }

    if (!handle || !state || sceUserServiceGetForegroundUser(&user) < 0)
        return -1;

    int h = handle(user, 0, 0), r = h < 0 ? h : state(h, data);
    uint32_t buttons;

    if (!told)
    {
        told = 1;
        dbg("[pad] reading the controller beside a game: %#x", (unsigned)r);
    }

    if (r < 0)
        return -1;

    memcpy(&buttons, data, 4);

    return (buttons & (PAD_DOWN | PAD_TOUCH)) == (PAD_DOWN | PAD_TOUCH);
}
#else
static int combo_held(void)
{
    return -1;
}
#endif

void *ov_thread(void *arg)
{
    volatile int *quit = arg;
    char id[10], told[10] = "";
    int open = 0, can = 1, was = 0, since = 0;

    while (!*quit)
    {
        if (open && can)
            for (int i = 0; i < 40 && !*quit && can; i++) /* two seconds */
            {
                int now = combo_held();

                can = now >= 0;

                if (now > 0 && !was)
                    lp_show_menu();

                was = now > 0;
                usleep(50000);
            }
        else
            sleep(2);

        open = bl_open_game(id);
        since = open ? since + 1 : 0;

        if (!open)
        {
            can = 1;
            told[0] = 0;
        }

        /* once per game, after its own pop-ups */
        if (since == 12 && strcmp(told, id))
        {
            snprintf(told, sizeof told, "%s", id);
            notify(can ? "Hold the touchpad and press D-pad down for servers and friends" : "Open this for servers and friends while you play");
        }
    }

    return NULL;
}
