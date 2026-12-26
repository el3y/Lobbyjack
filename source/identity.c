/*
Copyright (C) 2026 ItsJokerZz

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the
Free Software Foundation; either version 3, or (at your option) any
later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; see the file LICENSE. If not, see
<http://www.gnu.org/licenses/>.
*/
/*
Modified in December 2026 for Lobbyjack, which is built on BetterLAN.
*/

#include "betterlan.h"
#include "identity.h"
#include "discovery.h"
#include "link.h"
#include "servers.h"

#define BL_TITLE_MAX 48
#define BL_VER_MAX   16

struct bl_app
{
    char name[BL_TITLE_MAX];
    char ver[BL_VER_MAX];
    int media;
};

// finds a key in a param.sfo and hands back where its value is
static int bl_sfo_find(const uint8_t *sfo, size_t got, const char *key, size_t *off, size_t *len)
{
    uint32_t keys, data, count;

    if (got < 20 || memcmp(sfo, "\0PSF", 4))
        return 0;

    memcpy(&keys, sfo + 8, 4);
    memcpy(&data, sfo + 12, 4);
    memcpy(&count, sfo + 16, 4);

    if (keys >= got || data >= got || count > 512)
        return 0;

    size_t klen = strlen(key) + 1;

    for (uint32_t i = 0; i < count; i++)
    {
        size_t entry = 20 + (size_t)i * 16;
        uint16_t key_off;
        uint32_t vlen, val_off;

        if (entry + 16 > got)
            break;

        memcpy(&key_off, sfo + entry, 2);
        memcpy(&vlen, sfo + entry + 4, 4);
        memcpy(&val_off, sfo + entry + 12, 4);

        size_t k = keys + key_off;
        size_t v = data + val_off;

        if (k >= got || got - k < klen || memcmp(sfo + k, key, klen))
            continue;

        if (v >= got || !vlen)
            return 0;

        *off = v;
        *len = vlen < got - v ? vlen : got - v;

        return 1;
    }

    return 0;
}

static int bl_sfo_str(const uint8_t *sfo, size_t got, const char *key, char *out, size_t outlen)
{
    size_t off, len;

    out[0] = 0;

    if (!bl_sfo_find(sfo, got, key, &off, &len))
        return 0;

    size_t n = len < outlen ? len : outlen - 1;

    memcpy(out, sfo + off, n);
    out[n] = 0;

    return out[0] != 0;
}

static long bl_sfo_int(const uint8_t *sfo, size_t got, const char *key)
{
    size_t off, len;
    uint32_t v;

    if (!bl_sfo_find(sfo, got, key, &off, &len) || len < 4)
        return -1;

    memcpy(&v, sfo + off, 4);

    return (long)v;
}

static size_t bl_json_string_end(const char *b, size_t n, size_t i)
{
    for (i++; i < n; i++)
    {
        if (b[i] == '\\')
        {
            i++;
            continue;
        }

        if (b[i] == '"')
            return i + 1;
    }

    return n;
}

static size_t bl_json_end(const char *b, size_t n, size_t i)
{
    int depth = 0;

    for (; i < n; i++)
    {
        if (b[i] == '"')
        {
            i = bl_json_string_end(b, n, i) - 1;
            continue;
        }

        if (b[i] == '{' || b[i] == '[')
            depth++;
        else if ((b[i] == '}' || b[i] == ']') && --depth <= 0)
            return i + 1;
    }

    return n;
}

static size_t bl_json_value(const char *b, size_t n, size_t from, size_t to, const char *key)
{
    size_t klen = strlen(key);

    if (to > n)
        to = n;

    for (size_t i = from; i + klen + 1 < to; i++)
    {
        if (b[i] != '"')
            continue;

        if (!memcmp(b + i + 1, key, klen) && b[i + 1 + klen] == '"')
        {
            size_t j = i + klen + 2;

            while (j < to && (b[j] == ' ' || b[j] == '\t' || b[j] == '\n' || b[j] == '\r'))
                j++;

            if (j < to && b[j] == ':')
            {
                for (j++; j < to && (b[j] == ' ' || b[j] == '\t' || b[j] == '\n' || b[j] == '\r'); j++)
                    ;

                if (j < to)
                    return j;
            }
        }

        i = bl_json_string_end(b, n, i) - 1;
    }

    return 0;
}

static int bl_json_str(const char *b, size_t n, size_t i, char *out, size_t outlen)
{
    size_t o = 0;

    out[0] = 0;

    if (i >= n || b[i] != '"')
        return 0;

    for (i++; i < n && o + 1 < outlen; i++)
    {
        char c = b[i];

        if (c == '"')
            break;

        if (c == '\\')
        {
            if (++i >= n)
                break;

            switch (b[i])
            {
                case 'u':
                    i += 4;

                    c = '?';
                    break;
                case 'n':
                case 'r':
                case 't':
                case 'b':
                case 'f':
                    c = ' ';
                    break;
                default:
                    c = b[i];
            }
        }

        out[o++] = c;
    }

    out[o] = 0;

    return out[0] != 0;
}

static int bl_json_title(const char *b, size_t n, char *out, size_t outlen)
{
    static const char *langs[] = {"en-US", "en-GB"};
    size_t loc = bl_json_value(b, n, 0, n, "localizedParameters");
    char def[24];

    out[0] = 0;

    if (loc && b[loc] == '{')
    {
        size_t end = bl_json_end(b, n, loc);

        for (unsigned l = 0; l < sizeof langs / sizeof *langs; l++)
        {
            size_t o = bl_json_value(b, n, loc, end, langs[l]);

            if (!o || b[o] != '{')
                continue;

            size_t t = bl_json_value(b, n, o, bl_json_end(b, n, o), "titleName");

            if (t && bl_json_str(b, n, t, out, outlen))
                return 1;
        }

        size_t d = bl_json_value(b, n, loc, end, "defaultLanguage");

        if (d && bl_json_str(b, n, d, def, sizeof def) && def[0])
        {
            size_t o = bl_json_value(b, n, loc, end, def);

            if (o && b[o] == '{')
            {
                size_t t = bl_json_value(b, n, o, bl_json_end(b, n, o), "titleName");

                if (t && bl_json_str(b, n, t, out, outlen))
                    return 1;
            }
        }
    }

    size_t t = bl_json_value(b, n, 0, n, "titleName");

    return t && bl_json_str(b, n, t, out, outlen);
}

// keeps plain ASCII only (some titles carry Sony's private symbols), one space between words
static void bl_ascii_only(char *s)
{
    size_t w = 0;

    for (size_t r = 0; s[r]; r++)
    {
        unsigned char c = (unsigned char)s[r];

        if (c < 0x20 || c > 0x7e)
            continue;

        if (c == ' ' && (!w || s[w - 1] == ' '))
            continue;

        s[w++] = (char)c;
    }

    while (w && s[w - 1] == ' ')
        w--;

    s[w] = 0;
}

static long bl_json_int(const char *b, size_t n, const char *key)
{
    size_t i = bl_json_value(b, n, 0, n, key);

    if (!i || i >= n || b[i] < '0' || b[i] > '9')
        return -1;

    long v = 0;

    for (; i < n && b[i] >= '0' && b[i] <= '9' && v < 100000000L; i++)
        v = v * 10 + (b[i] - '0');

    return v;
}

// PS4: a game is CATEGORY gd (or gdO for PS2 classics) and isn't filed under TV & Video
static void bl_sfo_app(const uint8_t *sfo, size_t got, struct bl_app *app)
{
    static const char *names[] = {"TITLE_01", "TITLE_18", "TITLE"};
    char cat[8];

    for (unsigned i = 0; i < sizeof names / sizeof *names && !app->name[0]; i++)
        bl_sfo_str(sfo, got, names[i], app->name, sizeof app->name);

    if (!bl_sfo_str(sfo, got, "APP_VER", app->ver, sizeof app->ver))
        bl_sfo_str(sfo, got, "VERSION", app->ver, sizeof app->ver);

    /* gd is a game. Once it has an update, its details come from the patch and say gp. */
    if (bl_sfo_str(sfo, got, "CATEGORY", cat, sizeof cat) && strcmp(cat, "gd") && strcmp(cat, "gdO") &&
        strcmp(cat, "gp"))
        app->media = 1;

    if (bl_sfo_int(sfo, got, "DISP_LOCATION_1") == 1)
        app->media = 1;
}

// PS5: applicationCategoryType 0 is a game, everything else is a media or system app
static void bl_json_app(const char *b, size_t n, struct bl_app *app)
{
    bl_json_title(b, n, app->name, sizeof app->name);

    size_t v = bl_json_value(b, n, 0, n, "contentVersion");

    if (v)
        bl_json_str(b, n, v, app->ver, sizeof app->ver);

    if (bl_json_int(b, n, "applicationCategoryType") > 0)
        app->media = 1;
}

// looks up a running title's name, version and whether it's a game, from param.sfo or param.json
static int bl_app_info(const char *id, struct bl_app *app)
{
    static const char *shapes[] = {
        "/system_data/priv/appmeta/%s/param.sfo",
        "/system_data/priv/appmeta/%s/param.json",
        "/user/appmeta/%s/param.sfo",
        "/user/appmeta/%s/param.json",
        "/system_data/priv/appmeta/external/%s/param.sfo",
        "/system_data/priv/appmeta/external/%s/param.json",
        "/user/appmeta/external/%s/param.sfo",
        "/user/appmeta/external/%s/param.json",
        "/user/app/%s/sce_sys/param.sfo",
        "/user/app/%s/sce_sys/param.json",
        "/system_ex/app/%s/sce_sys/param.sfo",
        "/system_ex/app/%s/sce_sys/param.json",
        "/system/vsh/app/%s/sce_sys/param.sfo",
        "/system/vsh/app/%s/sce_sys/param.json",
    };

    static uint8_t meta[65536];

    memset(app, 0, sizeof *app);

    if (!id || !id[0])
        return 0;

    for (unsigned d = 0; d < sizeof shapes / sizeof *shapes; d++)
    {
        char path[256];
        snprintf(path, sizeof path, shapes[d], id);

        int fd = open(path, O_RDONLY);

        if (fd < 0)
            continue;

        ssize_t n = read(fd, meta, sizeof meta);
        close(fd);

        if (n <= 20)
            continue;

        if (memcmp(meta, "\0PSF", 4))
            bl_json_app((const char *)meta, (size_t)n, app);
        else
            bl_sfo_app(meta, (size_t)n, app);

        bl_ascii_only(app->name);
        bl_ascii_only(app->ver);

        if (app->name[0])
            return 1;

        memset(app, 0, sizeof *app);
    }

    return 0;
}

static pthread_mutex_t info_lock = PTHREAD_MUTEX_INITIALIZER; // bl_app_info reads into one buffer

// an installed game's name
int bl_game_name(const char *id, char *name, size_t size)
{
    struct bl_app app;

    pthread_mutex_lock(&info_lock);

    int ok = bl_app_info(id, &app) && !app.media;

    snprintf(name, size, "%s", ok ? app.name : "");
    pthread_mutex_unlock(&info_lock);

    return ok;
}

/* Like bl_game_name but without the "is it a game, not a media app" gate. The
 * launcher filters by plugin and title anyway, and some regional disc copies set
 * a flag that trips that gate, so this lets any region be found and started. */
int bl_app_title(const char *id, char *name, size_t size)
{
    struct bl_app app;

    pthread_mutex_lock(&info_lock);

    int ok = bl_app_info(id, &app) && app.name[0];

    snprintf(name, size, "%s", ok ? app.name : "");
    pthread_mutex_unlock(&info_lock);

    return ok;
}

void bl_game_version(const char *id, char *version, size_t size)
{
    struct bl_app app;

    pthread_mutex_lock(&info_lock);
    snprintf(version, size, "%s", bl_app_info(id, &app) ? app.ver : "");
    pthread_mutex_unlock(&info_lock);
}

// the game's name and version are all Lobbyjack reports; no PSN name, MAC, LAN address or firmware
void send_identity(void)
{
    static char last[AUTO_TITLE];
    char id[AUTO_TITLE] = {0};
    struct bl_app app;

    auto_title(id);
    sv_running(id);

    if (!strcmp(id, last))
        return;

    memcpy(last, id, sizeof last);

    pthread_mutex_lock(&info_lock);

    int known = bl_app_info(id, &app);

    pthread_mutex_unlock(&info_lock);

    /* everyone needs the same version, so the room sees it: "Call of Duty: Ghosts v1.21" */
    char text[LP_GAME + 1];
    const char *v = known ? app.ver : "";

    while (*v == '0' && v[1] != '.')
        v++;

    snprintf(text, sizeof text, *v ? "%.36s v%.8s" : "%.47s", known ? app.name : id, v);
    lp_set_game(known && app.media ? "" : text);
}
