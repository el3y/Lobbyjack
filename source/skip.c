/* Takes Ghosts and Advanced Warfare straight to Multiplayer.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * On a PS4 disc each mode is a program of its own. eboot.bin starts the first one,
 * whose menu starts the others with sceSystemServiceLoadExec. This has that first
 * program make the same call for Multiplayer, as if it was picked in the menu. How
 * the call is made in there follows nineS by ItsJokerZz (GPL-3.0-or-later).
 */
#include "skip.h"

#include <ctype.h>
#include <string.h>

int sk_is_mp(const char *program)
{
    size_t n = strlen(program);

    if (n < 6 || strcmp(program + n - 4, ".elf"))
        return 0;

    for (const char *p = program; *p; p++)
        if (tolower((unsigned char)p[0]) == 'm' && tolower((unsigned char)p[1]) == 'p' && !isalpha((unsigned char)p[2]) &&
            (p == program || !isalpha((unsigned char)p[-1])))
            return 1;

    return 0;
}

#ifdef __PROSPERO__
#include "betterlan.h"
#include "log.h"
#include "notify.h"
#include "process.h"
#include "../vendor/ptrace/ptrace.h"

#include <dirent.h>
#include <ps5/kernel.h>
#include <signal.h>
#include <sys/mman.h>

#define OFF_FILE LP_DIR "/no-skip.txt" /* there after it once closed the game */

static char title[10];
static volatile int working;

static int mp_program(const char *id, char *out, size_t size)
{
    char folder[64];
    DIR *d;
    struct dirent *e;
    int found = 0;

    snprintf(folder, sizeof folder, "/mnt/sandbox/%s_000/app0", id);
    d = opendir(folder);

    if (!d)
        dbg("[skip] %s can't be opened", folder);

    while (d && (e = readdir(d)) != NULL)
        if (strstr(e->d_name, ".elf"))
        {
            dbg("[skip]   %s", e->d_name);

            if (!found && sk_is_mp(e->d_name))
            {
                snprintf(out, size, "/app0/%s", e->d_name);
                found = 1;
            }
        }

    if (d)
        closedir(d);

    return found;
}

/* Runs LoadExec(path, NULL) on a new thread of that process. 0 when it has started. */
static int load_exec(pid_t pid, const char *path)
{
    static const char *const libs[] = {"libSceSystemService.sprx", "libSceSystemService.prx"};
    uint32_t lib = 0;
    intptr_t call = 0;

    for (int i = 0; i < 2 && call <= 0; i++)
        if (!kernel_dynlib_handle(pid, libs[i], &lib))
            call = kernel_dynlib_dlsym(pid, lib, "sceSystemServiceLoadExec");

    if (call <= 0)
    {
        dbg("[skip] the game has no LoadExec to call");
        return -1;
    }

    /* sub rsp,8; xor esi,esi; mov rax,call; call rax; add rsp,8; xor eax,eax; ret. The path is the thread's argument. */
    uint8_t code[] = {0x48, 0x83, 0xec, 8, 0x31, 0xf6, 0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xd0, 0x48, 0x83, 0xc4, 8, 0x31, 0xc0, 0xc3};
    int wrong = -1;

    memcpy(code + 8, &call, 8);

    if (pt_attach(pid))
    {
        dbg("[skip] can't attach, errno=%d", errno);
        return -1;
    }

    intptr_t page = pt_mmap(pid, 0, 0x8000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    intptr_t create = pt_resolve(pid, "pthread_create"), made = -1;

    if (page > 0 && create > 0 && !kernel_mprotect(pid, page, 0x8000, PROT_READ | PROT_WRITE | PROT_EXEC) &&
        !pt_copyin(pid, code, page, sizeof code) && !pt_copyin(pid, path, page + 0x4000, strlen(path) + 1))
    {
        const uint64_t args[6] = {(uint64_t)page + 0x6000, 0, (uint64_t)page, (uint64_t)page + 0x4000};

        wrong = pt_call(pid, create, args, &made) || (int)made;
    }

    dbg("[skip] memory %#lx, thread %#lx, result %d", (unsigned long)page, (unsigned long)create, (int)made);

    if (pt_detach(pid, 0))
    {
        dbg("[skip] can't detach, errno=%d", errno);
        kill(pid, SIGCONT);
    }

    return wrong;
}

static void *skip_thread(void *unused)
{
    char id[10], program[40] = "", path[300], open[10];
    pid_t pid = 0;
    int steady = 0, at_mp = 0;

    (void)unused;
    snprintf(id, sizeof id, "%s", title);

    /* the first program, left alone until it and nexHEN's plugins have settled */
    for (int i = 0; i < 90 && steady < 9 && !at_mp; i++)
    {
        pid_t now = bl_game_program(id, program, sizeof program);

        steady = now > 0 && now == pid && strncmp(program, "eboot", 5) ? steady + 1 : 0;
        at_mp = now > 0 && sk_is_mp(program);
        pid = now;
        sleep(1);
    }

    dbg("[skip] %s is running %s", id, program[0] ? program : "nothing");

    if (at_mp || steady < 9)
    {
        working = 0;
        return NULL; /* already there, or never opened */
    }

    if (!mp_program(id, path, sizeof path) || load_exec(pid, path))
    {
        notify("Choose Multiplayer. Lobbyjack does the rest");
        working = 0;
        return NULL;
    }

    for (int i = 0; i < 40 && !at_mp; i++)
    {
        sleep(1);
        at_mp = bl_game_program(id, program, sizeof program) > 0 && sk_is_mp(program);
    }

    dbg("[skip] asked for %s: %s", path, at_mp ? "running" : program);

    if (!at_mp && !bl_open_game(open))
    {
        FILE *f = fopen(OFF_FILE, "w");

        if (f)
            fclose(f);

        notify("The game closed on the way to Multiplayer. Lobbyjack won't try that again, so choose Multiplayer yourself");
    }

    working = 0;

    return NULL;
}

void sk_start(const char *id)
{
    pthread_t t;

    if (working || !access(OFF_FILE, F_OK))
        return;

    working = 1;
    snprintf(title, sizeof title, "%s", id);

    if (pthread_create(&t, NULL, skip_thread, NULL))
        working = 0;
    else
        pthread_detach(t);
}
#else
void sk_start(const char *id)
{
    (void)id;
}
#endif
