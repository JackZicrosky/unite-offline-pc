# Menus checked

Every page opened from the lobby in a test game on December 22, 2026 (version 1.17.2).

| Page | State |
|---|---|
| Pokemon, Boost Emblems, Held Items, Battle Items, Closet, Customize, Item Box | open |
| Achievements, Mail, Rankings, Friends, Chat, Spectate, Practice, Settings | open (friends, chat and spectate are empty while you play alone) |
| Battle Pass, Shop, Set Shop, UNITE Club, Currency, Energy Rewards, Events | open |
| Unite Squad | opens; the server has code for creating, joining and searching squads, but it was not tried in this round |
| Tournament | opens empty: every tournament in the 1.17.2 data ended by February 2025. The server has code for teams and sign-up; not tried |
| Gallery | does nothing: the game opens an official web comic in a browser, which no local server has |
| Lobby Search, the prize machine, the missions page and the pages inside each event | not checked in this round |

Of 560 kinds of request in the protocol, 132 have no handler on the server. They belong to old event mini-games (dice boards, scratch cards, ball lottery, turntables, fishing, picture puzzles, ...),
real-money offers, phone log-in, and developer or statistics messages. Squads and tournaments are covered (an earlier version of this page said otherwise). A request without an answer is logged by the server
as `No handler for ...`.

**Known picture fault:** a News card whose picture no archive had (Miraidon, Bronze Style) shows a red question mark. The server sends another picture, but the game checks each one against a list of checksums and refuses it.
