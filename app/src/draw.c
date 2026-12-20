/* Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#include "draw.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wordmark.h"

uint32_t canvas[W * H];

struct font { int16_t up, line; int32_t pad; struct { uint32_t at; uint8_t w, h; int8_t x, y; uint16_t step, pad; } glyph[224]; };
struct picture { uint32_t at; uint16_t w, h; };

static uint8_t *art;
static size_t art_size;
static const struct font *fonts;
static const struct picture *pictures;
static int nfonts, npictures;
static uint32_t back[W * H];
static uint32_t *wallpaper; /* optional branded background (assets/background.bin), else NULL */

static uint32_t mix(uint32_t under, uint32_t over, unsigned a)
{
    unsigned i = 255 - a;
    uint32_t rb = ((over & 0xff00ff) * a + (under & 0xff00ff) * i + 0x800080);
    uint32_t g = ((over & 0x00ff00) * a + (under & 0x00ff00) * i + 0x008000);

    rb = ((rb + ((rb >> 8) & 0xff00ff)) >> 8) & 0xff00ff;
    g = ((g + ((g >> 8) & 0x00ff00)) >> 8) & 0x00ff00;

    return 0xff000000u | rb | g;
}

const char *const theme_names[THEMES] = {"Blue", "Teal", "Green", "Purple", "Pink", "Red", "Silver", "Midnight"};
static const struct { float hue, sat, dark; } themes[THEMES] = {{215, 1, 1}, {186, .9f, .9f}, {145, .8f, .85f}, {268, .85f, 1}, {325, .8f, .95f}, {355, .8f, .9f}, {215, .07f, .85f}, {215, .95f, .42f}};
static int theme = -1;

static float bright(float r, float g, float b)
{
    return .2126f * powf(r, 2.2f) + .7152f * powf(g, 2.2f) + .0722f * powf(b, 2.2f);
}

static void to_rgb(float h, float s, float l, float out[3])
{
    static const int order[6][3] = {{2, 1, 0}, {1, 2, 0}, {0, 2, 1}, {0, 1, 2}, {1, 0, 2}, {2, 0, 1}};

    h = fmodf(h + 720, 360);

    float c = (1 - fabsf(2 * l - 1)) * s, x = c * (1 - fabsf(fmodf(h / 60, 2) - 1)), m = l - c / 2, v[3] = {m, m + x, m + c};

    for (int i = 0; i < 3; i++)
        out[i] = v[order[(int)(h / 60) % 6][i]];
}

static uint32_t tint_for(int t, uint32_t colour)
{
    float r = (float)(colour >> 16 & 255) / 255, g = (float)(colour >> 8 & 255) / 255, b = (float)(colour & 255) / 255;
    float hi = fmaxf(r, fmaxf(g, b)), lo = fminf(r, fminf(g, b)), d = hi - lo, l = (hi + lo) / 2, out[3];

    if (t <= 0 || d < .001f)
        return colour;

    float s = d / (1 - fabsf(2 * l - 1)), h = hi == r ? fmodf((g - b) / d + 6, 6) : hi == g ? (b - r) / d + 2 : (r - g) / d + 4;
    float limit = bright(r, g, b);

    h = h * 60 - 215 + themes[t].hue;
    s = fminf(1, s * themes[t].sat);

    if (l < .34f)
        l *= themes[t].dark;

    to_rgb(h, s, l, out);

    /* greens and reds aren't as bright as a blue of the same lightness, or are much brighter:
     * match what the eye sees, so white writing stays as easy to read on every theme */
    if (l > .34f)
        for (int i = 0; i < 40 && bright(out[0], out[1], out[2]) > limit * 1.02f && l < .66f; i++)
            to_rgb(h, s, l *= .97f, out);

    if (l >= .6f) /* coloured writing: purple and red look darker than blue, so lift them */
        for (int i = 0; i < 40 && bright(out[0], out[1], out[2]) < limit * .98f && l < .97f; i++)
            to_rgb(h, s, l *= 1.01f, out);

    return (colour & 0xff000000u) | (uint32_t)(out[0] * 255 + .5f) << 16 | (uint32_t)(out[1] * 255 + .5f) << 8 | (uint32_t)(out[2] * 255 + .5f);
}

static uint32_t tint(uint32_t c)
{
    static uint32_t from[64], to[64];
    static int was = -1;
    unsigned i = (c ^ c >> 7 ^ c >> 15) & 63;

    if (was != theme)
    {
        memset(from, 0, sizeof from);
        was = theme;
    }

    if (from[i] != c)
    {
        to[i] = tint_for(theme, c);
        from[i] = c;
    }

    return from[i] ? to[i] : c;
}

void draw_theme(int now)
{
    if (now == theme || now < 0 || now >= THEMES)
        return;

    theme = now;

    /* a branded wallpaper, when one shipped, is the background on every theme; the UI's own
     * colours still follow the chosen theme. Falls back to the gradient below if it's absent. */
    if (wallpaper)
    {
        memcpy(back, wallpaper, sizeof back);
        return;
    }

    /* deep blue, lighter towards the top right; a little noise hides the steps */
    unsigned seed = 1;
    const uint32_t blues[3] = {0xff12468fu, 0xff0a2046u, 0xff050b1au};
    float stops[3][3];

    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            stops[i][j] = (float)(tint(blues[i]) >> (16 - 8 * j) & 255);

    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
        {
            float dx = ((float)x - 1440) / 1500, dy = (float)y / 1150, d = sqrtf(dx * dx + dy * dy);
            float t = d > 1 ? 1 : d, c[3];
            int s = t >= .45f;
            float k = s ? (t - .45f) / .55f : t / .45f;

            seed = seed * 1103515245u + 12345u;

            for (int i = 0; i < 3; i++)
                c[i] = stops[s][i] + (stops[s + 1][i] - stops[s][i]) * k + (float)((seed >> 16) & 255) / 255.f;

            back[y * W + x] = 0xff000000u | (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | (uint32_t)c[2];
        }
}

int draw_load(const char *folder)
{
    char path[256];
    long size;

    snprintf(path, sizeof path, "%s/art.bin", folder);

    FILE *f = fopen(path, "rb");

    if (!f)
        return -1;

    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    art = size > 12 && size < (8 << 20) ? malloc((size_t)size) : NULL;

    int ok = art && fread(art, 1, (size_t)size, f) == (size_t)size && !memcmp(art, "LPA1", 4);

    fclose(f);

    if (!ok)
        return -1;

    uint16_t n[2];

    memcpy(n, art + 4, 4);
    nfonts = n[0];
    npictures = n[1];
    art_size = (size_t)size;
    fonts = (const struct font *)(void *)(art + 8);
    pictures = (const struct picture *)(void *)(art + 8 + (size_t)nfonts * sizeof(struct font) + 4);

    /* optional branded background; silently falls back to the gradient if it isn't present */
    snprintf(path, sizeof path, "%s/background.bin", folder);

    FILE *bf = fopen(path, "rb");

    if (bf)
    {
        size_t want = sizeof(uint32_t) * W * H;

        wallpaper = malloc(want);

        if (!wallpaper || fread(wallpaper, 1, want, bf) != want)
        {
            free(wallpaper);
            wallpaper = NULL;
        }

        fclose(bf);
    }

    draw_theme(0);

    return 0;
}

void draw_back(void)
{
    memcpy(canvas, back, sizeof canvas);
}

static void raw_box(int x, int y, int w, int h, int round, uint32_t from, uint32_t to)
{
    for (int j = 0; j < h; j++)
    {
        if (y + j < 0 || y + j >= H)
            continue;

        uint32_t *row = canvas + (y + j) * W;

        for (int i = 0; i < w; i++)
        {
            if (x + i < 0 || x + i >= W)
                continue;

            uint32_t c = from == to ? from : mix(from, to, (unsigned)(i * 255 / (w > 1 ? w - 1 : 1)));
            unsigned a = from >> 24;

            if (round)
            {
                float cx = i < round ? (float)round - (float)i - .5f : i >= w - round ? (float)i + .5f - (float)(w - round) : 0;
                float cy = j < round ? (float)round - (float)j - .5f : j >= h - round ? (float)j + .5f - (float)(h - round) : 0;

                if (cx > 0 && cy > 0)
                {
                    float in = (float)round + .5f - sqrtf(cx * cx + cy * cy);

                    if (in <= 0)
                        continue;

                    if (in < 1)
                        a = (unsigned)((float)a * in);
                }
            }

            row[x + i] = a >= 255 ? (c | 0xff000000u) : mix(row[x + i], c, a);
        }
    }
}

void box(int x, int y, int w, int h, int round, uint32_t from, uint32_t to)
{
    raw_box(x, y, w, h, round, tint(from), tint(to));
}

void draw_swatch(int x, int y, int w, int h, int round, int t, uint32_t from, uint32_t to)
{
    raw_box(x, y, w, h, round, tint_for(t, from), tint_for(t, to));
}

static void stamp(int x, int y, const uint8_t *m, int w, int h, int stride, uint32_t colour)
{
    unsigned solid = colour >> 24;

    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            if (m[j * stride + i] && x + i >= 0 && x + i < W && y + j >= 0 && y + j < H)
            {
                uint32_t *p = &canvas[(y + j) * W + x + i];

                *p = mix(*p, colour, m[j * stride + i] * solid / 255);
            }
}

static void raw_mask(int x, int y, int icon, int size, uint32_t colour)
{
    if (icon < 0 || icon >= npictures)
        return;

    const struct picture *p = &pictures[icon];
    const uint8_t *m = art + p->at;
    uint8_t small[120 * 120];

    if (p->at + (size_t)p->w * p->h > art_size || p->w > 120)
        return;

    if (size == p->w || size > 120)
    {
        stamp(x, y, m, p->w, p->h, p->w, colour);
        return;
    }

    for (int j = 0; j < size; j++) /* average the covered area */
        for (int i = 0; i < size; i++)
        {
            float x0 = (float)i * p->w / (float)size, x1 = (float)(i + 1) * p->w / (float)size;
            float y0 = (float)j * p->h / (float)size, y1 = (float)(j + 1) * p->h / (float)size, sum = 0, area = 0;

            for (int v = (int)y0; v < p->h && (float)v < y1; v++)
                for (int u = (int)x0; u < p->w && (float)u < x1; u++)
                {
                    float a = (fminf(x1, (float)u + 1) - fmaxf(x0, (float)u)) * (fminf(y1, (float)v + 1) - fmaxf(y0, (float)v));

                    sum += a * m[v * p->w + u];
                    area += a;
                }

            small[j * size + i] = (uint8_t)(area > 0 ? sum / area : 0);
        }

    stamp(x, y, small, size, size, size, colour);
}

void mask(int x, int y, int icon, int size, uint32_t colour)
{
    raw_mask(x, y, icon, size, tint(colour));
}

/* the logo wordmark, a transparent image, laid over whatever theme is behind it */
void draw_wordmark(int x, int y)
{
    for (int j = 0; j < WM_H; j++)
        for (int i = 0; i < WM_W; i++)
        {
            uint32_t s = wordmark_argb[j * WM_W + i];
            unsigned a = s >> 24;
            int px = x + i, py = y + j;

            if (!a || px < 0 || px >= W || py < 0 || py >= H)
                continue;

            canvas[py * W + px] = mix(canvas[py * W + px], s & 0xffffffu, a);
        }
}

/* one character; only Latin letters are drawn */
static int letter(const char **s)
{
    const unsigned char *p = (const unsigned char *)*s;
    int c = *p;

    if (c < 0x80)
        *s += 1;
    else if ((c == 0xc2 || c == 0xc3) && (p[1] & 0xc0) == 0x80)
    {
        c = (c & 3) << 6 | (p[1] & 63);
        *s += 2;
    }
    else
    {
        c = '?';
        *s += 1;

        while ((**s & 0xc0) == 0x80)
            *s += 1;
    }

    return c < 32 ? 0 : c - 32;
}

int text_width(int font, const char *s)
{
    int n = 0;

    while (*s)
        n += fonts[font].glyph[letter(&s)].step;

    return (n + 63) / 64;
}

int text_height(int font)
{
    return fonts[font].line;
}

int text(int x, int y, int font, uint32_t colour, const char *s, int max)
{
    const struct font *f = &fonts[font];
    int at = x * 64, dots = 0;

    colour = tint(colour);

    if (max && text_width(font, s) > max)
        dots = text_width(font, "..");

    while (*s)
    {
        int c = letter(&s);

        if (dots && at / 64 + f->glyph[c].step / 64 + dots > x + max)
        {
            s = "..";
            dots = 0;
            max = 0;
            continue;
        }

        if (f->glyph[c].w && f->glyph[c].at + (size_t)f->glyph[c].w * f->glyph[c].h <= art_size)
            stamp((at + 32) / 64 + f->glyph[c].x, y + f->glyph[c].y, art + f->glyph[c].at, f->glyph[c].w, f->glyph[c].h,
                  f->glyph[c].w, colour);

        at += f->glyph[c].step;
    }

    return at / 64 - x;
}

int paragraph(int x, int y, int w, int font, uint32_t colour, const char *s, int lines)
{
    char line[256];

    while (*s && lines-- > 0)
    {
        size_t fit = 0, n = 0;

        while (s[n] && s[n] != '\n' && n + 1 < sizeof line)
        {
            line[n] = s[n];
            line[++n] = 0;

            if ((!s[n] || s[n] == ' ' || s[n] == '\n') && text_width(font, line) <= w)
                fit = n;
            else if (text_width(font, line) > w)
                break;
        }

        if (!fit)
            fit = n > 1 ? n - 1 : n;

        line[fit] = 0;

        if (fit)
            text(x, y, font, colour, line, 0);

        y += fonts[font].line;
        s += fit;

        if (*s == ' ' || *s == '\n')
            s++;
    }

    return y;
}

static uint32_t hue(float h, float s, float l)
{
    float v[3];

    to_rgb(h, s, l, v);

    return 0xff000000u | (uint32_t)(v[0] * 255) << 16 | (uint32_t)(v[1] * 255) << 8 | (uint32_t)(v[2] * 255);
}

static void photo(int x, int y, int size, int round, const uint16_t *pic)
{
    for (int j = 0; j < size; j++)
        for (int i = 0; i < size; i++)
        {
            int x0 = i * 120 / size, x1 = (i + 1) * 120 / size, y0 = j * 120 / size, y1 = (j + 1) * 120 / size, r = 0, g = 0, b = 0, n = 0;

            for (int v = y0; v < y1 || v == y0; v++)
                for (int u = x0; u < x1 || u == x0; u++, n++)
                {
                    int p = pic[v * 120 + u];

                    r += (p >> 11) * 255 / 31;
                    g += (p >> 5 & 63) * 255 / 63;
                    b += (p & 31) * 255 / 31;
                }

            float cx = i < round ? (float)(round - i) - .5f : i >= size - round ? (float)(i - size + round) + .5f : 0;
            float cy = j < round ? (float)(round - j) - .5f : j >= size - round ? (float)(j - size + round) + .5f : 0;
            float in = cx > 0 && cy > 0 ? (float)round + .5f - sqrtf(cx * cx + cy * cy) : 1;

            if (in > 0 && x + i >= 0 && x + i < W && y + j >= 0 && y + j < H)
            {
                uint32_t *to = &canvas[(y + j) * W + x + i];

                *to = mix(*to, (uint32_t)(r / n) << 16 | (uint32_t)(g / n) << 8 | (uint32_t)(b / n), in < 1 ? (unsigned)(in * 255) : 255);
            }
        }
}

void face(int x, int y, int size, const char *name, int faded, int look, const uint16_t *pic)
{
    static const struct { short hue; float sat; } colours[COLOURS] = {{215, .62f}, {192, .7f}, {168, .65f}, {135, .5f}, {88, .5f}, {325, .55f}, {285, .5f}, {255, .55f}, {352, .6f}, {215, .06f}};
    unsigned h = 5381;
    int round = size / 8 + 1, shape = (look - 1) % 32, colour = (look - 1) / 32;

    for (; *name; name++)
        h = h * 33 ^ (unsigned char)*name;

    if (look <= 0 || shape >= SHAPES || colour >= COLOURS)
    {
        shape = (int)(h % 5);
        colour = (int)(h / 7 % (COLOURS - 1));
    }

    if (pic)
        photo(x, y, size, round, pic);
    else
    {
        uint32_t under = hue(colours[colour].hue, colours[colour].sat, .34f);

        raw_box(x, y, size, size, round, under, under);
        raw_mask(x, y, shape >= 5 ? I_BADGE + shape - 5 : size == 56 ? I_FACE + shape : I_FACE_BIG + shape, size, hue(colours[colour].hue, fminf(1, colours[colour].sat * 1.4f), .8f));
    }

    if (faded)
        box(x, y, size, size, round, 0x990b1f42u, 0x990b1f42u);
}
