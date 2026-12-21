#ifndef RPCN_H
#define RPCN_H

#include <stddef.h>

/* Live RPCN (PS3 online) stats as JSON, for the PS3 emulator tab:
 *   {"total":122,"games":[{"name":"Demon's Souls","online":5},...]}
 * total is -1 until the first fetch lands. Serves a cached copy and
 * refreshes it in the background, so it never blocks the caller. */
size_t rpcn_json(char *out, size_t size);

/* Parse the rpcs3.net/rpcn page HTML into that JSON. No network; exposed
 * so the parser can be tested against a saved copy of the page. */
size_t rpcn_parse(const char *html, char *out, size_t size);

#endif
