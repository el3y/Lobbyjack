/* ElysiumNet shell start. Copyright (C) 2026 Lobbyjack contributors. SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef LP_ELY_H
#define LP_ELY_H

const char *ely_start(void); /* starts elysium-ps5.elf through the ELF loader; NULL ok, else a message */
int ely_installed(void);     /* is elysium-ps5.elf where we can reach it? */

#endif
