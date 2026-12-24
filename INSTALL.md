# Installing Lobbyjack

A step-by-step guide to getting Lobbyjack running on a jailbroken console, from
zero. If you already know your way around homebrew, the short version is: copy the
`PPSA98510` folder to `/data/homebrew/` on a PS5, open it, done.

Lobbyjack is **free software (GPL-3.0-or-later)**, built on
[BetterLAN](https://github.com/ItsJokerZz/BetterLAN-Client) by ItsJokerZz. It is
**not affiliated with Sony** or any game's publisher, and homebrew carries risk —
see the warnings at the end.

---

## 1. What you need

**A jailbroken console with homebrew enabled.**

- **PS5** — with **nexHEN** and **ShadowMountPlus**. nexHEN enables homebrew;
  ShadowMountPlus is what adds the Lobbyjack tile to your home screen. The PS5
  gets the full home-screen program.
- **PS4** — with **nexHEN** (or another HEN with an ELF/payload loader). The PS4
  runs Lobbyjack's background part and you use the menu in a browser; the
  home-screen program and launching games from the menu are PS5-only.

You also need the **game** you want to play (Lobbyjack doesn't host games), and
everyone in a match needs the **same game and version**.

Nothing here touches PSN. Lobbyjack never shares your PSN name, MAC address,
firmware or LAN address.

---

## 2. Install the PS5 program

1. Download the latest release pack from
   [the Releases page](https://github.com/el3y/Lobbyjack/releases) and unzip it.
2. Copy the **`PPSA98510`** folder (inside `1 PS5/` in the pack) to
   **`/data/homebrew/`** on your PS5 — over FTP, or from a USB drive.
3. Open the **ShadowMountPlus** toolbox and let it mount homebrew. A **Lobbyjack**
   tile appears on the home screen.
4. Launch **Lobbyjack** from the home screen.

That's it — Lobbyjack starts its own background part automatically (through the
ELF loader on port 9021), so there's nothing else to run first.

---

## 3. First launch

When Lobbyjack opens you'll see its tabs: the server browser, Friends, the
network tabs (XeMoNet, PSXNet), emulator rooms, settings and more.

- For **relay LAN rooms**, paste your relay's **connection code** (from whoever
  runs your relay) and create or join a room. Then start your game and use its
  LAN / local-network menu — everyone who joined the room is "on your LAN".
- For **fan-run servers** (XeMoNet and the others), see section 5.
- For a quick **PC-server** game — Call of Duty (Ghosts, Advanced Warfare, Modern
  Warfare Remastered) on the **CoD-x** tab, or Quake III in **Games** — just pick
  a live server and press play. No relay or account needed; copy the included
  `CoD-x.sprx` to `/data/nexHEN/plugins` first for the CoD games.

---

## 4. The menu on your phone, and the in-game overlay

Lobbyjack serves its menu on your home network, so you can drive it from a second
screen while the game's on the TV:

- **From a phone or PC:** open `http://<your-ps5-ip>:9040` in any browser on the
  same network. (Anyone on your home network can open this menu.)
- **Over the game, with the controller:** hold the **touchpad and press D-pad
  down**. The console's own browser opens the menu over or beside the game —
  nothing is injected into the game itself. It only shows information; it never
  takes the controller away from the game.

---

## 5. Getting the fan-run networks working

Lobbyjack bundles just one plugin — **`CoD-x.sprx`** (for the Call of Duty games),
included in the download. Every other plugin or account you get from the people
who run it, and Lobbyjack just makes it one-click. The **Games → Setup** tab has a
QR code for each site that needs an account.

**Call of Duty** (Ghosts, Advanced Warfare, Modern Warfare Remastered — CoD-x)
1. Copy the included **`CoD-x.sprx`** to `/data/nexHEN/plugins`.
2. Open the **CoD-x** tab (first in the bar), pick a game, choose a live server
   and press **Join**. Lobbyjack loads CoD-x for that game and closes it after.
   No account needed.

**XeMoNet** (70+ PS4 games back online)
1. Make a XeMoNet account and download your **`XeMo.prx`** from them.
2. Put `XeMo.prx` in any plugins folder, or on a USB drive.
3. On the **XeMoNet** tab, pick your game and press play. Lobbyjack copies the
   plugin to nexHEN's folder, switches it on for that game, launches it, and
   switches it off again when the game closes.

**PSXNet** (GTA VI, on a separate private network)
1. Put PSXNet's **`psxnet.elf`** in `/data/nexHEN/payloads`.
2. On the **PSXNet** tab, Lobbyjack starts it, lists the open lobbies, and
   launches the game. PSXNet itself picks the lobby you land in. (Lobbyjack only
   asks it for the lobby list — it never reads `psxnet.conf` or contacts PSXNet's
   server.)

---

## 6. On a PS4

The PS4 runs the background part, with the menu in a browser:

1. Stop BetterLAN if it's running (don't run both at once).
2. Put **`lanparty-ps4.elf`** in `/data/nexHEN/payloads` and start it from
   **Payloads** in the nexHEN toolbox. It's a payload, **not a plugin** — don't
   load or autoload it from the Plugins page.
3. A pop-up shows the menu's address (e.g. `http://192.168.0.10:9040`). Open it in
   a browser on the same network and use it as above.

(The PS5 background-only route is the same idea with `lanparty-ps5.elf`.)

---

## 7. Staying up to date

Lobbyjack checks your repo on boot and, if a newer release exists, shows a single
notification — it never downloads or installs anything, so you update by grabbing
the new pack from GitHub yourself whenever you like.

---

## 8. Where your files live

Everything Lobbyjack keeps is under **`/data/LANParty/`**:

- `config.ini` — your settings.
- `LANParty.log` — the log (handy if you need to report a problem).
- `identity.key` — your player identity. Delete it to become a brand-new player.

---

## 9. Troubleshooting

**A game crashes right after it connects (XeMoNet).**
Some games load too fast for Lobbyjack to open their system-call range in time,
and crash (e.g. `0xa002030a` / `0xa0020328`). Big games (RDR2, Ghost Recon) catch
cleanly; very fast loaders are being worked on. If it happens, the reason is saved
to `/data/LANParty/xemonet-crash.txt`, and the `[allow] caught` / `[allow] freeze`
lines in `LANParty.log` show how the timing went — include those if you report it.

**Lobbyjack won't start up again after a game.**
Fixed in recent builds (the app used to stack background copies). Make sure you're
on the latest release.

**A game is stuck trying to use a server even when launched on its own.**
A plugin rule was left switched on by a crash. Just open Lobbyjack — it clears a
stuck rule on startup.

**The menu won't open in a browser.**
Use the exact address from the pop-up, on a device on the *same* home network.
Only private/home addresses are answered — that's deliberate.

---

## Warnings (please read)

- Homebrew carries risk. Use at your own risk.
- Whoever runs a relay can see players' addresses (Lobbyjack writes none down) and
  could read game traffic. Only play with strangers if you accept that.
- Lobbyjack can't fix security holes in a game.
- Going through a relay adds a little lag.
- Keep the credit to BetterLAN / ItsJokerZz and the GPL licence if you share it.
