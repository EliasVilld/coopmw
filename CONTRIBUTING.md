# Contributing to CoopMW

Thanks for wanting to help!

* **Found a bug?** [Open an issue](https://github.com/EliasVilld/coopmw/issues). The form tells you what to add.
* **Want to fix something?** Send a pull request. For anything big (the network protocol, a game rule), open an issue
  first, so that we can talk about it before you spend your evening on it.
* **Speak one of our languages?** The menus are in [files/data/l10n/TES3MP](files/data/l10n/TES3MP). Corrections are very
  welcome.

A few habits:

* One pull request, one change.
* The multiplayer code goes in `apps/openmw/mwmp/` (client) and `apps/openmw-mp/` (server). In OpenMW's own files, keep to
  a one-line hook, marked `tes3mp addition` or `tes3mp change`: it makes following OpenMW much easier.
* A game rule should work online as it does in single-player OpenMW. If it can't, say why.
* Code and comments in English. The style is OpenMW's, see `.clang-format`.

A bug that also happens in single-player OpenMW is better reported to [OpenMW](https://gitlab.com/OpenMW/openmw).
