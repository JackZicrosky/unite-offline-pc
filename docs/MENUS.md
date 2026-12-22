# Menus checked

Every page opened from the lobby in a test game on December 22, 2026 (version 1.17.2).

| Page | State |
|---|---|
| Pokemon, Boost Emblems, Held Items, Battle Items, Closet, Customize, Item Box | open |
| Achievements, Mail, Rankings, Friends, Chat, Spectate, Practice, Settings | open (friends, chat and spectate are empty while you play alone) |
| Battle Pass, Shop, Set Shop, UNITE Club, Currency, Energy Rewards, Events | open |
| Unite Squad | opens; creating, joining and searching squads have no server answer yet |
| Tournament | opens empty; teams, sign-up and history have no server answer yet |
| Gallery | does nothing: the game opens an official web comic in a browser, which no local server has |
| Lobby Search, the prize machine, the missions page and the pages inside each event | not checked in this round |

The client can send 497 kinds of request; the server has no answer for 157 of them. Most belong to old event mini-games (dice boards, scratch cards, ball lottery, match prediction, ...), squads (about 30) and
tournaments (about 20). A request without an answer is logged by the server as `No handler for ...`.

**Known picture fault:** a News card whose picture no archive had (Miraidon, Bronze Style) shows a red question mark. The server sends another picture, but the game checks each one against a list of checksums and refuses it.
