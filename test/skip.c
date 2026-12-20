/* Which of a game's programs is multiplayer. SPDX-License-Identifier: GPL-3.0-or-later */
#include "allow.h"
#include "skip.h"
#include <stdio.h>
int main(void)
{
    static const struct { const char *n; int w; } t[] = {{"default_mp.elf", 1}, {"iw6mp.elf", 1}, {"mp.elf", 1}, {"s1_MP.elf", 1}, {"default.elf", 0}, {"eboot.bin", 0}, {"default_mp.bin", 0}, {"temple.elf", 0}, {"dump_tool.elf", 0}, {"mp_x.elf", 1}, {"default_mp64.elf", 1}, {"", 0}, {".elf", 0}};
    int bad = 0;
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) { int ok = sk_is_mp(t[i].n) == t[i].w; bad += !ok; printf("%s %s %s multiplayer\n", ok ? "PASS" : "FAIL", t[i].n[0] ? t[i].n : "(no name)", t[i].w ? "is" : "isn't"); }
    static const struct { const char *n; unsigned long long a, b; int w; } r[] = {{"a library's range", 0x800000000, 0x800048000, 1}, {"low PS4 memory", 0x80298000, 0x802e0000, 1}, {"nothing", 0, 0, 0}, {"already open", 0, ~0ull, 0}, {"upside down", 0x900000, 0x800000, 0}, {"a kernel address", 0xffff800000000000ull, 0xffff800000040000ull, 0}, {"far too big", 0x10000, 0x7fffffffffff, 0}};
    int n = (int)(sizeof t / sizeof *t + sizeof r / sizeof *r);
    for (size_t i = 0; i < sizeof r / sizeof *r; i++) { int ok = aw_sane(r[i].a, r[i].b) == r[i].w; bad += !ok; printf("%s %s is %s\n", ok ? "PASS" : "FAIL", r[i].n, r[i].w ? "taken" : "left alone"); }
    printf("\n%d passed, %d failed\n", n - bad, bad);
    return bad > 0;
}
