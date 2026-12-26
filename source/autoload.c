/* Has nexHEN load the right plugin with each Call of Duty.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * nexHEN already starts plugins with a chosen game, and a plugin ends with the
 * game it is in. This only fills in that list, over nexHEN's own local port, for
 * the games that are installed. Each pair is set once and written down, so a
 * plugin switched off later in the toolbox stays off.
 */
#include "autoload.h"
#include "launch.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <unistd.h>

#define SET_PLUGIN 5

const char *const al_folders[] = {"/system_data/priv/appmeta", "/system_data/priv/appmeta/external", "/user/appmeta",
                                  "/user/appmeta/external", "/user/app", NULL};

const char *al_plugin(const char *game)
{
    char words[96];
    size_t n = 1;

    /* lower case, one space between words, nothing but letters and digits */
    words[0] = ' ';

    for (const char *c = game; *c && n + 2 < sizeof words; c++)
        if (isalnum((unsigned char)*c))
            words[n++] = (char)tolower((unsigned char)*c);
        else if (words[n - 1] != ' ')
            words[n++] = ' ';

    if (words[n - 1] != ' ')
        words[n++] = ' ';

    words[n] = 0;

    if (!strstr(words, " call of duty"))
        return NULL;

    if (strstr(words, " ghosts ") || strstr(words, " advanced warfare ") || strstr(words, " modern warfare remastered ") ||
        strstr(words, " black ops iii "))
        return "CoD-x.sprx";

    const char *ops = strstr(words, " black ops ");

    if (!ops)
        return NULL;

    /* DeadOps covers the first two only; III is CoD-x (handled above), 4, Cold War, 6 and later are other games */
    ops += 11;

    return !*ops || !strncmp(ops, "ii ", 3) || !strncmp(ops, "2 ", 2) ? "DeadOps.sprx" : NULL;
}

static size_t text_arg(uint8_t *b, const char *s)
{
    uint32_t n = (uint32_t)strlen(s), be = htonl(n);

    b[0] = 3;
    memcpy(b + 1, &be, 4);
    memcpy(b + 5, s, n);

    return 5 + n;
}

int al_ask(int port, const char *plugin, const char *title, char *why, size_t size)
{
    return al_rule(port, plugin, title, 1, why, size);
}

static int ask_nexhen(int port, const uint8_t *b, size_t n, char *r, size_t size)
{
    size_t got = 0;
    uint32_t word;
    struct sockaddr_in a;
    struct timeval tv = {15, 0};
    int s = socket(AF_INET, SOCK_STREAM, 0);

    if (s < 0)
        return -1;

    memset(&a, 0, sizeof a);
#ifndef __linux__
    a.sin_len = sizeof a;
#endif
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);

    if (!connect(s, (struct sockaddr *)&a, sizeof a) && send(s, b, n, MSG_NOSIGNAL) == (ssize_t)n)
        while (got + 1 < size)
        {
            ssize_t k = recv(s, r + got, size - 1 - got, 0);

            if (k <= 0)
                break;

            got += (size_t)k;
        }

    close(s);

    if (got < 4)
        return -1;

    memcpy(&word, r, 4);
    memmove(r, r + 4, got - 4);
    r[got - 4] = 0;

    return word != 0;
}

int al_rule(int port, const char *plugin, const char *title, int on, char *why, size_t size)
{
    uint8_t b[256];
    char r[256];
    uint32_t word = htonl(SET_PLUGIN);
    size_t n = 4;

    snprintf(why, size, "nexHEN didn't answer");

    if (strlen(plugin) > 64 || strlen(title) > 16)
        return -1;

    memcpy(b, &word, 4);
    b[n++] = 0; /* a number: -1, any open game */
    memset(b + n, 0xff, 4);
    n += 4;
    n += text_arg(b + n, plugin);
    b[n++] = 2; /* yes or no */
    b[n++] = on != 0;
    n += text_arg(b + n, title);

    int answer = ask_nexhen(port, b, n, r, sizeof r);

    if (answer == 1)
        snprintf(why, size, "%s", r);

    return answer;
}

int al_list(int port, char *out, size_t size)
{
    static const uint8_t plugins[] = {0, 0, 0, 6, 0, 0, 0, 0, 1};

    return ask_nexhen(port, plugins, sizeof plugins, out, size);
}

#ifndef __linux__
#include "betterlan.h"
#include "identity.h"
#include "log.h"
#include "notify.h"
#include "process.h"

#include <dirent.h>

#define NEXHEN_PORT 9030
#define DONE_FILE LP_DIR "/autoload.txt"

int al_name(const char *id, char *name, size_t size)
{
    static const struct { const char *id, *name; } known[] = {
        {"CUSA00018", "Call of Duty: Ghosts"}, {"CUSA00025", "Call of Duty: Ghosts"}, {"CUSA00028", "Call of Duty: Ghosts"},
        {"CUSA00803", "Call of Duty: Advanced Warfare"}, {"CUSA00851", "Call of Duty: Advanced Warfare"},
        {"CUSA00852", "Call of Duty: Advanced Warfare"}, {"CUSA00853", "Call of Duty: Advanced Warfare"},
        {"CUSA00961", "Call of Duty: Advanced Warfare"}, {"CUSA00962", "Call of Duty: Advanced Warfare"}};

    for (size_t i = 0; i < sizeof known / sizeof *known; i++)
        if (!strcmp(id, known[i].id))
        {
            snprintf(name, size, "%s", known[i].name);
            return 1;
        }

    return bl_game_name(id, name, size);
}

void al_version(const char *id, char *version, size_t size)
{
    bl_game_version(id, version, size);
}

/* The program comes with CoD-x and DeadOps. Where there's no copy yet, ours goes where nexHEN looks;
 * one that's already there is never touched. */
static void copy_ours(const char *folder, const char *to_folder, const char *plugin);

static void supply(const char *plugin)
{
    static const char *const there[] = {"/data/nexHEN/plugins", "/data/plugins", "/data/GoldHEN/plugins"};
    char path[128];

    for (size_t i = 0; i < sizeof there / sizeof *there; i++)
    {
        snprintf(path, sizeof path, "%s/%s", there[i], plugin);

        if (!access(path, F_OK))
            return;
    }

    mkdir("/data/nexHEN", 0777);
    copy_ours("assets/plugins", there[0], plugin);
}

/* From the program's own folder, wherever that is. */
static void copy_ours(const char *folder, const char *to_folder, const char *plugin)
{
    static const char *const from[] = {"/data/homebrew", "/mnt/ext0/homebrew", "/mnt/ext1/homebrew", "/mnt/usb0/homebrew", "/mnt/usb1/homebrew", "/data"};
    char path[128], to[128], half[140];
    FILE *in = NULL, *out;

    for (size_t i = 0; i < sizeof from / sizeof *from && !in; i++)
    {
        snprintf(path, sizeof path, "%s/" LP_APP_ID "/%s/%s", from[i], folder, plugin);
        in = fopen(path, "rb");
    }

    if (!in)
        return;

    mkdir(to_folder, 0777);
    snprintf(to, sizeof to, "%s/%s", to_folder, plugin);
    snprintf(half, sizeof half, "%s.part", to);
    out = fopen(half, "wb");

    int good = out != NULL;
    char b[4096];
    size_t n;

    while (good && (n = fread(b, 1, sizeof b, in)) > 0)
        good = fwrite(b, 1, n, out) == n;

    good = good && !ferror(in);
    fclose(in);

    if (out && fclose(out))
        good = 0;

    if (!good || rename(half, to))
        unlink(half);

    dbg("[autoload] %s from the program: %s", plugin, good ? "copied" : "couldn't be copied");
}

static int has_word(const char *name, const char *word)
{
    for (size_t n = strlen(word); *name; name++)
        if (!strncasecmp(name, word, n))
            return 1;

    return 0;
}

static int done_before(const char *line)
{
    char b[96];
    FILE *f = fopen(DONE_FILE, "r");
    int found = 0;

    while (f && !found && fgets(b, sizeof b, f))
    {
        b[strcspn(b, "\r\n")] = 0;
        found = !strcmp(b, line);
    }

    if (f)
        fclose(f);

    return found;
}

/* word: only games with this in their name, whatever was done before. Returns how many are ready. */
static int look_in(const char *folder, const char *word, char *wrong, size_t size, char seen[][10], int *nseen)
{
    int ready = 0;
    DIR *d = opendir(folder);
    struct dirent *e;

    while (d && (e = readdir(d)) != NULL)
    {
        char name[64], open[10], line[96], why[160];

        /* both plugins are for the PS4 versions */
        if (strncmp(e->d_name, "CUSA", 4) || strlen(e->d_name) != 9 || !al_name(e->d_name, name, sizeof name))
            continue;

        int again = 0;

        for (int i = 0; i < *nseen; i++)
            again |= !strcmp(seen[i], e->d_name);

        if (again)
            continue;

        const char *plugin = al_plugin(name);

        if (!plugin || (word && !has_word(name, word)))
            continue;

        snprintf(line, sizeof line, "%s %s", e->d_name, plugin);

        if (*nseen < 16)
            memcpy(seen[(*nseen)++], e->d_name, 10);

        int before = done_before(line);

        if (before && !word)
            continue;

        /* nexHEN would put it into an open game there and then, which can close it */
        while (bl_open_game(open))
        {
            if (word)
            {
                closedir(d);
                return ready + 1; /* too late for this one: whatever it started with stays */
            }

            sleep(10);
        }

        supply(plugin);

        int r = al_ask(NEXHEN_PORT, plugin, e->d_name, why, sizeof why);

        dbg("[autoload] %s with %s (%s): %s", plugin, name, e->d_name, r ? why : "on");

        if (r)
        {
            if (wrong)
                snprintf(wrong, size, "%s", !strcmp(why, "Plugin not found") ? "Copy CoD-x.sprx to /data/nexHEN/plugins first" : why);

            continue;
        }

        ready++;

        if (before)
            continue;

        FILE *f = fopen(DONE_FILE, "a");

        if (!f)
            dbg("[autoload] can't write %s, errno=%d", DONE_FILE, errno);

        if (f)
        {
            fprintf(f, "%s\n", line);
            fclose(f);
        }

        if (!word)
            notify("%.*s will now load with %s", (int)strcspn(plugin, "."), plugin, name);
    }

    if (d)
        closedir(d);

    return ready;
}

const char *al_prepare(const char *word)
{
    static char wrong[160];
    char seen[16][10];
    int ready = 0, n = 0;

    wrong[0] = 0;

    for (int i = 0; al_folders[i]; i++)
        ready += look_in(al_folders[i], word, wrong, sizeof wrong, seen, &n);

    /* not finding the game says nothing about the plugin, so that isn't reported here */
    return ready || !wrong[0] ? NULL : wrong;
}

void *al_thread(void *unused)
{
    (void)unused;
    sleep(5);

    /* nexHEN's toolbox opens over games, so its Payloads page can bring up our menu */
    if (access("/data/nexHEN/payloads/lanparty-menu.elf", F_OK) && !access("/data/nexHEN/payloads", F_OK))
        copy_ours("assets", "/data/nexHEN/payloads", "lanparty-menu.elf");

    char seen[16][10];
    int n = 0;

    for (int i = 0; al_folders[i]; i++)
        look_in(al_folders[i], NULL, NULL, 0, seen, &n);

    return NULL;
}
#endif
