/* Reads a web page with the console's own libraries, found when first needed.
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The library calls and their order follow nexHEN's downloader by ItsJokerZz
 * (GPL-3.0-or-later). Secure pages are only read when their certificate checks out.
 */
#include "betterlan.h"
#include "process.h"
#include "rooms.h"
#include "log.h"

#include <pthread.h>

struct cert { const char *text; size_t size; };

static const char *const roots[] = {
#include "roots.h"
};

static int (*pool_create)(const char *, int, int);
static int (*ssl_init)(size_t);
static int (*http_init)(int, int, size_t);
static int (*create_template)(int, const char *, int, int);
static int (*delete_template)(int);
static int (*create_connection)(int, const char *, int);
static int (*delete_connection)(int);
static int (*create_request)(int, int, const char *, uint64_t);
static int (*delete_request)(int);
static int (*add_header)(int, const char *, const char *, int);
static int (*send_request)(int, const void *, size_t);
static int (*get_status)(int, int *);
static int (*read_data)(int, void *, size_t);
static int (*load_cert)(int, int, const struct cert **, const struct cert *, const struct cert *);
static int (*set_resolve)(int, uint32_t), (*set_connect)(int, uint32_t), (*set_send)(int, uint32_t), (*set_recv)(int, uint32_t);

static int context = -1;

static int start(void)
{
    static int tried;
    static const struct { uint32_t id; const char *name; } modules[] = {
        {0x8000001c, "libSceNet.sprx"}, {0x8000000b, "libSceSsl.sprx"}, {0x8000000a, "libSceHttp.sprx"}};
    uint32_t at[3] = {0};

    if (tried)
        return context < 0 ? -1 : 0;

    tried = 1;

    for (int i = 0; i < 3; i++)
    {
        sceSysmoduleLoadModuleInternal(modules[i].id);

        if (kernel_dynlib_handle(getpid(), modules[i].name, &at[i]))
        {
            dbg("[rooms] %s is not available", modules[i].name);
            return -1;
        }
    }

    const struct { int from; const char *name; void *to; } calls[] = {
        {0, "sceNetPoolCreate", &pool_create}, {1, "sceSslInit", &ssl_init}, {2, "sceHttpInit", &http_init},
        {2, "sceHttpCreateTemplate", &create_template}, {2, "sceHttpDeleteTemplate", &delete_template},
        {2, "sceHttpCreateConnectionWithURL", &create_connection}, {2, "sceHttpDeleteConnection", &delete_connection},
        {2, "sceHttpCreateRequestWithURL", &create_request}, {2, "sceHttpDeleteRequest", &delete_request},
        {2, "sceHttpAddRequestHeader", &add_header}, {2, "sceHttpSendRequest", &send_request},
        {2, "sceHttpGetStatusCode", &get_status}, {2, "sceHttpReadData", &read_data},
        {2, "sceHttpsLoadCert", &load_cert}, {2, "sceHttpSetResolveTimeOut", &set_resolve},
        {2, "sceHttpSetConnectTimeOut", &set_connect}, {2, "sceHttpSetSendTimeOut", &set_send},
        {2, "sceHttpSetRecvTimeOut", &set_recv}};

    for (size_t i = 0; i < sizeof calls / sizeof *calls; i++)
    {
        intptr_t f = kernel_dynlib_dlsym(getpid(), at[calls[i].from], calls[i].name);

        if (!f)
        {
            dbg("[rooms] %s is missing", calls[i].name);
            return -1;
        }

        memcpy(calls[i].to, &f, sizeof f);
    }

    int pool = pool_create("lanparty", 128 << 10, 0), tls = pool < 0 ? pool : ssl_init(512 << 10);

    context = tls < 0 ? tls : http_init(pool, tls, 512 << 10);

    if (context < 0)
    {
        dbg("[rooms] web start-up failed (%#x)", (unsigned)context);
        return -1;
    }

    static struct cert all[sizeof roots / sizeof *roots];
    static const struct cert *list[sizeof roots / sizeof *roots];
    int n = (int)(sizeof roots / sizeof *roots);

    for (int i = 0; i < n; i++)
    {
        all[i].text = roots[i];
        all[i].size = strlen(roots[i]);
        list[i] = &all[i];
    }

    int rc = load_cert(context, n, list, NULL, NULL);

    if (rc < 0)
        dbg("[rooms] certificates did not load (%#x)", (unsigned)rc);

    return 0;
}

int lp_fetch(const char *url, const char *header, char *out, size_t size)
{
    static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
    int status = -1, rc = -1;
    size_t n = 0;

    out[0] = 0;
    pthread_mutex_lock(&one);

    if (start())
    {
        pthread_mutex_unlock(&one);
        return -1;
    }

    int t = create_template(context, "LANParty/0.7", 2, 1), c = t < 0 ? -1 : create_connection(t, url, 0);
    int r = c < 0 ? -1 : create_request(c, 0, url, 0);

    if (r >= 0)
    {
        set_resolve(r, 8000000);
        set_connect(r, 10000000);
        set_send(r, 10000000);
        set_recv(r, 15000000);

        if (header)
        {
            char name[40];
            size_t k = strcspn(header, ":");

            snprintf(name, sizeof name, "%.*s", (int)k, header);
            add_header(r, name, header + k + 2, 0);
        }

        rc = send_request(r, NULL, 0);

        if (rc >= 0)
            rc = get_status(r, &status);

        while (rc >= 0 && status == 200 && n + 1 < size)
        {
            rc = read_data(r, out + n, size - 1 - n);

            if (rc <= 0)
                break;

            n += (size_t)rc;
        }
    }

    out[n] = 0;

    if (rc < 0)
    {
        dbg("[rooms] a list could not be read (status %d, %#x)", status, (unsigned)rc);
        status = -1;
    }

    if (r >= 0)
        delete_request(r);

    if (c >= 0)
        delete_connection(c);

    if (t >= 0)
        delete_template(t);

    pthread_mutex_unlock(&one);

    return status;
}

int lp_title_open(const char *title_id)
{
    char open[10];

    return bl_open_game(open) && !strcmp(open, title_id);
}
