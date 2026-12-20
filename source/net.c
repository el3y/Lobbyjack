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
#include "net.h"
#include "log.h"
#include "link.h"

const char *macstr(const uint8_t *m, char *o)
{
    sprintf(o, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
    return o;
}

void tune_udp(int fd)
{
    int size = 64 << 10, one = 1;

    if (setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &size, sizeof size) < 0 ||
        setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &size, sizeof size) < 0)
        dbg("[net] UDP buffer tuning failed errno=%d", errno);

    if (setsockopt(fd, SOL_SOCKET, SO_TIMESTAMP, &one, sizeof one) < 0)
        dbg("[net] queue timestamps unavailable errno=%d", errno);
}

static void queue_note(struct msghdr *msg, struct queue_stats *stats)
{
    for (struct cmsghdr *c = CMSG_FIRSTHDR(msg); c; c = CMSG_NXTHDR(msg, c))
    {
        if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_TIMESTAMP &&
            c->cmsg_len >= CMSG_LEN(sizeof(struct timeval)))
        {
            struct timeval then, now;
            memcpy(&then, CMSG_DATA(c), sizeof then);
            gettimeofday(&now, NULL);

            long us = (now.tv_sec - then.tv_sec) * 1000000L + now.tv_usec - then.tv_usec;

            if (us >= 0)
            {
                stats->count++;
                stats->total_us += (unsigned long)us;

                if ((unsigned long)us > stats->max_us)
                    stats->max_us = (unsigned long)us;

                if ((unsigned long)us > stats->window_max_us)
                    stats->window_max_us = (unsigned long)us;
            }
        }
    }
}

ssize_t timed_recv(int fd, void *buf, size_t size, struct sockaddr_in *from, int flags, struct queue_stats *stats)
{
    union {
        struct cmsghdr align;
        char bytes[128];
    } control;

    struct iovec io = {buf, size};
    struct msghdr msg;

    memset(&msg, 0, sizeof msg);
    msg.msg_name = from;
    msg.msg_namelen = from ? sizeof *from : 0;
    msg.msg_iov = &io;
    msg.msg_iovlen = 1;
    msg.msg_control = control.bytes;
    msg.msg_controllen = sizeof control.bytes;

    ssize_t n = recvmsg(fd, &msg, flags);

    if (n >= 0)
    {
        queue_note(&msg, stats);

        if (msg.msg_flags & MSG_TRUNC)
        {
            errno = EMSGSIZE;
            return -1;
        }
    }

    return n;
}

int resolve_host(const char *host, struct in_addr *out)
{
    if (inet_pton(AF_INET, host, out) == 1)
        return 0;

    int rid = sceNetResolverCreate("lanparty", 0, 0);

    if (rid >= 0)
    {
        struct in_addr a;
        a.s_addr = 0;

        int rc = sceNetResolverStartNtoa(rid, host, &a, RESOLVE_TIMEO, RESOLVE_RETRY, 0);
        sceNetResolverDestroy(rid);

        if (rc >= 0 && a.s_addr)
        {
            *out = a;
            return 0;
        }
    }

    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;

    if (getaddrinfo(host, NULL, &hints, &res) == 0 && res)
    {
        *out = ((struct sockaddr_in *)(void *)res->ai_addr)->sin_addr;

        freeaddrinfo(res);

        return 0;
    }

    if (res)
        freeaddrinfo(res);

    return -1;
}

int discover_iface(void)
{
    struct ifaddrs *ifa, *p;

    if (getifaddrs(&ifa))
    {
        dbg("[if] getifaddrs errno=%d", errno);
        return -1;
    }

    char pick[IFNAMSIZ] = "";

    for (int pass = 0; pass < 3 && !pick[0]; pass++)
        for (p = ifa; p; p = p->ifa_next)
        {
            if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET)
                continue;

            if (p->ifa_flags & IFF_LOOPBACK)
                continue;

            if (!(p->ifa_flags & IFF_UP))
                continue;

            if (pass == 0 && strcmp(p->ifa_name, "eth0"))
                continue;

            if (pass == 1 && strcmp(p->ifa_name, "wlan0"))
                continue;

            strncpy(pick, p->ifa_name, IFNAMSIZ - 1);
            break;
        }
    if (!pick[0])
    {
        freeifaddrs(ifa);
        return -1;
    }

    strncpy(ifname, pick, IFNAMSIZ - 1);

    for (p = ifa; p; p = p->ifa_next)
    {
        if (strcmp(p->ifa_name, ifname) || !p->ifa_addr)
            continue;

        if (p->ifa_addr->sa_family == AF_INET)
        {
            uint32_t a = ((struct sockaddr_in *)p->ifa_addr)->sin_addr.s_addr;

            if ((ntohl(a) & 0xffff0000u) != 0x0a0d0000u)
            {
                primary_ip_be = a;

                if (p->ifa_netmask)
                {
                    primary_mask_be = ((struct sockaddr_in *)p->ifa_netmask)->sin_addr.s_addr;
                    primary_broadcast_be = a | ~primary_mask_be;
                }
            }
        }
        else if (p->ifa_addr->sa_family == AF_LINK)
        {
            struct sockaddr_dl *s = (struct sockaddr_dl *)p->ifa_addr;

            if (s->sdl_alen == 6)
                memcpy(local_mac, LLADDR(s), 6);
        }
    }

    freeifaddrs(ifa);

    dbg("[if] using %s", ifname); // no addresses, so the log is safe to share

    return 0;
}

// the relay hands out MACs whose last two bytes are the player's 10.13.x.x host
uint32_t seg_host_from_mac(const uint8_t *m)
{
    return (uint32_t)m[4] << 8 | m[5];
}

int lp_resolve(const char *host, struct in_addr *out)
{
    return resolve_host(host, out);
}

int tunnel_send(const uint8_t *frame, int flen)
{
    if (flen < 14 || flen > MAX_FRAME || !lp_in_room())
        return -1;

    if (lp_send(LP_K_FRAME, frame, (size_t)flen) == 0)
        return 0;

    stat_tx_drop++;

    return -1;
}

uint16_t csum16(const uint8_t *p, int n)
{
    uint32_t s = 0;

    for (int i = 0; i + 1 < n; i += 2)
        s += (uint32_t)((p[i] << 8) | p[i + 1]);

    if (n & 1)
        s += (uint32_t)(p[n - 1] << 8);

    while (s >> 16)
        s = (s & 0xffff) + (s >> 16);

    return (uint16_t)~s;
}
