/* Starts a game for the Lobbyjack program, which can't start one itself.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The program closes after asking. Waiting for that, and the launch calls, follow
 * PS5 RetroArch's forwarder/launch.c, Copyright (C) 2026 Mihawk (GPL-3.0-or-later).
 */
#include "betterlan.h"
#include "autoload.h"
#include "identity.h"
#include "launch.h"
#include "log.h"
#include "notify.h"
#include "process.h"
#include "psxnet.h"
#include "online.h"
#include "allow.h"
#include "skip.h"

#ifdef __PROSPERO__
#include <dirent.h>

struct launch { uint32_t size; int user; uint32_t option; uint64_t report, check; };

int sceSystemServiceLaunchApp(const char *title, const char *argv[], struct launch *p);
int sceLncUtilLaunchApp(const char *title, const char *argv[], struct launch *p);

static char waiting[10];

static int looked_at; /* PS4 games seen, for the message when none fits */

static int installed_in(const char *folder, const char *word, char id[10], int tell)
{
    DIR *d = opendir(folder);
    struct dirent *e;
    int found = 0;

    if (tell)
        dbg("[launch] looking in %s%s", folder, d ? "" : ", which can't be opened");

    while (d && !found && (e = readdir(d)) != NULL)
    {
        char name[64];

        if (strncmp(e->d_name, "CUSA", 4) || strlen(e->d_name) != 9)
            continue;

        int named = al_name(e->d_name, name, sizeof name) || bl_app_title(e->d_name, name, sizeof name);

        looked_at += tell;

        if (tell)
            dbg("[launch]   %s: %s", e->d_name, named ? name : "no name found");

        if (!named)
            continue;

        const char *plugin = al_plugin(name);

        found = plugin && plugin[0] == 'C' && strcasestr(name, word);

        if (found)
            snprintf(id, 10, "%s", e->d_name);
    }

    if (d)
        closedir(d);

    return found;
}

static int installed(const char *word, char id[10])
{
    looked_at = 0;

    for (int tell = 0; tell < 2; tell++) /* once quietly, then again for the log */
        for (int i = 0; al_folders[i]; i++)
            if (installed_in(al_folders[i], word, id, tell))
                return 1;

    return 0;
}

static int with_psxnet;

static void *launch_thread(void *unused)
{
    const char *none[] = {NULL};
    char open[10];
    int user = -1;

    (void)unused;

    for (int i = 0; i < 60 && bl_app_open(); i++)
        usleep(250000);

    if (with_psxnet && px_ready(25))
        notify("PSXNet didn't start, so GTA VI wasn't opened");
    else if (!bl_open_game(open))
    {
        sceUserServiceInitialize(NULL);
        sceUserServiceGetForegroundUser(&user);

        struct launch p = {sizeof p, user, 0, 0, 0};
        int rc = sceLncUtilLaunchApp(waiting, none, &p), again = 0;

        if (rc < 0)
            again = sceSystemServiceLaunchApp(waiting, none, &p);

        dbg("[launch] %s: %#x %#x", waiting, (unsigned)rc, (unsigned)again);

        if (rc < 0 && again < 0)
            notify("Couldn't start the game. Start it from the home screen");
    }

    waiting[0] = 0;

    return NULL;
}

/* The display name to look for, per CoD-x game id. Matching is by the game's real
 * title, so any region of the disc or download is found, not a fixed content id. */
static const char *cod_name(const char *game)
{
    if (!strcmp(game, "iw6"))
        return "Ghosts";

    if (!strcmp(game, "s1"))
        return "Advanced Warfare";

    if (!strcmp(game, "h1"))
        return "Modern Warfare Remastered";

    if (!strcmp(game, "t7"))
        return "Black Ops III";

    return NULL;
}

const char *lp_launch(const char *game)
{
    char id[10] = "", open[10];
    pthread_t t;

    if (waiting[0])
        return "A game is already starting";

    if (bl_open_game(open))
        return "Close the game that's open first";

    if (game[0] == 'o' && game[1])
    {
        const char *no = ol_prepare(game, id);

        if (no)
            return no;
    }
    else if (!strcmp(game, "q3"))
        strcpy(id, "PPSA99319");
    else if (!strcmp(game, "nx"))
        strcpy(id, "PPSA99360");
    else if (!strcmp(game, "gta6"))
        strcpy(id, "PPSA38500");
    else if (!strcmp(game, "ra"))
        strcpy(id, "PPSA99169");
    else if (!strcmp(game, "dc"))
        strcpy(id, "PPSA99247");
    else if (!strcmp(game, "ps3"))
        strcpy(id, "PPSA99303");
    else if (!strcmp(game, "x360"))
        strcpy(id, "PPSA50011");
    else
    {
        const char *find = cod_name(game);

        if (!find || !installed(find, id))
            {
            static char wrong[120];

            snprintf(wrong, sizeof wrong, "Couldn't find it among %d PS4 games. Start it from the home screen", looked_at);
            return wrong;
        }
    }

    const char *word = cod_name(game);
    const char *wrong = word ? al_prepare(word) : NULL;

    with_psxnet = !strcmp(game, "gta6");

    if (with_psxnet && !px_running())
        wrong = px_start();

    if (wrong)
        return wrong;

    if (ol_plugin(game))
        aw_start(id);

    strcpy(waiting, id);

    if (pthread_create(&t, NULL, launch_thread, NULL))
    {
        waiting[0] = 0;
        return "Couldn't start the game";
    }

    pthread_detach(t);

    if (word)
        sk_start(id);

    if (ol_plugin(game))
        ol_watch(id, 90);

    return NULL;
}
#else
/* PS4: games can't be started from here, so PSXNet, which is PS5 only, never is either */
const char *lp_launch(const char *game)
{
    char id[10];
    const char *no = game[0] == 'o' && game[1] ? ol_prepare(game, id) : NULL;

    if (no)
        return no;

    if (ol_plugin(game))
        ol_watch(id, 900); /* the player starts it, so give them time */

    return "Ready. Now start the game from the home screen";
}
#endif
