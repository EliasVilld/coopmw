CoopMW
======

![CoopMW: Morrowind co-op](docs/coopmw-banner.png)

Play Morrowind with your friends, on a current OpenMW.

**CoopMW is based on [TES3MP](https://github.com/TES3MP/TES3MP) and [OpenMW](https://gitlab.com/OpenMW/openmw).** TES3MP
is the multiplayer fork of OpenMW; its last release, 0.8.1, is still built on OpenMW 0.47, which is getting old. This repo
started from Gabriel Max's port of TES3MP to OpenMW 0.52, now [MWNet](https://github.com/dev-zetta/MWNet), and goes its own
way from there: client, server and network protocol, all updated together.

You need your own copy of Morrowind to play.

> **Status: work in progress.** No beta yet. It runs, people can play together, but expect rough edges and things
> that change between builds.

What you get
------------

* **Co-op that holds up in the details.** What one player does in the world should look the same for everyone:
  movement, combat, spells, animations, deaths, containers, doors, locks, the journal, factions, bounties, the weather
  and the time of day.
* **A current engine.** Everything OpenMW 0.52 brings (rendering, Lua scripting, bug fixes) is there, and we plan to
  keep following OpenMW releases.
* **OpenMW Lua mods in multiplayer.** Most Lua mods work online as they are: what they change in the world is sent to
  the other players, and their saved state is kept by the server. See [MOD_COMPATIBILITY.md](MOD_COMPATIBILITY.md).
* **Single-player still works.** Same client, same menu: start a normal game with your usual mods, or join a server.
* **A friendlier way in.** Server browser with favourites, details and a direct connect tab, your characters listed per
  server, a remembered password if you want one, and menus in English and French.

How it works, in short
----------------------

* **The server has the last word.** Like in TES3MP 0.8.1, a client asks, the server checks and tells everyone. For each
  cell, one player's client runs the NPCs and world scripts and shares the result with the others.
* **OpenMW stays OpenMW.** The changes inside OpenMW's own code are one-line hooks, each marked
  `tes3mp addition` or `tes3mp change`. The multiplayer code lives in `apps/openmw/mwmp/` (client) and
  `apps/openmw-mp/` (server). That keeps OpenMW updates easy to bring in.
* **Single-player is the reference.** A game rule online should behave like in single-player OpenMW 0.52, except where
  several players make that impossible: there is one shared clock and no pause.
* **Server scripts.** The Lua API of the TES3MP 0.8.1 server (CoreScripts) is kept and extended, so existing server
  scripts are still the starting point. Our own server scripts are in `files/tes3mp/coop-server-scripts/`.
* **Our own protocol.** We don't aim for compatibility with 0.8.1 servers or clients anymore. Client and server from this
  repo talk to each other, and both refuse a mismatched version with a clear message.
* **Tested by bots.** Changes are checked by scripted clients that play scenarios together on a local server.

Getting started
---------------

Player builds and install instructions will come with the first beta. The plan:

* install next to your OpenMW, or on top of an OpenMW setup of the same version;
* settings and saves in their own folder (`My Games/TES3MP-0.52`, its name since the first test builds), never in OpenMW's;
* reuse your OpenMW content list and saves for single-player.

Want to build it yourself? See [BUILD_INSTRUCTIONS.md](BUILD_INSTRUCTIONS.md).

Playing with mods
-----------------

* Content files (`.esm`, `.esp`, `.omwaddon`) have to be the same, in the same order, on the server and on every client.
  The server checks this when you connect and tells you what's missing.
* Lua-only mods (`.omwscripts`) can run on a single client if the server allows it.
* Everyone (server and clients) needs the same release of this project.

Tested so far:

| Mod | Works? |
|---|---|
| Questman, Skyrim Style Quest Notifications, Pursuit, Daisy's Lua Multimark (legacy), Max Yari's Script Services, Morrowind Optimization Patch, Tamriel Rebuilt + Tamriel Data, Unofficial Morrowind Official Plugins Patched | Yes |
| NCGDMW Lua Edition | Yes (skill decay also counts the time you're away) |
| Signpost Fast Travel | Yes (travelling doesn't skip time online) |
| Go Home!, Sun's Dusk, Mercy: Combat AI Overhaul | Mostly |
| Corporeal Carryable Containers | Not yet (objects created at run time aren't shared yet) |
| Dynamic Timescale, Pause Control | No, by design (they do nothing online, nothing breaks) |

Details and what's left to do: [MOD_COMPATIBILITY.md](MOD_COMPATIBILITY.md).

Controls
--------

* `Y`: open the chat and start typing.
* `F2`: cycle or hide the chat window.

You can change them in the `[Chat]` section of `tes3mp-client-default.cfg`. In game, a chat key wins over an OpenMW
action bound to the same key, so rebind one of them if you need both.

Found a bug?
------------

Open an issue with:

* the version, your OS, and the server scripts you use;
* your content files, in order;
* whether it also happens on a local server, and in single-player OpenMW 0.52.

Pull requests are welcome. Keep them focused, keep changes in OpenMW's code to marked one-line hooks, and open an issue
first for anything big (protocol, game rules).

Credits
-------

* **OpenMW**, the engine, by the OpenMW team and contributors ([AUTHORS.md](AUTHORS.md)).
* **TES3MP**, created by David Cernat and Stanislav Zhukov on top of OpenMW ([tes3mp-credits.md](tes3mp-credits.md)).
* **The TES3MP port to OpenMW 0.52** by Gabriel Max ([dev-zetta](https://github.com/dev-zetta)), which this repo started
  from; it goes on as MWNet, a separate project.
* **This repo** is maintained by [Elias Villd](https://github.com/EliasVilld).

License
-------

This is free software under the GNU General Public License version 3, with the additional terms inherited from
TES3MP. See [LICENSE](LICENSE).

**The Elder Scrolls III: Morrowind** and its trademarks belong to Bethesda Softworks / ZeniMax Media. No game files are
included here. This is a fan project, not affiliated with or endorsed by Bethesda, ZeniMax, the OpenMW team, the
original TES3MP team or MWNet.

Mods named in this repo belong to their authors. None of them is included, redistributed or modified here; grab them
from their own pages.

Fonts:

* DejaVuLGCSansMono.ttf: custom license, see [DejaVuFontLicense.txt](files/data/fonts/DejaVuFontLicense.txt).
* DemonicLetters.ttf: SIL Open Font License, see [DemonicLettersFontLicense.txt](files/data/fonts/DemonicLettersFontLicense.txt).
* MysticCards.ttf: SIL Open Font License, see [MysticCardsFontLicense.txt](files/data/fonts/MysticCardsFontLicense.txt).
