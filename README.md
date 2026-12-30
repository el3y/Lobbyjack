<p align="center">
  <img src="docs/wordmark.png" alt="Lobbyjack" width="520">
</p>

<p align="center"><b>Play online &amp; LAN on a jailbroken PS5 or PS4 — no PSN, no PC.</b></p>

<p align="center">
  <img alt="CI" src="https://github.com/el3y/Lobbyjack/actions/workflows/ci.yml/badge.svg">
  <img alt="license" src="https://img.shields.io/badge/license-GPL--3.0--or--later-6aa9ff">
  <img alt="status" src="https://img.shields.io/badge/status-early%20test-9f7aea">
  <img alt="platform" src="https://img.shields.io/badge/platform-PS5%20%7C%20PS4-39d0ff">
</p>

---

# Lobbyjack

Play LAN games over the internet on a jailbroken PS5 or PS4, without other players seeing your address.

Lobbyjack is built on [BetterLAN](https://github.com/ItsJokerZz/BetterLAN-Client) by ItsJokerZz, which does the hard part: catching a game's LAN traffic and handing other players' traffic back to it. This version changes how consoles connect to each other.

**Status: 0.9.57, early test.** CoD-x covers Ghosts, Advanced Warfare, Modern Warfare Remastered and Black Ops III on live public servers; Los Santos Online, Quake III, Fortnite and Minecraft each have their own tab under Games. Launch now tries every installed copy of a game so a dead duplicate can't block the working one, and server rows show the game version to run. Settings has a **View log** row (and a browser-copyable full log) to make bug reports easy, and every push runs the full test suite and a payload build in CI. See [CHANGELOG.md](CHANGELOG.md) for the full history.

## What's different from BetterLAN

- All traffic goes through a relay. Consoles never connect to each other or learn each other's addresses.
- Traffic between each console and the relay is encrypted, and the relay has to prove who it is.
- Rooms: public list, private rooms, passwords, kick and ban.
- A menu page you open in a browser on your home network.
- The relay is told only your nickname, the game's name and your ping. No PSN name, MAC address, firmware or LAN address.
- No remote log requests, no live log port and no self-updater.

Not compatible with BetterLAN. Don't run both at once.

## What it can't do

- Whoever runs the relay can see players' addresses and could read game traffic. It writes neither down.
- It can't fix security holes in a game. Only play with strangers if you accept that risk.
- Games that put a console's own LAN address inside their messages may not work, because that address isn't shared.
- Going through a relay adds some lag.
- A ban can be dodged by someone who changes both their network and their Lobbyjack key.

## The PS5 program

Copy the folder `PPSA98510` to `/data/homebrew/` and let ShadowMountPlus add its tile. Open **Lobbyjack** from the home screen. It starts its own background part through the ELF loader on port 9021, so nothing else needs starting first. Steps below are for running only the background part, with the menu in a browser.

## On a PS4

Send `lanparty-ps4.elf` to an ELF loader, or start it from nexHEN's Payloads. The menu opens in a browser. The program with its own screen is PS5 only, and so is starting games from the menu.

## Themes, icons and pictures

Settings has eight themes and a choice of 16 icons in 10 colours. Everyone in a room sees your icon. To use your own picture, open the menu on a phone and choose a photo in Settings. The phone shrinks it to 120 by 120 pixels and only those pixels are sent to the console.

Pictures only travel in Friends rooms, encrypted like everything else. A relay never learns that you have one and never passes one on, so strangers can't put a picture on your screen. The app only ever receives plain pixels of one size, so there is no image file to decode. Everyone needs 0.9 to see icons and pictures; older versions still share rooms.

## The game list

Games known to work over the internet come from Team XLink's wiki pages for PS4 and PS5, whose list was checked with XLink Kai. Games marked "not tested" are only said to have LAN, by the PSXHAX thread on XLink Kai and co-op.gg. Games with their own servers come from consolefacts' overview for jailbroken consoles. All read in December 2026.

Everyone in a match needs the same game version. Lobbyjack shows the version you have, shares it with the room you're in, and points out anybody on a different one. Map names in the server lists are written from memory and may contain a mistake.

## More online games

The **XeMoNet** tab lists XeMoNet's PS4 games, and **Games** has a tab each for Los Santos Online (GTA V), Fortnite (EZFN) and Minecraft PS4 Edition (XeMoNet or Nightfall), all on fan-run servers. Each shows which are installed and whether the version fits. Copies from other regions are matched by name. Play finds `XeMo.prx` in any plugins folder or on a USB drive, copies it to nexHEN's, switches it on for that game and starts it, then says whether it loaded. Once the game has closed, the plugin is switched off for it again, also after a restart (`/data/LANParty/xemonet.txt` remembers which). For another network's game it switches that plugin off first, so two networks don't clash. The plugin and key come from each player's own XeMoNet account and are not included. Games and versions were read from the services' pages in December 2026. On a PS5 (10.01, nexHEN) XeMoNet's plugin loads and connects, and Riptide GP then stops with 0xa002030a: PS5 games can't make system calls from outside libkernel, and the plugin makes 202 (`__sysctl`) itself. From 0.9.8 Lobbyjack widens that limit for the one game while it runs, as the payload SDK does for payloads; that hasn't connected a game yet. 0.9.9 also tried to take over the data folder at boot, which stopped the program loading on a real PS5; 0.9.10 removes that, so the folder's key and settings may not save, but the log, the menu and the game-launch widening all work. If a game is still stopped, Lobbyjack reads why from nexHEN's log server (port 3232) and keeps only the lines about the crash in `/data/LANParty/xemonet-crash.txt`.

**Games, Setup** has a QR code for each site that needs an account.

## PSXNet

[PSXNet](https://kaziko.tech/psxnet/) is a separate private network for GTA VI. Put its `psxnet.elf` in `/data/nexHEN/payloads`. Lobbyjack's PSXNet tab then starts it, asks it for the open lobbies over the local port it provides for game adapters (127.0.0.1:19050), and starts the game. Lobbyjack sends it only `room_list`, never reads `psxnet.conf` and never contacts its server. PSXNet itself picks the lobby you land in. If Lobbyjack started PSXNet, it closes it a minute after GTA VI closes.

## On the PS5, without the program

1. Stop BetterLAN if it's running.
2. Put `lanparty-ps5.elf` in `/data/nexHEN/payloads` and start it from **Payloads** in the nexHEN toolbox. It is not a plugin, so don't load or autoload it from the Plugins page.
3. A pop-up shows the menu's address, such as `http://192.168.0.10:9040`. Open it in a browser on the same network.
4. Paste your relay's connection code, then create or join a room.
5. Start your game and use its LAN or local network menu. Everyone needs the same game and version.

Settings are in `/data/LANParty/config.ini` and the log is `/data/LANParty/LANParty.log`. Delete `/data/LANParty/identity.key` to become a new player. Anyone on your home network can open the menu.

## PC servers

The **CoD-x** tab (first in the bar) and **Games** show live public servers with a Join button. They need no relay or PSN — Lobbyjack only finds the server and passes on the join:

- **Call of Duty**, on the CoD-x tab: **Ghosts**, **Advanced Warfare** and **Modern Warfare Remastered**, each with the game at its main menu. They need [CoD-x](https://github.com/ItsJokerZz/CoD-x), which Lobbyjack loads with the game and talks to over its own on-console web console. Ghosts and Advanced Warfare use [AlterWare](https://alterware.dev)'s public servers; Modern Warfare Remastered uses [Aurora / H1-Mod](https://auroramod.dev)'s.
- **Quake III Arena**, under Games, needs [PS5_Quake3e](https://github.com/griches/PS5_Quake3e) 1.4.0 or newer. Lobbyjack writes the server to its `cmdline.txt`, and removes it once Quake has started.
- **World of Padman**, under Games, needs the PS5 port from [chrhaeusler/worldofpadman](https://github.com/chrhaeusler/worldofpadman) (PPSA99517). It is joined the same way as Quake.
- **Test lists (0.9.57)**: Half-Life and Counter-Strike through [XashPS5](https://github.com/GordonProsperoMan/xash3d-ps5), and Open Arena, Team Arena, Quake III Classic and Elite Force through the PS4 packages of [ioQuake3-PS4](https://github.com/Mayo1970/ioQuake3-PS4). Written from the ports' source; not yet tried on a console.
- **Favourites**: OPTIONS on a server keeps it at the top of its list; the last three joined are kept too. Square steps through servers with players, all servers, and only servers with room.

The lists come from the same public list servers those games use. If a game's own list server can't be reached, Lobbyjack falls back to the [gameserve.rs](https://gameserve.rs) API, which aggregates the same lists. Each server you look up or join can see your internet address. The relay doesn't hide it.

## Online games guide

The menu has tabs: **CoD-x**, **Games**, **PSXNet**, **XeMoNet**, **Emulators**, **Recomp**, **LAN rooms**, **Game list**, **Friends**, **Settings** and **Thanks**. On the TV, L2 and R2 move between them.

## Emulator rooms

The Emulators tab shows rooms that are open right now, from the lists these projects publish for anyone: RetroArch's netplay lobby, Xenia's netplay server (Xbox 360) and the Eden lobby (Switch). Hosts' addresses are never shown.

- **Switch:** Join writes the room into [Playtendoh](https://github.com/premohq/PlayTendoh)'s settings (`/data/ps5cemu/ps5cemu.json`), which joins it with the next Switch game. Only the four room settings change, and only while Playtendoh is closed.
- **RetroArch and Xbox 360:** their rooms can only be joined from inside the emulator, so the menu says how.
- **PS3:** RPCN only shows rooms to people signed in inside the emulator, so none are listed.

## The relay

Needs a Linux server with a public address. On Ubuntu or Debian:

    cd relay
    sudo ./install.sh YOUR-SERVER-ADDRESS

Then allow **UDP 34510** in your provider's firewall page. The script prints the connection code to give to players. Keep a copy of `/var/lib/lanparty/relay.key`: with it, a rebuilt server at the same address keeps the same code. Never share that file.

## The menu on the TV

Starting Lobbyjack from Payloads with no game open shows the menu in the PS5's own browser. Use the direction buttons and X, or the pointer. To open it again, stop and start Lobbyjack in Payloads.

Pick a Ghosts or Advanced Warfare server, then start the game. Lobbyjack waits for CoD-x to reach the menus and joins for you. It forgets the pick after 15 minutes.

## The menu over games

The console's own browser can sit over or beside a game, so Lobbyjack shows its menu page there and puts nothing inside the game. A button on Lobbyjack's pop-ups opens it, and so do `lanparty-menu.elf` in nexHEN's Payloads, **Show on the TV** on the phone page, and holding the touchpad with D-pad down where the console lets a background program read the controller. Lobbyjack never opens the controller itself, since that would take it from the game.

## Straight to Multiplayer

Ghosts and Advanced Warfare start each mode as a program of its own. After starting one for a server, Lobbyjack has the first program call `sceSystemServiceLoadExec` for the multiplayer one, as its menu does. It uses [lib-ptrace](https://github.com/ps-payload-dev/lib-ptrace) and is PS5 only. If the game closes on the way, it isn't tried again: delete `/data/LANParty/no-skip.txt` to allow it.

## Messages

People in a Friends room can write to each other and send invitations to public servers. They go through the host's console, encrypted like the rest, are kept only in memory, and are never carried by a public relay.

## Friends only, peer to peer

One player hosts on their own PS5 and sends the others a friend code. There is no server: Lobbyjack runs the relay itself, for one room, with a new key each time.

- **Only for people you trust.** The code holds the host's home IP address, and the host's console sees each friend's. Friends can't see each other's. With a relay server, no player sees anyone's.
- **The router:** Lobbyjack asks it to open UDP 34510 (UPnP) and to close it on stopping. The port is opened for 4 hours at a time where the router allows that. If the router doesn't answer, forward UDP 34510 to the PS5 by hand and type in your home IP.
- **Shared addresses:** if the internet provider puts several homes behind one address, that player can't host. Someone else has to.

## Plugins that start with a game

Lobbyjack asks nexHEN to load CoD-x with Ghosts and Advanced Warfare, and [DeadOps](https://github.com/ItsJokerZz/DeadOps) with Black Ops and Black Ops II. The PS5 program comes with both and copies each to `/data/nexHEN/plugins` when a game needs it and no copy is there. Without the program, put them there yourself. Each plugin closes with its game. Only installed PS4 versions are set up. Picking a Ghosts or Advanced Warfare server switches CoD-x on again for that game, even if you had switched it off in the toolbox.

Both are by ItsJokerZz and unchanged. This source code doesn't include them: `app/build.sh` takes the folder from `PLUGINS`.

## Logs and bug reports

Something not connecting? **Settings → View log** shows the most recent activity right on the console. For the full log you can copy and paste into a bug report, open `http://<your-console-ip>:9040/log` in a browser on the same Wi-Fi. The log is also at `/data/LANParty/LANParty.log` (and `.prev` from the run before). None of it leaves your network on its own.

## Building and testing

    PS5_PAYLOAD_SDK=/path/to/ps5-payload-sdk make -f PS5.MK
    make -C relay
    test/run.sh

Every push and pull request runs the full test suite and a payload build in GitHub Actions (`.github/workflows/ci.yml`). Pushing a `v*` tag builds a release (`.github/workflows/release.yml`).

## Thanks

Lobbyjack was thought up, directed and tested by **El3y**. It is built on BetterLAN by ItsJokerZz, whose nexHEN, CoD-x and DeadOps it also works with. Thanks to EchoStretch and sleirsgoevy (kstuff), drakmor (ShadowMountPlus), John Törnblom (PS5 payload SDK and elfldr), and everyone listed in the menu's Thanks tab.

## Support

Lobbyjack is free, and always will be. If it's got you back online and you'd like to help keep it going — new games, fixes, and the late nights chasing crashes — you can [buy me a coffee](https://buymeacoffee.com/bhq3uisaoa). There's a scannable code in the menu's Thanks tab too.

## Licence

GPL-3.0-or-later, like BetterLAN. See [LICENSE](LICENSE). If you share the app, share its source too. Encryption is by [Monocypher](https://monocypher.org).

The PS5 program also needs `ps5-native-tool` and `libc.prx`, built from `app/native`:

    PS5_PAYLOAD_SDK=/path/to/sdk PS5_PACK_TOOLS=/path/to/tools app/build.sh

`app/bake.py` draws the lettering and icons, and `test/app.py FOLDER` saves a picture of every screen.

## Using and sharing it

Use, change and share Lobbyjack for free, as long as you credit **El3y**. It is under the GNU GPL version 3 or later, with that credit required under section 7(b). Say what you changed, and share your version's source under the same licence. See `NOTICE.txt` and `LICENSE`.
