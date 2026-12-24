# Pokémon UNITE on PC, after the servers close

The official servers close on **23 March 2027**. This project turns your own dump of the Switch version (**1.17.2**) into a native Windows program, without an emulator, and gives it
a game server on your own PC. You play against bots or with friends on your network, with every Pokémon, item and outfit open, except Duraludon, which this project leaves out on purpose.

**There is no game in here.** You need your own dump; everything is built from it on your PC. See [LEGAL.md](LEGAL.md). Please do not ask for, or share, game files or finished builds.

## What works

| | |
|---|---|
| Full matches with bots: Quick, Standard, Ranked (points and rank-ups), Custom Battles | played through |
| PS5, Xbox and Switch controllers, keyboard | PS5 layout used |
| Six bot ranks, callouts answered, picks by rank, the game's hidden help for bots switched off | measured; see [docs/AI.md](docs/AI.md) |
| Hosting and joining (password, search, reconnect) | a match was played through the tunnel on one PC; **two separate PCs: not tested yet** |
| Event battles outside their dates (Quick and Custom Battle): Halloween, Snowball, Eevee Appeal-o-rama, Catch 'Em, Dragon Dustup ... | all selectable; Halloween, Snowball, Eevee Appeal-o-rama, Catch 'Em, Dragon Dustup and Mer Stadium played to the end with bots |
| Event days: set the calendar to any day from July 2021 to February 2025 | the lobby and the event dates follow; not every event was tried |
| Custom Battle: choose seats and teams, bots in any seat | seats and bots tried |
| Settings window: F10, or L3 + R3 | graphics, controls, sound, bots, online, events, icon |
| Mark all as read: right stick click in the lobby | clears every red dot, "new" marker and unread mail at once and remembers it; claims and deletes nothing. New dots appear as usual. The empty held-item slot warning in the Pokémon picker stays |

## House rules in this one

- **Bosses go to the team that did the work.** For the Regis and Rayquaza, the last hit no longer decides: the reward goes to the team that dealt the larger share of the boss's health.
  Health the boss gets back takes the same share off both teams' count, and a full heal starts it over. An exact tie goes to the last hit. Zapdos, Drednaw and the other maps' bosses keep
  the game's rule. `UN_BOSS_LASTHIT=1` brings the original rule back. ([engine/runtime/unite_boss.cpp](engine/runtime/unite_boss.cpp))
- **Full Heal always works when it is off cooldown**, also while stunned, asleep, frozen, silenced, held or in the middle of a move, and it ends whatever keeps the Pokémon from acting. The cooldown is unchanged.
  Bots play by the same rule. `UN_HEAL_ORIGINAL=1` brings the original rule back. ([engine/runtime/unite_heal.cpp](engine/runtime/unite_heal.cpp))
- **No word filter, except for racial slurs**, in names and chat, in every language the filter covered. The list is `engine/runtime/unite_words.h` (written in ROT13). Speech is never filtered.
- **Voice chat** for friends in the same team; see [docs/LAN.md](docs/LAN.md).

## Two saves

`Pokémon Unite.exe` opens the save with everything unlocked. `"Pokémon Unite.exe" --save=new` opens a second one that starts from nothing: no items, no coins, and no
tutorials (what they give is handed over; you still make a trainer and choose the first Pokémon). Make it once with `py tools/new_save.py data-new my-new.ini`; `setup.py server` does it for you.
The two never touch each other: `server/data` and `server/data-new`, `v1.17.2/run/userdata` and `userdata-new`. Settings (F10) are shared.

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

- **No Duraludon:** `setup.py server` takes it out of the server's and the game's tables, with its holowear, shop entries and rewards, and empties its model files
  (`tools/remove_pokemon.py`). The server does not start with tables that still have it, and removes it from saves.
- **Friends:** [docs/LAN.md](docs/LAN.md). **Bots:** [docs/AI.md](docs/AI.md).
- **App icon:** put `.ico` files into a folder `icons`, choose one in F10 > Game. The game's official icons are not included here.
- **Event days:** `events.txt` lists dates for F10 > Events; add your own.
- **Event passes** (such as the Holiday Event Pass, 2024-12-12 to 12-31): points come from the pass's Challenge Missions or
  the Exchange button (20 Aeos gems per 100), the premium track costs the game's gem price, and every tier can be claimed.
- **Settings files:** F10 > Game > Settings files exports every setting to `Settings backups\settings-<date>.ini` (your
  network password stays out) and imports one back, also on another PC.
- **Match style:** F10 > Bots > Match style. Casual: bots may be a rank above or below their team's and the game's own
  help keeps matches close. Competitive (the default): every bot plays exactly its rank with normal numbers.
- **Antivirus:** the launcher is a small unsigned program that starts a database and a server, which some antivirus programs distrust; on the author's PC one blocked it. Its whole source is
  `launcher/launcher.cpp`. Decide for yourself; do not switch your protection off for it.

## Frame rate

The Switch runs the game at 30 fps. Here the F10 menu's **Frame rate** row sets it: 30, 40, 45, 60 (the default), 75, 90,
120, 144, 150, 165, 180, 200, 240, Unlocked (the monitor's refresh) or Steady (the highest rate the PC holds, in whole
refreshes). Measured in a bot match at 2560 x 1440 on a Ryzen 5 5600X / RTX 3060, every setting holds its cap (30, 60, 90
and 120 exactly). Videos play at their own speed whatever the cap, and the menus over them stay at the cap.

On a monitor without variable refresh, pick a rate that divides its refresh (on 180 Hz: 60, 90 or 180), or turn on
**Variable refresh (VRR)** in the same menu if the monitor and graphics driver support G-SYNC / FreeSync; otherwise frames
are held for an uneven number of refreshes (120 on 180 Hz alternates 1 and 2).


- Bots play with the game's own brains plus rank, paths, picks and callouts. Planning for the whole team exists but loses more than it wins, so it is off ([docs/AI.md](docs/AI.md)).
- Event days open the event maps and dates; event missions, shops and prizes were not checked one by one.
- Lucky Ice Pops (scratch card): the page and the eaten count work, but the reveal after eating stays on "Press A to proceed". The prize lists were never in the 1.17.2 data.
- Checked on one PC (Ryzen 5 5600X, RTX 3060). From a dump, `unpack` to `translate` and the server's tables were compared with the author's build and gave identical files;
  **the whole chain on a fresh PC has not been tried by anyone yet.**
- Only version 1.17.2. Other versions have other addresses and will not build.
- Pictures the official game downloaded (some event banners) are missing.

## HD UI pictures

The Switch version ships one set of small UI pictures (icons, emblems, item art, menu sheets). The recompilation can draw
sharper copies in their place:

1. Turn on **Settings > Graphics > Dump UI pictures**, then visit the screens you want sharper (lobby, menus, a match).
   Every UI picture the game loads is saved to `textures\dump` next to the game.
2. Get the free, local upscaler [Real-ESRGAN](https://github.com/xinntao/Real-ESRGAN/releases) (the
   `realesrgan-ncnn-vulkan` Windows zip) and unpack it to `ext\realesrgan`.
3. Run `python tools/texpack.py <game run folder>` (needs Pillow). It upscales every new picture 4x with the anime
   model, brings it to 2x, and writes it to `textures\replace`. Colour and transparency are upscaled separately: the
   tool's own transparency output is unreliable. Grey effect masks are skipped.
4. Start the game. **HD UI pictures** (on by default) draws them; the log lists each one as a `[texpack]` line.

For painted art (title and loading pictures, skies, map ground) `tools/reupscale.py` redoes the opaque pictures with
IllustrationJaNai V3 (free, local; the `IllustrationJaNai_V3_ONNX_fp16.7z` file of
[MangaJaNai's releases](https://github.com/the-database/MangaJaNai/releases), run with `onnxruntime-gpu` on an NVIDIA
card): `python tools/reupscale.py <game run folder> --min 64 --janai <4x_IllustrationJaNai_V3detail_FDAT_XL_27k_fp16.onnx>
--keep <hash,...>` (`--keep` leaves pictures you made by hand alone). Normal maps and masks get a plain resize.

A replacement is matched to the game's picture by a hash of its contents, so it only appears where those exact pixels
would. Delete a file in `textures\replace` to get the original back, or edit it in any image editor (32-bit TGA, any
size). Turn the setting off to compare.

## Sharp text

The game draws its text with the font files it ships, rasterized at the size its 1080p screen needs; at 1440p and above
those glyphs were magnified and soft. The recompilation rasterizes every UI text at 2x that size from the same font (same
design, accents, colours and outlines), the layout unchanged. `UNITE_TEXT_SCALE` (1 to 4) changes the factor; 1 is the
game's own. Text baked into pictures (titles like "Unite Battle") is part of the HD UI pictures above.

## Thanks

Built on [weeping-of-the-empire](https://github.com/daniel-madrid-07/weeping-of-the-empire) and [SpiritUNITE](https://github.com/revvmp/SpiritUNITE); see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
Unofficial; not connected with The Pokémon Company, Nintendo or TiMi Studio Group.
