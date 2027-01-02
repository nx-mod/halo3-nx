# Matchmaking

How online play finds other players, what works, and how to help. It is **in testing**: no match with other players has been played on a
console yet.
To turn it on, and the risk of a ban, see [Multiplayer](../README.md#multiplayer) in the README.

## How it finds players

1. You choose a playlist. Your game looks for other lobbies in it, each time less strict about skill, up to "Looking for any match".
2. After about 30 seconds without one, it opens a lobby of its own that others can find, and goes on looking.
3. Either way, one party joins the other, and the match starts with enough players.

So **search for a few minutes without backing out**: that closes your lobby. Others have to be in the **same playlist** at the
**same time**, and if they are in a match, wait for it to end.

## Without matchmaking

The online window (**L + R and -**) finds players directly:

- **Open games** lists the lobbies of players on this port with "Let anyone join my lobby" on. Each game lists its own.
- **Friends** are added by service tag, or by choosing a player in the game and then their gamer card. You see what they are doing, such
  as "Custom game: Slayer". You can invite a friend who is online to the lobby you are in; they get a notice and answer in
  the same window.

Halo 3 has the window from the version after 1.0.4.

This is the way to play ODST online: it has no matchmaking. Halo 3: ODST on a PC is another program, and its co-op needs all players
to run the same one, so a match between the two is not expected to work.

## What the screen says

| Text | Meaning |
| --- | --- |
| Population | Players in that playlist, you included, also those in a match already |
| Games Found: 0 | The server gave no lobby that you can join |
| Not enough players | The search ran out of time without a match. Nobody free was in that playlist: search again, or try another |
| Playlist not available | The playlists have not loaded: go back and try again |
| All downloadable maps needed | The playlist uses some of the 13 maps that are not on the Halo 3 disc, but on ODST's second disc. [How to add them](dlc.md); the game may still let you search without them |
| Sign in to Xbox LIVE | Not connected: check `online` and `online_server` |

## Why you may see players and not meet them

- They are in a match already, in a full lobby, or in another playlist.
- Their lobby has bots. Only the PC game can play with its bots, so the server does not show those lobbies to this port. A PC player
  can still find yours.
- A fault in this port. Please report it.

## Settings

In `halo3.toml` (`odst.toml`, `mythic.toml`), under `[halo3]`. They count from the next start.

| Setting | What it does |
| --- | --- |
| `online` | `true` turns online play on |
| `online_server` | The server's address, `https://...`. `http://` works for a server on your own network, for tests: no relay, so lobbies but no play through the Internet |

Your name is the service tag chosen in the game. Each tag has its own account and ranks.

## Reporting

Set `level = "info"` under `[log]`, search for a few minutes, and attach the newest file of `logs/` to an
[issue](https://github.com/nx-mod/halo3-nx/issues), with the playlist, the time and a screenshot. Never share the folder `online/`: it
holds your account.
