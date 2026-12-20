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
#include "notify.h"
#include "proxy.h"
#include "log.h"
#include "net.h"
#include "link.h"
#include "web.h"
#include "psxnet.h"
#include "discovery.h"
#include "capture.h"
#include "arp.h"
#include "inject.h"
#include "identity.h"
#include "control.h"
#include "process.h"
#include "autoload.h"
#include "online.h"
#include "overlay.h"
#include "host.h"
#include "launch.h"

#define KEEPALIVE_SEC    10
#define RECONNECT_SEC    3

#define MAX_PORTS 160

uint8_t local_mac[6];
char ifname[IFNAMSIZ];
uint32_t primary_ip_be = 0;
uint32_t primary_broadcast_be = 0;
uint32_t primary_mask_be = 0;
uint32_t seg_self_be = 0;
uint16_t ip_ident = 1;

int sock_fd = -1;
volatile int link_up = 0;
volatile int quit = 0;
static time_t link_since = 0;

unsigned long stat_cap = 0, stat_inj = 0, stat_rx_all = 0;
unsigned long stat_tx_drop = 0, stat_inj_drop = 0, stat_reconnects = 0;
struct queue_stats game_queue, relay_queue;

static void *heartbeat_thread(void *arg)
{
    (void)arg;

    unsigned long last_tx = 0, last_rx = 0;
    time_t told = 0;

    while (!quit)
    {
        for (int i = 0; i < KEEPALIVE_SEC && !quit; i++)
        {
            sleep(1);

            // the discovery thread scans while a relay is connected
            if (!link_up && i % 3 == 0)
                auto_scan();

            send_identity();

            /* Says in the log when the menu is stuck on one request, and which. Nothing is ended
             * here -- a game may still be playing over the relay -- but the next start (opening
             * the program again) ends this copy, and the log says what wedged it. */
            time_t busy = lp_web_busy;

            if (busy && time(NULL) - busy >= 20 && told != busy)
            {
                told = busy;
                dbg("[watchdog] the menu has been stuck for %lds on: %s", (long)(time(NULL) - busy),
                    lp_web_busy_what[0] ? lp_web_busy_what : "(a request still arriving)");
            }

            if (link_up)
            {
                lp_tick();

                if (lp_restart_wanted())
                    link_up = 0;
            }
        }

        if (quit)
            break;

        if (link_up)
            dbg(BL_HEARTBEAT_FORMAT, link_since ? (unsigned long)(time(NULL) - link_since) : 0, stat_cap,
                (stat_cap - last_tx) / KEEPALIVE_SEC, stat_inj, (stat_inj - last_rx) / KEEPALIVE_SEC, stat_reconnects);

        last_tx = stat_cap;
        last_rx = stat_inj;

        if (link_up)
            dbg("[latency] socket queue us: game avg=%lu max=%lu worst=%lu n=%lu relay avg=%lu "
                "max=%lu worst=%lu n=%lu; stall us capture=%lu inject=%lu; drops tx=%lu inj=%lu",
                game_queue.count ? game_queue.total_us / game_queue.count : 0, game_queue.max_us,
                game_queue.window_max_us, game_queue.count,
                relay_queue.count ? relay_queue.total_us / relay_queue.count : 0, relay_queue.max_us,
                relay_queue.window_max_us, relay_queue.count, stall_cap_us, stall_inj_us, stat_tx_drop, stat_inj_drop);

        game_queue.window_max_us = relay_queue.window_max_us = 0;
        stall_cap_us = stall_inj_us = 0;
    }

    return NULL;
}

void lp_log(const char *fmt, ...)
{
    char text[400];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    dbg("%s", text);
}

void lp_toast(const char *fmt, ...)
{
    char text[400];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    notify("%s", text);
}

// both tools claim the same 10.13.x.x addresses, so only one may run
static int betterlan_running(void)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a;
    struct timeval tv = {2, 0};
    char reply[8] = {0};

    if (s < 0)
        return 0;

    memset(&a, 0, sizeof a);
    a.sin_len = sizeof a;
    a.sin_family = AF_INET;
    a.sin_port = htons(BETTERLAN_CONTROL_PORT);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);

    int yes = connect(s, (struct sockaddr *)&a, sizeof a) == 0 && send(s, "ping", 4, MSG_NOSIGNAL) == 4 &&
              recv(s, reply, sizeof reply - 1, 0) > 0 && !strncmp(reply, "pong", 4);

    close(s);

    return yes;
}

// takes on the MAC and address the relay chose; the console's real MAC stays private
static void take_identity(void)
{
    char t[INET_ADDRSTRLEN] = "?";

    memcpy(local_mac, lp_my_mac, 6);

    if (seg_self_be == lp_my_ip)
        return;

    if (seg_self_be)
        del_ifalias(ifname, seg_self_be);

    seg_self_be = lp_my_ip;
    inet_ntop(AF_INET, &seg_self_be, t, sizeof t);
    add_ifalias(ifname, t);
}

static void bl_leave(void)
{
    log_close();
    pthread_mutex_lock(&log_lock);

    if (log_fd >= 0)
        close(log_fd);

    log_fd = -1;
    pthread_mutex_unlock(&log_lock);

    if (bl_own_process)
        _exit(0);

    pthread_exit(NULL);
}

// shows the menu on the TV, on a thread of its own so nothing waits for it
static void *show_menu(void *arg)
{
    const char *home = arg;
    char id[10];

    sleep(2);

    if (bl_app_open())
        return NULL; // the program has its own screens

    if (bl_open_game(id))
        return NULL; // the pop-up, the buttons and the phone open it when it's wanted

    for (int i = 1; i <= 3 && !quit && !lp_tv_views; i++)
    {
        lp_show_menu();

        for (int s = 0; s < 8 && !quit && !lp_tv_views; s++)
            sleep(1);
    }

    if (!lp_tv_views && !quit)
        notify("The menu didn't open here. Use http://%s:%d on your phone", home, LP_WEB_PORT);

    dbg("[menu] TV menu %s", lp_tv_views ? "loaded" : "did not load");

    return NULL;
}

int main(void)
{
    if (bl_inside_game())
    {
        // do nothing at all in here, and never return: leaving could close the game
        notify("Lobbyjack isn't a plugin. Start it from Payloads instead");

        for (;;)
            sleep(60);
    }

    mkdir(LP_DIR, 0755);
    chmod(LP_DIR, 0755); // so a file manager can fetch the log; the key and settings stay closed
    log_init();
    signal(SIGPIPE, SIG_IGN);
    setvbuf(stdout, NULL, _IONBF, 0);

    dbg("[boot] Lobbyjack " LP_RELEASE ", built on BetterLAN by ItsJokerZz");

    dbg("[boot] user %d", (int)geteuid());
    bl_name_process();
    kill_previous();
    bl_end_older_instances();

    if (bl_other_copy_running() || betterlan_running())
    {
        dbg("[boot] another copy, or BetterLAN, is already running");
        notify("Lobbyjack: stop BetterLAN or the other copy first");
        sleep(1);
        bl_leave();
    }

    sceKernelLoadStartModule("/system/common/lib/libSceNet.sprx", 0, NULL, 0, NULL, NULL);

    if (discover_iface() != 0)
    {
        dbg("[boot] no network interface available");
        notify("Lobbyjack: connect this console to a network first");
        sleep(1);
        bl_leave();
    }

    memset(local_mac, 0, 6); // never used or sent; the relay gives out a made-up one

    if (lp_start(LP_DIR) != 0)
    {
        dbg("[boot] no secure random numbers available");
        notify("Lobbyjack could not start, see its log");
        sleep(1);
        bl_leave();
    }

    static char home[INET_ADDRSTRLEN] = "?";

    inet_ntop(AF_INET, &primary_ip_be, home, sizeof home);
    notify("Lobbyjack menu: http://%s:%d", home, LP_WEB_PORT);

    fr_start(primary_ip_be);
    lp_home_ip = primary_ip_be;

    pthread_t services[4], menu;
    int started[4] = {0}, menu_on = pthread_create(&menu, NULL, lp_web_thread, (void *)(uintptr_t)&quit) == 0;
    void *(*fns[3])(void *) = {control_thread, heartbeat_thread, garp_thread};

    for (int i = 0; i < 3; i++)
        started[i] = pthread_create(&services[i], NULL, fns[i], NULL) == 0;

    pthread_t tv, al, px, ov;

    if (pthread_create(&ov, NULL, ov_thread, (void *)(uintptr_t)&quit) == 0)
        pthread_detach(ov);

    pthread_t kl;

    if (pthread_create(&kl, NULL, ol_klog_thread, (void *)(uintptr_t)&quit) == 0)
        pthread_detach(kl);

    px_open_game = bl_open_game;

    if (pthread_create(&px, NULL, px_watch, (void *)(uintptr_t)&quit) == 0)
        pthread_detach(px);

    ol_open_game = bl_open_game;
    ol_resume();

    up_check(); /* check GitHub for a newer release, notify once (its own thread) */

    if (pthread_create(&al, NULL, al_thread, NULL) == 0)
        pthread_detach(al);

    if (menu_on && pthread_create(&tv, NULL, show_menu, home) == 0)
        pthread_detach(tv);

    int lost = 0;

    while (!quit)
    {
        sock_fd = lp_ready() ? lp_connect(&quit) : -1;

        if (sock_fd < 0)
        {
            for (int i = 0; i < RECONNECT_SEC && !quit; i++)
                sleep(1);

            continue;
        }

        take_identity();
        link_up = 1;
        link_since = time(NULL);

        if (lost)
            notify(BL_NOTIFY_RECONNECTED);

        lost = 0;

        pthread_t tc, ti, td;
        int ri = pthread_create(&ti, NULL, inject_thread, NULL);
        int rc = ri ? ri : pthread_create(&tc, NULL, capture_thread, NULL);
        int rd = ri || rc ? -1 : pthread_create(&td, NULL, discovery_thread, NULL);

        if (ri || rc || rd)
        {
            dbg("[main] worker startup failed errno=%d", ri ? ri : rc ? rc : rd);
            link_up = 0;
        }

        if (!ri)
            pthread_join(ti, NULL);

        link_up = 0;

        if (!rc)
            pthread_join(tc, NULL);

        if (!rd)
            pthread_join(td, NULL);

        int asked = lp_restart_wanted();

        auto_close();
        lp_disconnect();
        proxy_cleanup(); // nobody from the last room stays reachable
        pthread_mutex_lock(&auto_lock);
        memset(auto_peers, 0, sizeof auto_peers);
        memset(&auto_wanted, 0, sizeof auto_wanted);
        pthread_mutex_unlock(&auto_lock);
        close(sock_fd);
        sock_fd = -1;

        if (!quit && !asked)
        {
            lost = 1;
            stat_reconnects++;
            notify(BL_NOTIFY_DISCONNECTED);
            sleep(RECONNECT_SEC);
        }
    }

    fr_stop(); // closes the port on the router too

    for (int i = 0; i < 3; i++)
        if (started[i])
            pthread_join(services[i], NULL);

    if (menu_on)
        pthread_join(menu, NULL);

    proxy_cleanup();

    if (seg_self_be)
        del_ifalias(ifname, seg_self_be);

    bl_leave();

    return 0;
}
