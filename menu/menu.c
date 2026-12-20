/* Opens Lobbyjack's menu on the TV, over any game. Start it from nexHEN's Payloads.
 * Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
int main(void)
{
    static const char ask[] = "POST /api/tv HTTP/1.1\r\nHost: 127.0.0.1:9040\r\nX-LAN-Party: 1\r\nContent-Length: 0\r\n\r\n";
    char b[256];
    struct sockaddr_in a;
    int s = socket(AF_INET, SOCK_STREAM, 0);

    memset(&a, 0, sizeof a);
    a.sin_len = sizeof a;
    a.sin_family = AF_INET;
    a.sin_port = htons(9040);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (s >= 0 && !connect(s, (struct sockaddr *)&a, sizeof a) && send(s, ask, sizeof ask - 1, 0) > 0)
        (void)!recv(s, b, sizeof b, 0);

    if (s >= 0)
        close(s);

    return 0;
}
