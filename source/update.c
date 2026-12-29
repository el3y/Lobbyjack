/* update.c -- level 1 auto-update: "check and notify".
 * On boot the app asks GitHub what the latest released Lobbyjack version is and,
 * if that is newer than this build, shows a single notification. It never
 * downloads or installs anything: the player updates from GitHub by hand.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */

#include "launch.h"

#ifdef __PROSPERO__

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>

#include "rooms.h"  /* lp_fetch */
#include "notify.h"
#include "log.h"
#include "web.h"

/* Pull the first "a.b.c" out of a string into three numbers, skipping a leading
 * 'v' or other non-digit. Missing parts read as 0, and anything after (like a
 * "-rc2" suffix on our own LP_RELEASE) is ignored. */
static void three(const char *s, int v[3])
{
    v[0] = v[1] = v[2] = 0;

    while (*s && (*s < '0' || *s > '9'))
        s++;

    sscanf(s, "%d.%d.%d", &v[0], &v[1], &v[2]);
}

static int is_newer(const int a[3], const int b[3]) /* a strictly newer than b? */
{
    for (int i = 0; i < 3; i++)
        if (a[i] != b[i])
            return a[i] > b[i];

    return 0;
}

static void *run(void *arg)
{
    char body[128] = "", latest[32] = "";
    int there[3], here[3];

    (void)arg;

    /* Let the network settle after boot before reaching out, and never block the
     * program starting -- this runs on its own detached thread. */
    sleep(8);

    if (lp_fetch(LP_UPDATE_URL, NULL, body, sizeof body) <= 0)
        return NULL; /* offline, repo private, or no VERSION file yet -- stay quiet */

    if (sscanf(body, "%31s", latest) != 1 || !latest[0])
        return NULL;

    three(latest, there);
    three(LP_RELEASE, here);
    snprintf(up_latest, sizeof up_latest, "%d.%d.%d", there[0], there[1], there[2]); /* for the Settings screen */

    if (is_newer(there, here))
    {
        notify("Lobbyjack %s is available on GitHub", latest);
        dbg("[update] newer version %s available (running %s)", latest, LP_RELEASE);
    }
    else
    {
        dbg("[update] up to date (latest %s, running %s)", latest, LP_RELEASE);
    }

    return NULL;
}

void up_check(void)
{
    pthread_t t;

    if (!pthread_create(&t, NULL, run, NULL))
        pthread_detach(t);
}

#else
void up_check(void) { } /* host/sim build: nothing to check */
#endif
