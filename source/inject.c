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
#include "inject.h"
#include "notify.h"
#include "proxy.h"
#include "log.h"
#include "net.h"
#include "link.h"
#include "discovery.h"
#include "capture.h"
#include "arp.h"

static int valid_udp_frame(const uint8_t *f, int n)
{
    if (n < 42 || f[12] != 8 || f[13] != 0 || (f[14] >> 4) != 4 || f[23] != 17)
        return 0;

    int h = (f[14] & 15) * 4, len = (f[16] << 8) | f[17];
    return h >= 20 && len >= h + 8 && 14 + len <= n && !(f[20] & 0x3f) && !f[21];
}

void *inject_thread(void *arg)
{
    (void)arg;

    static uint8_t dg[LP_MAX_PKT], body[LP_MAX_BODY];

    while (link_up)
    {
        ssize_t dn = timed_recv(sock_fd, dg, sizeof dg, NULL, 0, &relay_queue);

        if (lp_restart_wanted())
            break;

        if (dn < 0)
        {
            if (errno == EINTR || errno == EMSGSIZE || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;

            break;
        }

        uint64_t began = mono_us();
        int n = lp_receive(dg, (size_t)dn, body);

        if (n == -2)
            break;

        // only frames from a player the relay vouched for, never our own
        if (n >= 24 && n <= MAX_FRAME && lp_mac_id(body + 6) && memcmp(body + 6, local_mac, 6))
            frame_in(body, n);

        uint64_t took = mono_us() - began;

        if (took > stall_inj_us)
            stall_inj_us = (unsigned long)took;
    }

    link_up = 0;

    return NULL;
}

void frame_in(const uint8_t *f, int flen)
{
    stat_rx_all++;

    uint16_t et = (uint16_t)((f[12] << 8) | f[13]);

    if (et == 0x88b5)
    {
        auto_receive(f, flen);
        return;
    }

    if (stat_rx_all <= 20)
    {
        int dp = -1, sp = -1;
        char who[INET_ADDRSTRLEN] = "";

        if (valid_udp_frame(f, flen))
        {
            int ihl = (f[14] & 0x0f) * 4;
            sp = (f[14 + ihl] << 8) | f[14 + ihl + 1];
            dp = (f[14 + ihl + 2] << 8) | f[14 + ihl + 3];
        }

        if (et == 0x0806 && flen >= 42)
        {
            uint32_t tpa;
            memcpy(&tpa, f + 14 + 24, 4);

            inet_ntop(AF_INET, &tpa, who, sizeof who);
        }

        dbg("[rx] relay->us type=0x%04x %s sport=%d dport=%d len=%u %s", et,
            et == 0x0806   ? "ARP who-has"
            : et == 0x0800 ? "IPv4"
                           : "?",
            sp, dp, flen, who);
    }

    if (et == 0x0806)
    {
        handle_arp(f, flen);
        return;
    }

    if (valid_udp_frame(f, flen))
    {
        int ihl = (f[14] & 0x0f) * 4;
        int dp = (f[14 + ihl + 2] << 8) | f[14 + ihl + 3];

        if (mark_seen(rx_seen, &n_rxseen, dp))
            dbg("[rx] NEW udp dport %d from relay (peer sends here)", dp);
    }

    tunnel_to_local(f, flen);
}
