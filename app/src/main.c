/* Lobbyjack's own program: the screens.
 *
 * Copyright (C) 2026 El3y and Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Everything that touches a game, a room or a server happens in the payload. This
 * draws what the payload says and sends it what the player picks.
 */
#include "draw.h"
#include "qr.h"
#include "json.h"
#include "net.h"
#include "../../include/launch.h"

#include <stdio.h>
#include <unistd.h>

enum { CODX, GAMES, PSXNET, XEMONET, EMUS, RECOMP, LAN, LIST, FRIENDS, SETTINGS, THANKS, TABS };
enum { NONE, PLAY, FORGET, START, NXJOIN, HOST, HOSTIP, JOINCODE, ENDFRIENDS, KICK, BAN, JOINROOM, JOINPRIVATE, CREATE, LEAVE,
       RELAY, NAME, MAXPLAYERS, PX_START, PX_STOP, PX_PLAY, THEME, ICON, NOPICTURE, OPEN, EMPTY, SAY, INVITE, ACCEPT, SVCOFF };

#define ROWS 130
#define SUBS 12 /* the most sub-tabs any tab has */

struct row
{
    char name[72], status[48], right[172], tag[24], detail[900], addr[48], arg[8];
    int icon, face, dim, locked, id, warn, look, qr, fav; /* qr: 1 + which in qrs */
    char pic[17], ask[48];
    struct { char label[28]; int act; } btn[3];
    int nbtn;
};

static struct row rows[ROWS];
static int tab_busy[SUBS]; /* players in each sub-tab's game, -1 when not known */
static int nrows, tab, sub[TABS], sel, top, panel, button, filter, max_friends = 4; /* filter: 0 servers with players, 1 all, 2 only ones with room */
static char chosen[120]; /* which row is picked, so it stays picked when a list moves */
static char foot[160], said[220];
static uint64_t said_until;
static char nick[40], place[40];
static int busy_list;
static int my_theme, my_look, pick_x, pick_y, pick_shape, pick_colour;
static char my_pic[17];
static uint64_t look_held; /* just changed here, so don't go back to what the payload said before */

static const char *const tabs[TABS] = {"CoD-x", "Games", "PSXNet", "XeMoNet", "Emulators", "Recomp", "LAN rooms", "Game list", "Friends", "Settings", "Thanks"};

static const char *subs[3][SUBS] = {{"Ghosts", "Advanced Warfare", "MW Remastered", "Black Ops III"},
                                 {"Los Santos Online", "Quake III", "Open Arena", "Team Arena", "Q3 Classic", "Elite Force", "Padman", "Half-Life", "Counter-Strike", "Fortnite", "Minecraft", "Setup"},
                                 {"RetroArch", "Switch", "Xbox 360", "PS3", "Dreamcast"}};
static const int nsubs[3] = {4, 12, 5};
enum { G_LSO = 0, G_FN = 9, G_MC = 10, G_SETUP = 11 }; /* GAMES sub-tabs that aren't server-browser games */

static const char *codx_ids[4] = {"iw6", "s1", "h1", "t7"};            /* CoD-x server-browser games */
static const char *game_ids[SUBS] = {"", "q3", "oa", "ta", "q3c", "ef", "wop", "hl", "cs", "", "", ""}; /* Games subs, in the order of subs[1] */
static const char *emu_ids[5] = {"ra", "nx", "x360", "", ""};

/* Only CoD-x, Games and Emulators have a sub-menu row. These keep that test tied to the tab
 * by name, so reordering the tabs can't make a positional index point at the wrong one.
 * sub_row() picks the subs[]/nsubs[] slot: 0 for CoD-x, 1 for Games, 2 for Emulators. */
static int has_subs(void) { return tab == CODX || tab == GAMES || tab == EMUS; }
static int sub_row(void) { return tab == CODX ? 0 : tab == GAMES ? 1 : 2; }
/* Is the current sub a server-browser game (CoD-x games, or Quake in Games)? */
/* Black Ops III (t7) has no Lobbyjack server list - it's joined in BOIII's own in-game browser. */
static int is_bo3(void) { return tab == CODX && !strcmp(codx_ids[sub[CODX]], "t7"); }
static int server_sub(void) { return (tab == CODX && codx_ids[sub[CODX]][0] && !is_bo3()) || (tab == GAMES && game_ids[sub[GAMES]][0]); }

/* ---- pop-ups ---- */
enum { M_NONE, M_ASK, M_KEYS, M_THEME, M_ICON };
static struct
{
    int kind, at, choices, act, big;
    char title[80], body[900], choice[2][40];
} modal;
static struct row held; /* the row a pop-up is about */
static struct { char label[60], text[260]; int max, secret, act, shift, symbols, x, y, optional; } keys;
static char first_answer[40];

static void say(const char *s)
{
    snprintf(said, sizeof said, "%s", s);
    said_until = plat_ms() + 7000;
}

static void ask(int act, const char *title, const char *body, const char *yes, const char *no, int at)
{
    modal.kind = M_ASK;
    modal.act = act;
    modal.at = at;
    modal.choices = yes ? 2 : 1;
    snprintf(modal.title, sizeof modal.title, "%s", title);
    snprintf(modal.body, sizeof modal.body, "%s", body);
    snprintf(modal.choice[0], sizeof modal.choice[0], "%s", yes ? yes : no);
    snprintf(modal.choice[1], sizeof modal.choice[1], "%s", no);
}

static void type(int act, const char *label, const char *text_now, int max, int secret, int optional)
{
    memset(&keys, 0, sizeof keys);
    modal.kind = M_KEYS;
    keys.act = act;
    keys.max = max;
    keys.secret = secret;
    keys.optional = optional;
    keys.y = 1;
    snprintf(keys.label, sizeof keys.label, "%s", label);
    snprintf(keys.text, sizeof keys.text, "%s", text_now);
}

/* ---- what each tab shows ---- */
static struct row *add(const char *key, const char *name)
{
    static struct row spare;
    struct row *r = nrows < ROWS ? &rows[nrows++] : &spare;

    memset(r, 0, sizeof *r);
    r->icon = -1;
    snprintf(r->addr, sizeof r->addr, "%s", key);
    snprintf(r->name, sizeof r->name, "%s", name);

    return r;
}

static void act(struct row *r, int what, const char *label)
{
    r->btn[r->nbtn].act = what;
    snprintf(r->btn[r->nbtn++].label, sizeof r->btn[0].label, "%s", label);
}

static struct row *info(const char *name, const char *status, int icon, const char *detail)
{
    struct row *r = add(name, name);

    r->icon = icon;
    snprintf(r->status, sizeof r->status, "%s", status);
    snprintf(r->detail, sizeof r->detail, "%s", detail);

    return r;
}

static const char *game_name(const char *id)
{
    return !strcmp(id, "iw6") ? "Ghosts" : !strcmp(id, "s1") ? "Advanced Warfare" : !strcmp(id, "h1") ? "MW Remastered" : !strcmp(id, "t7") ? "Black Ops III" : !strcmp(id, "q3") ? "Quake III" : !strcmp(id, "wop") ? "World of Padman" : !strcmp(id, "oa") ? "Open Arena" : !strcmp(id, "ta") ? "Team Arena" : !strcmp(id, "q3c") ? "Quake III Classic"
         : !strcmp(id, "ef") ? "Elite Force" : !strcmp(id, "hl") ? "Half-Life" : !strcmp(id, "cs") ? "Counter-Strike"
         : !strcmp(id, "gta6") ? "GTA VI" : !strcmp(id, "ra") ? "RetroArch" : !strcmp(id, "dc") ? "PSFlyCast" : !strcmp(id, "ps3") ? "PS5SX3" : !strcmp(id, "x360") ? "PS5X360" : "Playtendoh";
}

/* The game version CoD-x needs, shown on each server so you know what to be on. "" if none. */
static const char *game_version(const char *id)
{
    return !strcmp(id, "iw6") ? "1.21" : !strcmp(id, "s1") ? "1.24" : !strcmp(id, "h1") ? "1.15" : !strcmp(id, "t7") ? "1.33" : "";
}

static void starts(struct row *r, const char *id)
{
    char b[28];

    snprintf(b, sizeof b, "Start %s", !strcmp(id, "s1") ? "Adv. Warfare" : game_name(id));
    snprintf(r->arg, sizeof r->arg, "%s", id);
    act(r, START, b);
}

static void list_status(const char *list, int shown, const char *what)
{
    char trouble[120];

    js_text(list, "trouble", trouble, sizeof trouble);
    busy_list = !list[0] || js_int(list, "busy");

    if (busy_list)
        snprintf(foot, sizeof foot, shown ? "Found %d so far" : "Looking", shown);
    else if (trouble[0])
        snprintf(foot, sizeof foot, "%s", trouble);
    else if (shown)
        snprintf(foot, sizeof foot, "%s found: %d", what, shown);
    else
        snprintf(foot, sizeof foot, "%s found: none right now", what);
}

static void build_online(void)
{
    const char *l = strcmp(net_list_id, "o:") ? "" : net_list;
    int plugin = js_int(l, "plugin"), count = 0, here = 0;

    busy_list = !l[0];

    if (busy_list)
    {
        snprintf(foot, sizeof foot, "Looking");
        return;
    }

    if (tab == XEMONET)
    {
        static const char *const how[] = {"Nothing started yet", "starting", "XeMoNet is on", "didn't load", "closed, XeMoNet is off", "closed too early", "never opened", "stopped by the PS5"};
        char last[72], b[230] = "";
        int state = js_int(l, "state");

        js_text(l, "last", last, sizeof last);

        if (last[0] && state > 0 && state < 8)
        {
            if (state == 7)
                snprintf(b, sizeof b, "The PS5 stopped %s. XeMoNet's plugin made system call %d, which it doesn't allow. Save the log on your phone and send it to El3y.\n\n", last, js_int(l, "call"));
            else
                snprintf(b, sizeof b, "Last game: %s, %s.\n\n", last, how[state]);
        }

        struct row *r = info(plugin ? "XeMoNet is ready" : "Set up XeMoNet once", plugin ? "Pick a game and press X" : "Free account needed", I_GLOBE, "");

        if (plugin)
        {
            snprintf(r->detail, sizeof r->detail, "%sPress X on a game. Lobbyjack switches XeMoNet on, starts the game, and switches it off when you leave.\n\nThen use the game's own online menu.\n\nIf XeMoNet ever gets stuck on after a game (the game keeps trying to connect, or Lobbyjack won't reopen), switch it off here by hand.", b);
            snprintf(r->arg, sizeof r->arg, "x");
            act(r, SVCOFF, "Switch XeMoNet off");
        }
        else
        {
            snprintf(r->detail, sizeof r->detail, "Sign in with Discord for your own key and XeMo.prx. Put the .prx on a USB stick or in /data/nexHEN/plugins, then press Triangle.");
            r->warn = 1;
            r->qr = 1;
        }
    }

    for (int pass = 0; pass < 2; pass++) /* what's installed first */
        for (const char *g = js_first(js_get(l, "games")); g && nrows < ROWS; g = js_next(g))
        {
            char service[24], version[24], have[16], ids[24], name[72], key[16];
            int fits = js_int(g, "fits"), other = js_int(g, "other");

            if (js_int(g, "hidden"))
                continue; /* the player took this one out of the menu */

            if (js_int(g, "here") == pass)
                continue;

            js_text(g, "service", service, sizeof service);

            if (strcmp(service, "XeMoNet"))
                continue; /* the other services have their own tabs in Games */

            js_text(g, "name", name, sizeof name);
            js_text(g, "version", version, sizeof version);
            js_text(g, "have", have, sizeof have);
            js_text(g, "ids", ids, sizeof ids);
            snprintf(key, sizeof key, "o%d", js_int(g, "i"));

            struct row *r = add(key, name);
            int xemo = !strcmp(service, "XeMoNet");

            count++;
            here += !pass;
            r->face = 3;
            r->icon = -1;
            r->dim = pass;
            snprintf(r->arg, sizeof r->arg, "%s", key);
            snprintf(r->status, sizeof r->status, "%s", pass ? "Not installed" : xemo && !plugin ? "Needs plugin" : !fits ? "Wrong version" : other ? "Other region" : "Ready");
            r->warn = !pass && strcmp(r->status, "Ready");
            if (xemo && have[0])
                snprintf(r->right, sizeof r->right, "You have %s", have);
            else if (!xemo)
                snprintf(r->right, sizeof r->right, "%s", service);

            snprintf(r->tag, sizeof r->tag, "%s", version);
            snprintf(r->detail, sizeof r->detail, "Online through %s\n\nNeeds version %s\n%s%s%s\n\n%s", service, version, have[0] ? "You have " : "Title ID ", have[0] ? have : ids, other ? ", another region" : "",
                     pass ? "Not on this console. Install your own copy and Play shows up here."
                     : xemo && !plugin ? "XeMo.prx wasn't found. Set up XeMoNet first, at the top of the list."
                     : !fits ? "It may not connect on this version, but you can try."
                     : other ? "This region isn't on their list, so it may not connect. You can try."
                     : xemo ? "Press X. XeMoNet goes on, the game starts, and it goes off again when you leave. Use the game's own online menu."
                     : !strcmp(service, "EZFN") ? "Uses EZFN's own version of Fortnite and a free account from ezfn.dev. Sign in inside the game."
                     : !strcmp(service, "Nightfall") ? "Set it up once with the steps from nightfall-lce.com. Then use the game's own online menu."
                     : "Press X. Lobbyjack copies LSOPlugin.prx to nexHEN and turns XeMoNet off for GTA V so they don't clash. Your BlueSphere key must be in /data/bluesphere/bluesphere.txt. Set it up first from lossantosonline.com.");

            if (!pass)
                act(r, START, fits && !other ? "Play" : "Play anyway");
        }

    snprintf(foot, sizeof foot, "%d games, %d on this console. Made for PS4, so not every one runs on a PS5.", count, here);
}

static void build_setup(void)
{
    /* icon, name, what it's for, what to do, which QR code */
    static const struct { const char *name, *status, *detail; int qr; } s[] = {
        {"Block Sony first", "Important", "Going online on a jailbroken console can get it banned by Sony - consoles have been banned just for connecting. Before you use any online feature, stop yours from reaching Sony's servers.\n\nBest: run Pi-hole or AdGuard on your network with a PSN blocklist (github.com/djdarien/ps4updateblock, covers PS4 and PS5) and set the console's DNS to it in Settings, Network.\n\nSimpler: set DNS manually to a community PSN-block resolver, e.g. Primary 62.210.38.117, Secondary 0.0.0.0 - check it still works first, a dead one causes NW-31297-2 errors.\n\nThis doesn't affect XeMoNet, Los Santos Online, RPCN or the other fan servers - they use their own servers, not Sony's.", 0},
        {"1. CoD-x and DeadOps", "Included", "For Ghosts, Advanced Warfare, Modern Warfare Remastered and Black Ops III (CoD-x), and Black Ops and Black Ops II (DeadOps).\n\nCoD-x.sprx comes with the download - copy it to /data/nexHEN/plugins. DeadOps comes from its own release. Lobbyjack loads the right one when you start a game. No account needed.", 0},
        {"2. XeMoNet", "Free account", "Sign in with Discord for your own key and XeMo.prx. Put the .prx on a USB stick or in /data/nexHEN/plugins. Never share the key.", 1},
        {"3. EZFN", "Free account", "For Fortnite: the standalone EZFN package, or retail Fortnite 7.40 at update 2.02. Make the account, then sign in inside the game. No plugin needed.", 2},
        {"4. PSXNet", "Free account", "For GTA VI. Put psxnet.elf in /data/nexHEN/payloads, then follow the site's steps.", 3},
        {"5. Los Santos Online", "Account", "For GTA V PS4 1.52, 1.53 or 1.57. Use the Los Santos Online PS4 install app: it sets up the plugin and gives you a console link code. Save that code as /data/bluesphere/bluesphere.txt and put the plugin file in /data. Then open Los Santos Online, the first tab here in Games. Check if it costs anything first.", 4},
        {"6. Nightfall", "Account", "For Minecraft PS4 Edition 1.95. Sign up on its site and follow its setup steps.", 5},
        {"7. RPCN", "Free account", "For PS3 games in PS5SX3. Make the account inside PS5SX3. The site shows which games have players.", 6},
        {"No account needed", "", "Friends rooms, the CoD-x games, Quake III, RetroArch, Dreamcast and the Recomp games.\n\nUse a new password for every account, and never your PSN one.", 0}};

    for (size_t i = 0; i < sizeof s / sizeof *s; i++)
        info(s[i].name, s[i].status, i == 0 ? I_WARN : s[i].qr ? I_GLOBE : I_PAD, s[i].detail)->qr = s[i].qr;

    snprintf(foot, sizeof foot, "Scan a code with your phone's camera to open the site. Do each one once.");
}

static void build_lso(void)
{
    const char *l = strcmp(net_list_id, "o:") ? "" : net_list;
    int count = 0;

    struct row *r = info("Los Santos Online", "GTA V online, powered by BlueSphere", I_GLOBE, "");

    snprintf(r->detail, sizeof r->detail,
             "GTA V PS4 Edition, firmware 1.52, 1.53 or 1.57.\n\n"
             "1. Open the Los Santos Online PS4 install app. It sets up the plugin and gives you a console link code.\n"
             "2. Save that code on the console as /data/bluesphere/bluesphere.txt (just the code, nothing else).\n"
             "3. Put the Los Santos plugin file in /data.\n"
             "4. Press X on GTA V below. Lobbyjack loads it into the game and turns XeMoNet off for GTA V so they don't clash.\n\n"
             "It can take a minute to hook (kstuff), and it's still alpha, so it won't catch every time.");
    r->qr = 4;
    busy_list = !l[0];

    if (busy_list) /* the description is there to read while the games are looked up */
    {
        snprintf(foot, sizeof foot, "Looking for GTA V");
        return;
    }

    for (int pass = 0; pass < 2; pass++)
        for (const char *g = js_first(js_get(l, "games")); g && nrows < ROWS; g = js_next(g))
        {
            char service[24], version[24], have[16], ids[24], name[72], key[16];
            int fits = js_int(g, "fits"), other = js_int(g, "other");

            if (js_int(g, "hidden") || js_int(g, "here") == pass)
                continue;

            js_text(g, "service", service, sizeof service);

            if (strcmp(service, "Los Santos Online"))
                continue;

            js_text(g, "name", name, sizeof name);
            js_text(g, "version", version, sizeof version);
            js_text(g, "have", have, sizeof have);
            js_text(g, "ids", ids, sizeof ids);
            snprintf(key, sizeof key, "o%d", js_int(g, "i"));

            struct row *rr = add(key, name);

            count++;
            rr->face = 3;
            rr->icon = -1;
            rr->dim = pass;
            snprintf(rr->arg, sizeof rr->arg, "%s", key);
            snprintf(rr->status, sizeof rr->status, "%s", pass ? "Not installed" : !fits ? "Wrong firmware" : other ? "Other region" : "Ready");
            rr->warn = !pass && strcmp(rr->status, "Ready");
            if (have[0])
                snprintf(rr->right, sizeof rr->right, "You have %s", have);
            snprintf(rr->tag, sizeof rr->tag, "%s", version);
            snprintf(rr->detail, sizeof rr->detail, "GTA V online through Los Santos Online.\n\nNeeds firmware %s\n%s%s%s\n\n%s", version, have[0] ? "You have " : "Title ID ", have[0] ? have : ids, other ? ", another region" : "",
                     pass ? "Not on this console. Install GTA V (PS4 Edition) and Play shows up here."
                     : "Press X. Lobbyjack loads Los Santos Online into GTA V and turns XeMoNet off for GTA V. Needs your code in /data/bluesphere/bluesphere.txt and the plugin file in /data.");

            if (!pass)
                act(rr, START, fits && !other ? "Play" : "Play anyway");
        }

    snprintf(foot, sizeof foot, count ? "GTA V only. Code and plugin come from the Los Santos Online PS4 install app." : "Install GTA V (PS4 Edition) to use Los Santos Online.");
}

/* A single online game on its own Games sub-tab (Fortnite, Minecraft): a description,
 * then the matching copies from the online list with a Play button. match is a name
 * fragment; a game can appear once per service (Minecraft has XeMoNet and Nightfall). */
static void build_service_game(const char *match, const char *title, const char *blurb, const char *detail)
{
    const char *l = strcmp(net_list_id, "o:") ? "" : net_list;
    int here = 0, plugin = js_int(l, "plugin");

    struct row *r = info(title, blurb, I_GLOBE, "");

    snprintf(r->detail, sizeof r->detail, "%s", detail);
    busy_list = !l[0];

    if (busy_list) /* the description is there to read while the games are looked up */
    {
        snprintf(foot, sizeof foot, "Looking for %s", title);
        return;
    }

    for (int pass = 0; pass < 2; pass++)
        for (const char *g = js_first(js_get(l, "games")); g && nrows < ROWS; g = js_next(g))
        {
            char service[24], version[24], have[16], ids[24], name[72], key[16];
            int fits = js_int(g, "fits"), other = js_int(g, "other");

            if (js_int(g, "hidden") || js_int(g, "here") == pass)
                continue;

            js_text(g, "name", name, sizeof name);

            if (!strstr(name, match))
                continue;

            js_text(g, "service", service, sizeof service);
            js_text(g, "version", version, sizeof version);
            js_text(g, "have", have, sizeof have);
            js_text(g, "ids", ids, sizeof ids);
            snprintf(key, sizeof key, "o%d", js_int(g, "i"));

            struct row *rr = add(key, name);
            int needs = !strcmp(service, "XeMoNet") && !plugin; /* XeMo.prx isn't on the console yet */

            here += !pass;
            rr->face = 3;
            rr->icon = -1;
            rr->dim = pass;
            snprintf(rr->arg, sizeof rr->arg, "%s", key);
            snprintf(rr->status, sizeof rr->status, "%s", pass ? "Not installed" : needs ? "Needs plugin" : !fits ? "Wrong version" : other ? "Other region" : "Ready");
            rr->warn = !pass && strcmp(rr->status, "Ready");
            snprintf(rr->right, sizeof rr->right, "%s", service);
            snprintf(rr->tag, sizeof rr->tag, "%s", version);
            snprintf(rr->detail, sizeof rr->detail, "Online through %s\n\nNeeds version %s\n%s%s%s\n\n%s", service, version, have[0] ? "You have " : "Title ID ", have[0] ? have : ids, other ? ", another region" : "",
                     pass ? "Not on this console. Install your own copy and Play shows up here."
                     : needs ? "XeMo.prx wasn't found. Set up XeMoNet first, on its own tab."
                     : !fits ? "It may not connect on this version, but you can try."
                     : other ? "This region isn't on their list, so it may not connect. You can try."
                     : !strcmp(service, "EZFN") ? "Press X to start it, then sign in with your EZFN account inside the game."
                     : !strcmp(service, "Nightfall") ? "Set it up once with the steps from nightfall-lce.com. Then press X and use the game's own online menu."
                     : "Press X. XeMoNet goes on, the game starts, and it goes off again when you leave. Use the game's own online menu.");

            if (!pass)
                act(rr, START, fits && !other ? "Play" : "Play anyway");
        }

    snprintf(foot, sizeof foot, here ? "%d way%s to play on this console" : "Install your own copy, and Play shows up here", here, here == 1 ? "" : "s");
}

static void build_fortnite(void)
{
    build_service_game("Fortnite", "Fortnite", "Online through EZFN",
                       "Fortnite online through EZFN, with a free account from ezfn.dev.\n\n"
                       "Use the standalone EZFN package (title ID EZFN12610, version 1.00), or retail Fortnite at version 2.02. Press Play below, then sign in with your EZFN account inside the game.");
}

static void build_minecraft(void)
{
    build_service_game("Minecraft: PS4 Edition", "Minecraft", "PS4 Edition online",
                       "Minecraft: PS4 Edition online, version 1.95, through XeMoNet or Nightfall.\n\n"
                       "Set up XeMoNet first on its own tab, or Nightfall with the steps from nightfall-lce.com, then press Play on the one you set up. Use the game's own online menu after it starts.");
}

/* The server browser for one game id (the CoD-x games and Quake III share it). */
static void build_server(const char *g)
{
    char want[12], waiting[80], b[200];
    const char *l = net_list;
    int quiet = 0, shown = 0;

    snprintf(want, sizeof want, "s:%s", g);

    if (strcmp(net_list_id, want))
        l = "";

    js_text(l, "waiting", waiting, sizeof waiting);

    if (waiting[0])
    {
        struct row *r = add("waiting", waiting);

        r->icon = I_PAD;
        snprintf(r->status, sizeof r->status, "Picked");
        snprintf(r->detail, sizeof r->detail, "Start %s here and it goes to Multiplayer and joins by itself. If you start it yourself, choose Multiplayer and wait at its main menu.", game_name(g));
        starts(r, g);
        act(r, FORGET, "Cancel");
    }

    for (const char *s = js_first(js_get(l, "servers")); s; s = js_next(s))
    {
        int players = js_int(s, "players"), bots = js_int(s, "bots"), ping = js_int(s, "ping");

        int max = js_int(s, "max"), fav = js_int(s, "fav"), recent = js_int(s, "recent");

        /* favourites always show; the rest go by the filter Square steps through */
        if (!fav && (filter == 0 ? !players && !bots : filter == 2 ? !players || (max && players >= max) || js_int(s, "locked") : 0))
        {
            quiet++;
            continue;
        }

        if (nrows >= ROWS)
            break;

        struct row *r = add("", "");
        char map[40], mode[40];

        js_text(s, "addr", r->addr, sizeof r->addr);
        js_text(s, "name", r->name, sizeof r->name);
        js_text(s, "map", map, sizeof map);
        js_text(s, "mode", mode, sizeof mode);
        snprintf(r->arg, sizeof r->arg, "%s", g);
        r->face = 3;
        r->icon = fav ? I_HEART : I_PEOPLE;
        r->fav = fav;
        r->locked = js_int(s, "locked");
        r->dim = !players;
        snprintf(r->status, sizeof r->status, "%d of %d", players, max);
        snprintf(r->right, sizeof r->right, "%s", map);

        const char *ver = game_version(g);

        if (ver[0])
            snprintf(r->tag, sizeof r->tag, "v%s \xc2\xb7 %d ms", ver, ping);
        else
            snprintf(r->tag, sizeof r->tag, "%d ms", ping);
        snprintf(b, sizeof b, bots ? "\n%d bots" : "", bots);
        snprintf(r->detail, sizeof r->detail, "%s%s%s\n%d of %d players%s\n%d ms away%s%s", map, mode[0] ? "\n" : "", mode, players,
                 max, b, ping, r->locked ? "\nNeeds a password" : "", fav ? "\n\nOne of your favourites. OPTIONS takes it off." : recent ? "\n\nYou joined this one before. OPTIONS keeps it as a favourite." : "\n\nOPTIONS keeps it at the top as a favourite.");
        act(r, PLAY, "Join");

        if (js_int(net_friends, "mode") && js_get(net_state, "room") && *js_get(net_state, "room") == '{')
            act(r, INVITE, "Invite friends");

        shown++;
    }

    list_status(l, shown, filter == 1 ? "Servers" : filter == 2 ? "Servers with room" : "Servers with players");

    if (quiet && !busy_list)
    {
        size_t n = strlen(foot);

        snprintf(foot + n, sizeof foot - n, filter == 2 ? ". Empty, full or locked, and hidden: %d" : ". Empty and hidden: %d", quiet);
    }

    if (!shown && !waiting[0] && !busy_list)
    {
        struct row *r = info("How it works", "", I_WARN, !strcmp(g, "iw6") ? "These are live public servers with PC players.\n\nGhosts needs version 1.21, and CoD-x.sprx in /data/nexHEN/plugins. Lobbyjack loads it for you, and it closes with the game."
            : !strcmp(g, "s1") ? "These are live public servers with PC players.\n\nAdvanced Warfare needs version 1.24, and CoD-x.sprx in /data/nexHEN/plugins. Lobbyjack loads it for you, and it closes with the game."
            : !strcmp(g, "h1") ? "These are live public servers with PC players.\n\nModern Warfare Remastered needs version 1.15, and CoD-x.sprx in /data/nexHEN/plugins. Lobbyjack loads it for you, and it closes with the game."
            : !strcmp(g, "t7") ? "These are live public servers with PC players.\n\nBlack Ops III needs version 1.33, and CoD-x.sprx in /data/nexHEN/plugins. Lobbyjack loads it for you, and it closes with the game. For custom maps, turn on nexHEN's Extra Memory for PS4 Games."
            : !strcmp(g, "hl") || !strcmp(g, "cs") ? "Test build: this list hasn't been tried on a console yet.\n\nThese are live public servers with PC players. You need XashPS5 installed (title PPSA19111) with your own Half-Life or Counter-Strike files. Join starts it on the server you picked. \"Original engine\" servers are ordinary PC ones, which Xash can join if the server lets it."
            : !strcmp(g, "oa") || !strcmp(g, "ta") || !strcmp(g, "q3c") || !strcmp(g, "ef") ? "Test build: this list hasn't been tried on a console yet.\n\nThese are live public servers with PC players. You need that game's package from ioQuake3-PS4 (a PS4 homebrew port), with its files under /data/ioq3. Whether those packages run on a PS5 is one of the things to find out."
            : !strcmp(g, "wop") ? "These are live public servers with PC players.\n\nWorld of Padman is a free cartoon shooter. You need its PS5 port installed (title PPSA99517); the game files come with it."
            : "These are live public servers with PC players.\n\nYou need PS5_Quake3e installed, with your own game files.");

        if (quiet)
            act(r, EMPTY, "Show empty ones");
    }
}

static void build_bo3(void)
{
    struct row *r = add("start", "Black Ops III");

    r->icon = I_PAD;
    snprintf(r->status, sizeof r->status, "Start");
    snprintf(r->detail, sizeof r->detail,
             "Start Black Ops III here, then join from its own in-game server browser \xe2\x80\x94 not Lobbyjack.\n\n"
             "In the game, open the browser (swipe down on the touchpad, or ~ on a USB keyboard) and pick a server. It has the full room list and joins properly.\n\n"
             "Needs version 1.33, the zone files in /data/CoD-x/T7/zone, CoD-x autoload, and nexHEN's Extra Memory for PS4 Games.");
    starts(r, "t7");

    info("Why it's different here", "BOIII is Steam-based", I_WARN,
         "Ghosts, Advanced Warfare and Modern Warfare Remastered share one simple server list, so Lobbyjack shows it and joins for you.\n\n"
         "Black Ops III runs on BOIII, which uses Steam. Its servers are on a different network and it won't take a one-click join, so its own in-game browser is the way to see every room and get in.");

    snprintf(foot, sizeof foot, "Start it, then use the in-game server browser");
}

static void build_codx(void)
{
    if (is_bo3())
        build_bo3();
    else
        build_server(codx_ids[sub[CODX]]);
}

static void build_games(void)
{
    if (sub[GAMES] == G_SETUP)
    {
        build_setup();
        return;
    }

    if (sub[GAMES] == G_LSO)
    {
        build_lso();
        return;
    }

    if (sub[GAMES] == G_FN)
    {
        build_fortnite();
        return;
    }

    if (sub[GAMES] == G_MC)
    {
        build_minecraft();
        return;
    }

    build_server(game_ids[sub[GAMES]]);
}

static void build_emus(void)
{
    int e = sub[EMUS], shown = 0;

    if (e == 3)
    {
        const char *l = strcmp(net_list_id, "n:") ? "" : net_list;
        int total = l[0] ? js_int(l, "total") : -1;
        char head[48];

        if (total == -1)
            snprintf(head, sizeof head, "Checking rpcs3.net...");
        else if (total < 0)
            snprintf(head, sizeof head, "Live counts at rpcs3.net/rpcn");
        else
            snprintf(head, sizeof head, "%d player%s online now", total, total == 1 ? "" : "s");

        starts(info("RPCN players", head, I_GLOBE, total >= 0
            ? "Live from rpcs3.net/rpcn: the PS3 games people are playing online through RPCN right now. Set it up with the steps below, then join from the game's own online menu."
            : "rpcs3.net blocks the console from reading its live list, so open rpcs3.net/rpcn in a browser to see who's online. Set up RPCN with the steps below, then join from the game's own online menu."), "ps3");

        for (const char *g = js_first(js_get(l, "games")); g && nrows < ROWS; g = js_next(g))
        {
            char name[72], right[16];
            int on = js_int(g, "online");

            js_text(g, "name", name, sizeof name);

            if (!name[0])
                continue;

            snprintf(right, sizeof right, "%d online", on);
            info(name, right, -1, "People are in this game's online right now. Join from its own online menu inside PS5SX3.");
        }

        info("1. Install PS5SX3", "", I_CHIP, "It's the PS3 emulator for PS5 with online play. You need your own PS3 system file and games.");
        info("2. Add the online settings", "", I_COG, "Get ps5sx3-rpcn-configs by Lucidic15 on GitHub. Copy the files for your games into PS5SX3's game_configs folder.\n\nThey cover 681 games.");
        info("3. Make a free RPCN account", "", I_PEOPLE, "Sign in to it inside PS5SX3, on the official server.\n\nNever use your PSN password.");
        info("4. Use the game's online menu", "", I_PAD, "Its rooms are listed there.\n\nRPCN only shows rooms to people signed in inside the emulator, so they can't be listed here.");
        return;
    }

    if (e == 4)
    {
        starts(info("Games with their own servers", "", I_GLOBE, "PSFlyCast can use DCNet, which brought some Dreamcast servers back. Use the game's own online menu.\n\nIts maker hasn't tested this on PS5."), "dc");
        info("Any two-player game", "", I_PEOPLE, "Use Netplay in PSFlyCast's Online settings and type in your friend's address.\n\nThere is no public room list.\n\nIts maker hasn't tested this on PS5.");
        return;
    }

    char want[12];
    const char *l = net_list;

    snprintf(want, sizeof want, "r:%s", emu_ids[e]);

    if (strcmp(net_list_id, want))
        l = "";

    for (const char *s = js_first(js_get(l, "rooms")); s && nrows < ROWS; s = js_next(s))
    {
        struct row *r = add("", "");
        char host[48], count[40] = "";
        int players = js_int(s, "players"), most = js_int(s, "max");

        js_text(s, "addr", r->addr, sizeof r->addr);
        js_text(s, "name", r->name, sizeof r->name);
        js_text(s, "game", r->right, sizeof r->right);
        js_text(s, "host", host, sizeof host);
        r->face = 3;
        r->icon = I_PEOPLE;
        r->locked = js_int(s, "locked");

        if (most)
            snprintf(count, sizeof count, "%d of %d", players, most);
        else if (players)
            snprintf(count, sizeof count, "%d playing", players);
        else
            snprintf(count, sizeof count, "Open");

        snprintf(r->status, sizeof r->status, "%s", count);

        if (r->locked)
            snprintf(r->tag, sizeof r->tag, "LOCKED");

        if (!r->addr[0])
            snprintf(r->addr, sizeof r->addr, "%.30s%.16s", r->name, host);

        snprintf(r->detail, sizeof r->detail, "%s%s%s%s", r->right, host[0] ? "\nHost: " : "", host,
                 e == 0 ? "\n\nTo join: start the same game in RetroArch with the same core, open Netplay, refresh the host list and pick this player."
                 : e == 2 ? "\n\nTo join: turn on Online in PS5X360, start the same game and use its Xbox LIVE menu." : "\n\nAfter joining, start the game in Playtendoh and choose local wireless play.");

        if (e == 1)
            act(r, NXJOIN, "Join");
        else if (e == 0)
            starts(r, "ra");
        else
            starts(r, "x360");

        shown++;
    }

    list_status(l, shown, "Rooms");
}

/* The players in a room, and what the host can do about them. */
/* The newest first, then a way to answer. */
static void add_messages(void)
{
    const char *all[32];
    int n = 0;

    act(info("Send a message", "To everyone in the room", I_PEOPLE, "It pops up on their screens, also while they're in a game.\n\nTo ask them to join a server, pick one in Games and choose Invite friends."), SAY, "Write it");

    for (const char *m = js_first(js_get(net_state, "says")); m && n < 32; m = js_next(m))
        all[n++] = m;

    for (int i = n - 1; i >= 0 && i >= n - 8; i--)
    {
        char key[24], text[172], nick_[40];
        struct row *r;

        js_text(all[i], "nick", nick_, sizeof nick_);
        js_text(all[i], "text", text, sizeof text);
        snprintf(key, sizeof key, "say %d", js_int(all[i], "n"));
        r = add(key, js_int(all[i], "you") ? "You" : nick_);
        r->face = 3;

        if (js_int(all[i], "kind") == 1)
        {
            char g[8] = "", addr[48] = "", name[100] = "";

            if (sscanf(text, "%7s %47s %99[^\n]", g, addr, name) < 2)
                continue;

            snprintf(r->arg, sizeof r->arg, "%s", g);
            snprintf(r->pic, sizeof r->pic, "%s", "");
            snprintf(r->right, sizeof r->right, "Join me: %.90s", name[0] ? name : addr);
            snprintf(r->detail, sizeof r->detail, "%s\n%s\n\nAn invitation to a public server.", name, game_name(g));
            snprintf(r->ask, sizeof r->ask, "%s", addr);

            if (!js_int(all[i], "you"))
                act(r, ACCEPT, "Join them");
        }
        else
        {
            snprintf(r->right, sizeof r->right, "%s", text);
            snprintf(r->detail, sizeof r->detail, "%s", text);
        }
    }
}

static void add_players(const char *room)
{
    int host = 0;

    for (const char *p = js_first(js_get(room, "players")); p; p = js_next(p))
        host |= js_int(p, "you") && js_int(p, "host");

    for (const char *p = js_first(js_get(room, "players")); p && nrows < ROWS; p = js_next(p))
    {
        struct row *r = add("", "");
        int you = js_int(p, "you"), ping = js_int(p, "ping");

        js_text(p, "nick", r->name, sizeof r->name);
        js_text(p, "game", r->right, sizeof r->right);
        js_text(p, "pic", r->pic, sizeof r->pic);
        r->look = js_int(p, "icon");
        r->id = js_int(p, "id");
        snprintf(r->addr, sizeof r->addr, "player %d", r->id);
        r->face = 1;
        r->icon = r->right[0] ? I_PAD : I_PEOPLE;
        snprintf(r->status, sizeof r->status, "%s", r->right[0] ? "Playing" : "In the room");
        snprintf(r->tag, sizeof r->tag, "%s", js_int(p, "host") ? "HOST" : you ? "YOU" : "");
        snprintf(r->detail, sizeof r->detail, ping ? "%s\n%d ms away" : "%s", r->right[0] ? r->right : "No game running", ping);

        if (host && !you)
        {
            act(r, KICK, "Kick");
            act(r, BAN, "Ban");
        }
    }
}

/* Says so when somebody is on another version of the game we're playing. */
static void compare_versions(const char *room)
{
    char mine[72] = "", theirs[72];

    for (const char *p = js_first(js_get(room, "players")); p; p = js_next(p))
        if (js_int(p, "you"))
            js_text(p, "game", mine, sizeof mine);

    char *v = strstr(mine, " v");

    for (char *next = v; next; next = strstr(next + 1, " v"))
        v = next;

    if (!v)
        return;

    for (int i = 0; i < nrows; i++)
    {
        size_t n = (size_t)(v - mine) + 2;

        snprintf(theirs, sizeof theirs, "%s", rows[i].right);

        if (strncmp(rows[i].addr, "player ", 7) || strncmp(mine, theirs, n) || !strcmp(mine, theirs))
            continue;

        size_t k = strlen(rows[i].detail);

        rows[i].warn = 1;
        snprintf(rows[i].status, sizeof rows[i].status, "Mismatch");
        snprintf(rows[i].detail + k, sizeof rows[i].detail - k, "\n\nYou have %s and they have %s. You both need the same version to play together.", v + 2, theirs + n);
        snprintf(foot, sizeof foot, "%.40s has a different version of the game", rows[i].name);
    }
}

static void build_start(void)
{
    struct row *r = info("Start a game", "", I_PAD, "Everyone needs the same game on the same version. Use its LAN or local network menu.\n\nThe Game list tab shows which games work.\n\nFor any other game, start it from the home screen.");

    starts(r, "iw6");
    act(r, START, "Start Adv. Warfare");
}

static void build_friends(void)
{
    const char *room = js_get(net_state, "room");
    int mode = js_int(net_friends, "mode");
    char code[80], note[200], b[260];
    struct row *r;

    js_text(net_friends, "code", code, sizeof code);
    js_text(net_friends, "note", note, sizeof note);

    if (room && *room != '{')
        room = NULL;

    if (!mode)
    {
        r = info("Host for friends", "", I_HOME, "You open a room on this console and get a code. Friends join with it. No server needed.");
        act(r, HOST, "Host");
        r = info("Join a friend", "", I_PEOPLE, "");
        snprintf(r->detail, sizeof r->detail, "Type the code your friend sent you.%s%s%s", place[0] ? "\n\nIt's long. You can paste it on your phone instead, at\n" : "", place,
                 place[0] ? "\nin the Friends tab." : "");
        act(r, JOINCODE, "Type the code");
        snprintf(b, sizeof b, "%d", max_friends);
        r = info("Most players", b, I_PEOPLE, "How many people fit in the room you host, counting you.");
        act(r, MAXPLAYERS, "Change");
        info("Read this first", "", I_WARN, "Only use this with people you trust.\n\nIt shows home internet addresses. Anyone with your code can see yours, and someone could use it to knock your internet offline.\n\nIf you join, the host can see yours. Other friends can't.\n\nNever post a code in public.")->warn = 1;
        snprintf(foot, sizeof foot, "Friends only, straight between consoles");
        return;
    }

    snprintf(foot, sizeof foot, "%s", note[0] ? note : mode == 1 ? "Setting up your room. This can take 10 seconds." : mode == 2 ? "You are hosting. Keep the PS5 on." : room ? "You are in your friend's room" : "Connecting to your friend");

    if (js_int(net_friends, "address"))
    {
        r = info("Type your home IP", "", I_WARN, "Your router wouldn't tell Lobbyjack your address.\n\nOn a phone using your Wi-Fi, search \"what is my IP\" and type the number here.");
        r->warn = 1;
        act(r, HOSTIP, "Type it");
    }

    if (code[0])
    {
        r = info("Your friend code", "", I_LOCK, "");
        snprintf(r->right, sizeof r->right, "%s", code);
        snprintf(r->detail, sizeof r->detail, "%s\n\nSend it only to friends.%s%s%s", code, place[0] ? " You can copy it on your phone at\n" : "", place, place[0] ? "\nin the Friends tab." : "");
    }

    if (room)
    {
        add_players(room);
        compare_versions(room);
        add_messages();
        build_start();
    }

    r = info(mode == 3 ? "Leave" : "Stop hosting", "", I_CROSS, mode == 3 ? "Leaves your friend's room." : "Closes the room for everyone, and closes the port on your router. The code stops working.");
    act(r, ENDFRIENDS, mode == 3 ? "Leave" : "Stop hosting");
}

static void build_lan(void)
{
    const char *room = js_get(net_state, "room");
    char trouble[160];
    struct row *r;

    if (js_int(net_friends, "mode"))
    {
        info("You're playing with friends", "", I_PEOPLE, "Leave the friends room before using LAN rooms.");
        return;
    }

    if (!js_int(net_state, "relay"))
    {
        r = info("Connect to a relay", "", I_GLOBE, "");
        snprintf(r->detail, sizeof r->detail, "LAN rooms let you play any LAN game with other jailbroken consoles.\n\nThey need a relay server and its code. Our own relay isn't running yet.%s%s", place[0] ? "\n\nYou can paste a code on your phone at\n" : "", place);
        act(r, RELAY, "Type a code");
        info("Playing with people you know?", "", I_PEOPLE, "Use the Friends tab. It needs no server.");
        snprintf(foot, sizeof foot, "No relay set up");
        return;
    }

    js_text(net_state, "trouble", trouble, sizeof trouble);

    if (room && *room == '{')
    {
        char name[40];

        js_text(room, "name", name, sizeof name);
        snprintf(foot, sizeof foot, "In room %s", name);
        add_players(room);
        compare_versions(room);
        build_start();
        act(info("Leave room", "", I_CROSS, "Leaves this room."), LEAVE, "Leave room");
        return;
    }

    if (!js_int(net_state, "online"))
    {
        info("Connecting", "", I_GLOBE, trouble[0] ? trouble : "Connecting to the relay.");
        snprintf(foot, sizeof foot, "%s", trouble[0] ? trouble : "Connecting");
        return;
    }

    act(info("Create a room", "", I_HOME, "Give it a name. A password is optional."), CREATE, "Create");
    act(info("Join a private room", "", I_LOCK, "You need its name and password."), JOINPRIVATE, "Join");

    int shown = 0;

    for (const char *s = js_first(js_get(net_state, "rooms")); s && nrows < ROWS; s = js_next(s), shown++)
    {
        r = add("", "");
        js_text(s, "name", r->name, sizeof r->name);
        js_text(s, "game", r->right, sizeof r->right);
        snprintf(r->addr, sizeof r->addr, "%.40s", r->name);
        r->face = 1;
        r->icon = I_PEOPLE;
        r->locked = js_int(s, "locked");
        snprintf(r->status, sizeof r->status, "%d of %d", js_int(s, "count"), js_int(s, "max"));
        snprintf(r->tag, sizeof r->tag, "%s", r->locked ? "LOCKED" : "");
        snprintf(r->detail, sizeof r->detail, "%s\n%s players%s", r->right[0] ? r->right : "No game running yet", r->status, r->locked ? "\nNeeds a password" : "");
        act(r, JOINROOM, "Join room");
    }

    snprintf(foot, sizeof foot, shown ? "Public rooms: %d" : "No public rooms right now", shown);
}

/* The list opens and closes in groups. Group 0 is what's on this console. */
static int opened = 0;

static void build_list(void)
{
    const char *l = strcmp(net_list_id, "l:") ? "" : net_list, *list = js_get(l, "games");
    char group[40], was[40] = "", b[80];
    int at = 0, count = 0, tested = 0, own = 0, mine = 0;

    busy_list = !l[0];

    if (busy_list)
    {
        snprintf(foot, sizeof foot, "Looking");
        return;
    }

    for (const char *g = js_first(list); g; g = js_next(g))
    {
        js_text(g, "have", b, sizeof b);
        mine += b[0] != 0;
        tested += js_int(g, "tested") == 1;
        own += js_int(g, "tested") == 2;
        count++;
    }

    for (int pass = 0; pass < 2; pass++) /* ours first, then every group */
    {
        struct row *head = NULL;
        int in = 0;

        if (!pass)
        {
            head = add("group 0", "On this PS5");
            snprintf(head->tag, sizeof head->tag, "%d", mine);
            snprintf(head->detail, sizeof head->detail, mine ? "Games on this console that have a LAN mode, with the version you have." : "None of the games in this list were found on this console.");
        }

        for (const char *g = js_first(list); g && nrows < ROWS; g = js_next(g))
        {
            char name[72], have[16], players[64], system[16], version[12], note[160];

            js_text(g, "group", group, sizeof group);
            js_text(g, "have", have, sizeof have);

            if (pass && strcmp(group, was))
            {
                snprintf(was, sizeof was, "%s", group);
                in = 0;
                at++;
                snprintf(b, sizeof b, "group %d", at);
                head = add(b, !strcmp(group, "Not tested") ? "Said to have LAN, not tested" : !strcmp(group, "Own servers") ? "Online with their own servers" : group);
                snprintf(head->detail, sizeof head->detail, !strcmp(group, "Not tested") ? "Lists on the web say these have a LAN mode, but nobody has confirmed them over the internet. Some may only share one screen. Tell us what you find." : !strcmp(group, "Own servers") ? "These don't use LAN. Fans run free servers for them that work on jailbroken consoles. Each one has its own set-up, and Lobbyjack hasn't tested them." : "These have been played over the internet with XLink Kai, which works the same way as Lobbyjack.");
            }

            if (pass ? head == NULL : !have[0])
                continue;

            in++;

            if (pass)
                snprintf(head->tag, sizeof head->tag, "%d", in);

            if (opened != (pass ? at : 0))
                continue;

            js_text(g, "name", name, sizeof name);
            js_text(g, "players", players, sizeof players);
            js_text(g, "system", system, sizeof system);
            js_text(g, "version", version, sizeof version);
            js_text(g, "note", note, sizeof note);
            snprintf(b, sizeof b, "%d%.40s", pass, name);

            struct row *r = add(b, name);

            if (!pass && !strcmp(group, "Call of Duty"))
                snprintf(r->name, sizeof r->name, "Call of Duty: %.50s", name);

            r->face = 3;
            int kind = js_int(g, "tested");

            r->icon = -1;
            snprintf(r->status, sizeof r->status, "%s", kind == 2 ? "Own server" : kind ? "Tested" : "Not tested");
            snprintf(r->right, sizeof r->right, !strncmp(version, "no", 2) ? "Use it with %s" : kind == 2 && !version[0] ? "See its site" : "Use %s", version[0] ? version : "newest update");
            snprintf(r->tag, sizeof r->tag, have[0] == '?' ? "Installed" : have[0] ? "You: %s" : "", have);
            snprintf(r->detail, sizeof r->detail, "%s game\n\nBest version: %s\n%s%s%s%s%s%s\nEveryone needs the same version.%s%s", system,
                     version[0] ? version : kind == 2 ? "see its site" : "the newest update you can all get", have[0] && have[0] != '?' ? "You have: " : "", have[0] != '?' ? have : "", have[0] && have[0] != '?' ? "\n" : "",
                     players[0] ? "Players: " : "", players, players[0] ? "\n" : "", note[0] ? "\n\n" : "", note);

            if (version[0] && strncmp(version, "no", 2) && have[0] && have[0] != '?' && strcmp(version, have))
                r->warn = 1;
        }
    }

    for (int i = 0; i < nrows; i++)
        if (!strncmp(rows[i].addr, "group ", 6))
        {
            rows[i].id = atoi(rows[i].addr + 6);
            rows[i].icon = rows[i].id == opened ? I_OPEN : I_SHUT;
            act(&rows[i], OPEN, rows[i].id == opened ? "Close" : "Open");
        }

    snprintf(foot, sizeof foot, "%d tested online, %d with their own server, %d more to try", tested, own, count - tested - own);
}

static void build_psxnet(void)
{
    const char *l = strcmp(net_list_id, "p:") ? "" : net_list;
    int status = js_int(l, "status"), shown = 0, looked = js_int(l, "looked");
    struct row *r;
    char cid[40] = "";

    busy_list = 0;

    js_text(l, "id", cid, sizeof cid);

    if (cid[0])
    {
        char d[200];

        snprintf(d, sizeof d, "This is the Console ID PSXNet asks for when you join lobbies. It comes from your console, so you don't have to hunt for it in a file.\n\n%s", cid);
        info("Your PSXNet Console ID", cid, I_GLOBE, d);
    }

    if (!looked)
    {
        snprintf(foot, sizeof foot, "Looking for PSXNet");
        busy_list = 1;
    }
    else if (!status)
    {
        int there = js_int(l, "installed");

        snprintf(foot, sizeof foot, js_int(l, "starting") ? "Starting PSXNet" : there ? "PSXNet isn't running" : "PSXNet isn't installed");
        r = info("Start PSXNet", there ? "Ready" : "Not found", I_GLOBE, there ? "PSXNet is a private network for GTA VI Online on jailbroken PS5s.\n\nStart it to see the open lobbies, or play straight away. Lobbyjack loads PSXNet first, and closes it a minute after you close the game." : "Copy psxnet.elf to\n/data/nexHEN/payloads\nthen come back here.");

        if (there && !js_int(l, "starting"))
        {
            act(r, PX_START, "Start PSXNet");
            act(r, PX_PLAY, "Play GTA VI");
        }
    }
    else
    {
        r = info("Play GTA VI", status == 2 ? "Online" : "Running", I_PAD, status == 2 ? "Opens GTA VI. In its pause menu choose Online, and PSXNet puts you in a lobby by itself.\n\nFor its own menu, hold L1 and R1, then press Triangle." : "PSXNet is running but hasn't reached its server yet. It keeps trying.");
        snprintf(r->arg, sizeof r->arg, "gta6");
        act(r, PX_PLAY, "Play GTA VI");
        act(r, PX_STOP, "Close PSXNet");

        for (const char *s = js_first(js_get(l, "rooms")); s && nrows < ROWS; s = js_next(s), shown++)
        {
            char id[48], name[48];

            js_text(s, "id", id, sizeof id);
            js_text(s, "name", name, sizeof name);
            r = add(id, name);
            js_text(s, "game", r->right, sizeof r->right);

            if (!name[0])
                snprintf(r->name, sizeof r->name, "Lobby %d", shown + 1);

            r->face = 3;
            r->icon = I_PEOPLE;
            snprintf(r->status, sizeof r->status, "%d of %d", js_int(s, "players"), js_int(s, "max"));
            snprintf(r->detail, sizeof r->detail, "%s\n%s players\n\nPSXNet chooses the lobby for you when you go Online, so you may land in a different one.", r->right, r->status);
            snprintf(r->arg, sizeof r->arg, "gta6");
            act(r, PX_PLAY, "Play GTA VI");
        }

        if (status == 2)
            snprintf(foot, sizeof foot, shown ? "Open lobbies: %d" : "No lobbies are open right now", shown);
        else
            snprintf(foot, sizeof foot, "PSXNet is connecting");
    }

    info("Good to know", "", I_WARN, "PSXNet is a separate project and still a beta. GTA VI is the only game it supports so far.\n\nLeave its optional plugin, psxnet.prx, switched off. GTA VI doesn't need it, and it would load into your other games too.\n\nFrom v1.0 it keeps its files in /data/psxnet. Never share psxnet.conf: it holds your console's private identity.");
    info("No account needed", "", I_PEOPLE, "From v1.0, PSXNet needs no account, invite or token. It makes your console its own identity on first boot.\n\nInstall it with a payload manager or the installer at kaziko.tech/psxnet, and let it start before GTA VI.");
}

static void build_recomp(void)
{
    info("Unreal Tournament 2004", "Server list", I_GLOBE, "Join Game on the main menu lists the community servers.\n\nNeeds your own CD key.\n\nBy Tiago Belchior, on GitHub as UT2004-PS5.");
    info("Super Mario 64 co-op", "Rooms", I_GLOBE, "Play, Host, CoopNet. Friends find it in Join, Public Lobbies. Plays with PC on sm64coopdx 1.5.1.\n\nStrangers' public lobbies show up but never finish loading. Use a friend's.\n\nBy KongaTime, on GitHub as SM64CoopDX-PS5-Edition.");
    info("The Getaway", "Server list", I_GLOBE, "Its multiplayer has public servers.\n\nBy Second Coat Games, on GitHub as second-coat-london.");
    info("Frequency", "Room codes", I_GLOBE, "Multiplayer, ONLINE. Up to 4 players with a three-word room code and no account.\n\nBy TheSmokeSession, on GitHub as frequency-remaster.");
    info("GoldenEye and Perfect Dark", "Rooms", I_GLOBE, "Rooms only show inside the game.\n\nInstall Perfect Eye, pick ONLINE on GoldenEye's mode select, sign in with any name and PIN, then choose Browse Rooms.");
    info("Steam games through Playden", "Online", I_GLOBE, "Playden runs your Steam games on the PS5. Set Steam features to Online (experimental).\n\nReported working: PEAK, R.E.P.O., Lethal Company, Meccha Chameleon, Granblue Fantasy: Versus and Chicken Invaders 5.\n\nTeam Fortress 2 uses anti-cheat and could get your account banned. Use a spare account.");
    info("Half-Life and Counter-Strike", "LAN", I_HOME, "XashPS5 has working LAN play, so try it in a Friends or LAN room.\n\nNot tested with Lobbyjack yet.");
    snprintf(foot, sizeof foot, "Separate apps. From their makers' notes, not tested by Lobbyjack.");
}

static void build_settings(void)
{
    act(info("Your name", nick, I_PEOPLE, "Other players see this. Don't use your PSN name."), NAME, "Change name");

    struct row *i = info("Your icon", my_pic[0] ? "Your picture" : my_look ? "Picked by you" : "Automatic", -1, "");

    i->look = my_look;
    i->face = 2;
    snprintf(i->pic, sizeof i->pic, "%s", my_pic);
    snprintf(i->detail, sizeof i->detail, "Other players see the icon.\n\nFor your own picture, open this on your phone and go to Settings:\n%s\n\nOnly friends in a Friends room see a picture. Everyone else sees the icon.", place);
    act(i, ICON, "Choose icon");

    if (my_pic[0])
        act(i, NOPICTURE, "Remove picture");

    act(info("Theme", theme_names[my_theme], I_DISC, "Changes the colours of Lobbyjack."), THEME, "Choose theme");

    if (place[0])
    {
        struct row *r = info("Use your phone", place, I_GLOBE, "");

        snprintf(r->detail, sizeof r->detail, "Open this on a phone on the same Wi-Fi:\n\n%s\n\nIt's handy for pasting long codes and adding your picture.", place);
    }

    if (js_int(net_state, "relay"))
        act(info("Relay", js_int(net_state, "online") ? "Connected" : "Not connected", I_HOME, "The server LAN rooms go through."), RELAY, "Change relay");

    {
        /* A quick look at the payload's recent log, and where to read the full copyable log.
         * net_log is kept fresh by work() while this tab is open; net_lock is already held here. */
        struct row *r = info("View log", net_log[0] ? "Recent activity" : "Nothing yet", I_COG, "");
        int h = snprintf(r->detail, sizeof r->detail,
                         "The most recent activity, newest at the bottom. Handy if something won't connect.%s%s%s\n\n",
                         place[0] ? "\n\nFor the full log you can copy, open this on a phone on the same Wi-Fi:\n" : "",
                         place[0] ? place : "", place[0] ? "/log" : "");
        const char *tail = net_log;
        size_t ln = strlen(net_log), room = sizeof r->detail - (size_t)h - 1;

        if (ln > room) /* show the newest part that fits, starting at a line boundary */
        {
            tail += ln - room;

            const char *nl = strchr(tail, '\n');

            if (nl)
                tail = nl + 1;
        }

        snprintf(r->detail + h, sizeof r->detail - (size_t)h, "%s", net_log[0] ? tail : "Nothing logged yet. Start something and it'll show up here.");
    }

    {
        /* The payload checks GitHub once after it starts; say here what it found. */
        int have[3] = {0, 0, 0}, out[3] = {0, 0, 0};
        int known = sscanf(net_latest, "%d.%d.%d", &out[0], &out[1], &out[2]) == 3 && sscanf(LP_RELEASE, "%d.%d.%d", &have[0], &have[1], &have[2]) == 3;
        int newer = known && (out[0] != have[0] ? out[0] > have[0] : out[1] != have[1] ? out[1] > have[1] : out[2] > have[2]);
        char status[40];

        snprintf(status, sizeof status, newer ? "%s  \xc2\xb7  %s is out" : known ? "%s  \xc2\xb7  up to date" : "%s", LP_RELEASE, net_latest);

        struct row *r = info("Version", status, I_COG, "");

        r->warn = newer;
        snprintf(r->detail, sizeof r->detail, "%s%s%sLobbyjack is free software.\n\nAnyone may use, change and share it, as long as they keep the credit to El3y, say what they changed, and share their version's source under the same licence, the GNU GPL version 3.",
                 newer ? "Lobbyjack " : "", newer ? net_latest : "", newer ? " is out. Get it from github.com/el3y/Lobbyjack and copy it over this one.\n\n" : "");
    }
}

static void build_thanks(void)
{
    static const char *const t[][2] = {
        {"El3y", "Lobbyjack: the idea, the direction and testing on a real PS5"},
        {"ItsJokerZz", "BetterLAN, which Lobbyjack is built on, plus nexHEN, CoD-x and DeadOps"},
        {"The PSXNet contributors", "PSXNet, the private network for GTA VI. MIT licence, copyright 2026 psxnet contributors."},
        {"XeMoisties", "XeMoNet, online servers for over 70 PS4 games"},
        {"EZFN, Los Santos Online and Nightfall", "Fortnite, GTA V and Minecraft online"},
        {"EchoStretch and sleirsgoevy", "kstuff"},
        {"drakmor", "ShadowMountPlus"},
        {"John T\xc3\xb6rnblom", "PS5 payload SDK and elfldr"},
        {"BlackBearReloaded", "The native app tools this program is packaged with, and ProsperoEden"},
        {"Mihawk", "RetroArch on PS5, which showed how a program like this works"},
        {"AlterWare", "The server list for Ghosts and Advanced Warfare"},
        {"Aurora and H1-Mod", "The server list for Modern Warfare Remastered"},
        {"gameserve.rs", "The backup server list, for when a game's own one is quiet"},
        {"PadWorld Entertainment and chrhaeusler", "World of Padman, and its PS5 port"},
        {"FWGS and GordonProsperoMan", "Xash3D, and XashPS5 for Half-Life and Counter-Strike"},
        {"Mayo1970", "ioQuake3-PS4: Open Arena, Team Arena, Classic and Elite Force"},
        {"TheSmokeSession", "GoldenEye, Perfect Dark and Frequency on PS5"},
        {"Gary Riches", "Quake III on PS5"},
        {"Ripalda", "RecompStore"},
        {"premohq", "Playtendoh"},
        {"BrinooTk", "PS5X360"},
        {"Press5elect", "PSFlyCast"},
        {"RPCS3, RipleyTom and Lucidic15", "RPCN and the PS3 online settings"},
        {"libretro, AdrianCassar and Eden", "The public room lists"},
        {"leolobato", "Playden"},
        {"KongaTime", "Mario 64 co-op"},
        {"Tiago Belchior", "UT2004"},
        {"Second Coat Games", "The Getaway"},
        {"Loup Vaillant", "Monocypher, which encrypts Lobbyjack rooms"},
        {"Rasmus Andersson", "Inter, the lettering you're reading"}};

    struct row *coffee = info("Support Lobbyjack", "Buy me a coffee", I_GLOBE,
                              "Lobbyjack is free, and always will be. If it's got you back online and you'd like to help me keep building it -- new games, fixes, late nights chasing crashes -- you can buy me a coffee.\n\nScan the code, or go to buymeacoffee.com/bhq3uisaoa");

    coffee->qr = 7; /* buymeacoffee QR -- index 6 in qrs[] */

    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++)
    {
        struct row *r = info(t[i][0], "", -1, t[i][1]);

        r->face = 3;
        snprintf(r->right, sizeof r->right, "%s", t[i][1]);
    }

    snprintf(foot, sizeof foot, "And everyone in the PS4 and PS5 homebrew scene");
}

static const char *watched(void)
{
    static char id[12];

    id[0] = 0;

    if (tab == CODX && !is_bo3())
        snprintf(id, sizeof id, "s:%s", codx_ids[sub[CODX]]);
    else if (tab == GAMES)
    {
        if (sub[GAMES] == G_SETUP)
            id[0] = 0;
        else if (sub[GAMES] == G_LSO || sub[GAMES] == G_FN || sub[GAMES] == G_MC)
            snprintf(id, sizeof id, "o:");
        else
            snprintf(id, sizeof id, "s:%s", game_ids[sub[GAMES]]);
    }
    else if (tab == EMUS && sub[EMUS] == 3)
        snprintf(id, sizeof id, "n:"); /* PS3: live RPCN player stats */
    else if (tab == EMUS && emu_ids[sub[EMUS]][0])
        snprintf(id, sizeof id, "r:%s", emu_ids[sub[EMUS]]);
    else if (tab == XEMONET)
        snprintf(id, sizeof id, "o:");
    else if (tab == PSXNET)
        snprintf(id, sizeof id, "p:");
    else if (tab == LIST)
        snprintf(id, sizeof id, "l:");

    return id;
}

static int visible(void)
{
    return has_subs() ? 8 : 9;
}

static void remember(void)
{
    snprintf(chosen, sizeof chosen, "%s", sel < nrows ? rows[sel].addr : "");
}

static void build(void)
{
    char ip[20];

    nrows = busy_list = 0;
    foot[0] = 0;
    net_log_watch(tab == SETTINGS); /* keep the log fresh only while the Settings tab shows it */
    net_summary_watch(tab == CODX || tab == GAMES);
    pthread_mutex_lock(&net_lock);

    for (int i = 0; i < SUBS; i++) /* players in each game, for the numbers beside the sub-tabs; -1 when not known yet */
    {
        const char *id = tab == CODX && i < 4 ? codx_ids[i] : tab == GAMES ? game_ids[i] : "";
        const char *busy = id[0] ? js_get(net_summary, id) : NULL;

        tab_busy[i] = busy && *busy == '{' && js_int(busy, "known") ? js_int(busy, "players") : -1;
    }

    js_text(net_state, "nick", nick, sizeof nick);

    if (net_state[0] && plat_ms() > look_held && modal.kind != M_THEME)
    {
        my_theme = js_int(net_state, "theme");
        my_theme = my_theme >= 0 && my_theme < THEMES ? my_theme : 0;
        my_look = js_int(net_state, "icon");
        js_text(net_state, "pic", my_pic, sizeof my_pic);
        draw_theme(my_theme);
    }

    snprintf(ip, sizeof ip, "%s", net_address);
    snprintf(place, sizeof place, ip[0] ? "http://%s:%d" : "%s", ip, plat_menu_port);

    if (net_link != LINK_OK && tab != RECOMP && tab != THANKS)
    {
        struct row *r = info(net_link == LINK_STARTING ? "Starting Lobbyjack" : net_link == LINK_OLD ? "An older Lobbyjack is running" : "Couldn't start Lobbyjack", "", net_link == LINK_STARTING ? I_PAD : I_WARN,
            net_link == LINK_STARTING ? "This takes a few seconds."
            : net_link == LINK_OLD ? "It wouldn't close by itself.\n\nRestart the PS5, load nexHEN, then open Lobbyjack again."
            : "Open nexHEN Toolbox, Payloads, and start lanparty-ps5.elf there.\n\nThis screen carries on by itself once it's running.");

        r->warn = net_link != LINK_STARTING;
        snprintf(foot, sizeof foot, net_link == LINK_STARTING ? "Starting" : "Not connected");
    }
    else
    {
        static void (*const make[TABS])(void) = {build_codx, build_games, build_psxnet, build_online, build_emus, build_recomp, build_lan, build_list, build_friends, build_settings, build_thanks};

        make[tab]();
    }

    pthread_mutex_unlock(&net_lock);

    for (int i = 0; chosen[0] && i < nrows; i++)
        if (!strcmp(rows[i].addr, chosen))
            sel = i;

    if (sel >= nrows)
        sel = nrows ? nrows - 1 : 0;

    if (sel < top)
        top = sel;

    if (sel >= top + visible())
        top = sel - visible() + 1;

    if (top > nrows - visible())
        top = nrows > visible() ? nrows - visible() : 0;

    if (panel && (!nrows || !rows[sel].nbtn))
        panel = 0;

    if (nrows && button >= rows[sel].nbtn)
        button = rows[sel].nbtn ? rows[sel].nbtn - 1 : 0;
}

/* ---- drawing ---- */
#define WHITE 0xffffffffu
#define SOFT  0xffb8cdeeu
#define SKY   0xff5fb0ffu
#define ALERT 0xffe6f0ffu /* warnings stand out by being lighter, in any theme */

static int hint(int x, const char *key, int icon, const char *what)
{
    int w = icon >= 0 ? 34 : text_width(F_SMALL, key) + 30;

    box(x, 993, w, 36, 18, 0xff7fb4f5u, 0xff7fb4f5u);
    box(x + 2, 995, w - 4, 32, 16, 0xff081a38u, 0xff081a38u);

    if (icon >= 0)
        mask(x + 5, 999, icon, 24, WHITE);
    else
        text(x + 15, 996, F_SMALL, WHITE, key, 0);

    x += w + 10;

    if (what[0])
        x += text(x, 996, F_SMALL, SOFT, what, 0) + 38;

    return x;
}

static void draw_row(const struct row *r, int y, int on)
{
    uint32_t main = on ? WHITE : r->dim ? 0xff8ea6cbu : WHITE, sky = on ? WHITE : r->warn ? ALERT : r->dim ? 0xff4f7db5u : SKY;
    int x = 138, left = 780, words = r->status[0] || r->right[0];

    if (on)
        box(118, y + 3, 1234, 73, 10, panel ? 0xff1d4f96u : 0xff2f8cffu, panel ? 0xff173f7cu : 0xff1c62c9u);

    if (r->face == 3) /* a game, a server or a project: its first letter */
    {
        char l[2] = {0};

        for (const char *c = r->name; *c && !l[0]; c++)
            if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9'))
                l[0] = *c >= 'a' && *c <= 'z' ? (char)(*c - 32) : *c;

        uint32_t c = on ? 0xff5aa6ffu : r->dim ? 0xff102a55u : 0xff1b427fu;

        box(x, y + 13, 52, 52, 10, c, c);
        text(x + (52 - text_width(F_BOLD, l)) / 2, y + 21, F_BOLD, main, l, 0);
        x += 78;
    }
    else if (r->face)
    {
        face(x, y + 11, 56, r->face == 2 ? nick : r->name, r->dim, r->look, net_picture(r->pic));
        x += 78;
    }
    else if (r->icon >= 0)
    {
        mask(x + 8, y + 19, r->icon, 40, sky);
        x += 78;
    }

    if (r->face && !r->status[0] && r->right[0]) /* a name and a sentence */
    {
        text(x, y + 21, F_BOLD, main, r->name, 450);
        text(670, y + 24, F_SMALL, on ? WHITE : SOFT, r->right, 664);
        return;
    }

    int tag = r->tag[0] ? text_width(F_SMALL, r->tag) : 0;

    text(x, y + 21, F_BOLD, main, r->name, words ? 640 - x : 1330 - x);

    if (r->status[0])
    {
        int at = r->face && r->icon >= 0 ? 712 : 670;

        if (at == 712)
            mask(670, y + 23, r->icon, 32, sky);

        left = text(at, y + 21, F_TEXT, sky, r->status, r->right[0] ? 890 - at : 1330 - at);
        left = left + at > 896 ? left + at + 24 : 920;
    }
    else
        left = 670;

    if (r->right[0])
        text(left, y + 24, F_SMALL, on ? WHITE : SOFT, r->right, 1342 - left - (tag ? tag + 24 : 0));

    if (tag)
        text(1342 - tag, y + 24, F_SMALL, on ? WHITE : SKY, r->tag, 0);
}

static void draw_qr(int which, int x, int y)
{
    int n = qrs[which].n, d = 372 / (n + 8), from = (372 - n * d) / 2;

    box(x, y, 372, 372, 12, WHITE, WHITE);

    for (int i = 0; i < n * n; i++)
        if (qrs[which].dots[i] == '#')
            box(x + from + i % n * d, y + from + i / n * d, d, d, 0, 0xff000000u, 0xff000000u);

    text(x, y + 384, F_SMALL, SKY, qrs[which].url + 8, 372);
}

static void draw_panel(void)
{
    const struct row *r = &rows[sel];
    int y = 246, bottom = 968;

    box(1382, 212, 428, 756, 14, 0xff0f2b59u, 0xff0f2b59u);

    if (!nrows)
        return;

    if (r->nbtn)
        bottom = 968 - 24 - r->nbtn * 86;

    if (r->qr)
    {
        draw_qr(r->qr - 1, 1410, 528);
        bottom = 516;
    }
    else if (r->face && r->face != 3)
    {
        face(1410, y, 120, r->face == 2 ? nick : r->name, r->dim, r->look, net_picture(r->pic));
        y += 140;
    }
    else if (!r->face && r->icon >= 0)
    {
        mask(1410, y - 6, r->icon, 64, r->warn ? ALERT : SKY);
        y += 76;
    }

    y = paragraph(1410, y, 372, F_TITLE, WHITE, r->name, 2) + 12;
    paragraph(1410, y, 372, F_SMALL, SOFT, r->detail, (bottom - y) / text_height(F_SMALL));

    for (int i = 0; i < r->nbtn; i++)
    {
        int by = bottom + 8 + i * 86, on = panel && i == button, first = !panel && i == 0;
        uint32_t c = on ? WHITE : first ? 0xff2f6cc4u : 0xff1d4280u;

        box(1410, by, 372, 70, 10, c, c);
        text(1436, by + 17, on ? F_BOLD : F_TEXT, on ? 0xff0b2a5cu : WHITE, r->btn[i].label, 320);
    }
}

static const char *const board[2][4] = {{"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm_.:"}, {"1234567890", "!@#$%^&*()", "-_=+[]{}/|", ";:'\",.<>?~"}};

static void draw_pick_theme(void)
{
    box(390, 300, 1140, 480, 18, 0xff10305fu, 0xff0f2b59u);
    text(440, 336, F_TITLE, WHITE, "Theme", 0);
    text(440, 396, F_TEXT, SOFT, "The screen shows each one as you move.", 0);

    for (int i = 0; i < THEMES; i++)
    {
        int x = 440 + i % 4 * 266, y = 464 + i / 4 * 146, on = i == pick_x + pick_y * 4, was = my_theme;

        if (on)
            box(x - 5, y - 5, 252, 130, 15, WHITE, WHITE);

        /* drawn in its own colours, whatever the theme is now */
        draw_swatch(x, y, 242, 120, 11, i, 0xff2f8cffu, 0xff12468fu);
        text(x + 20, y + 72, F_BOLD, WHITE, theme_names[i], 0);

        if (i == was)
            text(x + 222 - text_width(F_SMALL, "Now"), y + 12, F_SMALL, WHITE, "Now", 0);
    }
}

static void draw_pick_icon(void)
{
    box(390, 190, 1140, 700, 18, 0xff10305fu, 0xff0f2b59u);
    text(590, 250, F_TITLE, WHITE, "Your icon", 0);
    text(590, 306, F_TEXT, SOFT, my_pic[0] ? "Shown to people who can't see your picture." : "Pick a shape and a colour.", 0);
    face(440, 236, 120, nick, 0, 1 + pick_shape + 32 * pick_colour, NULL);

    for (int i = 0; i < SHAPES; i++)
    {
        int x = 440 + i % 8 * 132, y = 400 + i / 8 * 132, on = pick_y < 2 && i == pick_x + pick_y * 8;

        if (on)
            box(x - 5, y - 5, 120, 120, 17, WHITE, WHITE);

        face(x, y, 110, "", 0, 1 + i + 32 * pick_colour, NULL);
    }

    for (int i = 0; i < COLOURS; i++)
    {
        int x = 440 + i * 105, on = pick_y == 2 && i == pick_x;

        if (on || i == pick_colour)
            box(x - 5, 681, 82, 82, 14, on ? WHITE : SKY, on ? WHITE : SKY);

        face(x, 686, 72, "", 0, 1 + 32 * i, NULL);
    }

    int on = pick_y == 3;

    for (int i = 0; i < 2; i++)
    {
        uint32_t c = on && pick_x == i ? WHITE : 0xff1d4280u;
        const char *l = i ? "Automatic" : "Save";

        box(440 + i * 530, 792, 510, 70, 10, c, c);
        text(440 + i * 530 + (510 - text_width(F_BOLD, l)) / 2, 809, F_BOLD, on && pick_x == i ? 0xff0b2a5cu : WHITE, l, 0);
    }
}

static void draw_modal(void)
{
    box(0, 0, W, H, 0, 0xb0030814u, 0xb0030814u);

    if (modal.kind == M_THEME)
    {
        draw_pick_theme();
        return;
    }

    if (modal.kind == M_ICON)
    {
        draw_pick_icon();
        return;
    }

    if (modal.kind == M_ASK)
    {
        int lines = 0, h;
        static char body[900];

        snprintf(body, sizeof body, "%s", modal.body);
        lines = (paragraph(0, 5000, 820, F_TEXT, 0, body, 18) - 5000) / text_height(F_TEXT);
        h = 48 + 60 + lines * text_height(F_TEXT) + 40 + 74 + 48;

        int y = (H - h) / 2;

        box(490, y, 940, h, 18, 0xff10305fu, 0xff0f2b59u);
        text(550, y + 44, F_TITLE, WHITE, modal.title, 820);
        paragraph(550, y + 108, 820, F_TEXT, SOFT, body, 18);

        for (int i = 0; i < modal.choices; i++)
        {
            int w = modal.choices == 1 ? 820 : 400, x = 550 + i * 420, on = i == modal.at;
            uint32_t c = on ? WHITE : 0xff1d4280u;

            box(x, y + h - 122, w, 74, 10, c, c);
            text(x + (w - text_width(on ? F_BOLD : F_TEXT, modal.choice[i])) / 2, y + h - 103, on ? F_BOLD : F_TEXT, on ? 0xff0b2a5cu : WHITE, modal.choice[i], 0);
        }

        return;
    }

    char shown[262];
    const char *s = keys.text;

    box(390, 190, 1140, 700, 18, 0xff10305fu, 0xff0f2b59u);
    text(440, 226, F_TITLE, WHITE, keys.label, 1040);
    box(440, 292, 1040, 78, 10, 0xff06132bu, 0xff06132bu);

    if (keys.secret)
    {
        size_t n = strlen(keys.text);

        memset(shown, '*', n);
        shown[n] = 0;
        s = shown;
    }

    while (text_width(F_TEXT, s) > 980)
        s++;

    int at = 464 + text(464, 313, F_TEXT, WHITE, s, 0);

    box(at + 3, 308, 3, 46, 0, SKY, SKY);

    for (int y = 0; y < 5; y++)
        for (int x = 0; x < (y < 4 ? 10 : 5); x++)
        {
            static const char *const wide[5] = {"Shift", "", "Space", "Delete", "Done"};
            int w = y < 4 ? 95 : 199, bx = 440 + x * (w + 10) - (y < 4 ? 0 : 0), by = 394 + y * 92, on = keys.x == x && keys.y == y;
            char one[2] = {0};
            const char *l = y < 4 ? one : x == 1 ? (keys.symbols ? "abc" : "#+=") : wide[x];

            if (y < 4)
            {
                one[0] = board[keys.symbols][y][x];
                one[0] = keys.shift && one[0] >= 'a' && one[0] <= 'z' ? (char)(one[0] - 32) : one[0];
            }

            uint32_t c = on ? WHITE : (y == 4 && ((x == 0 && keys.shift) || (x == 4))) ? 0xff2f6cc4u : 0xff1d4280u;

            box(bx, by, w, 80, 10, c, c);
            text(bx + (w - text_width(on ? F_BOLD : F_TEXT, l)) / 2, by + 22, on ? F_BOLD : F_TEXT, on ? 0xff0b2a5cu : WHITE, l, 0);
        }
}

static void draw(void)
{
    char b[200];
    int x = 110;

    draw_back();
    draw_wordmark(110, 34);

    pthread_mutex_lock(&net_lock);

    int mode = js_int(net_friends, "mode"), ping = js_int(net_state, "ping");

    if (net_link != LINK_OK)
        snprintf(b, sizeof b, net_link == LINK_STARTING ? "Starting" : "Not connected");
    else if (mode)
        snprintf(b, sizeof b, mode == 2 ? "Hosting for friends" : "With friends");
    else if (js_int(net_state, "relay"))
        snprintf(b, sizeof b, js_int(net_state, "online") ? (ping ? "Online, %d ms" : "Online") : "Connecting", ping);
    else
        snprintf(b, sizeof b, "Ready");

    pthread_mutex_unlock(&net_lock);
    if (nick[0])
    {
        int w = text_width(F_BOLD, nick);

        face(1750, 46, 60, nick, 0, my_look, net_picture(my_pic));
        text(1732 - (w > 500 ? 500 : w), 41, F_BOLD, WHITE, nick, 500);
        text(1732 - text_width(F_SMALL, b), 77, F_SMALL, SKY, b, 0);
    }
    else
        text(1810 - text_width(F_TEXT, b), 60, F_TEXT, SOFT, b, 0);

    int all_tabs = 0;

    for (int i = 0; i < TABS; i++)
        all_tabs += text_width(i == tab ? F_BOLD : F_TEXT, tabs[i]) + 42;

    for (int i = 0; i < TABS; i++) /* the first starts and the last ends with the boxes below */
    {
        int on = i == tab, font = on ? F_BOLD : F_TEXT, w = text_width(font, tabs[i]) + 42;

        if (on)
            box(x, 136, w, 60, 12, 0xff2f8cffu, 0xff1f6fdcu);

        text(x + 21, 148, font, on ? WHITE : 0xff9fbbe4u, tabs[i], 0);
        x += w + (1700 - all_tabs) / (TABS - 1);
    }

    box(110, 212, 1260, 756, 14, 0xff0b1f42u, 0xff0b1f42u);

    int y = 212;

    if (has_subs())
    {
        /* Games has more sub-tabs than fit, so the strip slides to keep the chosen one in view. */
        int count = nsubs[sub_row()], wide[SUBS], first = 0, room = 1204;
        char num[SUBS][12];

        for (int i = 0; i < count; i++)
        {
            wide[i] = text_width(i == sub[tab] ? F_BOLD : F_TEXT, subs[sub_row()][i]);
            num[i][0] = 0;

            /* how many people are playing it right now, once the payload has looked */
            if (tab_busy[i] >= 0)
            {
                snprintf(num[i], sizeof num[i], "%d", tab_busy[i]);
                wide[i] += 10 + text_width(F_SMALL, num[i]);
            }
        }

        for (int used = 0, i = sub[tab]; i >= 0; i--)
        {
            used += wide[i] + 48;

            if (used - 48 > room - 40) /* the 40 leaves room for the "more this way" marks */
                break;

            first = i;
        }

        x = 138;

        if (first)
        {
            text(x, y + 14, F_TEXT, 0xff5f7396u, "<", 0);
            x += 30;
        }

        for (int i = first; i < count; i++)
        {
            int on = i == sub[tab], w = text_width(on ? F_BOLD : F_TEXT, subs[sub_row()][i]);

            if (x + wide[i] > 138 + room - (i + 1 < count ? 30 : 0))
            {
                text(138 + room - 14, y + 14, F_TEXT, 0xff5f7396u, ">", 0);
                break;
            }

            text(x, y + 14, on ? F_BOLD : F_TEXT, on ? WHITE : 0xff86a6d4u, subs[sub_row()][i], 0);

            if (on)
                box(x, y + 59, w, 4, 2, 0xff2f8cffu, 0xff2f8cffu);

            if (num[i][0])
                text(x + w + 10, y + 14, F_SMALL, tab_busy[i] ? 0xff58d68du : 0xff5f7396u, num[i], 0);

            x += wide[i] + 48;
        }

        box(110, y + 63, 1260, 1, 0, 0xff16356au, 0xff16356au);
        y += 64;
    }

    for (int i = top; i < nrows && i < top + visible(); i++, y += 79)
    {
        if (i > top && i != sel && i - 1 != sel)
            box(138, y, 1204, 1, 0, 0xff16356au, 0xff16356au);

        draw_row(&rows[i], y, i == sel);
    }

    if (nrows > visible()) /* where you are in a long list */
    {
        int all = visible() * 79, from = has_subs() ? 276 : 212, h = all * visible() / nrows;

        h = h < 40 ? 40 : h;
        box(1359, from + 4 + (all - 8 - h) * top / (nrows - visible()), 5, h, 2, 0xff4f8fdeu, 0xff4f8fdeu);
    }

    if (plat_ms() < said_until)
        text(138, 930, F_SMALL, WHITE, said, 1200);
    else
        text(138, 930, F_SMALL, SOFT, foot, 1200);

    draw_panel();
    x = 110;

    if (modal.kind == M_KEYS)
    {
        x = hint(x, "", I_CROSS, "Type");
        x = hint(x, "", I_SQUARE, "Delete");
        x = hint(x, "", I_TRIANGLE, "Shift");
        x = hint(x, "OPTIONS", -1, "Done");
        hint(x, "", I_CIRCLE, "Cancel");
    }
    else if (modal.kind)
    {
        x = hint(x, "", I_CROSS, "Select");
        hint(x, "", I_CIRCLE, "Back");
    }
    else
    {
        x = hint(x, "", I_CROSS, "Select");
        x = hint(x, "", I_CIRCLE, panel ? "Back" : "Close");
        x = hint(x, "L2", -1, "") - 2;
        x = hint(x, "R2", -1, "Change tab");

        if (has_subs())
        {
            x = hint(x, "L1", -1, "") - 2;
            x = hint(x, "R1", -1, tab == EMUS ? "Change emulator" : "Change game");
        }

        if (watched()[0])
            x = hint(x, "", I_TRIANGLE, "Refresh");

        if (server_sub())
        {
            x = hint(x, "", I_SQUARE, filter == 0 ? "Show all" : filter == 1 ? "Only with room" : "With players");

            if (nrows && rows[sel].nbtn && rows[sel].btn[0].act == PLAY)
                hint(x, "OPTIONS", -1, rows[sel].fav ? "Unfavourite" : "Favourite");
        }
    }

    if (modal.kind)
        draw_modal();
}

/* ---- doing things ---- */
static char body[480];

static const char *one(const char *name, const char *value)
{
    body[0] = 0;
    net_field(body, sizeof body, name, value);

    return body;
}

static void more(const char *name, const char *value)
{
    net_field(body, sizeof body, name, value);
}

static const char *three(const char *a, const char *av, const char *b, const char *bv, const char *c, const char *cv)
{
    one(a, av);
    more(b, bv);
    more(c, cv);

    return body;
}

static int leaving;

static void launch(const char *game)
{
    say("Starting the game");
    net_post(R_LAUNCH, "launch", one("game", game));
}

static void play(const char *pass)
{
    one("game", held.arg);
    more("addr", held.addr);
    more("pass", pass);
    net_post(R_PLAY, "play", body);
    say("Joining");
}

static void join_nx(const char *pass)
{
    one("addr", held.addr);
    more("pass", pass);
    net_post(R_ROOM, "joinroom", body);
    say("Joining");
}

static void host(const char *ip)
{
    char n[8];

    snprintf(n, sizeof n, "%d", max_friends);
    one("agreed", "1");
    more("max", n);
    more("ip", ip);
    net_post(R_SAY, "host", body);
}

static const char warning[] = "Only do this with people you know and trust. It shows home internet addresses.\n\nAnyone with your code can see yours. It can show roughly which area you live in, and someone could use it to knock your internet offline.\n\nIt also asks your router to open one port, UDP 34510, and to close it when you stop.";
static const char warning_join[] = "Only do this with someone you know and trust.\n\nYour friend, as the host, will be able to see your home internet address. Other friends in the room won't.";

static void doit(struct row *r, int n)
{
    int what = n < r->nbtn ? r->btn[n].act : NONE;
    char b[80];

    held = *r;

    switch (what)
    {
    case PLAY:
        if (r->locked)
            type(PLAY, "Server password", "", 32, 1, 0);
        else
            play("");
        break;
    case NXJOIN:
        if (r->locked)
            type(NXJOIN, "Room password", "", 32, 1, 0);
        else
            join_nx("");
        break;
    case FORGET: net_post(R_SAY, "forget", ""); break;
    case START: launch(n ? "s1" : r->arg); break;
    case PX_PLAY: launch("gta6"); break;
    case PX_STOP:
        net_post(R_SAY, "psxnet", one("game", "stop"));
        say("Closing PSXNet");
        break;
    case SVCOFF:
        net_post(R_SAY, "serviceoff", one("name", "XeMoNet"));
        say("Switching off");
        break;
    case PX_START:
        net_post(R_SAY, "psxnet", one("game", "start"));
        say("Starting PSXNet");
        break;
    case HOST: ask(HOST, "Read this before you host", warning, "I understand, host", "Back", 1); break;
    case JOINCODE: ask(JOINCODE, "Read this before you join", warning_join, "I understand, join", "Back", 1); break;
    case HOSTIP: type(HOSTIP, "Your home IP", "", 15, 0, 0); break;
    case MAXPLAYERS: max_friends = max_friends == 2 ? 4 : max_friends == 4 ? 6 : max_friends == 6 ? 8 : max_friends == 8 ? 12 : max_friends == 12 ? 16 : 2; break;
    case ENDFRIENDS: net_post(R_SAY, "endfriends", ""); say("Stopping"); break;
    case KICK:
    case BAN:
        snprintf(b, sizeof b, "%s %.50s?", what == BAN ? "Ban" : "Kick", r->name);
        ask(what, b, what == BAN ? "They won't be able to come back to this room." : "They can join again if they still have the code or password.", what == BAN ? "Ban" : "Kick", "Back", 1);
        break;
    case JOINROOM:
        if (r->locked)
            type(JOINROOM, "Room password", "", 32, 1, 0);
        else
            net_post(R_SAY, "join", one("name", r->name));
        break;
    case JOINPRIVATE: type(JOINPRIVATE, "Room name", "", 24, 0, 0); break;
    case CREATE: type(CREATE, "Name your room", "", 24, 0, 0); break;
    case LEAVE: net_post(R_SAY, "leave", ""); break;
    case RELAY: type(RELAY, "Relay code", "", 200, 0, 0); break;
    case NAME: type(NAME, "Your name", nick, 16, 0, 0); break;
    case SAY: type(SAY, "Message", "", 120, 0, 0); break;
    case INVITE:
        net_post(R_SAY, "say", three("game", r->arg, "addr", r->addr, "text", r->name));
        say("Your friends have been asked to join");
        break;
    case ACCEPT:
        held = *r;
        net_post(R_PLAY, "play", three("game", r->arg, "addr", r->ask, "pass", ""));
        say("Joining them");
        break;
    case THEME:
        modal.kind = M_THEME;
        pick_x = my_theme % 4;
        pick_y = my_theme / 4;
        break;
    case ICON:
        modal.kind = M_ICON;
        pick_shape = my_look ? (my_look - 1) % 32 : 0;
        pick_colour = my_look ? (my_look - 1) / 32 : 0;
        pick_shape = pick_shape < SHAPES ? pick_shape : 0;
        pick_colour = pick_colour < COLOURS ? pick_colour : 0;
        pick_x = pick_shape % 8;
        pick_y = pick_shape / 8;
        break;
    case NOPICTURE:
        net_post(R_SAY, "look", one("picture", "none"));
        my_pic[0] = 0;
        look_held = plat_ms() + 2500;
        break;
    case OPEN: opened = opened == r->id ? -1 : r->id; break;
    case EMPTY: filter = 1; break;

    default: break;
    }
}

static void typed(void)
{
    char b[8];
    const char *t = keys.text;

    switch (keys.act)
    {
    case PLAY: play(t); break;
    case NXJOIN: join_nx(t); break;
    case HOSTIP: host(t); break;
    case JOINCODE:
        one("agreed", "1");
        more("code", t);
        net_post(R_SAY, "friend", body);
        say("Connecting to your friend");
        break;
    case JOINROOM:
        one("name", held.name);
        more("pass", t);
        net_post(R_SAY, "join", body);
        break;
    case JOINPRIVATE:
    case CREATE:
        snprintf(first_answer, sizeof first_answer, "%s", t);
        type(keys.act == CREATE ? CREATE + 100 : JOINPRIVATE + 100, keys.act == CREATE ? "Password (leave empty for none)" : "Room password", "", 32, 1, keys.act == CREATE);
        return;
    case JOINPRIVATE + 100:
        one("name", first_answer);
        more("pass", t);
        net_post(R_SAY, "join", body);
        break;
    case CREATE + 100:
        one("name", first_answer);
        more("pass", t);
        snprintf(b, sizeof b, "8");
        more("max", b);
        ask(CREATE, "Show it in the public list?", "Everyone on this relay can see a public room and try to join it. For a private one, tell people its name.", "Public", "Private", 1);
        return;
    case RELAY: net_post(R_SAY, "relay", one("code", t)); break;
    case NAME: net_post(R_SAY, "nick", one("name", t)); break;
    case SAY: net_post(R_SAY, "say", one("text", t)); break;
    }

    modal.kind = M_NONE;
}

static void answered(int yes)
{
    char id[12];
    int what = modal.act;

    modal.kind = M_NONE;

    if (what == CREATE)
    {
        more("public", yes ? "1" : "0");
        net_post(R_SAY, "create", body);
        return;
    }

    if (!yes)
        return;

    switch (what)
    {
    case HOST: host(""); say("Setting up your room"); break;
    case JOINCODE: type(JOINCODE, "Friend code", "friend-", 62, 0, 0); break;
    case KICK:
    case BAN:
        snprintf(id, sizeof id, "%d", held.id);
        one("id", id);

        if (what == BAN)
            more("ban", "1");

        net_post(R_SAY, "kick", body);
        break;
    case START: launch(held.arg[0] ? held.arg : "nx"); break;
    case NONE: leaving = 1; break;
    }
}

static void results(void)
{
    int kind;
    char error[200], b[120];

    while (net_result(&kind, error, sizeof error))
    {
        if (error[0])
        {
            say(error);
            continue;
        }

        said_until = 0;

        if (kind == R_LAUNCH)
            leaving = 1;
        else if (kind == R_PLAY)
        {
            snprintf(b, sizeof b, "Start %s now?", game_name(held.arg));
            ask(START, b, game_version(held.arg)[0] == 0 ? "It goes straight to the server you picked." : "It goes to Multiplayer and joins by itself, which takes a minute or two. If it stops at the first menu, choose Multiplayer.", "Start", "Not yet", 0);
        }
        else if (kind == R_ROOM)
        {
            held.arg[0] = 0;
            ask(START, "Start Playtendoh now?", "Open the same Switch game and choose local wireless play. You go into the room by yourself.", "Start", "Not yet", 0);
        }
    }
}

static void press_key(void)
{
    size_t n = strlen(keys.text);

    if (keys.y < 4 || keys.x == 2)
    {
        char c = keys.y < 4 ? board[keys.symbols][keys.y][keys.x] : ' ';

        if (keys.shift && c >= 'a' && c <= 'z')
            c = (char)(c - 32);

        if ((int)n < keys.max && n + 1 < sizeof keys.text)
        {
            keys.text[n] = c;
            keys.text[n + 1] = 0;
        }
    }
    else if (keys.x == 0)
        keys.shift = !keys.shift;
    else if (keys.x == 1)
        keys.symbols = !keys.symbols;
    else if (keys.x == 3 && n)
        keys.text[n - 1] = 0;
    else if (keys.x == 4 && (n || keys.optional))
        typed();
}

static void pick_theme(uint32_t b)
{
    char t[4];

    if (b & (B_LEFT | B_RIGHT))
        pick_x = (pick_x + (b & B_RIGHT ? 1 : 3)) % 4;
    else if (b & (B_UP | B_DOWN))
        pick_y = !pick_y;
    else if (b & B_CIRCLE)
    {
        modal.kind = M_NONE;
        draw_theme(my_theme);
        return;
    }
    else if (b & B_CROSS)
    {
        my_theme = pick_x + pick_y * 4;
        snprintf(t, sizeof t, "%d", my_theme);
        net_post(R_SAY, "look", one("theme", t));
        look_held = plat_ms() + 2500;
        modal.kind = M_NONE;
    }

    draw_theme(pick_x + pick_y * 4);
}

static void pick_icon(uint32_t b)
{
    static const int across[4] = {8, 8, COLOURS, 2};
    char t[8];

    if (b & (B_LEFT | B_RIGHT))
        pick_x = (pick_x + (b & B_RIGHT ? 1 : across[pick_y] - 1)) % across[pick_y];
    else if (b & (B_UP | B_DOWN))
    {
        int was = pick_y;

        pick_y = (pick_y + (b & B_DOWN ? 1 : 3)) % 4;

        if (across[was] != across[pick_y])
            pick_x = pick_y == 2 ? pick_colour : pick_y == 3 ? 0 : pick_shape % 8;
    }
    else if (b & B_CIRCLE)
        modal.kind = M_NONE;
    else if (b & B_CROSS && pick_y == 3)
    {
        my_look = pick_x ? 0 : 1 + pick_shape + 32 * pick_colour;
        snprintf(t, sizeof t, "%d", my_look);
        net_post(R_SAY, "look", one("icon", t));
        look_held = plat_ms() + 2500;
        modal.kind = M_NONE;
    }
    else if (b & B_CROSS) /* picked: on to the next thing to choose */
    {
        if (pick_y < 2)
            pick_shape = pick_x + pick_y * 8;
        else
            pick_colour = pick_x;

        pick_x = pick_y < 2 ? pick_colour : 0;
        pick_y = pick_y < 2 ? 2 : 3;
    }
}

static void pressed(uint32_t b)
{
    if (modal.kind == M_THEME || modal.kind == M_ICON)
    {
        (modal.kind == M_THEME ? pick_theme : pick_icon)(b);
        return;
    }

    if (modal.kind == M_ASK)
    {
        if (b & (B_LEFT | B_RIGHT))
            modal.at = modal.choices > 1 ? !modal.at : 0;
        else if (b & B_CROSS)
            answered(modal.at == 0 && modal.choices > 1);
        else if (b & B_CIRCLE)
        {
            if (modal.act == CREATE) /* Back here must not create anything */
                modal.kind = M_NONE;
            else
                answered(0);
        }

        return;
    }

    if (modal.kind == M_KEYS)
    {
        int n;

        if (b & (B_UP | B_DOWN))
        {
            int was = keys.y;

            keys.y = (keys.y + (b & B_DOWN ? 1 : 4)) % 5;

            if (keys.y == 4)
                keys.x /= 2;
            else if (was == 4)
                keys.x *= 2;
        }
        else if (b & (B_LEFT | B_RIGHT))
        {
            n = keys.y < 4 ? 10 : 5;
            keys.x = (keys.x + (b & B_RIGHT ? 1 : n - 1)) % n;
        }
        else if (b & B_CROSS)
            press_key();
        else if (b & B_SQUARE && keys.text[0])
            keys.text[strlen(keys.text) - 1] = 0;
        else if (b & B_TRIANGLE)
            keys.shift = !keys.shift;
        else if (b & B_OPTIONS && (keys.text[0] || keys.optional))
            typed();
        else if (b & B_CIRCLE)
            modal.kind = M_NONE;

        return;
    }

    if (b & (B_L2 | B_R2))
    {
        tab = (tab + (b & B_R2 ? 1 : TABS - 1)) % TABS;
        sel = top = panel = button = 0;
        said_until = 0;
        chosen[0] = 0;
        net_watch(watched(), 1);
    }
    else if (b & (B_L1 | B_R1) && has_subs())
    {
        sub[tab] = (sub[tab] + (b & B_R1 ? 1 : nsubs[sub_row()] - 1)) % nsubs[sub_row()];
        sel = top = panel = button = 0;
        said_until = 0;
        chosen[0] = 0;
        net_watch(watched(), 1);
    }
    else if (b & (B_UP | B_DOWN))
    {
        int step = b & B_DOWN ? 1 : -1;

        if (panel)
            button = button + step < 0 || button + step >= rows[sel].nbtn ? button : button + step;
        else if (sel + step >= 0 && sel + step < nrows)
        {
            sel += step;
            button = 0;
            remember();
        }
    }
    else if (b & B_RIGHT && nrows && rows[sel].nbtn)
        panel = 1;
    else if (b & B_LEFT)
        panel = 0;
    else if (b & B_CROSS && nrows)
    {
        if (!panel && rows[sel].nbtn > 1)
            panel = 1;
        else
        {
            remember();
            doit(&rows[sel], panel ? button : 0);
        }
    }
    else if (b & B_CIRCLE)
    {
        if (panel)
            panel = 0;
        else
            ask(NONE, "Close Lobbyjack?", "Any room you're in keeps running in the background.", "Close", "Stay", 1);
    }
    else if (b & B_TRIANGLE && watched()[0])
        net_watch(watched(), 1);
    else if (b & B_SQUARE && server_sub())
    {
        filter = (filter + 1) % 3;
        remember();
    }
    else if (b & B_OPTIONS && server_sub() && nrows && rows[sel].nbtn && rows[sel].btn[0].act == PLAY)
    {
        /* its own button, so Join stays one press */
        struct row *r = &rows[sel];

        net_post(R_QUIET, "favourite", three("game", r->arg, "addr", r->addr, "on", r->fav ? "0" : "1"));
        say(r->fav ? "Taken off your favourites" : "Added to your favourites");
    }
}

int main(void)
{
    uint32_t was = 0;
    uint64_t next = 0, polled = 0;
    unsigned seen = 0;
    int dirty = 1, talking = 0;
    const char *wrong = plat_open();

    if (wrong || draw_load(plat_assets))
    {
        plat_exit();
        return 1;
    }

    net_start();
    net_watch(watched(), 1);

    while (!leaving)
    {
        uint32_t now = plat_buttons(), fresh = now & ~was;
        uint64_t t = plat_ms();

        if (fresh)
            next = t + 380;
        else if (now & (B_UP | B_DOWN | B_LEFT | B_RIGHT) && t >= next)
        {
            fresh = now & (B_UP | B_DOWN | B_LEFT | B_RIGHT);
            next = t + 85;
        }

        was = now;

        if (fresh)
        {
            pressed(fresh);
            dirty = 1;
        }

        /* PSXNet's list is only read when asked, so ask now and then while it's open */
        if (tab == PSXNET && t - polled > 6000)
        {
            polled = t;
            net_watch("p:", 1);
        }

        if (net_changes != seen)
        {
            seen = net_changes;
            results();
            dirty = 1;
        }

        if (talking != (t < said_until))
        {
            talking = t < said_until;
            dirty = 1;
        }

        if (dirty)
        {
            build();
            draw();
            plat_show(canvas);
            dirty = 0;
        }
        else
            usleep(12000);
    }

    plat_exit();

    return 0;
}
