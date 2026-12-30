# The bots

**Two brains.** The game's own bot brains (Easy, Normal, Difficult) fight, farm and score. `engine/runtime/unite_ai.cpp` sits on top: it gives each rank its level, makes bots answer callouts, and can
(experimental, off) plan plays for the whole team.

**Ranks**

| Rank | the game's brain | hesitates | follows a callout | picks |
|---|---|---|---|---|
| Beginner | Easy | 50 % | 60 % | at random |
| Great | Easy | 35 % | 75 % | mostly at random |
| Expert | Normal | 22 % | 85 % | some plan |
| Veteran | Normal | 12 % | 92 % | good, and against your favourites |
| Ultra | Difficult | 5 % | 96 % | strong |
| Master | Difficult | never | always | strongest answers |

*Hesitates*: for moments of 0.4 s the bot keeps running but decides and attacks nothing. The numbers are in `ai-knowledge.txt`, with explanations, editable without building (for playing alone; with friends
everyone uses the built-in values, because every PC has to decide alike).

**No hidden help.** The original game secretly strengthens or weakens its bots by the score and by a level deficit, to keep matches close (its brains add the effects 1000569 to 1000573, 1000580, 1000581, 1000622

**Match style** (F10 > Bots) sets both at once: Casual turns on mixed ranks and the hidden help, as in the game's own casual
matches; Competitive turns both off. Changing either row by hand shows Custom.
and 1000623 to themselves). Here that is off, so ranks differ only in what bots do; F10 > Bots brings it back when you play alone. Two things remain from the original: Easy bots sometimes decide not to score while
they are ahead, and bots get positions from the game itself instead of looking at a screen.

**How much do ranks matter, measured?** Six fast test matches, four bots against four (December 2026, points half a minute before the end, knock-outs suffered):

| | points | knocked out | winner |
|---|---|---|---|
| Beginner - Master | 357 - 475 | 19 - 5 | Master |
| Master - Beginner | 602 - 179 | 3 - 38 | Master |
| Beginner - Master | 281 - 498 | 21 - 4 | Master |
| Beginner - Expert | 150 - 466 | 19 - 4 | Expert |
| Master - Expert | 502 - 271 | 3 - 21 | Master |
| Expert - Master | 386 - 441 | 14 - 16 | Expert, in the last seconds |

Great, Veteran and Ultra measured in 12 fair 4v4 matches (each pairing four times, sides swapped): Ultra beat Great 4-0, Ultra beat Veteran 3-1, Veteran beat Great 4-0; each side won about half (5 and 7). Before the hidden help was removed, the rank made no difference at all: the same side won all seven control matches. (The test idles one bot per team; it now idles the other team's bot in the lane the player's team left empty, which removed a lean towards one side.)

**Team plays (on).** Bots of Veteran and above act as a team around the moment that decides matches. In 90 recorded matches more than half of all points came after 8:00, most of them from the team that took the final objective, and the game's own bots sent two or three to it and hardly ever contested it. So:

- the whole team meets beside the pit before 8:00 and waits together;
- it fights first, together on the weakest enemy, and takes the objective when the way is clear or it is nearly down;
- between fights, one bot goes to help an outnumbered teammate nearby.

Against equal bots without it (Master, 4v4, both map sides equally) it won 30 of 40 fresh matches. The game's own bots in the same place won 7 of 20 played alongside and 18 of 40 before. Against all 60, the plays are worth 168 points a match (standard error 52), and the team took the final objective in 31 of 40 matches instead of 10 of 20. The rule for passing was fixed before the test.

What did not help stays out: scoring at an undefended goal, defending, objectives as they come, fighting with the numbers, a last-two-minutes rush, a crew for the early objectives (-216 +- 95) and saving points before 8:00 (-137 +- 95). Earlier versions built from those won no more than they lost. Preparing for a known player's path is out too, because the tests cannot measure it.

**Opponents that adapt (F10 > Bots > Opponents > "Adapts to you (close matches)", off by default).** The other team's strength follows your results. It is a level from 0 (every opponent a Beginner bot) to
5 (all Master); in between the team is a mix: at 3.4 each bot has a 40 % chance of the higher of the two ranks. It starts at your own rank. A narrow win or loss moves it by 0.2, a runaway result (three quarters of all points or more) by up to one whole
rank. Only matches against a team made of bots count, custom rooms never do. The level is kept per trainer in `bot-level.txt` beside the settings; deleting the file starts over. In a simulation it settles at the player's strength with about half
of the matches won; somebody weaker than Beginner bots still wins 42 %, and somebody clearly stronger than Master bots keeps winning, because there is nothing above Master. In the game itself it was confirmed in one ranked match (a 380-517 loss moved it from 5 to 4.69), not over a long series.

**Adapting to the player (tried, off).** The bots can recognise a player who fights a lot, farms, falls behind or gets caught alone, and answer it. Measured in December 2026 with one Master bot standing in for
the player (fighter, farmer or objective player), rules for passing fixed before the first match:

| | first 48 matches | 40 fresh matches | |
|---|---|---|---|
| the player's own team backs them up and joins them | -130 +- 76 points | not played | off |
| the other team gangs up on them and guards the goal they head for | +99 +- 76 points | +66 +- 112 points, 12 wins of 20 with it and 12 of 20 without | off |

The second needed 1.64 standard errors in the fresh matches and reached 0.6. It may help a little; 40 matches cannot show an effect that small. `UN_AI_SKIP` without 24 and 25 plays it.

For tests: `UN_AI_SKIP=5,6` leaves out plays by reason number (`31`: none left out), `UN_AI_ONLY=51` gives them to one team, and `UN_AI_PLAN` names a file with `skip` and `only` lines that is read again at every match. The map side matters: with the same bots on both teams one side won 13 of 20, so always play both sides equally, and do not trust a dozen matches.

**Callouts** (the chat wheel: D-pad up, aim with the right stick, or the map): "Gather here!", "Retreat!", "Keep the pressure on!", "Now's our chance to score!", "Let's attack wild Pokémon!" and "Let's keep
pushing until the end!" are followed by teammates, more reliably the higher their rank. In a test all four Master teammates ran across the map to the player. The game drops callouts sent too quickly.

**Paths:** on the selection screen every bot announces its path: two top, two bottom, one in the middle, its Pokémon's usual path first. Choose one yourself and a bot makes room. In two test matches all eight
teammates went where they had announced.

**Picks:** each team's bots plan their Pokemon and lanes together (`BotTeamPlan`): one of each role if they can (attacker,
all-rounder, defender, speedster, supporter), a speedster or all-rounder in the jungle, a front line plus damage in each side
lane. Your pick and path are planned around: your role is not doubled, your lane is yours, and Pokemon that work well with
yours count more (most in your lane). When you pick, move path or cancel, your teammate bots plan again 0.8 s after your last
change; a bot keeps what it shows unless the new team is clearly better, so they never keep swapping among themselves. A
teammate bot hands over a Pokemon you choose and picks again. `ai-meta.txt` holds the tier list (January 2025, moved by the
Master rank top 100 of February 11, 2025), what each Pokemon does for a team (carry, heal, peel, engage, dive), how well those
go together, well-known pairs and jungle-capable Pokemon; beginners ignore tiers, Masters follow them closely. Hidden enemy
picks are never used.

**Learning:** with *Bots get to know you* on, Veteran bots and above use a small file about you (favourite Pokemon, usual path, how often you fight, how much you carry before scoring). Only the favourite Pokemon is used so far: they pick against it. It stays on your PC, can be
read, copied and deleted in F10 > Bots, and is not used when friends play with you.

**Checking a change:** `tools/ranks.sh out.txt "master beginner" "beginner master"` (Git Bash) plays matches at about seven times the speed, off-screen and silent, on a separate test save.

Sources for the strategy: pokemon.com's minute-by-minute guide, Game8, TheGamer, and 2025 World Championship reports; tier list: roonby.com, 10 January 2025.
