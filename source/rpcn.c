/* Live RPCN (PS3 online) stats for the PS3 emulator tab.
 *
 * The rpcs3.net/rpcn page is server-rendered, so a plain fetch gets the
 * numbers with no JavaScript needed. The total and the whole active-games
 * list sit in the first ~130KB, so we only read that much. We serve a cached
 * copy and refresh it in the background, so a slow fetch never blocks a menu
 * request. The page's own markup is the only contract here, so the parser
 * locks onto stable anchors (the player-count class, the game-link class and
 * the "N Online" span) rather than exact whitespace. */

#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "rpcn.h"

/* Declared in rooms.h / log.h, but those headers pull in PS5-only system
 * headers. Like the other sources shared with the host test build, we just
 * declare the two functions we use. */
int lp_fetch(const char *url, const char *header, char *out, size_t size);
void dbg(const char *fmt, ...);

#define RPCN_URL "https://www.rpcs3.net/rpcn"
#define RPCN_CAP (200 * 1024) /* total + games live in the first ~130KB; headroom for busier days */
#define RPCN_TTL 60           /* seconds between refreshes */
#define RPCN_MAX 48           /* most games to list */
/* rpcs3.net sits behind Cloudflare, which 403s requests that don't look like a
 * real browser. A user-agent alone isn't enough, so we send the headers a
 * browser navigating to the page would (no Accept-Encoding, so the reply isn't
 * compressed). Passed as one CRLF-joined block. */
#define RPCN_UA \
    "User-Agent: Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36\r\n" \
    "Accept: text/html,application/xhtml+xml,application/xml;q=0.9,image/avif,image/webp,*/*;q=0.8\r\n" \
    "Accept-Language: en-GB,en;q=0.9\r\n" \
    "Sec-Fetch-Dest: document\r\n" \
    "Sec-Fetch-Mode: navigate\r\n" \
    "Sec-Fetch-Site: none\r\n" \
    "Sec-Fetch-User: ?1\r\n" \
    "Upgrade-Insecure-Requests: 1"

/* Copy the text of one game link into out: drop the tags (the <img>), decode
 * the few HTML entities a title can carry, and squeeze runs of space down. */
static void clean_name(const char *s, const char *end, char *out, size_t size)
{
    size_t o = 0;
    int in_tag = 0, pending_space = 0;
    const char *p = s;

    while (p < end && o + 1 < size)
    {
        char c = *p;

        if (c == '<') { in_tag = 1; p++; continue; }
        if (c == '>') { in_tag = 0; p++; continue; }
        if (in_tag) { p++; continue; }

        if (c == '&')
        {
            if (!strncmp(p, "&#039;", 6) || !strncmp(p, "&#39;", 5)) { c = '\''; p += p[3] == '9' ? 5 : 6; }
            else if (!strncmp(p, "&amp;", 5)) { c = '&'; p += 5; }
            else if (!strncmp(p, "&quot;", 6)) { c = '"'; p += 6; }
            else if (!strncmp(p, "&nbsp;", 6)) { c = ' '; p += 6; }
            else { c = '&'; p += 1; }
        }
        else
            p++;

        if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
        {
            if (o)
                pending_space = 1; /* collapse; never leading */
            continue;
        }

        if (pending_space)
        {
            out[o++] = ' ';
            pending_space = 0;
            if (o + 1 >= size)
                break;
        }

        out[o++] = c;
    }

    out[o] = 0;
}

/* Make a title safe to drop between JSON quotes. */
static void json_escape(const char *s, char *out, size_t size)
{
    size_t o = 0;

    for (; *s && o + 2 < size; s++)
    {
        if (*s == '"' || *s == '\\')
        {
            out[o++] = '\\';
            out[o++] = *s;
        }
        else if ((unsigned char)*s < 0x20)
            out[o++] = ' ';
        else
            out[o++] = *s;
    }

    out[o] = 0;
}

size_t rpcn_parse(const char *html, char *out, size_t size)
{
    int total = -1;
    const char *p = strstr(html, "rpcn-playerbase-user-count");
    size_t n = 0;
    int count = 0;
    const char *q = html;

    if (p && (p = strstr(p, "<span>")))
        total = atoi(p + 6);

    if (!size)
        return 0;

    n += (size_t)snprintf(out + n, size - n, "{\"total\":%d,\"games\":[", total);

    /* One game per table row: a game-link anchor (its text is the title),
     * then, before the next game-link, a "N&nbsp;Online" span with the count. */
    while (n < size && count < RPCN_MAX && (q = strstr(q, "class=\"table-game-link\"")))
    {
        const char *gt = strchr(q, '>');
        const char *end = gt ? strstr(gt, "</a>") : NULL;
        const char *span, *next, *d;
        char name[64], esc[128];
        int online;

        q = gt ? gt + 1 : q + 1;

        if (!end)
            break;

        span = strstr(end, "&nbsp;Online</span>");
        next = strstr(end, "class=\"table-game-link\"");

        if (!span || (next && next < span))
            continue; /* a preview link with no count of its own: skip it */

        for (d = span; d > end && isdigit((unsigned char)d[-1]); d--)
            ;
        online = atoi(d);

        clean_name(gt + 1, end, name, sizeof name);

        if (!name[0])
            continue;

        json_escape(name, esc, sizeof esc);

        /* Keep room for the closing "]}": a game that doesn't fit whole is left out, and so is
         * everything after it, rather than writing past the end or leaving broken JSON. */
        size_t was = n;

        n += (size_t)snprintf(out + n, size - n, "%s{\"name\":\"%s\",\"online\":%d}", count ? "," : "", esc, online);

        if (n + 3 > size)
        {
            n = was;
            break;
        }

        count++;
    }

    if (n + 3 > size) /* not even the opening fits */
    {
        if (size)
            out[0] = 0;

        return 0;
    }

    n += (size_t)snprintf(out + n, size - n, "]}");

    return n;
}

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char cache[8192] = "{\"total\":-1,\"games\":[]}";
static char page[RPCN_CAP];
static time_t tried;
static int fetching;

static void *refresh(void *arg)
{
    char json[8192];
    int got;

    (void)arg;

    got = lp_fetch(RPCN_URL, RPCN_UA, page, sizeof page);

    if (got == 200 && page[0])
    {
        rpcn_parse(page, json, sizeof json);
        pthread_mutex_lock(&lock);
        snprintf(cache, sizeof cache, "%s", json);
        pthread_mutex_unlock(&lock);
        dbg("[rpcn] refreshed from rpcs3.net: %.48s", json);
    }
    else
    {
        /* Mark it unreachable, but only if we don't already have good data to keep. */
        pthread_mutex_lock(&lock);
        if (strstr(cache, "\"total\":-"))
            snprintf(cache, sizeof cache, "{\"total\":-2,\"games\":[]}");
        pthread_mutex_unlock(&lock);
        dbg("[rpcn] rpcs3.net gave status %d (%zu bytes)", got, strlen(page));
    }

    pthread_mutex_lock(&lock);
    fetching = 0;
    pthread_mutex_unlock(&lock);

    return NULL;
}

size_t rpcn_json(char *out, size_t size)
{
    pthread_t t;
    size_t n;

    pthread_mutex_lock(&lock);

    if (!fetching && time(NULL) - tried >= RPCN_TTL)
    {
        fetching = 1;
        tried = time(NULL); /* back off on failure too, so we don't refetch every poll */
        if (pthread_create(&t, NULL, refresh, NULL) == 0)
            pthread_detach(t);
        else
            fetching = 0;
    }

    n = (size_t)snprintf(out, size, "%s", cache);
    pthread_mutex_unlock(&lock);

    return n;
}
