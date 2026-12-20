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

#ifndef BETTERLAN_PROCESS_H
#define BETTERLAN_PROCESS_H

#include "betterlan.h"

extern int bl_own_process;

int bl_other_copy_running(void);
void kill_previous(void);
void bl_name_process(void);
int bl_inside_game(void);
pid_t bl_game_program(const char *id, char *program, size_t size);
int bl_open_game(char title[10]);
int bl_app_open(void);
void bl_end_older_instances(void);
void bl_end_other_copies(void);

#endif
