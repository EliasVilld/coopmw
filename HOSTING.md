# Hosting a server

For a game between friends. The server does little against cheating, so play with people you trust.

## What you need

* `tes3mp-server` and `tes3mp-host-cli`, from the same release as your players' game.
* A folder for the world, `server`, next to them.
* A Morrowind in the same language as your players'.

### The `server` folder

If yours came with one, skip this. If you built CoopMW yourself:

1. Copy what's in `files/tes3mp/core-scripts` into `server`.
2. Add the compiled Lua modules `cjson` and (on Windows) `io2` to `server/lib`. They are in the TES3MP 0.8.1 server.
3. Create `server/data`, with these empty folders in it: `cell`, `custom`, `map`, `player`, `recordstore`, `world`.
4. In `server/data`, create `banlist.json`:
   ```json
   { "playerNames": [], "ipAddresses": [] }
   ```
   and `requiredDataFiles.json`, the content files everyone must have, in order:
   ```json
   [ { "Morrowind.esm": [] }, { "Tribunal.esm": [] }, { "Bloodmoon.esm": [] } ]
   ```
5. For the coop extras (required mods, Lua mods remembered by the server, rules against some changes): copy
   `files/tes3mp/coop-server-scripts/*.lua` into `server/scripts/custom`, then add to `server/scripts/customScripts.lua`:
   ```lua
   require("custom/coopsettings")
   require("custom/coopluastate")
   require("custom/innrent")
   require("custom/coopspells")
   require("custom/coopmods")
   require("custom/cooprules")
   ```

## Settings

Copy `tes3mp-server-default.cfg` to a new folder, as `config/tes3mp-server.cfg`, and edit the copy:

* `hostname`: the name players see in the list.
* `password`: leave it empty and anyone can come in.
* `maximumPlayers` and `port` (25565 by default).
* `[MasterServer] enabled`: `true` shows your server to everyone in the Internet tab. With `false`, your friends join by
  your address, in the Direct connect tab.

The game rules (what's shared, resting, respawning...) are in `server/scripts/config.lua`.

## Starting it

From the folder of the server:

```
tes3mp-host-cli run --replace=config --config config --user-data config
```

This backs the world up, starts the server, and starts it again when you ask for a restart. The logs are in `config`.

## Letting your friends in

* Open the port of the server, **UDP 25565**, in your firewall and on your router (look for "port forwarding"; send it to
  the computer that hosts).
* Give your friends your public address, and the password.
* You, on the same computer, join `localhost`. The list also finds it by itself.

If nobody can reach you, it's nearly always the port: check that it's UDP, not TCP.

## Becoming the owner

Join once with your character, then, in another window:

```
tes3mp-host-cli --replace=config --config config --user-data config setrank YourAccount owner
```

You then have the admin commands in the chat: `/help` lists them.

## Running it

All of these are `tes3mp-host-cli`, then the same three options as above, then:

| Command | What it does |
|---|---|
| `status`, `players` | how the server is doing, who's on it |
| `say "text"` | a message to everyone |
| `shutdown 60`, `restart 60` | stop or restart in 60 seconds; players are warned |
| `kick`, `ban`, `unban` + an account | what you'd expect |
| `resetpassword` + an account | for a friend who forgot theirs: gives a code to pick a new one |
| `settings`, `set` + name and value | see and change the settings |

Run it without a command for the whole list. Stop the server with `stop` or `shutdown`, rather than by closing its window.

## Backups

`run` makes one at each start, in `server/backups`.

* `backup`: one more, now. The ten newest are kept.
* `backups`: the list.
* `restore` + a name: goes back to it. Stop the server first. The current world is backed up before, so you can change
  your mind.

Before installing a new release, stop the server and make a backup.

## Mods

* Content files (`.esm`, `.esp`, `.omwaddon`) go in `requiredDataFiles.json`. Everyone needs the same ones.
* With the coop extras, `/requiredmod add "Name of the mod" https://link file.esp` in the chat tells a player who lacks it
  where to find it.

See [MOD_COMPATIBILITY.md](MOD_COMPATIBILITY.md) for the mods we tried.
