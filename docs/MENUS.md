# Menus checked

Every page opened from the lobby in a test game on December 22 and 23, 2026 (version 1.17.2).

| Page | State |
|---|---|
| Pokemon, Boost Emblems, Held Items, Battle Items, Closet, Customize, Item Box | open |
| Achievements, Mail, Rankings, Friends, Chat, Spectate, Practice, Settings | open (friends, chat and spectate are empty while you play alone) |
| Battle Pass | opens; its Daily Missions list was empty before. The game's data does not say which missions a season has, so the server draws three a day from the newest ones. One button on the Missions tab shows its internal name instead of a text |
| Shop, Set Shop, UNITE Club, Currency, Energy Rewards, Lobby Search, Solo Challenge, Beginner Challenge, Aeos Gems Bonus | open |
| Prize Machine | works: throwing, gauges, 12-hour cooldown, paying gems to shorten it, winning, and the ten free Holiday Balls a day. It was a black page before |
| Unite Squad | creating and leaving a squad work; joining another player's squad was not tried |
| Tournament | the list shows cups, and entering asks for a team first; creating a team and playing a cup were not tried |
| Events, Featured tab | every entry opens. Neo Street's daily missions were an empty list before; they load and pay out |
| Events, Daily tab | every entry opens. Weekly Log-In Bonus did not load before; it does, pays out and keeps its history. Assist Crash Course! has missions again (1.17.2 points it at a group with none, so it borrows an earlier run's); their payout was not tried |
| Gallery | does nothing: the game opens an official web comic in a browser, which no local server has |
| Links to the forums, X, YouTube and account linking | not pressed: they lead to outside sites |

**Different from the official server:** Holiday Balls do not vanish at midnight, although the page says so.

**Pictures still missing:** the game fetches most menu pictures (backgrounds, shop items, trainer cards, map help) from a picture server while it runs. Without a copy of them the pages work but look bare:
the Prize Machine, UNITE Club Membership, Beginner Challenge, Tournament and Battle Pass pages have black or empty parts. `server/src/tools/fetch_resources.py images` of SpiritUNITE can fetch them while the official server is up.

**News cards:** cards whose picture no archive has show another picture when the game's tables are patched on the player's PC; without that patch they show a red question mark,
because the game checks each picture against a list of checksums.

About 125 kinds of request in the protocol have no handler on the server. They belong to old event mini-games (dice boards, scratch cards, turntables, fishing, picture puzzles, ...),
real-money offers, phone log-in, and developer or statistics messages. A request without an answer is logged by the server as `No handler for ...`.
