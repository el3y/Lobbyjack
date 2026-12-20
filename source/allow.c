/* Lets a plugin made for PS4 make its system calls in a PS5's PS4 game.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A PS5 stops any game that makes a system call from outside libkernel. A PS4 with
 * GoldHEN doesn't, so plugins for it do that. The kernel keeps the allowed range for
 * each process. The payload SDK by John Tornblom widens it for payloads in
 * crt/patch.c (GPL-3.0-or-later); this does the same for one game, while it runs.
 * Neither the game nor the plugin is changed.
 */
#include "allow.h"

int aw_sane(uint64_t low, uint64_t high)
{
    return low >= 0x10000 && high > low && high - low < 0x1000000 && high < 0x800000000000ull;
}

/* 1 while a game launch is being caught and widened; the scans read it and pause. */
volatile int lp_widen_hot = 0;

#ifdef __PROSPERO__
#include "betterlan.h"
#include "log.h"
#include "process.h"

#include <dirent.h>
#include <fcntl.h>
#include <ps5/kernel.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <sys/stat.h>

void notify(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static char title[10];
static volatile int turn;

/* 1 when it's wide open, 0 when it isn't ready yet, -1 when it looks wrong */
static int widen(pid_t pid, int *told)
{
    intptr_t proc = kernel_get_proc(pid), libs = 0;
    uint64_t range[2] = {0}, all[2] = {0, ~0ull};

    if (!proc || kernel_copyout(proc + 0x3e8, &libs, sizeof libs) || !libs)
        return 0;

    if ((uint64_t)libs < 0xffff800000000000ull)
        return -1;

    if (kernel_copyout(libs + 0xf0, range, sizeof range))
        return 0;

    if (range[0] == all[0] && range[1] == all[1])
        return 1;

    if (!range[0] && !range[1])
        return 0; /* libkernel isn't in yet */

    if (!*told)
        dbg("[allow] pid %d may call from %#lx to %#lx", (int)pid, (unsigned long)range[0], (unsigned long)range[1]);

    if (!aw_sane(range[0], range[1]))
        return -1;

    /* the top first, so the range never turns inside out */
    if (kernel_copyin(&all[1], libs + 0xf8, 8) || kernel_copyin(&all[0], libs + 0xf0, 8))
        return -1;

    uint64_t check[2] = {1, 0};

    kernel_copyout(libs + 0xf0, check, sizeof check);

    if (!*told)
        dbg("[allow] widened for this game; it now reads %#lx to %#lx (%s)", (unsigned long)check[0], (unsigned long)check[1],
            check[0] == all[0] && check[1] == all[1] ? "held" : "did not hold");

    *told = 1;

    return 1;
}

/* Hold the game still while we widen it, then let it go. A loaded debugger made PS4
 * plugins work on a PS5 by freezing the game at its entry so its system-call range was
 * open before any module ran; it also tripped some plugins' anti-cheat, which reads the
 * debugger flag. A plain stop signal is not a debugger attach and sets no such flag, so
 * it does the same job without one being loaded. We stop, widen, and start again; if
 * libkernel isn't in yet we let it run a touch and stop once more, so the window before
 * the game's module_start (where the stopped game would otherwise crash) stays small. */
static int freeze_widen(pid_t pid, int *told)
{
    int r = 0, tries = 0;

    for (; tries < 800 && r == 0 && pid > 0; tries++)
    {
        kill(pid, SIGSTOP);
        r = widen(pid, told); /* this write to the game holds after it resumes */
        kill(pid, SIGCONT);

        /* The gap between SIGCONT and the next SIGSTOP is the only time the game runs. A
         * fast game (Riptide GP) reaches its module_start inside that gap and crashes before
         * we can widen. So early on, let it run only a sliver at a time -- just enough for
         * libkernel to come in -- then widen it before module_start can complete. Grow the
         * slice once the fast window is past, so a slow-loading game still gets its time. */
        if (r == 0)
            usleep(tries < 200 ? 100 : 500);
    }

    /* How the race went, for diagnosing a fast game: with the log's own timestamps, the gap
     * between "caught" and this line is how long the widen took to land. */
    dbg("[allow] freeze: %s after %d tr%s", r > 0 ? "widened" : r < 0 ? "looked wrong" : "ran out of tries",
        tries, tries == 1 ? "y" : "ies");

    return r;
}

/* How long to hold the game so kstuff can get ahead, in ms. Read from a file each launch so it can
 * be tuned on the console without a rebuild: 0 turns it off, blank/missing uses the default. */
static int headstart_ms(void)
{
    FILE *f = fopen(LP_DIR "/headstart.txt", "r");
    int ms = 600;

    if (f)
    {
        if (fscanf(f, "%d", &ms) != 1)
            ms = 600;
        fclose(f);
    }

    if (ms < 0)
        ms = 0;
    if (ms > 8000)
        ms = 8000;

    return ms;
}

/* Give kstuff a head start. A fast game reaches the plugin's execute-only reads before kstuff can
 * service them, and faults (SYSTEM_XO_VIOLATION); slow games load long enough that it keeps up. So
 * once the game is caught and its syscalls are widened, hold it still for a moment -- kstuff gets its
 * execute-only handling in place, then the game runs on and the reads are serviced instead of faulting.
 * Harmless for slow games (they already wait on a loading screen this long). */
static void kstuff_headstart(pid_t pid, int mine)
{
    int ms = headstart_ms();

    if (ms <= 0 || pid <= 0 || mine != turn)
        return;

    dbg("[allow] holding pid %d for %dms so kstuff can get ahead of the plugin", (int)pid, ms);
    kill(pid, SIGSTOP);
    usleep((useconds_t)ms * 1000);
    kill(pid, SIGCONT);
}

/* The widen lands only if this thread gets back onto the CPU the instant it un-freezes the
 * game, so the slice the game runs stays tiny. Right after a console restart the system is
 * busy (startup, server scans) and a default-priority thread can wait too long, letting a
 * fast game reach its module_start first -- the "never works first try on a fresh boot". Run
 * this thread at a raised priority so the scheduler comes back to it promptly even then.
 * Best effort: if the system won't grant it, nothing is lost. */
static void allow_prio_up(void)
{
    int lo = sched_get_priority_min(SCHED_RR), hi = sched_get_priority_max(SCHED_RR);

    if (hi > lo)
    {
        struct sched_param sp = {0};

        sp.sched_priority = lo + (hi - lo) * 3 / 4; /* well above the scanners, below the very top */
        pthread_setschedparam(pthread_self(), SCHED_RR, &sp);
    }
}

static void *allow_thread(void *arg)
{
    int mine = (int)(intptr_t)arg, told = 0, r = 0;
    char id[10], program[40];
    pid_t pid = 0;

    snprintf(id, sizeof id, "%s", title);

    allow_prio_up();

    /* Poll tightly so a fast-loading game (Riptide GP and the like) is caught the instant it
     * appears, before its module_start runs. Finer in the first few seconds, when the game is
     * actually spawning, so freeze_widen gets the earliest possible head start; same ~30s window. */
    int polls = 0;

    for (; polls < 74000 && !pid && mine == turn; polls++)
    {
        pid = bl_game_program(id, program, sizeof program);

        if (!pid)
            usleep(polls < 20000 ? 150 : 500);
    }

    /* The one that matters: widen it before its module_start runs, with it held still. */
    if (pid > 0 && mine == turn)
    {
        dbg("[allow] caught %s pid %d after %d polls", id, (int)pid, polls);
        lp_widen_hot = 1; /* scans back off until the widen lands */
        r = freeze_widen(pid, &told);
        lp_widen_hot = 0;

        kstuff_headstart(pid, mine);
    }

    /* the game is remade if it goes on to another program, so keep an eye on it for a while */
    for (int i = 0; i < 12000 && pid > 0 && r >= 0 && mine == turn; i++)
    {
        /* Only ever touch a game that is still alive. widen() reads and writes the game's
         * kernel memory; doing that to a process that has just crashed or closed reaches a
         * freed proc struct and faults the payload itself (a fast game like Riptide GP can
         * crash a moment after launch). So check it's there first, every pass, not rarely. */
        if (kill(pid, 0) == 0)
        {
            r = widen(pid, &told);
            usleep(r > 0 ? 20000 : 1000);
            continue;
        }

        /* The game we were holding is gone. It may have crashed or closed, or moved on to
         * another program (some games swap executable to go online). Look briefly for a
         * successor; if one appears, hold and widen that; if not, leave the loop cleanly. */
        pid_t now = 0;

        for (int w = 0; w < 10 && !now && mine == turn; w++)
        {
            usleep(50000);
            now = bl_game_program(id, program, sizeof program);
        }

        if (now > 0 && now != pid)
        {
            pid = now;
            told = 0;
            lp_widen_hot = 1; /* a successor program launched -- pause scans for its widen too */
            r = freeze_widen(pid, &told);
            lp_widen_hot = 0;

            kstuff_headstart(pid, mine);
        }
        else
            pid = 0; /* truly gone -- the loop's pid > 0 test ends it */
    }

    lp_widen_hot = 0; /* belt and braces: never leave the scans paused */

    if (r < 0 || !told)
        dbg("[allow] %s: %s", id, r < 0 ? "that didn't look right, so nothing was changed" : "nothing to widen");

    if (mine == turn)
        notify(r > 0 ? "Lobbyjack opened this game's system calls. Ready for XeMoNet" :
               r < 0 ? "Lobbyjack left this game alone (it looked wrong). It may close" :
                       "Lobbyjack couldn't get to this game in time. It may close");

    return NULL;
}

void aw_start(const char *id)
{
    pthread_t t;

    snprintf(title, sizeof title, "%s", id);

    if (!pthread_create(&t, NULL, allow_thread, (void *)(intptr_t)++turn))
        pthread_detach(t);
}

static int can_write(const char *dir)
{
    char path[200];

    snprintf(path, sizeof path, "%s/.try", dir);
    unlink(path);

    int f = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);

    if (f < 0)
        return 0;

    close(f);

    return !unlink(path);
}

static void each_file(const char *dir, int own)
{
    DIR *d = opendir(dir);
    struct dirent *e;

    while (d && (e = readdir(d)) != NULL)
    {
        char path[300];
        int secret = !strcmp(e->d_name, "identity.key") || !strncmp(e->d_name, "config.ini", 10);

        if (e->d_name[0] == '.' || snprintf(path, sizeof path, "%s/%s", dir, e->d_name) >= (int)sizeof path)
            continue;

        if (own)
        {
            (void)!chown(path, 0, 0);
            chmod(path, secret ? 0600 : 0644);
        }
        else if (strcmp(e->d_name, "identity.key")) /* that one is made again instead */
            chmod(path, 0644);
    }

    if (d)
        closedir(d);
}

/* Another tool may have made the folder as another user, and being user 0 isn't enough here to pass that. */
void aw_folder(const char *dir, char *what, size_t size)
{
    struct stat st;
    uint8_t had[16], all[16];

    if (stat(dir, &st))
    {
        snprintf(what, size, "can't be read, errno=%d", errno);
        return;
    }

    int n = snprintf(what, size, "user %d, mode %o", (int)st.st_uid, (unsigned)st.st_mode & 07777);

    if (can_write(dir))
        return;

    memset(all, 0xff, sizeof all);

    if (!kernel_get_ucred_caps(-1, had) && !kernel_set_ucred_caps(-1, all))
    {
        int a = chown(dir, 0, 0) ? errno : 0, b = chmod(dir, 0755) ? errno : 0;

        each_file(dir, 1);
        kernel_set_ucred_caps(-1, had);
        n += snprintf(what + n, size - (size_t)n, "; taking it over: %d %d", a, b);
    }

    if (!can_write(dir) && st.st_uid)
    {
        kernel_set_ucred_uid(-1, st.st_uid);

        int a = chmod(dir, 0777) ? errno : 0;

        each_file(dir, 0);
        kernel_set_ucred_uid(-1, 0);
        n += snprintf(what + n, size - (size_t)n, "; opening it up: %d", a);
    }

    snprintf(what + n, size - (size_t)n, can_write(dir) ? "; works now" : "; still can't write there");
}

void aw_root(void)
{
    if (!geteuid())
        return;

    kernel_set_ucred_uid(-1, 0);
    kernel_set_ucred_ruid(-1, 0);
}
#else
#include <stdio.h>

void aw_folder(const char *dir, char *what, size_t size)
{
    (void)dir;
    snprintf(what, size, "not checked");
}

void aw_start(const char *id)
{
    (void)id;
}

void aw_root(void)
{
}
#endif
