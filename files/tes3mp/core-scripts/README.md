# CoreScripts

These are the scripts used to implement most of the essential server logic in TES3MP, including gameplay adjustments for multiplayer as well as state saving and loading.

* Based on the TES3MP 0.8.1 CoreScripts, for the MWNet coop server (TES3MP 0.9, protocol 13 and later).
* Additions: the `OnCoopChannel` event (coop channel, packet `ID_COOP_CHANNEL`) in `serverCore.lua`, and a fix for container
  items whose saved charge differs from the client's (`cell/base.lua`).
* The coop server scripts are in `../coop-server-scripts`: copy them into `scripts/custom/` and `require` each one from
  `customScripts.lua` (see the header of each script).
* The C modules (`cjson`, `io2`, `luasql`) are not included: put the builds matching the server's LuaJIT in `lib/`.
