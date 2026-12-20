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
#include "process.h"
#include "launch.h"
#include "log.h"

int bl_own_process;

int bl_other_copy_running(void)
{
    for (int attempt = 0; attempt < 5; attempt++)
    {
        int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;

        if (s < 0)
            return 0;

        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);

        struct sockaddr_in sa;
        memset(&sa, 0, sizeof sa);
        sa.sin_family = AF_INET;
        sa.sin_len = sizeof sa;
        sa.sin_port = htons(CONTROL_PORT);

        int free_port = bind(s, (struct sockaddr *)&sa, sizeof sa) == 0;
        close(s);

        if (free_port)
            return 0;

        s = socket(AF_INET, SOCK_STREAM, 0);

        if (s < 0)
            return 0;

        inet_pton(AF_INET, "127.0.0.1", &sa.sin_addr);

        struct timeval tv = {2, 0};
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);

        char reply[16] = {0};
        int ours = connect(s, (struct sockaddr *)&sa, sizeof sa) == 0 && send(s, "ping", 4, 0) == 4 &&
                   recv(s, reply, sizeof reply - 1, 0) > 0 && !strncmp(reply, "pong", 4);

        close(s);

        if (!ours)
            return 0;

        dbg("[boot] another Lobbyjack still holds the control port; asking it again to stop");
        kill_previous();
    }

    return 1;
}

void kill_previous(void)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);

    if (s < 0)
        return;

    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_len = sizeof sa;
    sa.sin_port = htons(CONTROL_PORT);

    inet_pton(AF_INET, "127.0.0.1", &sa.sin_addr);

    struct timeval tv = {2, 0};
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);

    if (connect(s, (struct sockaddr *)&sa, sizeof sa) == 0)
    {
        (void)!send(s, "kill", 4, 0);

        char b[16];
        (void)!recv(s, b, sizeof b, 0);
        dbg("[boot] asked a previous instance to exit");
        close(s);
        sleep(3);
    }
    else
        close(s);
}

static uint8_t *bl_proc_table(size_t *len)
{
    int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PROC, 0};

    for (int attempt = 0; attempt < 2; attempt++)
    {
        size_t want = 0;

        if (sysctl(mib, 4, NULL, &want, NULL, 0) != 0 || !want)
            return NULL;

        want += want / 4;

        uint8_t *buf = malloc(want);

        if (!buf)
            return NULL;

        if (sysctl(mib, 4, buf, &want, NULL, 0) == 0)
        {
            *len = want;
            return buf;
        }

        int why = errno;
        free(buf);

        if (why != ENOMEM)
            return NULL;
    }

    return NULL;
}

static struct kinfo_proc *bl_proc_next(uint8_t *tab, size_t len, size_t *off)
{
    static const size_t need = offsetof(struct kinfo_proc, ki_comm) + sizeof((struct kinfo_proc *)0)->ki_comm;

    if (*off + sizeof(int) > len)
        return NULL;

    struct kinfo_proc *ki = (struct kinfo_proc *)(tab + *off);

    if (ki->ki_structsize <= 0 || (size_t)ki->ki_structsize < need || *off + (size_t)ki->ki_structsize > len)
        return NULL;

    *off += (size_t)ki->ki_structsize;
    return ki;
}

static void bl_proc_comm(const struct kinfo_proc *ki, char *out, size_t n)
{
    size_t k = sizeof ki->ki_comm < n - 1 ? sizeof ki->ki_comm : n - 1;

    memcpy(out, ki->ki_comm, k);
    out[k] = 0;
}

static int bl_proc_count(uint8_t *tab, size_t len, const char *name, pid_t except)
{
    size_t off = 0;
    int n = 0;
    struct kinfo_proc *ki;

    while ((ki = bl_proc_next(tab, len, &off)) != NULL)
    {
        char comm[sizeof ki->ki_comm + 1];
        bl_proc_comm(ki, comm, sizeof comm);

        if (ki->ki_pid != except && !strcmp(comm, name))
            n++;
    }

    return n;
}

// true when this file was loaded into a game as a plugin instead of on its own.
// both signs must agree, because a payload can inherit its launcher's title
int bl_inside_game(void)
{
    uint8_t info[1024] = {0};
    size_t len = 0, off = 0;
    pid_t me = getpid();

    if (sceKernelGetAppInfo(me, info) != 0 || (memcmp(info + 16, "CUSA", 4) && memcmp(info + 16, "PPSA", 4)))
        return 0;

    uint8_t *tab = bl_proc_table(&len);
    struct kinfo_proc *ki;
    int game = 0;

    while (tab && (ki = bl_proc_next(tab, len, &off)) != NULL)
        if (ki->ki_pid == me)
        {
            char comm[sizeof ki->ki_comm + 1];

            bl_proc_comm(ki, comm, sizeof comm);
            game = !strncmp(comm, "eboot", 5);
            break;
        }

    free(tab);

    return game;
}

// the title of any game that is open, even one that uses no network
static int game_comm(const char *comm, const uint8_t *app)
{
    const char *end = strrchr(comm, '.');

    /* PS4 games can go on to a program of another name, such as default_mp.elf */
    return !strncmp(comm, "eboot", 5) || (!memcmp(app, "CUSA", 4) && end && !strcmp(end, ".elf"));
}

static int open_title(char title[10], int ours)
{
    size_t len = 0, off = 0;
    uint8_t *tab = bl_proc_table(&len);
    struct kinfo_proc *ki;
    int found = 0;

    title[0] = 0;

    while (tab && !found && (ki = bl_proc_next(tab, len, &off)) != NULL)
    {
        uint8_t info[1024] = {0};
        char comm[sizeof ki->ki_comm + 1];

        bl_proc_comm(ki, comm, sizeof comm);

        if (ki->ki_pid == getpid() || sceKernelGetAppInfo(ki->ki_pid, info) != 0 || !game_comm(comm, info + 16))
            continue;

        found = (!memcmp(info + 16, "CUSA", 4) || !memcmp(info + 16, "PPSA", 4)) &&
                (memcmp(info + 16, LP_APP_ID, 9) == 0) == ours;

        if (found)
            snprintf(title, 10, "%.9s", (char *)info + 16);
    }

    free(tab);

    return found;
}

// the process and program an open game is in now, or 0
pid_t bl_game_program(const char *id, char *program, size_t size)
{
    size_t len = 0, off = 0;
    uint8_t *tab = bl_proc_table(&len);
    struct kinfo_proc *ki;
    pid_t pid = 0;

    while (tab && !pid && (ki = bl_proc_next(tab, len, &off)) != NULL)
    {
        uint8_t info[1024] = {0};
        char comm[sizeof ki->ki_comm + 1];

        bl_proc_comm(ki, comm, sizeof comm);

        if (ki->ki_pid != getpid() && !sceKernelGetAppInfo(ki->ki_pid, info) && !memcmp(info + 16, id, 9) && game_comm(comm, info + 16))
        {
            pid = ki->ki_pid;
            snprintf(program, size, "%s", comm);
        }
    }

    free(tab);

    return pid;
}

int bl_open_game(char title[10])
{
    return open_title(title, 0);
}

// our own program, which is not a game
int bl_app_open(void)
{
    char title[10];

    return open_title(title, 1);
}

void bl_name_process(void)
{
    char was[sizeof((struct kinfo_proc *)0)->ki_comm + 1] = "?";
    size_t len = 0, off = 0;
    pid_t me = getpid();
    uint8_t *tab = bl_proc_table(&len);

    if (!tab)
    {
        dbg("[boot] could not read the process table; leaving the process name alone");
        return;
    }

    struct kinfo_proc *ki;

    while ((ki = bl_proc_next(tab, len, &off)) != NULL)
        if (ki->ki_pid == me)
        {
            bl_proc_comm(ki, was, sizeof was);
            break;
        }
    int twins = bl_proc_count(tab, len, was, me);

    if (!strcmp(was, BL_PROCESS_NAME))
    {
#if BL_PLATFORM == 4
        static const char host[] = "ScePartyDaemon";

        if (!bl_proc_count(tab, len, host, me))
        {
            sceKernelSetProcessName(host);
            dbg("[boot] pid %d was renamed %s by an earlier build; its name %s is back", (int)me, BL_PROCESS_NAME,
                host);

            free(tab);

            return;
        }
#endif

        dbg("[boot] pid %d already carries the name %s", (int)me, BL_PROCESS_NAME);
        bl_own_process = 1;
    }
    else if (!strncmp(was, "Sce", 3) && !twins)
    {
        dbg("[boot] running inside system process '%s' (pid %d); its name is left alone", was, (int)me);
    }
    else
    {
        sceKernelSetProcessName(BL_PROCESS_NAME);
        bl_own_process = 1;
        dbg("[boot] process '%s' (pid %d, %d other%s of that name) renamed to %s", was, (int)me, twins,
            twins == 1 ? "" : "s", BL_PROCESS_NAME);
    }

    free(tab);
}

// kills older BetterLAN copies still running after an update
void bl_end_older_instances(void)
{
    if (!bl_own_process)
        return;

    size_t len = 0, off = 0;
    uint8_t *tab = bl_proc_table(&len);

    if (!tab)
    {
        dbg("[boot] could not read the process table, errno=%d", errno);
        return;
    }

    pid_t me = getpid();
    struct timeval mine = {0, 0};
    int found = 0;
    struct kinfo_proc *ki;

    while ((ki = bl_proc_next(tab, len, &off)) != NULL)
        if (ki->ki_pid == me)
        {
            mine = ki->ki_start;

            found = 1;
            break;
        }
    if (!found)
    {
        free(tab);

        dbg("[boot] not in the process table; not ending anything");

        return;
    }

    off = 0;

    while ((ki = bl_proc_next(tab, len, &off)) != NULL)
    {
        char comm[sizeof ki->ki_comm + 1];
        bl_proc_comm(ki, comm, sizeof comm);

        if (ki->ki_pid <= 1 || ki->ki_pid == me || strcmp(comm, BL_PROCESS_NAME))
            continue;

        if (!timercmp(&ki->ki_start, &mine, <))
            continue;

        if (kill(ki->ki_pid, SIGKILL) == 0)
            dbg("[boot] ended an older %s, pid %d", BL_PROCESS_NAME, (int)ki->ki_pid);
        else
            dbg("[boot] could not end older %s pid %d, errno=%d", BL_PROCESS_NAME, (int)ki->ki_pid, errno);
    }

    free(tab);
}

/* Ends every other Lobbyjack, however old and whatever process we run in. Only for when one is
 * known to be stuck: it holds the menu port but won't answer or let go. A game crashing while
 * Lobbyjack was busy with it can leave the old copy like that, and then reopening Lobbyjack
 * showed "Starting" for good, because every attempt reached the stuck copy instead of the new one.
 * bl_end_older_instances can't cover that: it only works when we have a process of our own, and
 * only ends copies started before ours. */
void bl_end_other_copies(void)
{
    size_t len = 0, off = 0;
    uint8_t *tab = bl_proc_table(&len);
    pid_t me = getpid();
    struct kinfo_proc *ki;

    if (!tab)
    {
        dbg("[boot] could not read the process table to end a stuck copy, errno=%d", errno);
        return;
    }

    while ((ki = bl_proc_next(tab, len, &off)) != NULL)
    {
        char comm[sizeof ki->ki_comm + 1];
        bl_proc_comm(ki, comm, sizeof comm);

        if (ki->ki_pid <= 1 || ki->ki_pid == me || strcmp(comm, BL_PROCESS_NAME))
            continue;

        if (kill(ki->ki_pid, SIGKILL) == 0)
            dbg("[boot] ended a stuck %s, pid %d", BL_PROCESS_NAME, (int)ki->ki_pid);
        else
            dbg("[boot] could not end stuck %s pid %d, errno=%d", BL_PROCESS_NAME, (int)ki->ki_pid, errno);
    }

    free(tab);
}
