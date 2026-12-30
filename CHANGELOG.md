# Changelog

All notable changes to Lobbyjack. Newest first. Versions are the `VERSION`
file / `LP_RELEASE`, matching the git tags.

## 0.9.57 (test build)
New server lists, written from each port's source and checked against stand-in
servers, but not yet tried on a console or against the live lists.
- Half-Life and Counter-Strike, through XashPS5 (PPSA19111). The list comes
  from the address that port's engine has built in (xash.su/server-list), and
  each server is then asked itself: Xash's own kind with "info 49", the
  original engine's kind with the usual Source query. Join writes
  xash_args.txt ("-game cstrike +connect <address>", with "gs" for the original
  engine's kind) and removes it once the game runs.
- Open Arena, Team Arena, Quake III Classic and Elite Force, through the PS4
  ioQuake3 packages (QUAK03002, 03001, 03003, 03004). Each asks the master,
  port and protocol its package is compiled with; Team Arena keeps only
  servers running the missionpack. Join writes autoexec.cfg into the game's
  folder under /data/ioq3 and removes it after the game has had time to read it.
- Games now has more sub-tabs than fit, so the strip slides, with < and > marks.
- Still not added: Jedi Academy, Wolfenstein/Enemy Territory and Xonotic. No
  PS4 or PS5 homebrew port of them turned up.

## 0.9.56
- New: World of Padman, a free cartoon shooter on the Quake III engine, has its
  own tab under Games with live public servers and one-press Join. It needs the
  PS5 port (PPSA99517) from chrhaeusler/worldofpadman. The master server, name
  and protocol are the ones in that port's source; the join uses its
  cmdline.txt, as Quake's does. Not yet tried on a console.
- New: favourite servers. OPTIONS on a server keeps it at the top of its list,
  with a heart; OPTIONS again takes it off. Kept in /data/LANParty/servers.txt.
- New: the last three servers joined in each game are kept near the top.
- New: Square now steps through three views: servers with players, all
  servers, and only servers with room (not full, not locked).
- New: the number of people playing each game shows beside its tab on CoD-x and
  Games, refreshed every few minutes while those tabs are open.
- New: a pop-up says who joined or left the room you are in.
- Phone menu: World of Padman added next to Quake III.
- Not added, and why: OpenArena, Team Arena and classic Quake III need a
  different engine build than PS5_Quake3e. Half-Life/Counter-Strike (XashPS5),
  Quake II, Quake and OpenRCT2 have PS5 ports, but their own notes say online
  play is untested or left out. LittleBigPlanet 3 still waits for a built
  plugin.

## 0.9.55
A check-over of the whole program, with the fixes it turned up.
- Games: the "More online" tab is gone. It was left empty in 0.9.54 once Fortnite
  and Minecraft got their own tabs. Minecraft is back in the XeMoNet list too, and
  the Minecraft tab no longer shows Minecraft Dungeons.
- Fortnite, Minecraft and Los Santos Online show their description straight away
  instead of a blank screen while the games are looked up, and a tab you switch
  to now loads at once (it could sit on "Looking" for up to four seconds).
- Launch: when a game has more than one copy listed, the one that is really on a
  drive is tried first, so the PS5 isn't asked to start a deleted copy (which put
  up "Can't find what you're looking for") before the real one.
- The menu address shown on the TV, in Settings and in the pop-up now has the
  port the menu really took. It always said 9040, even after moving to a spare
  port because a stuck copy held that one.
- Settings, Version: says whether you're up to date, or which version is out.
- Server lists: a server name from the backup web list (gameserve.rs) holding a
  quote or backslash could break the whole list; names are cleaned now, player
  counts are capped, and entries with no port are dropped.
- PS3 (RPCN) player list: fixed a write past the end of a buffer when the list
  was longer than fits. Found by fuzzing; the other readers (room lists, server
  replies, friends messages, the menu's web server) were fuzzed too and held up.
- Phone menu: Modern Warfare Remastered now sits with the other CoD-x games (it
  was under the Recomp games), and the Black Ops III button is gone, as that
  game is joined from its own in-game browser.
- Setup and Thanks text brought up to date (Black Ops III, the EZFN package,
  where the Los Santos Online tab is, credit for the MWR and backup lists).

## 0.9.54
- Launch now tries every installed copy of a game, not just the first one
  found. If you have two copies of the same game (e.g. a dead/leftover install
  and a working one), and the first won't boot, Lobbyjack falls back to the
  next until one starts, instead of giving up with "Couldn't start the game".
  Fixes Advanced Warfare not launching when a stub CUSA00803 was picked ahead
  of the working CUSA00851. The jump-to-Multiplayer skip now follows the copy
  that actually booted.
- Fortnite and Minecraft moved out of the "More online" list into their own
  tabs under Games (alongside Los Santos Online and Quake III), each with a
  short description so the tab doesn't look empty.
- Server rows now show the best game version in the right-hand box, above Join
  (e.g. "v1.24 · 42 ms"), for CoD-x and the other servers that have a known
  required version.

## 0.9.53
- Black Ops III tab now points to BOIII's own in-game server browser instead of
  a partial server list and a Join that can't connect. BO3 runs on BOIII
  (Steam-based), a different network from the other three, so its browser is the
  way to see every room and join; Lobbyjack still boots the game one-click and
  lists the setup it needs (1.33, zone files, autoload, Extra Memory).

## 0.9.52
- Fortnite (EZFN): recognise and boot the standalone EZFN PS5 package
  (EZFN12610, version 1.00) from the More online list, not just retail
  Fortnite. The online-game scan now also sees EZFN##### folders, which it
  skipped before because it only looked at CUSA (PS4) games.

## 0.9.51
- Black Ops III (T7) added to the CoD-x tab, with CoD-x v4.00 bundled. Pick it
  for one-click launch and its public server list (through the T7 aggregator,
  since BO3 follows BOIII rather than the master the other three share). Needs
  game version 1.33; turn on nexHEN's Extra Memory for PS4 Games for custom maps.
  The bundled v4.00 plugin also fixes the Modern Warfare Remastered multiplayer
  crash and the empty Find Game screen.

## 0.9.50
- Launch any regional copy of the CoD games. The app finds an installed game by
  its real title rather than a fixed content-id list, and no longer skips a copy
  flagged as "media" (some regional discs set that flag), so EU/US/other builds
  all work. Modern Warfare Remastered is now wired into the launcher too — before
  this, only Ghosts and Advanced Warfare could be started from the app.

## 0.9.49
- Record the game versions CoD-x needs, in the how-to and the in-game list:
  Ghosts 1.21, Advanced Warfare 1.24, Modern Warfare Remastered 1.15. The
  game must be on that exact version; a different one (a base 1.00 install
  included) crashes on boot or when opening Multiplayer.

## 0.9.48
- Server lists fall back to the [gameserve.rs](https://gameserve.rs) HTTPS API
  when a game's own UDP master answers nothing, so the list can still fill if a
  master is down, blocked or slow to resolve. It degrades silently to the old
  behaviour on any failure, and is only tried after the master comes up empty.

## 0.9.47
- In-app log viewer: **Settings → View log** shows the most recent activity on
  the console, and `http://<console-ip>:9040/log` serves the full log as plain
  text you can copy from a phone browser (LAN-only). New payload routes
  `GET /api/logtail` and `GET /log`.
- Continuous integration: `ci.yml` runs the full test suite and builds the
  payload on every push and pull request; `release.yml` publishes a GitHub
  Release when a `v*` tag is pushed.

## 0.9.46
- Modern Warfare Remastered: query its master with H1-Mod protocol **2** (the
  value its own client uses), so the live server list fills instead of coming
  back empty.

## 0.9.45
- Modern Warfare Remastered: point the server list at its real master,
  `h1.auroramod.dev` (with `master.ezz.lol` fallbacks), instead of AlterWare,
  which only hosts Ghosts and Advanced Warfare.

## 0.9.44
- Call of Duty moves to its own **CoD-x** tab (first in the bar), and
  **Modern Warfare Remastered (H1)** joins Ghosts and Advanced Warfare there.
  The updated CoD-x.sprx is bundled.

## 0.9.43
- Online play: warn to block Sony's servers with a DNS before going online, on
  the Setup screen and in the how-to.

## 0.9.42
- PS3 tab: when the live RPCN list can't be reached, the tab reads as
  intentional and points to rpcs3.net/rpcn rather than looking broken.

## 0.9.41
- RPCN: send full browser headers against Cloudflare; keep an honest fallback
  when the console still can't read the list.

## 0.9.40
- RPCN fetch: browser user-agent and honest status logging.

## 0.9.39
- Live RPCN player stats in the PS3 tab.

## 0.9.38
- Los Santos Online (GTA V) gets its own tab; firmware 1.57 supported; setup
  points at the Los Santos Online PS4 install app.

## 0.9.37
- Los Santos Online (GTA V) wired in as a managed network.

## 0.9.36
- Menu hide list (`/data/LANParty/hidden.txt`): take crashing games out of the
  XeMoNet menu without a rebuild.

## 0.9.35
- Give kstuff a head start on fast games, to dodge the execute-only page crash.

## 0.9.34
- Serve the menu on a spare port when a stuck copy is holding 9040.

## 0.9.33
- Add a Buy Me a Coffee support link.

## 0.9.32
- Combine the app-side game cleanup and logging with the stuck-copy transport
  fix.

## 0.9.31
- Recover when a crashed game leaves Lobbyjack stuck on "Starting".
- Do per-game plugin cleanup in the app, and log why the payload won't come
  back.

## 0.9.30
- Accept a payload on the same major.minor line, so an app/payload patch-level
  skew no longer hard-locks the app into a restart loop.

## 0.9.29
- Initial public version, built on [BetterLAN](https://github.com/ItsJokerZz/BetterLAN-Client):
  all traffic through an authenticated, encrypted relay so consoles never learn
  each other's addresses; public/private rooms with passwords, kick and ban.
