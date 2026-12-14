# Mod compatibility

How well popular OpenMW mods and TES3MP server scripts work in multiplayer with CoopMW (based on TES3MP and OpenMW 0.52), and
what is still missing **on our side** to support them. This page measures compatibility; it is not a list of recommended mods.

Last updated: 7 December 2026. Unless marked otherwise, a state comes from trying the mod online. What was only read in the
code, or never tried, is said to be.

- **No mod is modified or patched**, and none gets a special case in our code. A problem listed here is either a gap in our
  multiplayer layer (to be completed by us), a rule of multiplayer itself (shared clock, no pause), or a fault of the mod.
- **Reference behaviour**: what the mod does in single-player OpenMW 0.52.
- **Installing a mod for multiplayer**: content files (`.esm`, `.esp`, `.omwaddon`) must be identical, in the same order, on
  the server and on every client. Lua-only mods (`.omwscripts`) can run on a client alone, unless the server refuses
  client-only mods. The server can also require some mods: a player without them is refused and shown where to get them.
  A player whose files differ sees the server's list, and **Adjust** loads it for that server once the files are installed.
- **Give gameplay mods to everyone.** An interface mod is fine on one client. A Lua mod that moves NPCs or changes the world by
  itself is best installed by every player: from reading the code, what it does on its own is shared only while its owner's
  client runs the area, so with one owner it would work only some of the time.
- **Textures, models and sounds** are never compared between players.

**States**

- **Compatible**: the mod does in multiplayer what it does in single-player, for each player, and other players see what it
  changes in the world.
- **Partial**: the mod works, with the known issues listed.
- **Incompatible**: what the mod provides does not hold in multiplayer. The cause says whether it is **on our side** (to be
  completed) or **by design** (a multiplayer rule: the mod has no effect, nothing breaks).

## Summary

| Mod (version) | Type | State | Cause |
|---|---|---|---|
| Questman 1.6 | Lua (player, UI) | Compatible | — |
| OpenMW Skyrim Style Quest Notifications 1.38 | Lua (player, UI) | Compatible | — |
| NCGDMW Lua Edition 4.6.6 | Lua (player) | Compatible, one difference kept | Skill decay also counts the time a player is away (mod rule, kept) |
| Go Home! 1.19 | Lua (global, actors) | Partial | After the host disconnects at night, some NPCs stay indoors the next morning |
| Sun's Dusk 1.10.1 | Lua (player, global), addon | Partial | Cooked food and drinks, created at run time, should be lost on reconnection (cooking itself not tried) |
| Pursuit 2.1 | Lua (global, actors) | Compatible | — |
| Mercy: Combat AI Overhaul 1.6.7 | Lua (actor AI) | Partial | The AI script also runs on other players' copies of the NPC: different decisions, animations and voice lines |
| Max Yari's Script Services 2 | Lua (library) | Compatible | — |
| Corporeal Carryable Containers 1.02 | Lua (global, player) | Incompatible (our side) | Items created at run time are neither shared nor kept: the carried container is lost on reconnection |
| Daisy's Lua Multimark 1.6.1 (legacy) | Lua (player, global), addon | Compatible | — |
| Signpost Fast Travel | Lua (player, global), addon | Compatible, one difference by design | Travel does not advance the clock |
| Dynamic Timescale 1.21 | Lua (global) | Incompatible (by design) | The time scale is shared and set by the server: no effect, nothing breaks |
| Pause Control | Lua (player) | Incompatible (by design) | Menus never pause the game online: no effect, nothing breaks |
| Morrowind Optimization Patch 1.18.0 | Assets, small plugins | Compatible | — |
| Tamriel Rebuilt 26.11.19 + Tamriel Data 26.08 | ESM, MWScript, some Lua | Compatible, quests not tried | Part of the quest variables are not shared (our side) |
| Unofficial Morrowind Official Plugins Patched | ESP, MWScript | Compatible | — |

TES3MP server scripts have [their own table](#tes3mp-server-scripts).

## Details

<details>
<summary><b>Questman 1.6</b>: compatible</summary>

- **What it does**: a quest window (X key) that reads the journal, quests and topics; pinned and hidden quests are kept in
  the mod's saved state.
- **In multiplayer**: the journal shared by the server fills what the mod reads, including progress made by other players.
  Pins are personal: kept on the player's machine and restored on reconnection, never seen by others. The window does not
  pause the game.
</details>

<details>
<summary><b>OpenMW Skyrim Style Quest Notifications 1.38</b>: compatible</summary>

- **What it does**: a banner at each quest stage.
- **In multiplayer**: a stage reached by one player shows the banner for every player sharing the journal. Replaying the
  journal when a player connects shows no banner (the client mutes quest updates during that replay).
</details>

<details>
<summary><b>NCGDMW Lua Edition 4.6.6</b>: compatible, skill decay counts time away</summary>

- **What it does**: natural character growth (attributes and level rise with skills), optional slow skill decay.
- **In multiplayer**: its state is game progression and is kept by the server per account, when the server lists the mod's
  player script among the Lua states it keeps (`scripts/ncgdmw/player.lua`); otherwise the state is kept on the player's
  machine. Attributes raised by the mod are sent to the server.
- **Difference with single-player (kept)**: skill decay counts in-game hours. Online, the world clock keeps running while a
  player is away, so skills (and attributes) decay a little on return. In single-player, time only passes while playing.
</details>

<details>
<summary><b>Go Home! 1.19</b>: partial (some NPCs stay indoors after the host leaves)</summary>

- **What it does**: at night or in bad weather, NPCs walk home and go inside (or are disabled out of sight), and come back
  in the morning. Its global script runs on every client.
- **Install**: `go-home.omwscripts` (plus the language variant if needed), **without** `go-home.omwaddon` (OpenMW 0.49/0.50
  only).
- **In multiplayer**: every player sees the same NPCs at each step; NPCs entering or leaving their house are moved by the
  client that has authority over the cell they leave.
- **Known issues (our side)**:
  - The mod learns that an NPC went home only on the client where the NPC walked to its door (the cell authority). When the
    host leaves, authority and the mod's global state move to another client that does not know about those NPCs: they are
    not brought out in the morning. The world stays consistent; only the morning return is missing. The mod expects a single
    game to run its global script. To complete: let the host choose how the global state of a mod is kept.
  - When the mod resets, it teleports disabled NPCs back to their place; a Lua teleport re-enables them locally without
    sharing that state.
- **Setting "Only disable NPCs"** (no teleport into houses): no known issue.
- **Not checked yet**: the night door-locking module.
</details>

<details>
<summary><b>Sun's Dusk 1.10.1</b>: partial (cooked items lost on reconnection)</summary>

- **What it does**: survival needs (hunger, thirst, fatigue, cleanliness, temperature) as abilities on the player; food,
  cooking, tea, campfires, bathing, backpack; starter items.
- **In multiplayer**: needs and their effects are per player and kept by the server; eating from the inventory lowers hunger
  and consumes the item for the server too; starter items are given once; attributes stay stable across reconnections.
- **Expected issue (our side)**: cooked food and liquids are new item records created at run time (`world.createRecord`). These
  records exist only in the client's session: they are not shared with other players nor kept by the server. Seen with
  Corporeal Carryable Containers below; read in the code for Sun's Dusk.
- **Not checked yet**: cooking, campfire and other placed objects, woodcutting, bathing, tea, backpack.
</details>

<details>
<summary><b>Pursuit 2.1</b>: compatible</summary>

- **What it does**: a pursuer follows the player through doors, then goes back home.
- **In multiplayer**: the pursuer entering the player's cell is seen at the same place by every player; the cell change is
  made by the client that has authority over the cell left, or by the client that does it when nobody holds that cell.
- **Not checked yet**: a long chase in a real fight, with a pursuer run by another player's client.
</details>

<details>
<summary><b>Mercy: Combat AI Overhaul 1.6.7</b>: partial (AI also runs on other players' copies)</summary>

- **What it does**: NPC combat AI as a local script on each NPC: replaces the engine AI, drives the NPC (controls, stance),
  retreats, hides, surrenders (custom animation, drops its inventory, stops fighting), custom spells, voice lines. Uses
  random rolls. Requires Max Yari's Script Services.
- **In multiplayer**: position, engine animations, damage dealt to players, death and items dropped on surrender (one copy,
  seen by all) are decided by the client that has authority over the NPC.
- **Known issues (our side)**:
  - Actor scripts run on every client where the actor is active, including clients that only hold a copy. On a copy the
    script makes its own decisions (for example surrender for the authority, retreat on the copy) and rewrites the stance
    every frame against the network state: the other player may see the weapon drawn and sheathed repeatedly. To complete:
    ignore AI writes from actor scripts on a copy, or do not run them there and relay the decision.
  - Animations and voice lines played through Lua are not relayed: the surrender animation is seen only by the authority's
    player, and each client hears the lines of its own instance.
  - An item moved by Lua out of an NPC's inventory can stay in the copy's inventory. The likely cause, not confirmed, is a
    difference in the item's wear between clients; after an authority change the item could be dropped twice.
  - Spells and an item the mod creates at run time are not shared (the mod recreates missing spells, so this is tolerated).
- **Not checked yet**: custom spells of spellcaster NPCs; cost with many NPCs fighting.
</details>

<details>
<summary><b>Max Yari's Script Services 2</b>: compatible</summary>

- **What it does**: library used by Mercy (cached reads, combat targets relayed by OpenMW's music script). No write to the
  world.
- **In multiplayer**: loads without error. On an NPC copy the server gives the same combat target, which also starts Mercy
  on the copy (see Mercy, an issue on our side, not in this library).
</details>

<details>
<summary><b>Corporeal Carryable Containers 1.02</b>: incompatible, on our side</summary>

- **What it does**: pick up a sack, crate or chest with its contents as an item; the carried item uses a record created at
  run time (`world.createRecord`), the real container is hidden in an unused cell.
- **What breaks**: the carried container is lost when the player reconnects.
- **Why**: in single-player, the save game keeps records created at run time. Online there is no local save: nothing is sent
  when a record is created, and generated ids restart at each connection, so they differ between clients and sessions.
- **To complete on our side**: share records created by Lua (ids made unique per client and session, record sent to the
  server, kept as a permanent record and sent back before the inventory at connection). The container hidden in an
  unused cell must also be shared (not checked yet).
</details>

<details>
<summary><b>Daisy's Lua Multimark 1.6.1 (legacy)</b>: compatible</summary>

- **What it does**: several marks for Mark and Recall, with a window to name and choose them.
- **In multiplayer**: marks are personal, kept on the player's machine across reconnections; a recall is seen by other
  players. Use the "legacy" version (plugin): the newer one creates Lua magic effects with text ids that the network packets
  do not carry.
- **Not checked yet**: casting the Recall spell itself (the recall was started through the mod's own event).
</details>

<details>
<summary><b>Signpost Fast Travel</b>: compatible, travel does not advance time</summary>

- **What it does**: fast travel from signposts to named places already visited, for gold, advancing time.
- **In multiplayer**: the player travels, the gold paid reaches the server, other players see the arrival.
- **Difference with single-player (by design)**: travel time is not added. The clock is shared and kept by the server; a
  Lua request to advance time is refused online, with a warning in the log.
</details>

<details>
<summary><b>Dynamic Timescale 1.21</b>: incompatible by design (no effect)</summary>

- **What it does**: changes the speed of time depending on the place.
- **Why**: the clock is shared by all players and set by the server; one player cannot change it for others. The request is
  refused online with a warning; nothing breaks. Same class: any mod that advances time for one player or slows down the
  simulation.
- **Possible alternative**: a time scale decided by a server script.
</details>

<details>
<summary><b>Pause Control</b>: incompatible by design (no effect)</summary>

- **What it does**: chooses which menus pause the game.
- **Why**: the world does not stop for one player; online, no menu pauses the game. Nothing breaks.
</details>

<details>
<summary><b>Morrowind Optimization Patch 1.18.0</b>: compatible</summary>

- **What it does**: fixed and optimized models; small optional plugins.
- **In multiplayer**: rendering is local, nothing goes over the network. Optional plugins must be identical on the server
  and every client.
</details>

<details>
<summary><b>Tamriel Rebuilt 26.11.19 + Tamriel Data 26.08</b>: compatible, quests not tried</summary>

- **What it does**: the mainland (towns, quests, factions); Tamriel Data provides shared assets and a few Lua scripts.
- **In multiplayer**: the server checks the ESM files of each client; towns show the same actors to every player, with no Lua
  error from the TR/TD scripts. With Unofficial Morrowind Official Plugins Patched, add `TR_Firemoth_remover.esp` (otherwise
  TR reports incompatible mods at startup, as in single-player).
- **Mod issue (also in single-player)**: `l10n/tamrieldata/fr.yaml` is malformed.
- **Known risk on our side** (read in the files, effect in game not checked): the journal is shared, but a quest's global
  script variables are shared or kept only if the server lists them: 134 of the 817 in `TR_Mainland.esm`. Not all of the
  others matter; a quest that relies on one could go out of step between players.
- **Not checked yet**: TR quests played by several players, factions.
</details>

<details>
<summary><b>Unofficial Morrowind Official Plugins Patched</b>: compatible</summary>

- **What it does**: script and object fixes for the official plugins.
- **In multiplayer**: works like the base game (MWScript run by the authority or the player, relayed by the server).
</details>

## TES3MP server scripts

Scripts written for the TES3MP server (CoreScripts). Only the host installs them. Each one below was tried online, as its
author publishes it, with the scripts it depends on and settings suited to the server. Old scripts are
repaired on request, when the cause is on our side.

| Script (author) | State | Remark |
|---|---|---|
| Alternate Start Script (Boyos999) | Compatible | Set `config.useInstancedSpawn = false` |
| Cell Reset (urm) | Compatible | Needs the global `CellReset = require(...)` of its readme, or the server does not start |
| Container Framework (urm), Full Loot (urm) | Compatible | Need `allowOnContainerForUnloadedCells`; the default storage cell has an English name, change it for another language |
| Data Manager (urm) | Compatible | — |
| LoginState (johnnyhostile) | Compatible | — |
| Player Lobby (urm) | Compatible | The default lobby cell has an English name, change it for another language |
| Player Packet Helper (Boyos999) | Compatible | — |
| RandomSpawn (johnnyhostile) | Compatible | — |
| Shutdown Server (urm) | Compatible | — |
| Starter Equipment Script (Boyos999) | Compatible | — |
| TES3MP-MBSP (Illya Moskvin) | Compatible | — |
| trueDisableAssassins (Learwolf) | Compatible | — |
| Visual Harvesting (urm) | Compatible | — |
| YAM (johnnyhostile) | Compatible | — |
| Better Vanilla Leveling (urm) | Partial | Fault of the script: the new base health arrives one step late |
| Mail System (Learwolf) | Partial (our side) | Finds players by account name, not by character name |
| StarterKit (TeamFOSS) | Partial | Fault of the script: 2 of its 7 spells have wrong ids |
| Weather Controller (urm) | Partial (our side) | The weather can differ between players after its first change, as in TES3MP 0.8.1 |
| NCGD-TES3MP (johnnyhostile) | Incompatible (our side) | Expects the skill names of TES3MP 0.8.1; fails at the first skill gain |
| Double Trouble (urm) | Incompatible | Written for TES3MP 0.7 |
| Original Start (urm) | Incompatible | Uses TES3MP 0.7 settings |

**Not tried, expected not to work** (from reading their code):

- LevelingFramework and Atkana's scripts for 0.7: same skill names as NCGD-TES3MP.
- UniqueItems, IrcBridge, GeoLocation: they need Lua libraries our server does not include.
- Dawn of Resdayn, tes3mp_scriptloader: they replace the server's own scripts, sign-in included.

**Not tried to the end**: Custom Alchemy (urm) needs GuiFramework, which was not installed. Any script not named here has not
been tried.

## Our server mods

Made for CoopMW servers, by us. Only the host installs them, as server scripts.

| Mod | What it does | Players install |
|---|---|---|
| [CoopMW Regrowth](https://github.com/EliasVilld/CoopMW-Regrowth) | Harvested plants grow back after a few in-game days, as containers flagged "Respawns" do in single-player | A small client part, needed by at least one player |
| [CoopMW Record Overrider](https://github.com/EliasVilld/CoopMW-RecordOverrider) | Changes a few fields of existing records for everyone, from packs: lighter ingredients, lighter arrows and bolts, or your own | Nothing |

## Still to complete on our side

| Gap | Mods affected |
|---|---|
| Records created by Lua (`world.createRecord`) are neither shared nor kept | Corporeal Carryable Containers, Sun's Dusk (cooking), Mercy (minor) |
| Actor scripts run on copies of an actor and act there | Mercy |
| Lua animations and voice lines are not relayed | Mercy |
| Items moved by Lua out of an NPC's inventory can remain on the copy | Mercy |
| Global Lua mod state: a new host may not know what the previous one did | Go Home! |
| Global Lua mod state: up to a minute old for a player who returns right after the host left | any mod with a global script |
| A Lua teleport that re-enables an object does not share the enabled state | Go Home! (reset) |
| `onNewGame` of global scripts runs at each connection | none of the mods above (risk for mods that give items there) |
| Skill names of TES3MP 0.8.1 are not accepted from server scripts | NCGD-TES3MP |

**Expected from reading the code**, with no mod tried yet:

| Gap | Kind of mod |
|---|---|
| Most script variables of quest mods are neither shared nor kept; the journal is | Quest mods, new lands |
| More than 1000 content files: the connection closes without an explanation | Very large mod lists |
| Magic effects added by Lua are not sent to the other players | Spell packs made with Lua |
| A hit on an NPC run by another player's client does not reach the attacker's Lua scripts | Lua combat mods |
| Scenery moved by Lua sends a constant flow of updates | Animated lanterns and similar |
| The saved state of all global scripts together is limited to about 144 KB; past that, none is saved | Very large mod lists |

Multiplayer rules (not gaps): one shared clock and no pause. They explain Dynamic Timescale, Pause Control, Signpost Fast
Travel's travel time and NCGDMW's decay while away.
