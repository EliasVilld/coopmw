-- Coop 0.52 settings, sent to every player in config.gameSettings (ID_GAME_SETTINGS, already sent by the 0.8.1
-- server: no binary change). The client reads them and never copies them into the player's OpenMW settings.
-- A server without this script sends nothing: the defaults are given below.

-- Client-only Lua mods (.omwscripts): true = accepted (default); false = the client shows a window with the reason
-- of the refusal and the list of its conflicting mods, then disconnects when the player closes it.
local ALLOW_CLIENT_ONLY_MODS = true

-- Combat between players (attacks, harmful spells): true = allowed (default, as in TES3MP 0.8.1).
local ALLOW_PVP = true

-- Combat between allied players (/invite): true = allowed (default, as in TES3MP 0.8.1); false = an ally cannot hurt
-- an ally (beneficial spells, such as healing, always go through).
local ALLOW_PVP_IN_TEAM = false

table.insert(config.gameSettings, { name = "allow client-only mods", value = ALLOW_CLIENT_ONLY_MODS })
table.insert(config.gameSettings, { name = "allow pvp", value = ALLOW_PVP })
table.insert(config.gameSettings, { name = "allow pvp in team", value = ALLOW_PVP_IN_TEAM })

-- Server-only settings, read by the other coop server scripts (never sent to the clients).
CoopSettings = CoopSettings or {}

-- NPC disposition (custom/npcdisposition.lua, P33): "player" = each player has their own relation with an NPC
-- (default, as without the script); "shared" = one value per NPC for the whole group (persuasion, bribes, crimes and
-- scripts of one player change it for all).
CoopSettings.npcDisposition = "player"

-- Rented inn rooms (custom/innrent.lua, T83-2): "player" = a room rented by one player is theirs alone (default, as in
-- TES3MP 0.8.1: rent_* globals are personal); "shared" = a room rented by one player is rented for the whole group
-- (rent_* globals become worldwide: every player may sleep in the bed until the rent ends).
CoopSettings.innRent = "player"

-- Spellbook rules (custom/coopspells.lua, P136, F5-2), per category of change: "acquired" (a spell, ability or power
-- added to or removed from the record) and "innateRemoval" (a race or birthsign ability removed by a mod). Values:
-- "allowed" (default, logged), "requiredMods" (F5, not written yet: same as "allowed"), "refused" (not saved, the
-- client is corrected). Admin command: /coopspellrule <category> <value>.
CoopSettings.spellbookRules = { acquired = "allowed", innateRemoval = "allowed" }

-- Lua mod state (custom/coopluastate.lua, P113): PLAYER scripts whose onSave state is game progression, kept by
-- the server per account instead of on the player's machine (script paths, e.g. "scripts/ncgdmw/player.lua").
-- Every other PLAYER script keeps its state on the player's machine; GLOBAL scripts are always kept here.
CoopSettings.luaStateServerScripts = {}
-- How often the clients capture the Lua mod state (onSave), in minutes (decimals allowed, 0.5 = 30 s). What changed
-- since the last capture is lost if the game closes abruptly. Admin command: /luastateperiod [minutes].
CoopSettings.luaStateSavePeriod = 1
