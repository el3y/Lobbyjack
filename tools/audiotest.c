/* audiotest.c -- Lobbyjack audio feasibility probe (step 1: output over a running game)
 *
 * Load this payload with your ELF sender (port 9021) WHILE A GAME IS RUNNING. It reports
 * each step as a PS5 notification, then plays a ~10s test tone. If you HEAR the tone over
 * your game's audio, it proves homebrew can mix sound into a running native game -- the
 * foundation for Lobbyjack voice chat. Mic capture is the separate step 2.
 *
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */

#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <unistd.h>
#include <sys/time.h>
#include <time.h>

#include "sdk.h" /* sceNotificationSend, SCE_NOTIFICATION_LOCAL_USER_ID_SYSTEM, sceUserService* */

/* sceAudioOut classic API (libSceAudioOut) -- no SDK header, declare it */
extern int sceAudioOutInit(void);
extern int sceAudioOutOpen(int user, int type, int index, unsigned len, unsigned freq, unsigned param);
extern int sceAudioOutOutput(int handle, const void *ptr);
extern int sceAudioOutClose(int handle);

/* output port types (stable PS4/PS5 values) */
#define OUT_MAIN 0
#define OUT_BGM 1
#define OUT_VOICE 2
#define OUT_PERSONAL 3
#define FMT_S16_MONO 0

#define GRAIN 256     /* samples per Output call */
#define FREQ 48000
#define SECONDS 10

/* Lobbyjack's proven notification toast, trimmed to this probe. */
static void toast(const char *message)
{
    char body[600], made[32], ends[32], json[1600];
    size_t j = 0;

    for (size_t i = 0; message[i] && j < sizeof body - 2; i++)
    {
        if (message[i] == '"' || message[i] == '\\')
            body[j++] = '\\';
        body[j++] = message[i];
    }
    body[j] = 0;

    struct timeval tv;
    gettimeofday(&tv, NULL);
    time_t at = tv.tv_sec;
    struct tm tm;

    gmtime_r(&at, &tm);
    snprintf(made, sizeof made, "%04d-%02d-%02dT%02d:%02d:%02d.000Z", tm.tm_year + 1900, tm.tm_mon + 1,
             tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    at += 30;
    gmtime_r(&at, &tm);
    snprintf(ends, sizeof ends, "%04d-%02d-%02dT%02d:%02d:%02d.000Z", tm.tm_year + 1900, tm.tm_mon + 1,
             tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);

    int n = snprintf(json, sizeof json,
                     "{\"rawData\":{\"viewTemplateType\":\"InteractiveToastTemplateB\",\"channelType\":\"Downloads\","
                     "\"isImmediate\":true,\"priority\":100,\"viewData\":{\"icon\":{\"type\":\"Predefined\","
                     "\"parameters\":{\"icon\":\"download\"}},\"message\":{\"body\":\"%s\"},"
                     "\"subMessage\":{\"body\":\"Lobbyjack audio probe\"}}},"
                     "\"createdDateTime\":\"%s\",\"updatedDateTime\":\"%s\",\"expirationDateTime\":\"%s\","
                     "\"localNotificationId\":\"%u\"}",
                     body, made, made, ends, (unsigned)(0x05F5E100u + (tv.tv_usec & 0x3FFFFFFF)));

    if (n > 0 && n < (int)sizeof json)
        sceNotificationSend(SCE_NOTIFICATION_LOCAL_USER_ID_SYSTEM, true, json);

    sleep(2); /* keep each message on screen long enough to read */
}

int main(void)
{
    char msg[256];
    int user = -1, handle = -1, type = -1;
    const int types[] = {OUT_PERSONAL, OUT_VOICE, OUT_MAIN, OUT_BGM};
    const char *names[] = {"PERSONAL", "VOICE", "MAIN", "BGM"};

    toast("Audio probe: starting (keep your game running)");

    sceUserServiceInitialize(NULL);
    sceUserServiceGetInitialUser(&user);
    snprintf(msg, sizeof msg, "User id: %d", user);
    toast(msg);

    int ir = sceAudioOutInit();
    snprintf(msg, sizeof msg, "sceAudioOutInit = %d (0 is good)", ir);
    toast(msg);

    /* Try each output bus; the first that opens alongside the game is our answer. */
    for (int i = 0; i < 4; i++)
    {
        int h = sceAudioOutOpen(user, types[i], 0, GRAIN, FREQ, FMT_S16_MONO);

        snprintf(msg, sizeof msg, "open %s bus -> %d", names[i], h);
        toast(msg);

        if (h > 0)
        {
            handle = h;
            type = i;
            break;
        }
    }

    if (handle <= 0)
    {
        toast("No output bus opened while the game runs. That is the key result -- tell Claude.");
        return 0;
    }

    snprintf(msg, sizeof msg, "Playing a 10s tone on the %s bus now. Do you hear it OVER your game?", names[type]);
    toast(msg);

    /* ~10 seconds of a 440 Hz square wave, S16 mono, written GRAIN samples at a time.
     * A square wave needs no math library and is very audible for a "do you hear it?" test. */
    int16_t buf[GRAIN];
    int half = FREQ / (440 * 2); /* samples per half period (~54) */
    int count = 0, rounds = FREQ * SECONDS / GRAIN;
    int16_t level = 6000;

    for (int r = 0; r < rounds; r++)
    {
        for (int s = 0; s < GRAIN; s++)
        {
            buf[s] = level;

            if (++count >= half)
            {
                count = 0;
                level = (int16_t)-level;
            }
        }

        sceAudioOutOutput(handle, buf);
    }

    sceAudioOutOutput(handle, NULL); /* drain */
    sceAudioOutClose(handle);

    snprintf(msg, sizeof msg, "Done. If you heard the tone over your game, voice output works on the %s bus.", names[type]);
    toast(msg);

    return 0;
}
