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

#ifndef BETTERLAN_NOTIFY_H
#define BETTERLAN_NOTIFY_H

#include "betterlan.h"

#define BL_NOTIFY_LOADED       "Lobbyjack is running"
#define BL_NOTIFY_STOPPED      "Lobbyjack stopped"
#define BL_NOTIFY_DISCONNECTED "Lobbyjack lost the relay, reconnecting"
#define BL_NOTIFY_RECONNECTED  "Lobbyjack is back online"

void notify(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#endif
