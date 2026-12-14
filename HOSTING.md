# Hosting a server

For a game between friends. The server does little against cheating, so play with people you trust.

- [Set it up](#set-it-up)
- [Run it](#run-it)
- [Mods](#mods-work-in-progress) (work in progress)
- [Game settings](#game-settings): difficulty, PvP, resting, what is shared...

Everyone needs the same version, and Morrowind in the same language. The server itself doesn't need Morrowind.

New characters start in the Census and Excise Office of Seyda Neen, whatever the language: there is nothing to set.

## Set it up

### 1. Get the server

There is no server package on the [Releases](https://github.com/EliasVilld/coopmw/releases) page yet: it comes in a later
release. It is a folder you unzip (`.zip` on Windows, `.tar.gz` on Linux), with everything below already in place. The Linux
AppImage on the Releases page is the game only: it has no server. Until then, [build CoopMW](BUILD_INSTRUCTIONS.md), then
make that folder yourself:

1. Make a folder for the server. Copy into it `tes3mp-server`, `tes3mp-host-cli` and `files/tes3mp/tes3mp-server-default.cfg`.
   On Windows, also copy every `.dll` next to them in your build (the server only loads those it needs), and install the
   [Microsoft Visual C++ runtime](https://aka.ms/vs/17/release/vc_redist.x64.exe). On Linux, the server needs
   Boost.ProgramOptions and LuaJIT from your system (on Debian or Ubuntu:
   `sudo apt install libboost-program-options1.74.0 libluajit-5.1-2`).
2. In it, create `openmw.cfg`, so that the server keeps its settings and logs in `config`:
   ```text
   config=./config
   user-data=./config
   ```
3. Copy `tes3mp-server-default.cfg` to `config/tes3mp-server.cfg`.
4. Copy what's in `files/tes3mp/core-scripts` into a `server` folder.
5. Add the compiled Lua modules `cjson` and (on Windows) `io2` to `server/lib`. They are in the TES3MP 0.8.1 server for your
   system (the Windows one has `.dll` files, the Linux one `.so` files).
6. Create `server/data`, with these empty folders in it: `cell`, `custom`, `map`, `player`, `recordstore`, `world`.
7. In `server/data`, create `banlist.json`:
   ```json
   { "playerNames": [], "ipAddresses": [] }
   ```
   and `requiredDataFiles.json`, the content files everyone must have, in order:
   ```json
   [ { "Morrowind.esm": [] }, { "Tribunal.esm": [] }, { "Bloodmoon.esm": [] } ]
   ```
8. For the coop extras (required mods, Lua mods remembered by the server, rules against some changes, shared inn rooms):
   copy `files/tes3mp/coop-server-scripts/*.lua` into `server/scripts/custom` (create that folder), then add to
   `server/scripts/customScripts.lua`:
   ```lua
   require("custom/coopsettings")
   require("custom/coopluastate")
   require("custom/innrent")
   require("custom/coopspells")
   require("custom/coopmods")
   require("custom/cooprules")
   ```

Only a few files are worth changing. Any text editor will do:

| File | What you change there |
|---|---|
| `config/tes3mp-server.cfg` | The server's name, password and port |
| `server/data/requiredDataFiles.json` | The content files players need: Morrowind's, and those of your [mods](#mods-work-in-progress) |
| `server/scripts/custom/coopsettings.lua` | The Lua mods players must have |

### 2. Name it and choose a password

Open `config/tes3mp-server.cfg` and fill it in:

| Setting | What it does | As delivered |
|---|---|---|
| `hostname` | Name shown in the server list | `CoopMW server` |
| `password` | Password to join | Empty: anyone can join |
| `port` | Port players connect to | `25565` |
| `maximumPlayers` | Most players at once | `8` |
| `enabled`, in `[MasterServer]` | `true`: your server is in the public Internet list. `false`: your friends type your address. Set it to `false` unless you want strangers to find your server | `true` |

If the server is already running, restart it.

### 3. Start it

Open a terminal in the server's folder (on Windows 11: right-click in the folder > Open in Terminal) and type:

```text
.\tes3mp-host-cli run
```

On Linux, it's `./tes3mp-host-cli run`. This backs the world up, starts the server, and starts it again when you ask for a
restart. To stop, type `.\tes3mp-host-cli stop` in another terminal. The server package will also have `start-server` and
`stop-server` scripts that do the same with a double-click.

Leave the server's window open while you play. To stop the server, prefer `stop` to closing its window.

### 4. Let your friends in

| Where they are | Address to type | What you need to do |
|---|---|---|
| Your PC | `127.0.0.1` | Nothing |
| Your home | Your PC's local address, such as `192.168.1.20` | Allow the server in your firewall |
| Elsewhere | Your public address | Also forward **UDP port 25565** to your PC, on your router |

If nobody can reach you, it's nearly always the port: check that it's UDP, not TCP.

Never forward port 26565: it is for the host's commands, on your PC only.

### 5. Become the owner

Join your server and create your character. Then, in a terminal opened in the server's folder, type:

```text
.\tes3mp-host-cli setrank "Your Name" owner
```

You then have the admin commands in the chat: `/help` lists them. The rank is kept by the server in `server/data/ranks.json`
and given again at each sign-in: it wins over the character's own file.

## Run it

### Everyday commands

Type them in a terminal opened in the server's folder, after `.\tes3mp-host-cli`: for example `.\tes3mp-host-cli status`.
On Linux, it's `./tes3mp-host-cli`. Put quotes around names and messages that have spaces.

| Command | What it does |
|---|---|
| `status` | Shows how the server is doing |
| `stop` | Saves and stops now |
| `shutdown 60` | Warns the players, then saves and stops after 60 seconds |
| `restart 60` | The same, then starts again |
| `cancel` | Cancels a `shutdown` or `restart` |
| `save` | Saves without stopping |
| `players` / `accounts` | Lists who is playing / all accounts |
| `say "Dinner time!"` | Sends a message to everyone |
| `kick "Name"` | Disconnects a player |
| `ban "Name"` / `unban "Name"` | Bans an account / undoes it. Its IP addresses aren't banned |
| `banip` / `unbanip` + an address, `banlist` | Bans an IP address / undoes it / lists what is banned |
| `setrank "Name" moderator` | Gives a rank: `player`, `moderator`, `admin` or `owner`. `ranks` lists them |
| `allow` / `disallow` + a name, `allowlist` | Manages the [list of the players](#only-your-friends) of the server |
| `logs` | Shows the last lines of the log |
| `purgelogs 30` | Deletes the logs older than 30 days |

`.\tes3mp-host-cli --help` shows them all.

The server's log is in `config`, and the logs of its previous runs in `config/logs`, with its crash files. During the beta
they are detailed by default (`logLevel = 0` in `tes3mp-server.cfg`; `1` writes less).

### Only your friends

By default anyone with the password can join. To let in only the accounts you chose:

```text
.\tes3mp-host-cli allow "Your Name"
.\tes3mp-host-cli allow "Friend's Name"
.\tes3mp-host-cli set useAllowList true
```

Add yourself first. Any other account is refused when it signs in, with a message telling it to ask you. `disallow`
removes an account and, while the list is used, puts it out of the game. `set useAllowList false` lets everyone in again.

The list is `server/data/allowlist.json`, and the ranks are `server/data/ranks.json`: both are read again at each sign-in,
so you can also edit them by hand while the server runs:

```json
{ "accounts": [ "Your Name", "Friend's Name" ] }
{ "accounts": { "Your Name": "owner", "Friend's Name": "moderator" } }
```

Banned accounts stay in `server/data/banlist.json`, changed with `ban` and `unban`; a hand edit of that file needs a restart.

### Backups

Each start makes a backup in `server/backups`, and keeps the last five. You can also use:

| Command | What it does |
|---|---|
| `backup` | Makes one now and keeps the last ten |
| `backups` | Lists them |
| `restore <backup>` | Goes back to one of them. Stop the server first; the current world is backed up too |

### Lost password

```text
.\tes3mp-host-cli resetpassword "Name"
```

Give the player the code it shows. They sign in with it as their password, then choose a new one. The code works once, for
an hour. The old password stops working right away.

### Update the server

1. Tell your players: they need the same new version. Nobody loses their character.
2. Stop the server (`.\tes3mp-host-cli stop`), wait for its window to close, then make a backup:
   `.\tes3mp-host-cli backup`.
3. Put the new version in a **new** folder, and keep the old one in case something goes wrong.
4. Copy `config`, `server/data` and `server/backups` from the old folder to the new one, replacing what is there.
5. If you added scripts or changed files in `server/scripts`, do it again in the new folder.
6. Start the new one.

## Mods (work in progress)

Many mods already work, others only partly. Look yours up in [MOD_COMPATIBILITY.md](MOD_COMPATIBILITY.md) first.

Nothing is downloaded for you: each player installs the mods, as they would for OpenMW. When theirs differ from yours, the game
shows them your list and can [put their files in your order](PLAYING.md#your-mods-are-not-the-servers) for your server only.

| Kind of mod | Who installs it | Does the server check it? |
|---|---|---|
| Content files: `.esm`, `.esp`, `.omwaddon` | Every player, in the same order | Yes |
| Lua mods (`.omwscripts`) that change the game | Best if every player has them | Only if you require them |
| Lua mods (`.omwscripts`) for the interface | Whoever wants them | Only if you require or refuse them |
| Textures, models, sounds | Whoever wants them | No |
| TES3MP server scripts | The host only | No |

- **Content files:** add each one to `server/data/requiredDataFiles.json`, in loading order, and restart the server. The
  server doesn't need the mods themselves. With a mod, the file looks like this:

  ```json
  [
    { "Morrowind.esm": [] },
    { "Tribunal.esm": [] },
    { "Bloodmoon.esm": [] },
    { "My Mod.esp": [] }
  ]
  ```

  With `[]`, any version of the file is accepted. To accept only yours, put its checksum (CRC32) there:
  `["0x1234ABCD"]`. The server's log shows those of each player who connects. With `[]` on Morrowind's own files, the
  server can't spot a player whose game is in another language.
  To give players a link to a mod, list its content files in `CoopSettings.requiredMods` too, just below.
- **Lua mods everyone must have:** in `server/scripts/custom/coopsettings.lua`, fill in `CoopSettings.requiredMods`, then
  restart. A player without one is shown its name and link:

  ```lua
  CoopSettings.requiredMods = {
      { name = "My Mod", link = "https://example.com/my-mod", files = { "MyMod.omwscripts" } },
  }
  ```

  An admin can also use `/requiredmod` in game, but that list is lost when the server stops.
- **Lua mods only some players have:** accepted by default. To refuse them:
  `.\tes3mp-host-cli set allowClientOnlyMods false`.
- **Server scripts:** put them in `server/scripts/custom` and add their `require` line to `customScripts.lua`. Our own:
  [CoopMW Regrowth](https://www.nexusmods.com/morrowind/mods/61203) (harvested plants grow back) and
  [CoopMW Record Overrider](https://www.nexusmods.com/morrowind/mods/61198) (lighter ingredients or arrows, and
  other record changes, for everyone).

Make a backup before changing the mods of a world you care about.

## Game settings

Change them while the server runs:

```text
.\tes3mp-host-cli settings
.\tes3mp-host-cli set restTogether true
.\tes3mp-host-cli unset restTogether
```

The first line lists everything, the second changes a setting, the third goes back to the default. Your changes are kept
when the server restarts, and win over `config.lua`.

In the tables, **Restart** means the change waits for `.\tes3mp-host-cli restart`.

### Most useful

| Setting | What it does | Default | When it applies |
|---|---|---|---|
| `difficulty` | Difficulty, from -100 to 100. For example `.\tes3mp-host-cli set difficulty -20` | `0` | Now |
| `restTogether` | Time passes when every player rests or waits, for the shortest time chosen. Otherwise, resting heals you but time doesn't pass | `true` | Now |
| `shareEnemyHealth` | Players nearby also see the health bar of the enemy you hit | `false` | Now |
| `shareMapExploration` | Everyone shares the explored world map | `true` | Restart |
| `showAllyStatus` | Players see the health and effects of their allies (`/invite`) | `true` | Now |
| `allowPvp` | Players can hurt each other | `true` | Now |
| `allowPvpInTeam` | Allies (`/invite`) can hurt each other | `false` | Now |
| `deathPenaltyJailDays` | Days in jail after dying | `5` | Now |

### Shared progress

| Setting | What is shared | Default | When it applies |
|---|---|---|---|
| `shareJournal` | Quests and journal | `true` | Restart |
| `shareTopics` | Dialogue topics | `true` | Restart |
| `shareFactionRanks` | Faction ranks | `true` | Restart |
| `shareFactionReputation` | Faction reputation | `true` | Restart |
| `shareFactionExpulsion` | Being expelled from a faction | `false` | Restart |
| `shareReputation` | Reputation | `true` | Restart |
| `shareBounty` | Bounty | `false` | Restart |
| `shareVideos` | Videos play for everyone | `true` | Restart |
| `npcDisposition` | How much an NPC likes you: `player` (each their own) or `shared` | `player` | Now |
| `innRent` | Rented inn rooms: `player` (only who paid) or `shared` | `player` | Now |

### Rest and commands

| Setting | What it does | Default | When it applies |
|---|---|---|---|
| `allowBedRest` | Players can rest in beds | `true` | Now |
| `allowWildernessRest` | Players can rest outside | `true` | Now |
| `allowWait` | Players can wait | `true` | Now |
| `allowConsole` | Players can open the console (and cheat) | `false` | Now |
| `allowSuicideCommand` | Players can use `/suicide` | `true` | Restart |
| `allowFixmeCommand` | Players can use `/fixme` when stuck | `true` | Restart |
| `testKit` | Players can use `/testkit` to get high skills, gold, gear and spells, for a server run to test the game | `false` | Now |
| `fixmeInterval` | Seconds between two `/fixme` | `30` | Restart |

### Death

| Setting | What it does | Default | When it applies |
|---|---|---|---|
| `playersRespawn` | Dead players come back | `true` | Now |
| `deathTime` | Seconds before they do | `5` | Now |
| `respawnAtImperialShrine` | They can come back at the nearest Imperial shrine | `true` | Now |
| `respawnAtTribunalTemple` | They can come back at the nearest Tribunal temple | `true` | Now |
| `bountyResetOnDeath` | Dying clears your bounty | `false` | Now |
| `bountyDeathPenalty` | Adds jail days that depend on your bounty | `false` | Now |

### World

| Setting | What it does | Default | When it applies |
|---|---|---|---|
| `passTimeWhenEmpty` | Time passes when nobody is playing | `false` | Now |
| `enablePlayerCollision` | Players can't walk through other characters | `true` | Restart |
| `enableActorCollision` | NPCs and creatures can't walk through each other | `true` | Restart |
| `enablePlacedObjectCollision` | Placed objects block the way | `false` | Restart |

### Players and limits

| Setting | What it does | Default | When it applies |
|---|---|---|---|
| `maximumPlayers` | Most players at once, up to the number in `tes3mp-server.cfg` | That number | Now |
| `useAllowList` | Only the accounts of the [list](#only-your-friends) can sign in | `false` | Now |
| `maxClientsPerIP` | Most players from one IP address. Raise it if more than 8 of you play from one home | `8` | Now |
| `maxAccountsPerAddress` | Most accounts made from one IP address (`0`: no limit) | `0` | Now |
| `maxAttributeValue` | Highest attribute, except Speed | `200` | Now |
| `maxSpeedValue` | Highest Speed | `365` | Now |
| `maxSkillValue` | Highest skill, except Acrobatics | `200` | Now |
| `maxAcrobaticsValue` | Highest Acrobatics | `1200` | Now |

### Mods

| Setting | What it does | Default | When it applies |
|---|---|---|---|
| `allowClientOnlyMods` | Accepts Lua mods that only some players have | `true` | Now |
| `luaStateSavePeriod` | Minutes between two saves of what Lua mods remember | `1` | Now |
| `rule.acquired` | Mods can give or remove spells, abilities and powers | `allowed` | Now |
| `rule.innateRemoval` | Mods can remove race and birthsign abilities | `allowed` | Now |
| `rule.stats` | Mods can change attributes and skills | `allowed` | Now |
| `rule.level` | Mods can change levels | `allowed` | Now |
| `rule.world` | Lua mods can change objects, containers and script variables | `allowed` | Now |

Each `rule` can be `allowed` (any mod), `requiredMods` (only the mods you require) or `refused` (no mod). The game itself is
never blocked.

### Only in `coopsettings.lua`

These are changed in `server/scripts/custom/coopsettings.lua`, then a restart:

| Setting | What it does | Default |
|---|---|---|
| `keepConstantEffectRolls` | An item with a constant effect of random strength keeps the strength it rolled when you put it on, when you come back to the server. With `false`, it rolls again at each connection. Putting the item on again always rolls again | `true` |
