# Playing with friends

One PC is the host; its game server also serves the others. Everybody needs their own build of the **same version of this project**: every PC calculates the whole match itself,
so different versions would drift apart. The joining PC refuses a host with another version and takes over the host's `ai-knowledge.txt`.

**Host:** F10 > Online > *Host*, choose a password, restart the game. Windows asks whether the game may use your network: allow private networks.
**Friend:** F10 > Online > *Join*, *Search my network*, pick the game, type the password, restart. If the search finds nothing, type the address the host's page shows.
Then add each other or make a room and a Custom Battle; empty seats can be bots.

- Off by default. Without *Host* nothing on your PC listens for others.
- Only the ports the game needs are passed on. The database and the server's administration page are never reachable.
- The password is checked without sending it (HMAC-SHA256). **The game traffic itself is not encrypted.**
- The trainer you play with at a friend's is saved on the friend's PC; your own stays as it is.
- Every joining PC gets a trainer of its own there: a random id, made once and kept in `friend-account.txt` in its save folder. Delete that file and the host sees a new trainer.

## Voice chat

Only with other people in your team; bots do not talk. Both trainers must be level 6 or higher (the game's own rule).

1. In a lobby room press **ZL** (L2). The first row is what you hear, the second your microphone. Both start switched off.
2. Switch on the first row, then the second. The first time, the game shows its chat rules once.
3. The microphone is the one Windows uses for communication (Windows Settings > System > Sound > Input). It is open only while the game's microphone switch is on.

The sound goes through the host's PC, never through an official server. Speech is not filtered. Text chat and names block racial slurs only.

Voices sound a little rough, and long pauses are shortened: that is the game's own voice code, not the connection.

**Not in the same house?** Use a private network such as [Tailscale](https://tailscale.com) (free for personal use): both join it, then use the host's 100.x address. Nothing has to be opened in the router.
Or forward TCP and UDP port 33170 to the host and switch on *Accept other networks too*; use a long password. Only if neither works (some providers do not allow either), a relay such as playit.gg can
stand in: it sees the unencrypted traffic.
