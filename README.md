# Pokémon UNITE on PC, after the servers close

The official servers close on **23 March 2027**. This project turns your own dump of the Switch version (**1.17.2**) into a native Windows program, without an emulator, and gives it
a game server on your own PC. You play against bots or with friends on your network, with every Pokémon, item and outfit open.

**There is no game in here.** You need your own dump; everything is built from it on your PC. See [LEGAL.md](LEGAL.md). Please do not ask for, or share, game files or finished builds.

## What works

| | |
|---|---|
| Full matches with bots: Quick, Standard, Ranked (points and rank-ups), Custom Battles | played through |
| PS5, Xbox and Switch controllers, keyboard | PS5 layout used |
| Six bot ranks, callouts answered, picks by rank, the game's hidden help for bots switched off | measured; see [docs/AI.md](docs/AI.md) |
| Hosting and joining (password, search, reconnect) | a match was played through the tunnel on one PC; **two separate PCs: not tested yet** |
| Event battles outside their dates (Quick and Custom Battle): Halloween, Snowball, Eevee Appeal-o-rama, Catch 'Em, Dragon Dustup ... | all selectable; Eevee Appeal-o-rama played to the end, the others not yet |
| Event days: set the calendar to any day from July 2021 to February 2025 | the lobby and the event dates follow; not every event was tried |
| Custom Battle: choose seats and teams, bots in any seat | seats and bots tried |
| Settings window: F10, or L3 + R3 | graphics, controls, sound, bots, online, events, icon |

## What you need

- Windows 10 or 11, 64 bit; a CPU with AVX2; a graphics card with Vulkan 1.3; 16 GB memory (the game takes about 7 GB)
- about 60 GB free while building
- your own dumps as `.nsp`: the game (`0100939011ED4000`) and the **1.17.2** update; your console's `prod.keys`
- [Git](https://git-scm.com), [Python 3.13](https://www.python.org), [LLVM](https://llvm.org) (made with 23), Visual Studio Build Tools with C++, the [Vulkan SDK](https://vulkan.lunarg.com) (1.4.341)

## Build

```powershell
git clone https://github.com/JackZicrosky/unite-offline-pc.git
cd unite-offline-pc
py -m pip install -r requirements.txt
py setup.py sources
py setup.py unpack "C:\dumps\game.nsp" "C:\dumps\update.nsp" "C:\dumps\prod.keys"
py setup.py translate
py setup.py engine
py setup.py server
py setup.py launcher
```

`translate` takes hours on most PCs; a step that stopped can simply be started again. If LLVM is not in `C:\Program Files\LLVM`, write `llvm = D:/path/to/bin` into a file `paths.ini`.
With a fixed CPU you can add `cpu = -march=native`.

Then start `Pokémon Unite.exe`. The first start makes a trainer; your save is in `server/data`.

## Good to know

- **Friends:** [docs/LAN.md](docs/LAN.md). **Bots:** [docs/AI.md](docs/AI.md).
- **App icon:** put `.ico` files into a folder `icons`, choose one in F10 > Game. The game's official icons are not included here.
- **Event days:** `events.txt` lists dates for F10 > Events; add your own.
- **Antivirus:** the launcher is a small unsigned program that starts a database and a server, which some antivirus programs distrust; on the author's PC one blocked it. Its whole source is
  `launcher/launcher.cpp`. Decide for yourself; do not switch your protection off for it.

## Known limits

- Bots play with the game's own brains plus rank, paths, picks and callouts. Planning for the whole team exists but loses more than it wins, so it is off ([docs/AI.md](docs/AI.md)).
- Event days open the event maps and dates; event missions, shops and prizes were not checked one by one.
- Checked on one PC (Ryzen 5 5600X, RTX 3060). From a dump, `unpack` to `translate` and the server's tables were compared with the author's build and gave identical files;
  **the whole chain on a fresh PC has not been tried by anyone yet.**
- Only version 1.17.2. Other versions have other addresses and will not build.
- Pictures the official game downloaded (some event banners) are missing.

## Thanks

Built on [weeping-of-the-empire](https://github.com/daniel-madrid-07/weeping-of-the-empire) and [SpiritUNITE](https://github.com/revvmp/SpiritUNITE); see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
Unofficial; not connected with The Pokémon Company, Nintendo or TiMi Studio Group.
