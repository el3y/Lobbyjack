/* Which PS4 and PS5 games have a LAN mode, and which of them are on this console.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * "Tested" means Team XLink's wiki lists the game as working over XLink Kai, which carries
 * LAN games over the internet as Lobbyjack does. The rest come from lists that only say a
 * game has LAN (PSXHAX's thread on XLink Kai, co-op.gg). Read in December 2026.
 * "Own servers" (tested 2) is from consolefacts' list of unofficial servers for jailbroken consoles.
 */
#include "lanlist.h"
#include "autoload.h"

#include <ctype.h>
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static const struct { const char *group, *name, *words, *without, *players, *system, *version, *note; int tested; } games[] = {
    {"Call of Duty", "Ghosts", "call of duty|ghosts", "", "", "PS4", "1.21", "The version CoD-x needs too, so the public servers work as well.", 1},
    {"Call of Duty", "Advanced Warfare", "call of duty|advanced warfare", "", "", "PS4", "1.24", "The version CoD-x needs too, so the public servers work as well.", 1},
    {"Call of Duty", "Black Ops III", "call of duty|black ops iii", "", "2 on each console", "PS4", "", "Some people could only see the other console's game after switching to a different PS5 user.", 1},
    {"Call of Duty", "Infinite Warfare", "call of duty|infinite warfare", "", "12 versus, 4 in co-op, 2 on each console", "PS4", "", "", 1},
    {"Call of Duty", "WWII", "call of duty|wwii", "", "4, with 2 on each console", "PS4", "", "", 1},
    {"Call of Duty", "Modern Warfare Remastered", "modern warfare remastered", "campaign", "", "PS4", "1.15", "The version CoD-x needs too, so the public servers work as well.", 1},
    {"Call of Duty", "Modern Warfare (2019)", "call of duty|modern warfare", "remastered|ii|iii|2|3|advanced|infinite", "", "PS4", "", "", 1},
    {"Call of Duty", "Black Ops Cold War", "black ops cold war", "", "", "PS4", "", "", 1},
    {"Co-op", "Borderlands 2", "borderlands 2", "", "4", "PS4", "", "Part of The Handsome Collection.", 1},
    {"Co-op", "Borderlands: The Pre-Sequel", "borderlands|pre sequel", "", "4", "PS4", "", "Part of The Handsome Collection.", 1},
    {"Co-op", "Tiny Tina's Assault on Dragon Keep", "assault on dragon keep", "", "4, all on one console or across several", "PS4", "", "", 1},
    {"Co-op", "Diablo III: Eternal Collection", "diablo iii", "", "", "PS4", "", "", 1},
    {"Co-op", "Dying Light", "dying light", "2|beast", "", "PS4", "", "", 1},
    {"Co-op", "Dead Island: Definitive Edition", "dead island", "riptide|2", "", "PS4", "", "Some people could only see the other console's game after switching to a different PS5 user.", 1},
    {"Co-op", "Dead Island: Riptide", "dead island riptide", "", "", "PS4", "", "", 1},
    {"Co-op", "Don't Starve Together", "starve together", "", "2", "PS4", "", "", 1},
    {"Co-op", "Saints Row IV: Re-Elected", "saints row iv", "", "", "PS4", "", "", 1},
    {"Co-op", "Saints Row: Gat out of Hell", "gat out of hell", "", "", "PS4", "", "", 1},
    {"Co-op", "Spelunky", "spelunky", "2", "", "PS4", "", "", 1},
    {"Racing", "Gran Turismo Sport", "gran turismo sport", "", "25, one on each console", "PS4", "", "", 1},
    {"Racing", "F1 2017", "f1 2017", "", "", "PS4", "", "", 1},
    {"Racing", "F1 2018", "f1 2018", "", "", "PS4", "", "", 1},
    {"Racing", "F1 2019", "f1 2019", "", "", "PS4", "", "", 1},
    {"Racing", "F1 2020", "f1 2020", "", "", "PS4", "", "", 1},
    {"Racing", "F1 2021", "f1 2021", "", "", "PS4 and PS5", "", "", 1},
    {"Racing", "F1 22", "f1 22", "", "", "PS4 and PS5", "", "", 1},
    {"Racing", "F1 23", "f1 23", "", "", "PS4 and PS5", "", "", 1},
    {"Versus and flying", "Quake II", "quake ii", "iii", "16", "PS4", "", "", 1},
    {"Versus and flying", "Air Conflicts: Pacific Carriers", "air conflicts|pacific", "", "8", "PS4", "", "", 1},
    {"Versus and flying", "Air Conflicts: Secret Wars", "air conflicts|secret", "", "8", "PS4", "", "", 1},
    {"Versus and flying", "Air Conflicts: Vietnam", "air conflicts|vietnam", "", "", "PS4", "", "", 1},
    {"Own servers", "Friday the 13th: The Game", "friday the 13th", "", "", "PS4", "", "Set it up through its Discord, code hAUKFVTeG", 2},
    {"Own servers", "LittleBigPlanet 3 (Bonzai)", "littlebigplanet 3", "", "", "PS4", "", "Bonzai. Still being made. It has its own Discord.", 2},
    {"Not tested", "Call of Duty: Black Ops 4", "call of duty|black ops 4", "", "", "PS4", "1.24", "One player couldn't get hosting a LAN game to work.", 0},
    {"Not tested", "7 Days to Die", "7 days to die", "", "", "PS4", "", "", 0},
    {"Not tested", "Age of Empires II: Definitive Edition", "age of empires ii", "", "", "PS5", "", "", 0},
    {"Not tested", "Baldur's Gate: Enhanced Editions", "baldur s gate|enhanced", "", "", "PS4", "", "", 0},
    {"Not tested", "Blightbound", "blightbound", "", "", "PS4", "", "", 0},
    {"Not tested", "Blue Estate", "blue estate", "", "", "PS4", "", "", 0},
    {"Not tested", "Child of Light", "child of light", "", "", "PS4", "", "", 0},
    {"Not tested", "Civilization VII", "civilization vii", "", "", "PS4 and PS5", "", "", 0},
    {"Not tested", "Defense Grid 2", "defense grid 2", "", "", "PS4", "", "", 0},
    {"Not tested", "Dick Wilde 2", "dick wilde 2", "", "", "PS4", "", "", 0},
    {"Not tested", "Divinity: Original Sin II", "divinity original sin ii", "", "", "PS4", "", "", 0},
    {"Not tested", "Earth Defense Force: World Brothers 2", "world brothers 2", "", "", "PS4 and PS5", "", "", 0},
    {"Not tested", "Farming Simulator 15", "farming simulator 15", "", "", "PS4", "", "", 0},
    {"Not tested", "Guns, Gore and Cannoli 2", "cannoli 2", "", "", "PS4", "", "", 0},
    {"Not tested", "Heretic + Hexen", "heretic", "", "", "PS4 and PS5", "", "", 0},
    {"Not tested", "Hypercharge: Unboxed", "hypercharge", "", "", "PS4 and PS5", "", "", 0},
    {"Not tested", "Icewind Dale: Enhanced Edition", "icewind dale", "", "", "PS4", "", "", 0},
    {"Not tested", "Insurgency: Sandstorm", "insurgency", "", "", "PS4 and PS5", "", "", 0},
    {"Not tested", "LittleBigPlanet 3", "littlebigplanet 3", "", "", "PS4", "", "", 0},
    {"Not tested", "Magicka 2", "magicka 2", "", "", "PS4", "", "", 0},
    {"Not tested", "Minecraft", "minecraft", "", "", "PS4", "", "", 0},
    {"Not tested", "Neverwinter Nights: Enhanced Edition", "neverwinter nights", "", "", "PS4", "", "", 0},
    {"Not tested", "Re:Legend", "re legend", "", "", "PS4 and PS5", "", "", 0},
    {"Not tested", "Ready or Not", "ready or not", "", "", "PS5", "", "", 0},
    {"Not tested", "Resident Evil: Revelations 2", "revelations 2", "", "", "PS4", "", "", 0},
    {"Not tested", "Rocket League", "rocket league", "", "", "PS4", "", "", 0},
    {"Not tested", "Rocketbirds 2: Evolution", "rocketbirds 2", "", "", "PS4", "", "", 0},
    {"Not tested", "Saints Row: The Third Remastered", "saints row|third", "", "", "PS4", "", "", 0},
    {"Not tested", "Samurai Warriors 4", "samurai warriors 4", "", "", "PS4", "", "", 0},
    {"Not tested", "Space Engineers", "space engineers", "", "", "PS4 and PS5", "", "", 0},
    {"Not tested", "Stardew Valley", "stardew valley", "", "", "PS4", "", "", 0},
    {"Not tested", "Sword Art Online: Lost Song", "lost song", "", "", "PS4", "", "", 0},
    {"Not tested", "Terraria", "terraria", "", "", "PS4", "", "", 0},
    {"Not tested", "Tiny Tina's Wonderlands", "tiny tina s wonderlands", "", "", "PS4 and PS5", "", "", 0},
    {"Not tested", "Tooth and Tail", "tooth and tail", "", "", "PS4", "", "", 0},
    {"Not tested", "Toukiden: The Age of Demons", "toukiden", "", "", "PS4", "", "", 0},
    {"Not tested", "Unturned", "unturned", "", "", "PS4", "", "", 0},
    {"Not tested", "V Rising", "v rising", "", "", "PS5", "", "", 0}};

#define COUNT (sizeof games / sizeof *games)

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char have[COUNT][12]; /* the version installed, "?" when it's there but says none */
static time_t looked;

/* lower case words with one space around each */
static void plain(const char *in, char *out, size_t size)
{
    size_t n = 1;

    out[0] = ' ';

    for (; *in && n + 2 < size; in++)
        if (isalnum((unsigned char)*in))
            out[n++] = (char)tolower((unsigned char)*in);
        else if (out[n - 1] != ' ')
            out[n++] = ' ';

    if (out[n - 1] != ' ')
        out[n++] = ' ';

    out[n] = 0;
}

/* list: phrases split by |. Counts those that are in words; all is how many there are. */
static int has(const char *words, const char *list, int *all)
{
    int found = 0;

    for (*all = 0; *list; (*all)++)
    {
        char one[48];
        size_t n = strcspn(list, "|");

        snprintf(one, sizeof one, " %.*s ", (int)n, list);
        found += strstr(words, one) != NULL;
        list += n + (list[n] == '|');
    }

    return found;
}

void ll_found(const char *name, const char *version)
{
    char words[96];
    int all;

    plain(name, words, sizeof words);

    for (size_t i = 0; i < COUNT; i++)
        if (has(words, games[i].words, &all) == all && !has(words, games[i].without, &all))
        {
            while (*version == '0' && version[1] != '.')
                version++;

            snprintf(have[i], sizeof have[i], "%.11s", *version ? version : "?");
        }
}

static void look(void)
{
    for (int i = 0; al_folders[i]; i++)
    {
        DIR *d = opendir(al_folders[i]);
        struct dirent *e;

        while (d && (e = readdir(d)) != NULL)
        {
            char name[64], version[16];

            if ((strncmp(e->d_name, "CUSA", 4) && strncmp(e->d_name, "PPSA", 4)) || strlen(e->d_name) != 9)
                continue;

            if (al_name(e->d_name, name, sizeof name))
            {
                al_version(e->d_name, version, sizeof version);
                ll_found(name, version);
            }
        }

        if (d)
            closedir(d);
    }
}

size_t ll_json(char *out, size_t size)
{
    size_t n;

    pthread_mutex_lock(&lock);

    if (!looked || time(NULL) - looked > 60)
    {
        look();
        looked = time(NULL);
    }

    n = (size_t)snprintf(out, size, "{\"games\":[");

    for (size_t i = 0; i < COUNT && n < size; i++)
        n += (size_t)snprintf(out + n, size - n, "%s{\"group\":\"%s\",\"name\":\"%s\",\"players\":\"%s\",\"system\":\"%s\",\"version\":\"%s\",\"note\":\"%s\",\"tested\":%d,\"have\":\"%s\"}",
                              i ? "," : "", games[i].group, games[i].name, games[i].players, games[i].system, games[i].version, games[i].note, games[i].tested, have[i]);

    if (n < size)
        n += (size_t)snprintf(out + n, size - n, "]}");

    pthread_mutex_unlock(&lock);

    return n < size ? n : 0;
}
