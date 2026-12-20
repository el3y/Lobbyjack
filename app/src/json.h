/* Just enough JSON, as in Lobbyjack's source/rooms.c. Stops at the closing zero.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef JSON_H
#define JSON_H
#include <stdlib.h>
#include <string.h>

static const char *js_space(const char *p) { return p + strspn(p, " \t\r\n"); }

static const char *js_past_text(const char *p)
{
    for (p++; *p && *p != '"'; p++)
        if (*p == '\\' && p[1])
            p++;

    return *p ? p + 1 : p;
}

static const char *js_past(const char *p)
{
    int depth = 0;

    p = js_space(p);

    do
    {
        if (*p == '"')
        {
            p = js_past_text(p);
            continue;
        }

        if (*p == '{' || *p == '[')
            depth++;
        else if (*p == '}' || *p == ']')
            depth--;
        else if (!depth)
        {
            p += strcspn(p, ",]} \t\r\n");
            break;
        }

        if (*p)
            p++;
    } while (*p && depth > 0);

    return p;
}

static const char *js_get(const char *p, const char *key)
{
    size_t n = strlen(key);

    if (!p || *(p = js_space(p)) != '{')
        return NULL;

    for (p = js_space(p + 1); *p == '"';)
    {
        const char *name = p + 1, *end = js_past_text(p);
        int same = (size_t)(end - name) == n + 1 && !memcmp(name, key, n);

        p = js_space(end);

        if (*p != ':')
            return NULL;

        p = js_space(p + 1);

        if (same)
            return p;

        p = js_space(js_past(p));

        if (*p != ',')
            return NULL;

        p = js_space(p + 1);
    }

    return NULL;
}

static const char *js_first(const char *p)
{
    if (!p || *(p = js_space(p)) != '[')
        return NULL;

    p = js_space(p + 1);

    return *p && *p != ']' ? p : NULL;
}

static const char *js_next(const char *p)
{
    p = js_space(js_past(p));

    if (*p != ',')
        return NULL;

    p = js_space(p + 1);

    return *p ? p : NULL;
}

static int js_int(const char *p, const char *key)
{
    p = js_get(p, key);

    return p ? (int)strtol(p, NULL, 10) : 0;
}

static void js_text(const char *p, const char *key, char *out, size_t size)
{
    size_t n = 0;

    out[0] = 0;
    p = js_get(p, key);

    if (!p || *p != '"')
        return;

    for (p++; *p && *p != '"' && n + 1 < size; p++)
    {
        if (*p == '\\' && p[1])
            p++;

        out[n++] = *p;
    }

    out[n] = 0;
}
#endif
