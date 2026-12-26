/* PS4 games that play online through fan-run servers, and starting them with what they need.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The games, ids and versions are from XeMoNet's own page and, for the other three, from
 * their makers' or players' guides, read in December 2026. Nothing of theirs is included:
 * the player gets each plugin or account from the people who run it.
 */
#include "online.h"
#include "autoload.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <dirent.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

/* from log.h and notify.h, whose own headers only build for a console */
void dbg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void notify(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static const struct { const char *name, *ids, *versions, *service; } games[] = {
    {"A Way Out", "CUSA08004 CUSA07995", "1.01", "XeMoNet"},
    {"Ace Combat 7", "CUSA07202", "2.20", "XeMoNet"},
    {"Active Soccer 2 DX", "CUSA08196", "1.01", "XeMoNet"},
    {"Assetto Corsa", "CUSA01830", "1.20", "XeMoNet"},
    {"ASTROSMASH", "CUSA50616", "1.04", "XeMoNet"},
    {"Castle Crashers Remastered", "CUSA14409", "1.04", "XeMoNet"},
    {"DayZ", "CUSA05645", "1.03", "XeMoNet"},
    {"DiRT Rally 2.0", "CUSA12819", "1.29", "XeMoNet"},
    {"Expeditions: A MudRunner Game", "CUSA44233", "1.22", "XeMoNet"},
    {"Farming Simulator 15", "CUSA01565", "1.02", "XeMoNet"},
    {"Farming Simulator 22", "CUSA25359", "1.30", "XeMoNet"},
    {"Fortnite", "CUSA07022 EZFN12610", "2.02 or 1.00", "EZFN"},
    {"Ghost of Tsushima: Legends", "CUSA13323", "2.24", "XeMoNet"},
    {"Ghost Recon Wildlands", "CUSA02819", "1.31", "XeMoNet"},
    {"Gran Turismo 7", "CUSA24769", "1.00", "XeMoNet"},
    {"Gran Turismo Sport", "CUSA02168 CUSA03220", "1.00", "XeMoNet"},
    {"Green Hell", "CUSA26347", "1.14", "XeMoNet"},
    {"GTA V", "CUSA00419 CUSA00411", "1.00 to 1.57", "XeMoNet"},
    {"GTA V", "CUSA00419 CUSA00411", "1.52 or 1.53 or 1.57", "Los Santos Online"},
    {"HAJWALA", "CUSA11340", "2.08", "XeMoNet"},
    {"Helldivers", "CUSA02974", "7.04", "XeMoNet"},
    {"Hobo: Tough Life", "CUSA29680", "1.04", "XeMoNet"},
    {"Human: Fall Flat", "CUSA07208", "1.17 or 1.26", "XeMoNet"},
    {"Inertial Drift", "CUSA17431", "1.00", "XeMoNet"},
    {"Injustice 2", "CUSA10688", "1.04", "XeMoNet"},
    {"Injustice: Gods Among Us", "CUSA00079", "1.02", "XeMoNet"},
    {"Insurgency: Sandstorm", "CUSA07668", "1.07", "XeMoNet"},
    {"JoJo's Bizarre Adventure: Eyes of Heaven", "CUSA04909", "1.00", "XeMoNet"},
    {"JUMP FORCE", "CUSA11638", "3.03", "XeMoNet"},
    {"Lethal League Blaze", "CUSA13507", "1.00", "XeMoNet"},
    {"Marooners", "CUSA04627", "1.00", "XeMoNet"},
    {"MARVEL vs. CAPCOM Fighting Collection", "CUSA46747", "1.04", "XeMoNet"},
    {"Minecraft Dungeons", "CUSA18779", "1.29", "XeMoNet"},
    {"Minecraft: PS4 Edition", "CUSA00265", "1.95", "XeMoNet"},
    {"Minecraft: PS4 Edition", "CUSA00265", "1.95", "Nightfall"},
    {"Monopoly Family Fun Pack", "CUSA01317", "1.02", "XeMoNet"},
    {"Monster Hunter: World Iceborne", "CUSA07708", "15.21", "XeMoNet"},
    {"Mortal Kombat 11", "CUSA11518 CUSA11379", "1.30", "XeMoNet"},
    {"Mortal Kombat XL", "CUSA03589", "1.06", "XeMoNet"},
    {"MudRunner", "CUSA09958", "1.00", "XeMoNet"},
    {"MX vs. ATV All Out", "CUSA06877", "1.00", "XeMoNet"},
    {"MY HERO ONE'S JUSTICE 2", "CUSA15929", "1.16", "XeMoNet"},
    {"Nickelodeon All-Star Brawl", "CUSA25399", "1.18", "XeMoNet"},
    {"Project CARS", "CUSA01338", "10.00", "XeMoNet"},
    {"Project CARS 2", "CUSA06569", "7.10", "XeMoNet"},
    {"Project CARS 3", "CUSA20100", "1.12", "XeMoNet"},
    {"Pummel Party", "CUSA18824", "1.02", "XeMoNet"},
    {"Rec Room", "CUSA09539", "3.64", "XeMoNet"},
    {"Red Dead Redemption 2 Online", "CUSA08519 CUSA03041", "1.32", "XeMoNet"},
    {"Resident Evil 5", "CUSA04284", "1.00", "XeMoNet"},
    {"Resident Evil 6", "CUSA03856 CUSA03840", "1.00 or 1.01", "XeMoNet"},
    {"Resident Evil Revelations", "CUSA06212", "1.00", "XeMoNet"},
    {"Resident Evil Revelations 2", "CUSA00924", "1.05", "XeMoNet"},
    {"RIDE 4", "CUSA20488", "1.34", "XeMoNet"},
    {"Riptide GP: Renegade", "CUSA04565", "1.00", "XeMoNet"},
    {"Rise of the Tomb Raider", "CUSA05794", "1.06", "XeMoNet"},
    {"Skater XL", "CUSA18795", "1.15", "XeMoNet"},
    {"SnowRunner", "CUSA17425", "1.64", "XeMoNet"},
    {"SpeedRunners", "CUSA05560", "1.00", "XeMoNet"},
    {"Stick Fight", "CUSA11826", "1.01", "XeMoNet"},
    {"Streets of Rage 4", "CUSA16237", "1.09", "XeMoNet"},
    {"Tekken 7", "CUSA06014", "5.10", "XeMoNet"},
    {"Terraria", "CUSA00740", "1.35", "XeMoNet"},
    {"The Escapists 2", "CUSA06267", "1.11", "XeMoNet"},
    {"The Forest", "CUSA12398", "1.15", "XeMoNet"},
    {"The Last of Us Remastered", "CUSA00556 CUSA00557", "1.11", "XeMoNet"},
    {"The Survivalists", "CUSA16273", "1.06", "XeMoNet"},
    {"Titan Quest", "CUSA08366", "1.10", "XeMoNet"},
    {"Totally Accurate Battle Simulator", "CUSA29952", "1.06", "XeMoNet"},
    {"Totally Reliable Delivery Service", "CUSA18566", "1.09", "XeMoNet"},
    {"Trailblazers", "CUSA10651", "1.00", "XeMoNet"},
    {"Ultimate Chicken Horse", "CUSA08580", "1.00", "XeMoNet"},
    {"Ultra Street Fighter IV", "CUSA01839", "1.00 or 1.07", "XeMoNet"},
    {"Umbrella Corps", "CUSA03109", "1.00", "XeMoNet"},
    {"WRC 10", "CUSA27790", "1.06", "XeMoNet"},
    {"WWE 2K16", "CUSA02693", "1.05", "XeMoNet"},
    {"WWE 2K24", "CUSA43272", "1.24", "XeMoNet"}};

#define COUNT ((int)(sizeof games / sizeof *games))

/* The fan-run networks that load a nexHEN plugin into the game it's for. A game's own
 * plugin goes on only for that game; the other networks' go off, so two never clash. */
static const struct { const char *service, *prx, *find; } nets[] = {
    {"XeMoNet", "XeMo.prx", "xemo"},
    {"Los Santos Online", "LSOPlugin.prx", "lso"},
    {NULL, NULL, NULL},
};

static const char *net_prx(const char *service)
{
    for (int i = 0; nets[i].service; i++)
        if (!strcmp(nets[i].service, service))
            return nets[i].prx;

    return NULL;
}

static const char *net_find(const char *service)
{
    for (int i = 0; nets[i].service; i++)
        if (!strcmp(nets[i].service, service))
            return nets[i].find;

    return NULL;
}

/* the service the game with this id belongs to, or NULL */
static const char *svc_of_id(const char *id)
{
    for (int i = 0; id[0] && i < COUNT; i++)
        if (strstr(games[i].ids, id))
            return games[i].service;

    return NULL;
}

/* is this nexHEN plugin entry (name followed by ") one of our own networks' plugins? */
static int ours_prx(const char *file)
{
    for (int k = 0; nets[k].prx; k++)
    {
        size_t L = strlen(nets[k].prx);

        if (!strncmp(file, nets[k].prx, L) && file[L] == '"')
            return 1;
    }

    return 0;
}

int ol_port = 9030;
const char *const *ol_apps = al_folders;
const char *ol_home = "/data/nexHEN/plugins";
const char *ol_places[] = {"/data", "/mnt/usb0", "/mnt/usb1", "/mnt/usb2", "/mnt/ext0", "/mnt/ext1", NULL};

int (*ol_open_game)(char id[10]);
const char *ol_note = "/data/LANParty/xemonet.txt";
int ol_second = 1000;

/* the last XeMoNet game: 1 starting, 2 playing with it, 3 playing without it, 4 closed, 5 closed early, 6 never opened, 7 stopped by the console for a system call */
static char last_id[10];
static int last_state, last_call, turn;
/* the service the player last set up, so a game on two services (GTA V) is watched as the right one */
static char armed_svc[40], armed_id[10];
int ol_klog = 3232;
const char *ol_crash = "/data/LANParty/xemonet-crash.txt";
const char *ol_hidden = "/data/LANParty/hidden.txt"; /* title IDs or names the player has taken out of the menu */

/* Does "haystack" contain "needle", ignoring case? */
static int ci_has(const char *hay, const char *needle)
{
    size_t nl = strlen(needle);

    if (!nl)
        return 0;

    for (; *hay; hay++)
        if (!strncasecmp(hay, needle, nl))
            return 1;

    return 0;
}

/* The player's own hide list: one title ID or game name per line, '#' starts a comment.
 * A game is hidden if any line matches one of its title IDs or its name. Re-read every
 * time the menu is built, so edits take effect without a restart. */
static int is_hidden(int i)
{
    FILE *f = fopen(ol_hidden, "r");
    char line[128];
    int hide = 0;

    if (!f)
        return 0;

    while (!hide && fgets(line, sizeof line, f))
    {
        char *s = line, *e;

        while (*s == ' ' || *s == '\t')
            s++;

        if ((e = strchr(s, '#')))
            *e = 0;

        for (e = s + strlen(s); e > s && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ' || e[-1] == '\t'); )
            *--e = 0;

        if (*s && (strstr(games[i].ids, s) || ci_has(games[i].name, s)))
            hide = 1;
    }

    fclose(f);

    return hide;
}

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct { char id[10], version[12]; int other; } have[COUNT]; /* other: a region that isn't on the list */
static time_t looked;

/* Is a version, "01.27", one of those in "1.17 or 1.27"? "1.00 to 1.57" is a range,
 * and "1.52 or 1.53 or 1.57" is any number of exact versions. */
static int fits(const char *version, const char *list)
{
    double v = strtod(version, NULL);
    const char *to = strstr(list, " to ");

    if (to)
    {
        double low = strtod(list, NULL), high = strtod(to + 4, NULL);

        return v > low - .001 && v < high + .001;
    }

    for (const char *p = list; p; )
    {
        double w = strtod(p, NULL);
        const char *next = strstr(p, " or ");

        if (v > w - .001 && v < w + .001)
            return 1;

        p = next ? next + 4 : NULL;
    }

    return 0;
}

/* Lower case words with one space around each. Apostrophes go, the curly one (E2 80 99) too. */
static void words(const char *in, char *out, size_t size)
{
    size_t n = 0;

    out[n++] = ' ';

    for (; *in && n + 2 < size; in++)
        if (!strncmp(in, "\xe2\x80\x99", 3))
            in += 2;
        else if (isalnum((unsigned char)*in))
            out[n++] = (char)tolower((unsigned char)*in);
        else if (*in != '\'' && out[n - 1] != ' ')
            out[n++] = ' ';

    if (out[n - 1] != ' ')
        out[n++] = ' ';

    out[n] = 0;
}

/* How well a title fits a game: the length that matched, or 0. "Project CARS" isn't "Project CARS 2". */
int ol_same(const char *title, const char *game)
{
    static const char *const also[][2] = {
        {"GTA V", "Grand Theft Auto V"}, {"Minecraft: PS4 Edition", "Minecraft PlayStation 4 Edition"},
        {"Red Dead Redemption 2 Online", "Red Dead Redemption 2"}, {"Ghost of Tsushima: Legends", "Ghost of Tsushima"},
        {"Monster Hunter: World Iceborne", "Monster Hunter World"}, {"Mortal Kombat XL", "Mortal Kombat X"}};
    char t[128], g[96];

    words(title, t, sizeof t);
    words(game, g, sizeof g);

    for (int pass = 0; pass < 2; pass++)
    {
        const char *at = strstr(t, g);

        if (at)
        {
            const char *next = at + strlen(g);
            size_t k = strcspn(next, " ");

            if (!(k && k < 4 && strspn(next, "ivx") == k) && !(k == 1 && isdigit((unsigned char)*next)))
                return (int)strlen(g);
        }

        for (size_t i = 0; i < sizeof also / sizeof *also; i++)
            if (!strcmp(game, also[i][0]))
                words(also[i][1], g, sizeof g);
    }

    return 0;
}

static void found(int i, const char *id, int other)
{
    char v[16] = "";
    const char *at = v;

    al_version(id, v, sizeof v);

    while (*at == '0' && at[1] != '.')
        at++;

    /* a listed region comes first, then a version that can play */
    if (have[i].id[0] && (other > have[i].other || (other == have[i].other && !fits(v, games[i].versions))))
        return;

    snprintf(have[i].id, sizeof have[i].id, "%s", id);
    snprintf(have[i].version, sizeof have[i].version, "%.11s", at);
    have[i].other = other;
}

static void look(void)
{
    if (looked && time(NULL) - looked < 60)
        return;

    looked = time(NULL);
    memset(have, 0, sizeof have);

    for (int f = 0; ol_apps[f]; f++)
    {
        DIR *d = opendir(ol_apps[f]);
        struct dirent *e;

        while (d && (e = readdir(d)) != NULL)
        {
            char name[128], id[10];
            int listed = 0, best = 0, match[COUNT];

            if ((strncmp(e->d_name, "CUSA", 4) && strncmp(e->d_name, "EZFN", 4)) || strlen(e->d_name) != 9)
                continue; /* PS4 games are CUSA; the standalone EZFN Fortnite package is EZFN##### */

            snprintf(id, sizeof id, "%.9s", e->d_name);

            for (int i = 0; i < COUNT; i++)
                if (strstr(games[i].ids, id))
                {
                    found(i, id, 0);
                    listed = 1;
                }

            if (listed || !al_name(id, name, sizeof name))
                continue;

            for (int i = 0; i < COUNT; i++)
            {
                match[i] = ol_same(name, games[i].name);
                best = match[i] > best ? match[i] : best;
            }

            for (int i = 0; best && i < COUNT; i++)
                if (match[i] == best)
                    found(i, id, 1);
        }

        if (d)
            closedir(d);
    }
}

/* XeMo.prx, whatever case it's written in: the newest one in any of the places, or in a plugins
 * folder one or two levels down, as their own app and nexHEN keep it. */
static void seek(const char *folder, int deeper, char *best, size_t size, time_t *when, const char *find)
{
    DIR *d = opendir(folder);
    struct dirent *e;
    size_t fl = strlen(find);

    while (d && (e = readdir(d)) != NULL)
    {
        char path[300];
        struct stat st;
        size_t n = strlen(e->d_name);

        if (e->d_name[0] == '.' || snprintf(path, sizeof path, "%s/%s", folder, e->d_name) >= (int)sizeof path)
            continue;

        if (n > fl + 3 && !strncasecmp(e->d_name, find, fl) && !strcasecmp(e->d_name + n - 3, "prx"))
        {
            if (!stat(path, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && (!best[0] || st.st_mtime > *when))
            {
                snprintf(best, size, "%s", path);
                *when = st.st_mtime;
            }
        }
        else if (!strcasecmp(e->d_name, "plugins"))
            seek(path, 0, best, size, when, find);
        else if (deeper && n + 10 < sizeof path - strlen(folder))
        {
            snprintf(path, sizeof path, "%s/%s/plugins", folder, e->d_name);
            seek(path, 0, best, size, when, find);
        }
    }

    if (d)
        closedir(d);
}

static int plugin(char *path, size_t size, const char *find)
{
    time_t when = 0;

    path[0] = 0;

    for (int i = 0; ol_places[i]; i++)
        seek(ol_places[i], 1, path, size, &when, find);

    return path[0] != 0;
}

/* Puts it where nexHEN always looks, under its proper name. */
static int bring(const char *from, const char *prx)
{
    char to[160], half[170], b[4096];
    size_t n;

    snprintf(to, sizeof to, "%s/%s", ol_home, prx);

    if (!strcmp(from, to))
        return 0;

    snprintf(half, sizeof half, "%s.part", to);
    mkdir(ol_home, 0777);

    FILE *in = fopen(from, "rb"), *out = in ? fopen(half, "wb") : NULL;
    int good = out != NULL;

    while (good && (n = fread(b, 1, sizeof b, in)) > 0)
        good = fwrite(b, 1, n, out) == n;

    good = good && !ferror(in);

    if (in)
        fclose(in);

    if (out && fclose(out))
        good = 0;

    if (good && !rename(half, to))
        return 0;

    unlink(half);

    return -1;
}

size_t ol_json(char *out, size_t size)
{
    char path[300];
    size_t n;

    pthread_mutex_lock(&lock);
    look();

    const char *last = "";

    for (int i = 0; i < COUNT; i++)
        if (last_id[0] && !strcmp(have[i].id, last_id) && net_prx(games[i].service))
            last = games[i].name;

    int xhere = plugin(path, sizeof path, "xemo");

    n = (size_t)snprintf(out, size, "{\"plugin\":%d,\"plugins\":{\"XeMoNet\":%d},\"last\":\"%s\",\"state\":%d,\"call\":%d,\"games\":[", xhere, xhere, last, last_state, last_call);

    for (int i = 0; i < COUNT && n < size; i++)
        n += (size_t)snprintf(out + n, size - n, "%s{\"i\":%d,\"name\":\"%s\",\"service\":\"%s\",\"ids\":\"%s\",\"version\":\"%s\",\"here\":%d,\"have\":\"%s\",\"fits\":%d,\"other\":%d,\"hidden\":%d}",
                              i ? "," : "", i, games[i].name, games[i].service, games[i].ids, games[i].versions, have[i].id[0] != 0, have[i].version,
                              have[i].id[0] && (!have[i].version[0] || fits(have[i].version, games[i].versions)), have[i].other, is_hidden(i));

    if (n < size)
        n += (size_t)snprintf(out + n, size - n, "]}");

    pthread_mutex_unlock(&lock);

    return n < size ? n : 0;
}

const char *ol_prepare(const char *which, char id[10])
{
    static char wrong[160];
    char why[120], path[300];
    int i = which[0] == 'o' && which[1] >= '0' && which[1] <= '9' ? atoi(which + 1) : -1;

    if (i < 0 || i >= COUNT)
        return "Unknown game";

    pthread_mutex_lock(&lock);
    looked = 0;
    look();
    snprintf(id, 10, "%s", have[i].id);
    pthread_mutex_unlock(&lock);

    if (!id[0])
        return "That game isn't installed";

    const char *service = games[i].service, *prx = net_prx(service);

    if (prx)
    {
        if (!plugin(path, sizeof path, net_find(service)))
        {
            snprintf(wrong, sizeof wrong, "%s wasn't found. See Games, Setup", prx);
            return wrong;
        }

        if (bring(path, prx))
        {
            snprintf(wrong, sizeof wrong, "Couldn't copy %s to /data/nexHEN/plugins", prx);
            return wrong;
        }
    }

    /* The game's own network goes on; every other network's plugin goes off, so two never clash. */
    for (int k = 0; nets[k].service; k++)
    {
        int on = prx && !strcmp(nets[k].service, service);
        int r = al_rule(ol_port, nets[k].prx, id, on, why, sizeof why);

        if (r && on)
        {
            snprintf(wrong, sizeof wrong, "nexHEN couldn't set up %s: %.100s", service, why);
            return wrong;
        }
    }

    if (prx)
    {
        snprintf(armed_svc, sizeof armed_svc, "%s", service);
        snprintf(armed_id, sizeof armed_id, "%s", id);
    }

    return NULL;
}

int ol_xemo(const char *which)
{
    int i = which[0] == 'o' && which[1] >= '0' && which[1] <= '9' ? atoi(which + 1) : -1;

    return i >= 0 && i < COUNT && !strcmp(games[i].service, "XeMoNet");
}

/* true for any game whose network loads a nexHEN plugin (XeMoNet): these need
 * the system-call limit widened and the plugin watched, the same way. */
int ol_plugin(const char *which)
{
    int i = which[0] == 'o' && which[1] >= '0' && which[1] <= '9' ? atoi(which + 1) : -1;

    return i >= 0 && i < COUNT && net_prx(games[i].service) != NULL;
}

/* From nexHEN's list of plugins: 1 loaded in the open game, 0 not, -1 not listed. */
int ol_loaded(const char *list, const char *file)
{
    char find[48];
    const char *at, *end, *yes;

    snprintf(find, sizeof find, "<plugin name=\"%s\"", file);
    at = strstr(list, find);

    if (!at)
        return -1;

    end = strchr(at, '>');
    yes = strstr(at, "loaded=\"true\"");

    return yes && end && yes < end;
}

/* Another plugin that nexHEN loads with just some games, this one among them. 1 and its name. */
int ol_clash(const char *list, const char *id, char *name, size_t size)
{
    for (const char *p = strstr(list, "<plugin name=\""); p; p = strstr(p + 1, "<plugin name=\""))
    {
        const char *end = strchr(p, '>'), *titles = strstr(p, "auto_titles=\""), *file = p + 14;
        const char *here = titles ? strstr(titles, id) : NULL;

        if (!end)
            break;

        if (!here || here > end || here > titles + 13 + strcspn(titles + 13, "\"") || ours_prx(file))
            continue;

        snprintf(name, size, "%.*s", (int)strcspn(file, "\""), file);

        return 1;
    }

    return 0;
}

static void note(const char *id)
{
    FILE *f = id ? fopen(ol_note, "w") : NULL;

    if (!id)
        unlink(ol_note);

    if (f)
    {
        fprintf(f, "%s\n", id);
        fclose(f);
    }
}

struct watched { char id[10]; int wait, turn; char prx[24], svc[16]; };

static int still_mine(const struct watched *w, int state)
{
    pthread_mutex_lock(&lock);

    int mine = w->turn == turn;

    if (mine && state)
        last_state = state;

    pthread_mutex_unlock(&lock);

    return mine;
}

static int is_open(const char *id)
{
    char open[10] = "";

    return ol_open_game && ol_open_game(open) && !strcmp(open, id);
}

static void second(void)
{
    usleep((useconds_t)ol_second * 1000);
}

/* "the process pid=342 directly issued a syscall 24 at 0x145525efe" */
int ol_blocked(const char *line)
{
    static const char words[] = "directly issued a syscall ";
    const char *at = strstr(line, words);

    return at && isdigit((unsigned char)at[sizeof words - 1]) ? atoi(at + sizeof words - 1) : -1;
}

static int klog_open(void)
{
    struct sockaddr_in a;
    int s = socket(AF_INET, SOCK_STREAM, 0);

    memset(&a, 0, sizeof a);
#ifndef __linux__
    a.sin_len = sizeof a;
#endif
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)ol_klog);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (s >= 0 && connect(s, (struct sockaddr *)&a, sizeof a))
    {
        close(s);
        s = -1;
    }

    return s;
}

struct klog { int s, n, kept, call; char line[400]; FILE *f; };

/* Reads what has come in. Only lines about a crash are kept: others may hold something private. */
static void klog_read(struct klog *k, int keep)
{
    static const char *const about[] = {"directly issued a syscall", "exception:", "fault address", "rip:", "signal:", "backtrace", "# Module", "XeMo.prx", NULL};
    char b[2048];
    ssize_t n;

    while (k->s >= 0 && (n = recv(k->s, b, sizeof b, MSG_DONTWAIT)) > 0)
        for (ssize_t i = 0; i < n; i++)
        {
            if (b[i] != '\n' && b[i] != '\r')
            {
                if (k->n + 1 < (int)sizeof k->line)
                    k->line[k->n++] = b[i] >= ' ' && b[i] < 127 ? b[i] : ' ';

                continue;
            }

            k->line[k->n] = 0;
            k->n = 0;

            int call = ol_blocked(k->line), match = 0;

            for (int j = 0; about[j]; j++)
                match |= strstr(k->line, about[j]) != NULL;

            if (!keep || !match || k->kept >= 60)
                continue;

            if (call >= 0 && k->call < 0)
                k->call = call;

            if (!k->f)
                k->f = fopen(ol_crash, "w");

            if (k->f)
                fprintf(k->f, "%s\n", k->line);

            k->kept++;
            dbg("[xemonet] console: %s", k->line);
        }
}

/* From boot: whatever a game crash writes to nexHEN's kernel log is copied into our log,
 * so the reason is kept however fast the game goes. Only crash lines, never anything else. */
void *ol_klog_thread(void *arg)
{
    volatile int *quit = arg;
    /* crash lines only; nothing loose like "fault" that also matches "default" in the shell's own log */
    static const char *const about[] = {"directly issued a syscall", "ILLEGAL_FUNCTION", "exception: 0x",
                                        "# rip", "backtrace:", "/nexHEN/plugins/", "XeMo.prx", "[Plugins] entry",
                                        "page fault", "signal:", NULL};
    char line[400], last[400] = "";
    int s = -1, tries = 0, announced = 0, n = 0, kept = 0;

    while (!*quit)
    {
        if (s < 0)
        {
            s = klog_open();

            if (s >= 0)
            {
                struct timeval tv = {1, 0};

                setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
                dbg("[klog] watching the kernel log for crashes");
                announced = 1;
                n = kept = 0;
            }
            else
            {
                if (++tries == 3 && !announced)
                    dbg("[klog] can't reach the Kernel Log Server on 3232; turn it on in nexHEN to capture crashes");

                sleep(2);
                continue;
            }
        }

        char b[2048];
        ssize_t r = recv(s, b, sizeof b, 0);

        if (r < 0)
        {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
                continue;

            close(s);
            s = -1;
            continue;
        }

        if (r == 0)
        {
            close(s);
            s = -1;
            sleep(1);
            continue;
        }

        for (ssize_t i = 0; i < r; i++)
        {
            if (b[i] != '\n' && b[i] != '\r')
            {
                if (n + 1 < (int)sizeof line)
                    line[n++] = b[i] >= ' ' && b[i] < 127 ? b[i] : ' ';

                continue;
            }

            line[n] = 0;

            int len = n, match = 0;

            n = 0;

            if (!len || kept >= 300)
                continue;

            for (int j = 0; about[j]; j++)
                match |= strstr(line, about[j]) != NULL;

            if (!match || !strcmp(line, last))
                continue;

            snprintf(last, sizeof last, "%s", line);
            dbg("[klog] %s", line);
            kept++;
        }
    }

    if (s >= 0)
        close(s);

    return NULL;
}

static void *watch(void *arg)
{
    struct klog k = {klog_open(), 0, 0, -1, "", NULL};
    struct watched w = *(struct watched *)arg;
    size_t size = 96 * 1024;
    char *list = malloc(size), why[120];
    int open = is_open(w.id), in = -2, gone = 0, state = 6;

    free(arg);

    if (list && !open && w.wait && !al_list(ol_port, list, size) && ol_clash(list, w.id, why, 60))
        notify("%s loads with this game too. If it won't connect, switch that off in nexHEN", why);

    for (int i = 0; i < w.wait && !open && still_mine(&w, 0); i++)
    {
        second();
        klog_read(&k, 0); /* from before, so not about this game */
        open = is_open(w.id);
    }

    for (int t = 1; open && gone < 3; t++)
    {
        second();
        klog_read(&k, 1);
        gone = is_open(w.id) ? 0 : gone + 1; /* three times in a row, as one look can miss it */

        if (in != 1 && list && !gone && t <= 45 && t % 5 == 0)
        {
            const char *tag = "[xemonet]";

            in = al_list(ol_port, list, size) ? -2 : ol_loaded(list, w.prx);

            if (in == 1 || t == 45)
            {
                if (in == 1 || in == 0)
                    dbg("%s %s: %s", tag, w.id, in == 1 ? "loaded" : "not loaded");
                else
                    dbg("%s %s: %s", tag, w.id, in == -1 ? "nexHEN doesn't list the plugin" : "nexHEN didn't answer");

                notify(in == 1 ? "%s is on. Use the game's online menu" : "%s didn't load in this game", w.svc);
                still_mine(&w, in == 1 ? 2 : 3);
            }
        }

        state = t < 45 && in != 1 ? 5 : 4;
    }

    free(list);

    if (k.s >= 0)
        close(k.s);

    if (k.f)
        fclose(k.f);

    if (k.call >= 0)
        state = 7;

    int mine = still_mine(&w, state), other;

    if (mine && k.call >= 0)
    {
        pthread_mutex_lock(&lock);
        last_call = k.call;
        pthread_mutex_unlock(&lock);
    }

    pthread_mutex_lock(&lock);
    other = strcmp(last_id, w.id) != 0;
    pthread_mutex_unlock(&lock);

    /* played again meanwhile: that one's own watch switches it off */
    if (!mine && !other)
        return NULL;

    int r = al_rule(ol_port, w.prx, w.id, 0, why, sizeof why);
    const char *tag = "[xemonet]";

    dbg("%s %s %s; plugin off: %s", tag, w.id, state == 6 ? "never opened" : "closed", r ? why : "yes");

    if (mine && !r)
        note(NULL);

    if (mine && open)
    {
        if (state == 7)
            notify("The PS5 stopped the game: %s's plugin made system call %d, which games can't make here", w.svc, k.call);
        else if (state == 5)
            notify("The game closed before %s loaded", w.svc);
        else
            notify(r ? "Couldn't switch %s off" : "%s is off", w.svc);
    }

    return NULL;
}

void ol_watch(const char *id, int wait)
{
    struct watched *w = malloc(sizeof *w);
    pthread_t t;

    if (!w)
        return;

    const char *svc = armed_id[0] && !strcmp(armed_id, id) ? armed_svc : svc_of_id(id);
    const char *prx = svc ? net_prx(svc) : NULL;

    note(id);
    snprintf(w->id, sizeof w->id, "%s", id);
    snprintf(w->svc, sizeof w->svc, "%s", prx ? svc : "XeMoNet");
    snprintf(w->prx, sizeof w->prx, "%s", prx ? prx : "XeMo.prx");
    w->wait = wait;
    pthread_mutex_lock(&lock);
    w->turn = ++turn;
    snprintf(last_id, sizeof last_id, "%s", id);
    last_state = 1;
    pthread_mutex_unlock(&lock);

    if (pthread_create(&t, NULL, watch, w))
        free(w);
    else
        pthread_detach(t);
}

void ol_resume(void)
{
    char id[16] = "", why[120];
    FILE *f = fopen(ol_note, "r");

    if (!f)
        return;

    if (fgets(id, sizeof id, f))
        id[strcspn(id, "\r\n")] = 0;

    fclose(f);

    if (!(strlen(id) == 9 && !strncmp(id, "CUSA", 4) && strspn(id + 4, "0123456789") == 5))
    {
        note(NULL);
        return;
    }

    if (is_open(id))
    {
        ol_watch(id, 0); /* still being played: watch it as normal, switch off when it closes */
        return;
    }

    /* A rule was left on for a game that isn't running: a crash, a dropped session, or a
     * killed watcher left it stuck, so the game would keep loading the plugin and hang or
     * crash on its own. Switch every network's plugin off for it and clear the note, so it
     * launches clean. This runs on every startup, so opening Lobbyjack always un-sticks it. */
    for (int k = 0; nets[k].service; k++)
        al_rule(ol_port, nets[k].prx, id, 0, why, sizeof why);

    note(NULL);
    dbg("[online] cleared a stuck plugin rule for %s on startup", id);
}

/* The manual "switch off" button in the app. A service that didn't switch itself off after a
 * game (XeMoNet keeping its server connection alive, say) stays loaded with its last game --
 * Lobbyjack recorded that game in the note, so switch the service's plugin off for exactly that
 * game and clear the note. Fast (no sweep over every supported game) and safe: it only touches
 * the one rule that was left on. Does nothing if that service has nothing left on. */
const char *ol_service_off(const char *service)
{
    const char *prx = net_prx(service);
    char why[120], id[16] = "";
    FILE *f;

    if (!prx)
        return "Unknown service";

    f = fopen(ol_note, "r");

    if (f)
    {
        if (fgets(id, sizeof id, f))
            id[strcspn(id, "\r\n")] = 0;

        fclose(f);
    }

    const char *svc = svc_of_id(id);

    if (svc && !strcmp(svc, service))
    {
        al_rule(ol_port, prx, id, 0, why, sizeof why);
        note(NULL);
        dbg("[online] %s switched off by hand (was on for %s)", service, id);
    }
    else
        dbg("[online] %s switched off by hand (nothing was left on)", service);

    return NULL;
}
