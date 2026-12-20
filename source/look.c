/* How a player looks: theme, icon and picture, and friends' pictures as they arrive.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Pictures are plain pixels of one fixed size, so nothing here has to decode a file
 * that came from somebody else. The phone's browser does the shrinking.
 */
#include "look.h"
#include "monocypher.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char folder[128];
static int theme, icon;
static uint8_t mine[LK_SIZE], my_stamp[LK_STAMP];
static const uint8_t none[LK_STAMP];
static struct { uint8_t stamp[LK_STAMP]; uint32_t have; unsigned used; uint8_t data[LK_SIZE]; } theirs[16];
static unsigned clock_now;

static void hash(uint8_t out[LK_STAMP], const uint8_t *data)
{
    crypto_blake2b(out, LK_STAMP, data, LK_SIZE);
}

static int write_file(const char *name, const void *data, size_t n)
{
    char path[176], tmp[180];

    snprintf(path, sizeof path, "%s/%s", folder, name);
    snprintf(tmp, sizeof tmp, "%s.new", path);

    FILE *f = fopen(tmp, "wb");
    int ok = f && fwrite(data, 1, n, f) == n && !fflush(f);

    if (f)
        fclose(f);

    if (ok && !rename(tmp, path))
        return 0;

    unlink(tmp);

    return -1;
}

static int valid_icon(long v)
{
    return v >= 0 && v <= 1 + 31 + 32 * 15;
}

void lk_start(const char *dir)
{
    char path[176];
    int a = 0, b = 0;

    snprintf(folder, sizeof folder, "%s", dir);
    snprintf(path, sizeof path, "%s/look.txt", folder);

    FILE *f = fopen(path, "r");

    if (f && fscanf(f, "theme=%d icon=%d", &a, &b) == 2)
    {
        theme = a >= 0 && a < LK_THEMES ? a : 0;
        icon = valid_icon(b) ? b : 0;
    }

    if (f)
        fclose(f);

    snprintf(path, sizeof path, "%s/picture.565", folder);
    f = fopen(path, "rb");

    if (f && fread(mine, 1, LK_SIZE, f) == LK_SIZE)
        hash(my_stamp, mine);

    if (f)
        fclose(f);
}

int lk_theme(void) { return theme; }
int lk_icon(void) { return icon; }

void lk_stamp(uint8_t out[LK_STAMP])
{
    pthread_mutex_lock(&lock);
    memcpy(out, my_stamp, LK_STAMP);
    pthread_mutex_unlock(&lock);
}

const char *lk_set(const char *t, const char *i)
{
    char b[40];
    long a = *t ? strtol(t, NULL, 10) : theme, c = *i ? strtol(i, NULL, 10) : icon;

    if (a < 0 || a >= LK_THEMES || !valid_icon(c))
        return "Unknown theme or icon";

    theme = (int)a;
    icon = (int)c;

    int n = snprintf(b, sizeof b, "theme=%d icon=%d\n", theme, icon);

    return write_file("look.txt", b, (size_t)n) ? "Couldn't save it" : NULL;
}

const char *lk_set_picture(const uint8_t *data, size_t n)
{
    if (n != LK_SIZE)
        return "That picture couldn't be used";

    pthread_mutex_lock(&lock);
    memcpy(mine, data, LK_SIZE);
    hash(my_stamp, mine);
    pthread_mutex_unlock(&lock);

    return write_file("picture.565", data, n) ? "Couldn't save it" : NULL;
}

const char *lk_no_picture(void)
{
    char path[176];

    pthread_mutex_lock(&lock);
    memset(my_stamp, 0, sizeof my_stamp);
    pthread_mutex_unlock(&lock);
    snprintf(path, sizeof path, "%s/picture.565", folder);
    unlink(path);

    return NULL;
}

int lk_mine(const uint8_t stamp[LK_STAMP], int piece, uint8_t out[LK_PIECE])
{
    pthread_mutex_lock(&lock);

    int ok = piece >= 0 && piece < LK_PIECES && memcmp(my_stamp, none, LK_STAMP) && !memcmp(stamp, my_stamp, LK_STAMP);

    if (ok)
        memcpy(out, mine + piece * LK_PIECE, LK_PIECE);

    pthread_mutex_unlock(&lock);

    return ok ? 0 : -1;
}

static int slot(const uint8_t stamp[LK_STAMP])
{
    for (int i = 0; i < 16; i++)
        if (theirs[i].used && !memcmp(theirs[i].stamp, stamp, LK_STAMP))
            return i;

    return -1;
}

int lk_wanted(const uint8_t stamp[LK_STAMP])
{
    int piece = -1;

    if (!memcmp(stamp, none, LK_STAMP))
        return -1;

    pthread_mutex_lock(&lock);

    int i = slot(stamp);

    if (i < 0) /* take the place of the one looked at longest ago */
    {
        i = 0;

        for (int j = 1; j < 16; j++)
            if (theirs[j].used < theirs[i].used)
                i = j;

        memcpy(theirs[i].stamp, stamp, LK_STAMP);
        theirs[i].have = 0;
    }

    theirs[i].used = ++clock_now;

    for (int p = 0; p < LK_PIECES && piece < 0; p++)
        if (!(theirs[i].have >> p & 1))
            piece = p;

    pthread_mutex_unlock(&lock);

    return piece;
}

void lk_got(const uint8_t stamp[LK_STAMP], int piece, const uint8_t *data, size_t n)
{
    uint8_t check[LK_STAMP];

    if (piece < 0 || piece >= LK_PIECES || n != LK_PIECE)
        return;

    pthread_mutex_lock(&lock);

    int i = slot(stamp);

    if (i >= 0 && !(theirs[i].have >> piece & 1))
    {
        memcpy(theirs[i].data + piece * LK_PIECE, data, LK_PIECE);
        theirs[i].have |= 1u << piece;

        if (theirs[i].have == (1u << LK_PIECES) - 1)
        {
            hash(check, theirs[i].data);

            if (memcmp(check, stamp, LK_STAMP))
                theirs[i].have = 0;
        }
    }

    pthread_mutex_unlock(&lock);
}

void lk_hex(const uint8_t stamp[LK_STAMP], char out[17])
{
    out[0] = 0;

    if (memcmp(stamp, none, LK_STAMP))
        for (int i = 0; i < LK_STAMP; i++)
            snprintf(out + i * 2, 3, "%02x", stamp[i]);
}

int lk_copy(const char *hex, uint8_t out[LK_SIZE])
{
    char h[17];
    int ok = 0;

    pthread_mutex_lock(&lock);
    lk_hex(my_stamp, h);

    if (h[0] && !strcmp(h, hex))
    {
        memcpy(out, mine, LK_SIZE);
        ok = 1;
    }

    for (int i = 0; i < 16 && !ok; i++)
        if (theirs[i].used && theirs[i].have == (1u << LK_PIECES) - 1)
        {
            lk_hex(theirs[i].stamp, h);

            if (!strcmp(h, hex))
            {
                memcpy(out, theirs[i].data, LK_SIZE);
                ok = 1;
            }
        }

    pthread_mutex_unlock(&lock);

    return ok ? 0 : -1;
}
