/* A pretend console: the real link.c and web.c, with a fake Ghosts behind them.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#define _GNU_SOURCE
#include "link.h"
#include "web.h"
#include "servers.h"
#include "host.h"
#include "rooms.h"
#include "launch.h"
#include "psxnet.h"
#include "lanlist.h"
#include "online.h"
#include <arpa/inet.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static volatile int quit;
const char *const al_folders[] = {NULL};
static const char *sim_apps[2];
int al_rule(int port, const char *plugin, const char *title, int on, char *why, size_t size) { (void)port; snprintf(why, size, "no"); printf("RULE %s %s %d\n", plugin, title, on); fflush(stdout); return 0; }
int al_name(const char *id, char *name, size_t size) { const char *n = !strcmp(id, "CUSA77777") ? "Project CARS\xe2\x84\xa2 2" : !strcmp(id, "CUSA77778") ? "Resident Evil 4" : ""; snprintf(name, size, "%s", n); return n[0] != 0; }
void al_version(const char *id, char *v, size_t size) { snprintf(v, size, "%s", !strcmp(id, "CUSA06014") ? "05.10" : !strcmp(id, "CUSA07202") ? "02.10" : "01.52"); }
const char *al_prepare(const char *word) { printf("PREPARE %s\n", word); fflush(stdout); return getenv("AL_BAD"); }
void dbg(const char *f, ...) { (void)f; }
extern char up_latest[32];
size_t log_recent(char *out, size_t cap) { return (size_t)snprintf(out, cap, "[app] open\n[servers] Modern Warfare Remastered: 7 listed, 7 answered\n[net] joined 9.9.9.2:27016\n"); }
void notify(const char *fmt, ...) { va_list a; va_start(a, fmt); printf("NOTE "); vprintf(fmt, a); puts(""); fflush(stdout); va_end(a); }
int al_list(int port, char *out, size_t size) { (void)port; snprintf(out, size, "<plugins><plugin name=\"XeMo.prx\" loaded=\"true\"/></plugins>"); return 0; }
static int ol_game(char id[10]) { FILE *f = fopen(getenv("OL_GAME"), "r"); id[0] = 0; if (!f) return 0; if (!fgets(id, 10, f)) id[0] = 0; fclose(f); return id[0] != 0; }
static int px_game(char title[10]) { int on = !access(getenv("PX_GAME"), F_OK); strcpy(title, on ? "PPSA38500" : ""); return on; }
const char *lp_launch(const char *game) { char id[10]; if (game[0] == 'o') { const char *no = ol_prepare(game, id); if (!no) { printf("TITLE %s\n", id); fflush(stdout); if (ol_xemo(game)) ol_watch(id, 90); } return no; } printf("LAUNCH %s\n", game); return strcmp(game, "s1") ? NULL : "That game isn't installed, or couldn't be found"; }
int lp_title_open(const char *id) { (void)id; return getenv("RM_OPEN") && !access(getenv("RM_OPEN"), F_OK); }
int lp_fetch(const char *url, const char *head, char *out, size_t size)
{
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons((uint16_t)atoi(getenv("RM_TEST") ? getenv("RM_TEST") : "1")), .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
    char q[400]; int s = socket(AF_INET, SOCK_STREAM, 0), st = -1; size_t n = 0; ssize_t k; out[0] = 0;
    int l = snprintf(q, sizeof q, "GET %s HTTP/1.0\r\nHost: x\r\n%s%s\r\n", strchr(url + 8, '/'), head ? head : "", head ? "\r\n" : "");
    if (!connect(s, (struct sockaddr *)&a, sizeof a) && send(s, q, (size_t)l, MSG_NOSIGNAL) == l)
        while (n + 1 < size && (k = recv(s, out + n, size - 1 - n, 0)) > 0) n += (size_t)k;
    out[n] = 0; close(s); char *b = strstr(out, "\r\n\r\n");
    if (b && n > 12) { st = atoi(out + 9); memmove(out, b + 4, strlen(b + 4) + 1); }
    return st;
}
static int host, frames, replies, pings_in, echoes;
int lp_resolve(const char *h, struct in_addr *o) { return inet_pton(AF_INET, h, o) == 1 ? 0 : -1; }
static void out(const char *k, const char *f, va_list a) { char b[300]; vsnprintf(b, sizeof b, f, a); printf("%s %s\n", k, b); fflush(stdout); }
void lp_log(const char *f, ...) { va_list a; va_start(a, f); out("LOG", f, a); va_end(a); }
void lp_toast(const char *f, ...) { va_list a; va_start(a, f); out("TOAST", f, a); va_end(a); }

static int build(uint8_t *f, const uint8_t *to, uint32_t dst, const char *msg, int len)
{
    memset(f, 0, 42); memcpy(f, to, 6); memcpy(f + 6, lp_my_mac, 6); f[12] = 8;
    f[14] = 0x45; lp_put16(f + 16, (uint16_t)(28 + len)); f[22] = 64; f[23] = 17;
    memcpy(f + 26, &lp_my_ip, 4); memcpy(f + 30, &dst, 4);
    lp_put16(f + 34, 3075); lp_put16(f + 36, 3075); lp_put16(f + 38, (uint16_t)(8 + len));
    memcpy(f + 42, msg, (size_t)len); return 42 + len;
}
static const uint8_t all[6] = {255, 255, 255, 255, 255, 255};
static uint8_t friend_mac[6]; static uint32_t friend_ip;

static void got(const uint8_t *f, int n)
{
    uint8_t r[LP_MAX_FRAME]; uint32_t src; frames++;
    if (f[12] == 0x88) { printf("ADVERT %02x%02x%02x%02x\n", f[20], f[21], f[22], f[23]); fflush(stdout); return; }
    if (f[12] != 8 || f[13]) return;
    memcpy(&src, f + 26, 4);
    if (host && n == 60 && !memcmp(f + 42, "\xff\xff\xff\xffgetinfo", 11))
        lp_send(LP_K_FRAME, r, (size_t)build(r, f + 6, src, "\xff\xff\xff\xffinfoResponse map:mp_prisonbreak", 35));
    else if (!memcmp(f + 42, "\xff\xff\xff\xffinfoResponse", 16)) {
        char ip[16]; inet_ntop(AF_INET, &src, ip, sizeof ip); replies++;
        memcpy(friend_mac, f + 6, 6); friend_ip = src; printf("FOUND %s\n", ip); fflush(stdout);
    } else if (!memcmp(f + 42, "MOVE", 4)) { uint8_t e[LP_MAX_FRAME]; pings_in++; char m[1300]; memcpy(m, f + 42, (size_t)(n - 42)); memcpy(m, "ECHO", 4); lp_send(LP_K_FRAME, e, (size_t)build(e, f + 6, src, m, n - 42)); }
    else if (!memcmp(f + 42, "ECHO", 4)) echoes++;
    else { printf("ODD frame %.*s\n", 20, f + 42); fflush(stdout); }
}

static void *keys(void *x)
{
    char line[200]; (void)x;
    while (fgets(line, sizeof line, stdin)) {
        uint8_t f[LP_MAX_FRAME]; int n;
        if (!strncmp(line, "search", 6)) { n = build(f, all, 0xffffffff, "\xff\xff\xff\xffgetinfo xxx\xcd\xb9 ", 18); printf("SENT %d\n", lp_send(LP_K_FRAME, f, (size_t)n)); }
        else if (!strncmp(line, "play", 4)) { int c = atoi(line + 5); char m[1200] = "MOVE"; echoes = 0; for (int i = 0; i < c; i++) { n = build(f, friend_mac, friend_ip, m, 40 + i % 1100); lp_send(LP_K_FRAME, f, (size_t)n); usleep(2000); } usleep(700000); printf("PLAYED %d of %d\n", echoes, c); }
        else if (!strncmp(line, "spoofmac", 8)) { n = build(f, all, 0xffffffff, "SPOOFMAC", 8); f[11] ^= 1; lp_send(LP_K_FRAME, f, (size_t)n); }
        else if (!strncmp(line, "spoofip", 7)) { n = build(f, all, 0xffffffff, "SPOOFIP!", 8); f[29] ^= 1; lp_send(LP_K_FRAME, f, (size_t)n); }
        else if (!strncmp(line, "badlen", 6)) { n = build(f, all, 0xffffffff, "BADLEN!!", 8); lp_put16(f + 38, 900); lp_send(LP_K_FRAME, f, (size_t)n); }
        else if (!strncmp(line, "tcp", 3)) { n = build(f, all, 0xffffffff, "TCPTCPTC", 8); f[23] = 6; lp_send(LP_K_FRAME, f, (size_t)n); }
        else if (!strncmp(line, "advert", 6)) { memset(f, 0, 26); memcpy(f, all, 6); memcpy(f + 6, lp_my_mac, 6); f[12] = 0x88; f[13] = 0xb5; memcpy(f + 14, "BLP2", 4); f[18] = 1; f[20] = 8; f[21] = 8; f[22] = 8; f[23] = 8; lp_put16(f + 24, 3075); lp_send(LP_K_FRAME, f, 26); }
        else if (!strncmp(line, "flood", 5)) { for (int i = 0; i < 3000; i++) { n = build(f, all, 0xffffffff, "FLOOD", 5); lp_send(LP_K_FRAME, f, (size_t)n); if (i % 20 == 0) usleep(1000);} }
        else if (!strncmp(line, "count", 5)) { printf("COUNT %d\n", frames); frames = 0; }
        else if (!strncmp(line, "quake", 5)) sv_running("PPSA99319");
        else if (!strncmp(line, "padman", 6)) sv_running("PPSA99517");
        else if (!strncmp(line, "xash", 4)) sv_running("PPSA19111");
        else if (!strncmp(line, "title ", 6)) { line[strcspn(line, "\r\n")] = 0; sv_running(line + 6); }
        else if (!strncmp(line, "junk", 4)) { for (int k = 0; k < 20; k++) for (int i = 0; i < 12; i++) { uint8_t j[300]; lp_random(j, sizeof j); lp_send((uint8_t)i, j, (size_t)(k * 15)); } printf("JUNKED\n"); }
        fflush(stdout);
    }
    quit = 1; return 0;
}

int main(int c, char **v)
{
    if (c < 4) return 2;
    lp_web_port = atoi(v[2]); host = atoi(v[3]);
    if (getenv("LP_PORT_FILE")) lp_port_file = getenv("LP_PORT_FILE");
    lp_log_dir = v[1]; if (lp_start(v[1])) return 1;
    { static char sp[300]; snprintf(sp, sizeof sp, "%s/servers.txt", v[1]); sv_saved_path = sp; }
    ll_found("Call of Duty(R): Ghosts", "01.21"); ll_found("Call of Duty: Modern Warfare Remastered", "01.15"); ll_found("Call of Duty: Black Ops III", "01.33"); ll_found("Dying Light 2 Stay Human", "01.02"); ll_found("F1 22", "");
    lp_set_game(getenv("SIM_GAME") ? getenv("SIM_GAME") : "Call of Duty: Ghosts");
    if (getenv("RM_FILE")) rm_playtendoh = getenv("RM_FILE");
    if (getenv("FR_TEST")) { router_test_port = atoi(getenv("FR_TEST")); fr_port = atoi(getenv("FR_PORT")); }
    if (getenv("PX_PORT")) { px_port = atoi(getenv("PX_PORT")); px_loader_port = atoi(getenv("PX_LOADER")); px_files[0] = getenv("PX_FILE"); px_pid_file = getenv("PX_PID"); px_open_game = px_game; px_tick_ms = 100; px_grace_s = 2; pthread_t pw; pthread_create(&pw, 0, px_watch, (void *)(uintptr_t)&quit); }
    if (getenv("OL_HIDDEN")) ol_hidden = getenv("OL_HIDDEN");
    if (getenv("OL_APPS")) { sim_apps[0] = getenv("OL_APPS"); ol_apps = sim_apps; ol_places[0] = getenv("OL_PLUGIN"); ol_places[1] = NULL; ol_home = getenv("OL_HOME"); ol_open_game = ol_game; ol_note = getenv("OL_NOTE"); ol_second = 20; ol_resume(); }
    lp_home_ip = inet_addr("192.168.1.50");
    if (getenv("UP_LATEST")) snprintf(up_latest, sizeof up_latest, "%s", getenv("UP_LATEST"));
    fr_start(htonl(INADDR_LOOPBACK));
    if (getenv("SV_TEST")) { sv_allow_private = 1; sv_master_override = "127.0.0.1"; sv_codx_port = 18080; sv_settle_ms = 300; sv_quake_dir = getenv("SV_TEST"); static char wop[300]; snprintf(wop, sizeof wop, "%s/wop", getenv("SV_TEST")); sv_wop_dir = wop; static char xa[300]; snprintf(xa, sizeof xa, "%s/xash", getenv("SV_TEST")); sv_xash_dir = xa; static char iq[300]; snprintf(iq, sizeof iq, "%s/ioq3", getenv("SV_TEST")); sv_ioq3_dir = iq; sv_late_secs = 1; }
    pthread_t w, k; pthread_create(&w, 0, lp_web_thread, (void *)(uintptr_t)&quit); pthread_create(&k, 0, keys, 0);
    while (!quit) {
        int s = lp_ready() ? lp_connect(&quit) : -1; time_t last = 0;
        if (s < 0) { usleep(300000); continue; }
        printf("ONLINE %02x:%02x:%02x:%02x:%02x:%02x\n", lp_my_mac[0], lp_my_mac[1], lp_my_mac[2], lp_my_mac[3], lp_my_mac[4], lp_my_mac[5]); fflush(stdout);
        while (!quit && !lp_restart_wanted()) {
            uint8_t p[LP_MAX_PKT], b[LP_MAX_BODY]; struct pollfd f = {s, POLLIN, 0};
            if (poll(&f, 1, 200) > 0) { ssize_t n = recv(s, p, sizeof p, 0); int r = n < 0 ? -1 : lp_receive(p, (size_t)n, b); if (r == -2) break; if (n < 0) usleep(50000); if (r >= 24) got(b, r); }
            if (time(0) != last) { last = time(0); lp_tick(); }
        }
        lp_disconnect(); close(s);
    }
    fr_stop(); pthread_join(w, 0); return 0;
}
