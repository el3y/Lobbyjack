/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "autoload.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int c, char **v)
{
    char why[160];
    if (c == 3) { const char *p = al_plugin(v[2]); puts(p ? p : "-"); return 0; }
    int r = al_ask(atoi(v[1]), v[2], v[3], why, sizeof why);
    printf("%d %s\n", r, r ? why : ""); return 0;
}
