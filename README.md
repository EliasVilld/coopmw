CoopMW
======

![CoopMW: Morrowind co-op](docs/coopmw-banner.png)

Play Morrowind with your friends, on a current OpenMW.

**CoopMW is based on [TES3MP](https://github.com/TES3MP/TES3MP) and [OpenMW](https://gitlab.com/OpenMW/openmw).** TES3MP
is the multiplayer fork of OpenMW; its last release, 0.8.1, is still built on OpenMW 0.47, which is getting old. This repo
started from Gabriel Max's port of TES3MP to OpenMW 0.52, now [MWNet](https://github.com/dev-zetta/MWNet), and goes its own
way from there: client, server and network protocol, all updated together.

You need your own copy of Morrowind to play.

> **Status: beta.** It is playable, and it has bugs. Builds for Windows and Linux are on the
> [Releases](https://github.com/EliasVilld/coopmw/releases) page.

What works today
----------------

* **Co-op.** Movement, combat, spells, animations, deaths, containers, doors, locks, the weather and the time of day are
  shared between players. There are still bugs, see [What doesn't work yet](#what-doesnt-work-yet).
* **One story for the group.** By default, the journal, dialogue topics, faction ranks and reputation are common to
  everyone, including players who are away or join later. Each player keeps their own inventory, skills, bounty and
  relations with NPCs. The host can choose what is shared.
* **A current engine.** CoopMW runs on OpenMW 0.52, with its rendering, Lua scripting and bug fixes.
* **OpenMW Lua mods in multiplayer.** Many of those we tried work online as they are: most of what they change in the world
  is sent to the other players, and their saved state survives a reconnection. Many TES3MP server scripts still work too. See
  [MOD_COMPATIBILITY.md](MOD_COMPATIBILITY.md).
* **Made for friends.** The server does little against cheating: play with people you trust.
* **Resting together.** The clock is shared: time passes when every player rests or waits, for the shortest time chosen.
  The host can turn this off with `restTogether`; resting then heals you without moving the clock.
* **A friendlier way in.** Server browser with favourites, details and a direct connect tab, your characters listed per
  server, a remembered password if you want one, and menus in eight [languages](#languages).
* **Your mods fitted to the server.** If they differ from the server's, the game shows what differs. With **Adjust**, it starts
  again with the server's list, for that server only. You install the missing ones yourself.

What doesn't work yet
---------------------

* **Some quests can get stuck**, and an admin has to step in. We are working on it.
* **One language per server.** Your Morrowind has to be in the same language as the server's; you are told if it isn't.
  See [Languages](#languages).
* **Single-player.** Starting a new single-player game with this client crashes. Use OpenMW for that.

Where it's going
----------------

Not there yet:

* **Server packages** for hosts, so that hosting no longer needs a build of your own.
* **A tool for hosts**, to set up a server without editing its files. Running it already goes through `tes3mp-host-cli`.
* **Single-player with the same client.**
* **Players in different languages** on the same server.
* **Following OpenMW**, with fewer and smaller changes in its code.

How it works, in short
----------------------

* **The clients play, the server shares and remembers.** Like in TES3MP 0.8.1, one player's client runs the NPCs and world
  scripts of each cell, and each player's client runs their own character. The server passes it all on, saves the world
  and runs its scripts, which can refuse some actions.
* **As little as possible inside OpenMW.** The multiplayer code lives in `apps/openmw/mwmp/` (client) and
  `apps/openmw-mp/` (server). A lot of it was moved out of OpenMW's own files; what remains there is marked
  `tes3mp addition` or `tes3mp change`. New changes are one-line hooks where possible, but larger blocks inherited from
  TES3MP are still there.
* **Single-player OpenMW is the reference.** We want a game rule to behave online as it does in single-player OpenMW 0.52,
  except where several players make that impossible: there is one shared clock and no pause.
* **Server scripts.** The Lua API of the TES3MP 0.8.1 server (CoreScripts) is kept and extended, so existing server
  scripts are still the starting point. The coop extras are in `files/tes3mp/coop-server-scripts/`.
* **Our own protocol.** We don't aim for compatibility with 0.8.1 servers or clients anymore. Client and server from this
  repo talk to each other, and both refuse a mismatched version with a clear message.
* **Tested by bots.** Changes are checked by scripted clients that play scenarios together on a local server.

Getting started
---------------

Player builds are on the [Releases](https://github.com/EliasVilld/coopmw/releases) page: a setup for Windows, an
AppImage for Linux. CoopMW installs next to your OpenMW without touching it, and keeps its settings in a folder of its own
(`My Games/TES3MP-0.52`, its name since the first test builds), never in OpenMW's.

* Want to play? See [PLAYING.md](PLAYING.md).
* Want to host a server? See [HOSTING.md](HOSTING.md).
* Want to build it yourself? See [BUILD_INSTRUCTIONS.md](BUILD_INSTRUCTIONS.md).

Updating: everyone needs the same release, so the host and the players update together. Your characters live on the server:
you don't lose them.

Playing with mods
-----------------

* Content files (`.esm`, `.esp`, `.omwaddon`) have to be the same, in the same order, on the server and on every client.
  The server checks this when you connect, and the game shows what differs. Once the server's mods are installed, **Adjust**
  puts them in the right order for that server, without changing your own list.
* Lua-only mods (`.omwscripts`) can run on a single client, unless the server refuses it. Mods that change the game itself
  are best installed by everyone.
* Textures, models and sounds are up to you: they aren't checked.
* Nothing is downloaded for you: each player installs the mods.
* Everyone (server and clients) needs the same release of this project.

Tried online so far:

| Mod | Works? |
|---|---|
| Questman, Skyrim Style Quest Notifications, Pursuit, Daisy's Lua Multimark (legacy), Max Yari's Script Services, Morrowind Optimization Patch, Unofficial Morrowind Official Plugins Patched | Yes |
| Tamriel Rebuilt + Tamriel Data | Yes for the land and its towns; quests not tried yet |
| NCGDMW Lua Edition | Yes (skill decay also counts the time you're away) |
| Signpost Fast Travel | Yes (travelling doesn't skip time online) |
| Go Home!, Sun's Dusk, Mercy: Combat AI Overhaul | Mostly |
| Corporeal Carryable Containers | Not yet (objects created at run time aren't shared yet) |
| Dynamic Timescale, Pause Control | No, by design (they do nothing online, nothing breaks) |

TES3MP server scripts are for the host only: most of those we tried work, at least in part.

Details, server scripts and what's left to do: [MOD_COMPATIBILITY.md](MOD_COMPATIBILITY.md).

Our own server mods, for hosts:

* [CoopMW Regrowth](https://github.com/EliasVilld/CoopMW-Regrowth): harvested plants grow back after a few in-game days.
* [CoopMW Record Overrider](https://github.com/EliasVilld/CoopMW-RecordOverrider): changes a few fields of the game's
  records for everyone on the server, such as lighter ingredients or arrows. Players install nothing.

Languages
---------

**Our menus and messages** are in English, French, German, Italian, Polish, Russian, Spanish and Swedish. Pick yours in the
game's options, under Language, then restart the game.

* German, Italian, Polish, Russian, Spanish and Swedish haven't been checked by a native speaker yet. If something reads
  badly, please tell us or fix it in [files/data/l10n/TES3MP](files/data/l10n/TES3MP).
* OpenMW's own settings aren't translated into Italian and Spanish: they stay in English.
* The launcher follows the language of your system: French, Polish, Russian, Swedish or Bulgarian, English otherwise.
* Messages written by the server's scripts, in the chat for instance, are mostly in English.

**Morrowind itself** stays in the language of your copy: changing the menus doesn't change it. Everyone on a server needs
Morrowind in the same language as the server's. We test with the French version; we haven't tried them all.

Controls
--------

* `Y`: open the chat and start typing.
* `F2`: cycle or hide the chat window.

You can change them in the game's options, in the Multiplayer tab. In game, a chat key wins over an OpenMW
action bound to the same key, so rebind one of them if you need both.

Found a bug?
------------

[Open an issue](https://github.com/EliasVilld/coopmw/issues) with:

* what you were doing, and what happened;
* `openmw.log`, in `My Games/TES3MP-0.52` (on Linux, usually `~/.config/tes3mp-0.52`). The logs of your previous games
  are kept in its `logs` folder, and they are detailed by default during the beta;
* after a crash or a freeze, `coopmw-crash.dmp` or `coopmw-freeze.dmp` from your user folder on Windows, or
  `coopmw-crash.log` from the temporary folder on Linux. They can hold personal data: send them privately if that worries
  you;
* the version, your OS, and the server scripts you use;
* your content files, in order;
* whether it also happens on a local server, and in single-player OpenMW 0.52.

Pull requests are welcome, see [CONTRIBUTING.md](CONTRIBUTING.md).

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
