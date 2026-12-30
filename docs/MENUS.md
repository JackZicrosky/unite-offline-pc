# Menus checked

Every page opened from the lobby in a test game between December 22 and 29, 2026 (version 1.17.2).

| Page | State |
|---|---|
| Pokemon, Boost Emblems, Held Items, Battle Items, Closet, Customize, Item Box | open |
| Achievements, Mail, Rankings, Friends, Chat, Spectate, Practice, Settings | open (friends, chat and spectate are empty while you play alone) |
| Battle Pass | opens; its Daily Missions list was empty before. The game's data does not say which missions a season has, so the server draws three a day from the newest ones. |
| Shop, Set Shop, UNITE Club, Currency, Energy Rewards, Lobby Search, Solo Challenge, Beginner Challenge, Aeos Gems Bonus | open |
| Prize Machine | works: throwing, gauges, 12-hour cooldown, paying gems to shorten it, winning, and the ten free Holiday Balls a day. It was a black page before |
| Unite Squad | creating and leaving a squad work; joining another player's squad was not tried |
| Tournament | a solo cup was entered, played and won; record, history, prize list and the prize by mail work. Bots fill the match after 10 seconds. Cups for teams of 2 to 5 need that many players and were not played. With only bots in it, your team is always first |
| Events, Featured tab | every entry opens. Neo Street's daily missions were an empty list before; they load and pay out |
| Events, Daily tab | every entry opens. Weekly Log-In Bonus did not load before; it does, pays out and keeps its history. Assist Crash Course! has missions again (1.17.2 points it at a group with none, so it borrows an earlier run's); assists count and it pays out |
| Gallery | opens the event pictures and films. The Switch version never connected this button |
| Links to the forums, X, YouTube and account linking | not pressed: they lead to outside sites |

**Different from the official server:** Holiday Balls do not vanish at midnight, although the page says so.

**Pictures:** the game fetches most menu pictures (backgrounds, shop items, trainer cards, map help) from a picture server while it runs. Without a copy of them the pages work but look bare.
`server/src/tools/fetch_resources.py images` of SpiritUNITE can fetch them while the official server is up. A few are gone from it already.

**News cards:** cards whose picture no archive has show another picture when the game's tables are patched on the player's PC; without that patch they show a red question mark,
because the game checks each picture against a list of checksums.

Most kinds of request that are left without a handler belong to real-money offers, phone log-in, and developer or statistics messages. A request without an answer is logged by the server as `No handler for ...`.
The event pages have their own list: [EVENTS.md](EVENTS.md).
