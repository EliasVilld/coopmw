TES3MP on OpenMW 0.52
=====================

Play Morrowind together. This project takes up [TES3MP](https://github.com/TES3MP/TES3MP), the multiplayer fork of
[OpenMW](https://gitlab.com/OpenMW/openmw) whose last release (0.8.1) is built on OpenMW 0.47, and brings it to the
current OpenMW engine. You need to own Morrowind to play it.

* OpenMW base version: 0.52
* License: GPLv3 with additional allowed terms (see [LICENSE](LICENSE))
* Upstream engine: [OpenMW on GitLab](https://gitlab.com/OpenMW/openmw)

Goals
-----

* **Cooperative multiplayer that works in detail**: what a player does in the world is seen the same way by every player.
* **Follow OpenMW**: keep up with new OpenMW releases.
* **Support OpenMW mods** that can work in multiplayer, without modifying them (see [Mod compatibility](#mod-compatibility)).
* **Install next to OpenMW, or on top of a matching OpenMW setup**, and keep playing existing single-player games and mods
  with the same client: single-player and multiplayer from one menu.

Status
------

Work in progress, before a first beta. Client, server and network protocol are developed together in this repository:
compatibility with TES3MP 0.8.1 servers and clients is **not** a goal. The server Lua API of TES3MP 0.8.1 (CoreScripts) is
kept and extended, so existing server scripts remain the starting point.

Synchronized today, with the server as the authority:

* players: movement, combat, spells, animations, equipment, stats, death and respawn;
* NPCs and creatures: position, AI, combat, equipment, stats, death;
* cells, weather, time, containers, doors, traps, object state, map exploration;
* dialogue, journal, topics, factions, reputation, bounties, kill counts;
* OpenMW Lua mods: world and player writes made by mod scripts, and the saved state of each mod.

Approach
--------

* **The server decides.** As in TES3MP 0.8.1, a client sends a request, the server validates it and sends the result back
  to every player. For each cell, one client has authority over the actors and world logic there and shares the result.
* **OpenMW stays OpenMW.** OpenMW is developed by another team. Our changes to its code are one-line hooks, each marked
  `tes3mp addition` or `tes3mp change`, and the multiplayer logic lives in `apps/openmw/mwmp/`. This keeps upstream updates
  easy to bring in (merge or cherry-pick), and keeps our changes easy to read for the OpenMW team. Fixes to bugs that also
  exist in single-player are allowed and marked the same way.
* **Lua mods without patches.** Writes made by OpenMW Lua scripts (objects, actors, player progression) are turned into
  network packets; logic that every client runs is shared by the cell authority; mods can talk to the server through a
  generic channel. Rules that only make sense for one player (advancing or pausing time, saving or loading the game) are
  refused online with a warning.
* **Lua writes are applied first, then confirmed.** A write made by a Lua script on the client that shares it (the
  player's own actions, or the cell authority for logic every client runs) is applied at once on that client, then sent
  to the server, which relays it to the other players. If a server script refuses it, the writing client is not rolled
  back: it keeps its change until the cell is reloaded, while the other players never see it. Objects placed again by
  Lua are the exception: a new object (placed or spawned), or a known object moved to another cell or whose stack is
  reduced, waits for the server's echo and is removed if none comes within five seconds (an object from a content file,
  or one in a cell this client does not run, is removed at once and comes back with the echo). On the other clients,
  enabling, scaling, moving and locking wait for the server's echo; removals and container changes made by the same
  logic are applied locally and not sent.
* **Single-player behaviour is the reference.** A game rule in multiplayer behaves as in single-player OpenMW 0.52, except
  where several players make it impossible (one shared clock, no pause).
* **Tested with automated clients.** Changes are checked by scenarios played by scripted clients on a local server.

Setup
-----

Player installation instructions will be published with the first beta. Planned:

* install next to an existing OpenMW, or on top of an OpenMW setup of the same base version;
* own folder for settings and saves (`My Games/TES3MP`), never writing into OpenMW's folders;
* read OpenMW's content list and saves, to play them in single-player.

Building from source: see [BUILD_INSTRUCTIONS.md](BUILD_INSTRUCTIONS.md).

Playing with mods
-----------------

* Content files (`.esm`, `.esp`, `.omwaddon`) must be identical and in the same order on the server and on every client;
  the server checks them at connection.
* Lua-only mods (`.omwscripts`) may run on a single client if the server allows client-only mods.
* All clients and the server must use the same release of this project.

Mod compatibility
-----------------

Measured with popular OpenMW mods. No mod is modified; issues are either gaps on our side or multiplayer rules. Details,
causes and what remains to be done: [MOD_COMPATIBILITY.md](MOD_COMPATIBILITY.md).

| Mod | State |
|---|---|
| Questman, Skyrim Style Quest Notifications, Pursuit, Daisy's Lua Multimark (legacy), Max Yari's Script Services, Morrowind Optimization Patch, Tamriel Rebuilt + Tamriel Data, Unofficial Morrowind Official Plugins Patched | Compatible |
| NCGDMW Lua Edition | Compatible (skill decay also counts time away) |
| Signpost Fast Travel | Compatible (travel does not advance time) |
| Go Home!, Sun's Dusk, Mercy: Combat AI Overhaul | Partial |
| Corporeal Carryable Containers | Incompatible (records created at run time are not shared yet) |
| Dynamic Timescale, Pause Control | Incompatible by design (no effect online, nothing breaks) |

Default multiplayer controls
----------------------------

* `Y`: focus chat and begin writing a message.
* `F2`: cycle or hide the chat window.

These keys are configured in the `[Chat]` section of `tes3mp-client-default.cfg`. During gameplay, a configured chat
shortcut takes priority over an OpenMW action bound to the same key; rebind the OpenMW action if both are needed.

Contributing
------------

Bug reports should give the version, operating system, server scripts, content list and order, whether the problem happens
on a local server, and whether it also happens in single-player OpenMW 0.52.

Keep changes focused. Changes to OpenMW code should stay one-line hooks marked as above, with the logic in
`apps/openmw/mwmp/`. Discuss large multiplayer or protocol changes before implementing them.

Credits and licenses
--------------------

* **OpenMW**: the engine, by the OpenMW team and contributors ([AUTHORS.md](AUTHORS.md)).
* **TES3MP**: founded and developed by David Cernat and Stanislav Zhukov on top of OpenMW
  ([tes3mp-credits.md](tes3mp-credits.md)).
* **TES3MP 1.0.0 port to OpenMW 0.52** by Gabriel Max ([dev-zetta](https://github.com/dev-zetta)), the starting point of
  this repository.
* **This project**: maintained by [Elias Villd](https://github.com/EliasVilld).

This program is free software under the GNU General Public License version 3, with additional allowed terms inherited from
OpenMW; see [LICENSE](LICENSE).

**The Elder Scrolls III: Morrowind** and its trademarks belong to Bethesda Softworks / ZeniMax Media. No game file is
included; you need your own copy of Morrowind. This project is not affiliated with or endorsed by Bethesda, ZeniMax, the
OpenMW team or the original TES3MP team.

**Mods** named in this repository belong to their authors. None is included, redistributed or modified here; get them from
their own pages.

Font licenses:

* DejaVuLGCSansMono.ttf: custom; see [DejaVuFontLicense.txt](files/data/fonts/DejaVuFontLicense.txt).
* DemonicLetters.ttf: SIL Open Font License; see [DemonicLettersFontLicense.txt](files/data/fonts/DemonicLettersFontLicense.txt).
* MysticCards.ttf: SIL Open Font License; see [MysticCardsFontLicense.txt](files/data/fonts/MysticCardsFontLicense.txt).
