/* Asks the home router to open a port, the way games do (UPnP).
 *
 * Copyright (C) 2026 Lobbyjack contributors
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Only used when a player chooses to host. Answers are only believed from the
 * address that sent them, and that has to be on the home network.
 */
#ifdef __linux__
#define _GNU_SOURCE
#endif
#include "host.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define LEASE 14400

int router_test_port;

static uint32_t router_ip;
static int router_port;
static char control[256], service[80];

/* strcasestr is not in the PS4 SDK */
static char *find_word(char *text, const char *word)
{
    size_t n = strlen(word);

    for (; *text; text++)
        if (!strncasecmp(text, word, n))
            return text;

    return NULL;
}

static int at_home(uint32_t be)
{
    uint32_t a = ntohl(be);

    return a >> 24 == 10 || a >> 20 == 0xac1 || a >> 16 == 0xc0a8 || (router_test_port && a >> 24 == 127);
}

static struct sockaddr_in address(uint32_t ip, int port)
{
    struct sockaddr_in a;

    memset(&a, 0, sizeof a);
#ifndef __linux__
    a.sin_len = sizeof a;
#endif
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = ip;

    return a;
}

/* Splits http://1.2.3.4:80/path. The address must be the router that answered. */
static int split(const char *url, uint32_t from, int *port, char *path, size_t size)
{
    char ip[16];
    struct in_addr a;

    if (strncasecmp(url, "http://", 7))
        return -1;

    url += 7;

    size_t n = strspn(url, "0123456789.");

    if (!n || n >= sizeof ip)
        return -1;

    memcpy(ip, url, n);
    ip[n] = 0;
    url += n;
    *port = 80;

    if (*url == ':')
        *port = (int)strtol(url + 1, (char **)&url, 10);

    if (inet_pton(AF_INET, ip, &a) != 1 || a.s_addr != from || *port < 1 || *port > 65535 || (*url && *url != '/'))
        return -1;

    return snprintf(path, size, "%s", *url ? url : "/") < (int)size ? 0 : -1;
}

/* One request. Returns the HTTP status; out gets the whole answer. */
static int request(const char *head, const char *body, char *out, size_t size)
{
    int s = socket(AF_INET, SOCK_STREAM, 0), status = -1;
    struct sockaddr_in a = address(router_ip, router_port);
    struct timeval tv = {3, 0};
    size_t n = 0;
    time_t began = time(NULL);

    out[0] = 0;

    if (s < 0)
        return -1;

    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);

    if (!connect(s, (struct sockaddr *)&a, sizeof a) && send(s, head, strlen(head), MSG_NOSIGNAL) == (ssize_t)strlen(head) &&
        (!*body || send(s, body, strlen(body), MSG_NOSIGNAL) == (ssize_t)strlen(body)))
        while (n + 1 < size && time(NULL) - began < 6)
        {
            ssize_t k = recv(s, out + n, size - 1 - n, 0);

            if (k <= 0)
                break;

            n += (size_t)k;
            out[n] = 0;

            if (strstr(out, "</s:Envelope>") || strstr(out, "</root>"))
                break;
        }

    out[n] = 0;
    close(s);

    if (!strncmp(out, "HTTP/1.", 7) && n > 12)
        status = atoi(out + 9);

    return status;
}

static int value(const char *xml, const char *tag, char *out, size_t size)
{
    char open[48];

    snprintf(open, sizeof open, "<%s>", tag);

    const char *a = strstr(xml, open), *b = a ? strchr(a += strlen(open), '<') : NULL;

    if (!b || (size_t)(b - a) >= size)
        return -1;

    memcpy(out, a, (size_t)(b - a));
    out[b - a] = 0;

    return 0;
}

static int describe(const char *path)
{
    const size_t size = 64 << 10;
    char head[400], *xml = malloc(size);
    int ok = -1;

    if (!xml)
        return -1;

    snprintf(head, sizeof head, "GET %s HTTP/1.1\r\nHost: %s:%d\r\nConnection: close\r\n\r\n", path,
             inet_ntoa((struct in_addr){.s_addr = router_ip}), router_port);

    if (request(head, "", xml, size) == 200)
        for (const char *p = strstr(xml, "<serviceType>"); p && ok; p = strstr(p + 1, "<serviceType>"))
        {
            char where[200];
            int port = router_port;

            if (value(p, "serviceType", service, sizeof service) ||
                (!strstr(service, ":WANIPConnection:") && !strstr(service, ":WANPPPConnection:")) ||
                strpbrk(service, "\"\r\n&") || value(p, "controlURL", where, sizeof where) || strpbrk(where, " \r\n"))
                continue;

            if (!strncasecmp(where, "http://", 7))
            {
                if (split(where, router_ip, &port, control, sizeof control))
                    continue;

                router_port = port;
            }
            else
                snprintf(control, sizeof control, "%s%s", where[0] == '/' ? "" : "/", where);

            ok = 0;
        }

    free(xml);

    return ok;
}

int router_find(uint32_t home_ip)
{
    static const char *kinds[] = {"urn:schemas-upnp-org:device:InternetGatewayDevice:1",
                                  "urn:schemas-upnp-org:device:InternetGatewayDevice:2",
                                  "urn:schemas-upnp-org:service:WANIPConnection:1"};
    int s = socket(AF_INET, SOCK_DGRAM, 0), found = -1;
    struct sockaddr_in to = address(router_test_port ? htonl(INADDR_LOOPBACK) : inet_addr("239.255.255.250"),
                                    router_test_port ? router_test_port : 1900);
    struct timeval tv = {0, 300000};
    unsigned char hops = 2;
    struct in_addr out = {.s_addr = home_ip};

    control[0] = 0;

    if (s < 0)
        return -1;

    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, &hops, sizeof hops);

    if (!router_test_port)
        setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, &out, sizeof out);

    for (int round = 0; round < 2 && found; round++)
    {
        time_t began = time(NULL);

        for (unsigned i = 0; i < sizeof kinds / sizeof *kinds; i++)
        {
            char ask[256];
            int n = snprintf(ask, sizeof ask, "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\n"
                                              "MAN: \"ssdp:discover\"\r\nMX: 1\r\nST: %s\r\n\r\n", kinds[i]);

            (void)!sendto(s, ask, (size_t)n, 0, (struct sockaddr *)&to, sizeof to);
        }

        while (found && time(NULL) - began < 3)
        {
            char b[2048], path[256], *where;
            struct sockaddr_in from;
            socklen_t len = sizeof from;
            ssize_t n = recvfrom(s, b, sizeof b - 1, 0, (struct sockaddr *)&from, &len);

            if (n <= 0 || !at_home(from.sin_addr.s_addr))
                continue;

            b[n] = 0;
            where = find_word(b, "\nlocation:");

            if (!where)
                continue;

            where += 10;
            where += strspn(where, " ");
            where[strcspn(where, "\r\n ")] = 0;

            if (split(where, from.sin_addr.s_addr, &router_port, path, sizeof path))
                continue;

            router_ip = from.sin_addr.s_addr;
            found = describe(path);
        }
    }

    close(s);

    return found;
}

static int call(const char *action, const char *args, char *out, size_t size)
{
    char body[1024], head[640];

    if (!control[0])
        return -1;

    int n = snprintf(body, sizeof body,
                     "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
                     "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:%s xmlns:u=\"%s\">%s</u:%s>"
                     "</s:Body></s:Envelope>", action, service, args, action);

    if (n >= (int)sizeof body)
        return -1;

    snprintf(head, sizeof head, "POST %s HTTP/1.1\r\nHost: %s:%d\r\nContent-Type: text/xml; charset=\"utf-8\"\r\n"
                                "SOAPAction: \"%s#%s\"\r\nContent-Length: %d\r\nConnection: close\r\n\r\n",
             control, inet_ntoa((struct in_addr){.s_addr = router_ip}), router_port, service, action, n);

    return request(head, body, out, size);
}

int router_open(uint32_t home_ip, int port)
{
    char args[512], out[4096];

    /* some routers only take a port without an end time */
    for (int lease = LEASE; ; lease = 0)
    {
        snprintf(args, sizeof args, "<NewRemoteHost></NewRemoteHost><NewExternalPort>%d</NewExternalPort>"
                 "<NewProtocol>UDP</NewProtocol><NewInternalPort>%d</NewInternalPort><NewInternalClient>%s</NewInternalClient>"
                 "<NewEnabled>1</NewEnabled><NewPortMappingDescription>Lobbyjack</NewPortMappingDescription>"
                 "<NewLeaseDuration>%d</NewLeaseDuration>", port, port, inet_ntoa((struct in_addr){.s_addr = home_ip}), lease);

        if (call("AddPortMapping", args, out, sizeof out) == 200)
            return 0;

        if (!lease)
            return -1;
    }
}

int router_close(int port)
{
    char args[200], out[2048];

    snprintf(args, sizeof args, "<NewRemoteHost></NewRemoteHost><NewExternalPort>%d</NewExternalPort>"
                                "<NewProtocol>UDP</NewProtocol>", port);

    return call("DeletePortMapping", args, out, sizeof out) == 200 ? 0 : -1;
}

int router_address(char ip[16])
{
    char out[4096];
    struct in_addr a;

    ip[0] = 0;

    return call("GetExternalIPAddress", "", out, sizeof out) == 200 && !value(out, "NewExternalIPAddress", ip, 16) &&
           inet_pton(AF_INET, ip, &a) == 1 ? 0 : -1;
}
