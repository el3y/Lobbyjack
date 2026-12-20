/* Runs the real online.c and autoload.c for together.py. SPDX-License-Identifier: GPL-3.0-or-later */
#include "autoload.h"
#include "online.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static const char *apps[2], *open_file;
int al_name(const char *id, char *name, size_t size) { (void)id; snprintf(name, size, "%s", ""); return 0; }
void al_version(const char *id, char *v, size_t size) { (void)id; snprintf(v, size, "%s", !strcmp(id, "CUSA06014") ? "05.10" : "01.52"); }
#include <pthread.h>
#include <stdarg.h>
void dbg(const char *f, ...) { va_list a; va_start(a, f); printf("DBG "); vprintf(f, a); puts(""); fflush(stdout); va_end(a); }
void notify(const char *f, ...) { va_list a; va_start(a, f); printf("NOTE "); vprintf(f, a); puts(""); fflush(stdout); va_end(a); }
static int game(char id[10]) { FILE *f = fopen(open_file, "r"); id[0] = 0; if (!f) return 0; if (!fgets(id, 10, f)) id[0] = 0; fclose(f); return id[0] != 0; }
int main(int c, char **v)
{
    static char json[28800]; char line[64], id[10], why[160];
    if (c < 4) return 2;
    static char p[5][200]; const char *n[] = {"apps", "usb", "hen", "open", "note"};
    for (int i = 0; i < 5; i++) snprintf(p[i], sizeof p[i], "%s/%s", v[1], n[i]);
    ol_port = atoi(v[2]); apps[0] = p[0]; ol_apps = apps; ol_places[0] = p[1]; ol_places[1] = p[2]; ol_places[2] = NULL; ol_home = p[2]; open_file = p[3]; ol_open_game = game; ol_note = p[4]; ol_second = 20; ol_klog = atoi(v[3]); static char cr[200]; snprintf(cr, sizeof cr, "%s/crash", v[1]); ol_crash = cr;
    ol_resume();
    static volatile int never = 0; pthread_t kt; pthread_create(&kt, 0, ol_klog_thread, (void *)&never);
    while (fgets(line, sizeof line, stdin))
    {
        line[strcspn(line, "\n")] = 0;
        if (!strcmp(line, "json")) { ol_json(json, sizeof json); printf("JSON %s\n", json); }
        else if (!strncmp(line, "cod ", 4)) printf("COD %d\n", al_ask(ol_port, "CoD-x.sprx", line + 4, why, sizeof why));
        else { const char *no = ol_prepare(line, id); if (!no && ol_plugin(line)) ol_watch(id, 60); printf("PLAY %s\n", no ? no : id); }
        fflush(stdout);
    }
    return 0;
}
