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
#include <sys/stat.h>

struct launch { uint32_t size; int user; uint32_t option; uint64_t report, check; };

int sceSystemServiceLaunchApp(const char *title, const char *argv[], struct launch *p);
int sceLncUtilLaunchApp(const char *title, const char *argv[], struct launch *p);

static char waiting[10];

#define MAX_COPIES 6
static char copies[MAX_COPIES][10]; /* every installed copy of the game to try, in turn */
static int ncopies;
static int do_skip; /* a CoD game, so jump it to Multiplayer once it's up */

static int looked_at; /* PS4 games seen, for the message when none fits */

static void installed_in(const char *folder, const char *word, char ids[][10], int *n, int tell)
{
    DIR *d = opendir(folder);
    struct dirent *e;

    if (tell)
        dbg("[launch] looking in %s%s", folder, d ? "" : ", which can't be opened");

    while (d && *n < MAX_COPIES && (e = readdir(d)) != NULL)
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

        if (!plugin || plugin[0] != 'C' || !strcasestr(name, word))
            continue;

        int seen = 0;

        for (int j = 0; j < *n; j++)
            seen |= !strcmp(ids[j], e->d_name);

        if (!seen)
            snprintf(ids[(*n)++], 10, "%s", e->d_name);
    }

    if (d)
        closedir(d);
}

/* 1 when the game itself is on a drive. A game that was deleted, or one another region's
 * disc once showed, can leave its details behind with nothing to start. */
static int on_drive(const char *id)
{
    static const char *const drives[] = {"/user/app", "/mnt/ext0/user/app", "/mnt/ext1/user/app", NULL};

    for (int i = 0; drives[i]; i++)
    {
        char path[64];
        struct stat st;

        snprintf(path, sizeof path, "%s/%s", drives[i], id);

        if (!stat(path, &st) && S_ISDIR(st.st_mode))
            return 1;
    }

    return 0;
}

/* Collect every copy of the game the console knows of. Returns how many; the caller tries
 * each in turn, since one may be only leftover details that won't start while another is
 * the real, working install. Copies that are really on a drive go first, so the PS5 isn't
 * asked to start a missing one (it puts up "Can't find what you're looking for"). */
static int installed(const char *word, char ids[][10])
{
    int n = 0;

    looked_at = 0;

    for (int tell = 0; tell < 2; tell++) /* once quietly, then again for the log */
    {
        n = 0;

        for (int i = 0; al_folders[i] && n < MAX_COPIES; i++)
            installed_in(al_folders[i], word, ids, &n, tell);
    }

    for (int i = 0, front = 0; i < n && n > 1; i++)
        if (on_drive(ids[i]))
        {
            char found[10];

            /* move it up behind the others already known to be there, keeping their order */
            memcpy(found, ids[i], sizeof found);
            memmove(ids[front + 1], ids[front], (size_t)(i - front) * sizeof found);
            memcpy(ids[front++], found, sizeof found);
        }

    if (n > 1)
        dbg("[launch] %d copies of %s; trying %s first", n, word, ids[0]);

    return n;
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
        int ok = 0;

        for (int c = 0; c < ncopies && !ok; c++)
        {
            int rc = sceLncUtilLaunchApp(copies[c], none, &p), again = 0;

            if (rc < 0)
                again = sceSystemServiceLaunchApp(copies[c], none, &p);

            dbg("[launch] %s: %#x %#x", copies[c], (unsigned)rc, (unsigned)again);

            if (rc >= 0 || again >= 0)
            {
                ok = 1;
                strcpy(waiting, copies[c]); /* the copy that actually booted */

                if (do_skip)
                    sk_start(copies[c]);
            }
            else if (c + 1 < ncopies)
                dbg("[launch] that copy wouldn't start; trying another");
        }

        if (!ok)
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

    ncopies = 0;

    if (game[0] == 'o' && game[1])
    {
        const char *no = ol_prepare(game, id);

        if (no)
            return no;
    }
    else if (!strcmp(game, "q3"))
        strcpy(id, "PPSA99319");
    else if (!strcmp(game, "wop"))
        strcpy(id, "PPSA99517");
    else if (!strcmp(game, "hl") || !strcmp(game, "cs"))
        strcpy(id, "PPSA19111");
    else if (!strcmp(game, "oa"))
        strcpy(id, "QUAK03002");
    else if (!strcmp(game, "ta"))
        strcpy(id, "QUAK03001");
    else if (!strcmp(game, "q3c"))
        strcpy(id, "QUAK03003");
    else if (!strcmp(game, "ef"))
        strcpy(id, "QUAK03004");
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

        if (!find || !(ncopies = installed(find, copies)))
            {
            static char wrong[120];

            snprintf(wrong, sizeof wrong, "Couldn't find it among %d PS4 games. Start it from the home screen", looked_at);
            return wrong;
        }

        strcpy(id, copies[0]);
    }

    if (!ncopies) /* a single-id game (online, Quake, RetroArch and the rest) */
    {
        strcpy(copies[0], id);
        ncopies = 1;
    }

    const char *word = cod_name(game);
    const char *wrong = word ? al_prepare(word) : NULL;

    do_skip = word != NULL; /* only CoD games get the jump-to-Multiplayer skip */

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
