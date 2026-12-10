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

-- They can also be changed by the tools of the host (serverSettings.lua), like those of the other coop scripts
if serverSettings ~= nil then
    local function register(key, name, help)
        local entry = nil
        for _, setting in ipairs(config.gameSettings) do
            if setting.name == name then entry = setting end
        end
        serverSettings.Register({ key = key, group = "coop", type = "bool", live = true, help = help,
            get = function() return entry.value end,
            set = function(value) entry.value = value end,
            apply = serverSettings.SendToPlayers })
    end

    register("allowClientOnlyMods", "allow client-only mods", "Lua mods that only some players have are accepted")
    register("allowPvp", "allow pvp", "The players can hurt each other")
    register("allowPvpInTeam", "allow pvp in team", "Allied players can hurt each other")
end

-- Server-only settings, read by the other coop server scripts (never sent to the clients).
CoopSettings = CoopSettings or {}

-- NPC disposition (npcDisposition.lua): "player" = each player has their own relation with an NPC
-- (default, as without the script); "shared" = one value per NPC for the whole group (persuasion, bribes, crimes and
-- scripts of one player change it for all).
CoopSettings.npcDisposition = "player"

-- Rented inn rooms (custom/innrent.lua): "player" = a room rented by one player is theirs alone (default, as in
-- TES3MP 0.8.1: rent_* globals are personal); "shared" = a room rented by one player is rented for the whole group
-- (rent_* globals become worldwide: every player may sleep in the bed until the rent ends).
CoopSettings.innRent = "player"

-- Constant effects of equipped items with a range of magnitudes (player/base.lua, LoadSpellsActive): true = the
-- magnitudes rolled when an item was equipped are kept when the player reconnects (default, as a saved game keeps them
-- in single player); false = they are rolled again at every connection. Equipping an item again always rolls them.
CoopSettings.keepConstantEffectRolls = true

-- Rules per category of action (custom/cooprules.lua): what a mod may change. Categories: "acquired" (a spell,
-- ability or power added or removed), "innateRemoval" (a race or birthsign ability removed), "stats" (attributes
-- and skills; health, magicka and fatigue are never ruled), "level", "birthsign" (no effect yet: a sign changed
-- by a Lua mod is not sent), "world" (objects, containers, mwscript variables changed by a Lua mod). Values:
-- "allowed" (default: any change), "requiredMods" (only the mods of CoopSettings.requiredMods), "refused" (only the
-- game itself). The game (level up, merchants, mwscript, OpenMW's own Lua scripts) is always allowed; code typed at
-- the Lua console is allowed under "requiredMods". The rules are sent to the clients, which do not apply a change
-- refused for an identified mod. Admin command: /cooprule [<category> <value>].
CoopSettings.actionRules = { acquired = "allowed", innateRemoval = "allowed", stats = "allowed", level = "allowed",
    birthsign = "allowed", world = "allowed" }

-- Lua mod state (custom/coopluastate.lua): PLAYER scripts whose onSave state is game progression, kept by
-- the server per account instead of on the player's machine (script paths, e.g. "scripts/ncgdmw/player.lua").
-- Every other PLAYER script keeps its state on the player's machine; GLOBAL scripts are always kept here.
CoopSettings.luaStateServerScripts = {}
-- How often the clients capture the Lua mod state (onSave), in minutes (decimals allowed, 0.5 = 30 s). What changed
-- since the last capture is lost if the game closes abruptly. Admin command: /luastateperiod [minutes].
CoopSettings.luaStateSavePeriod = 1

-- Required mods (custom/coopmods.lua): every player must load the content files of these mods (the content= names of
-- openmw.cfg, case ignored), checked before the sign-in; a player who lacks one is refused and shown the mods with
-- their links. hashes: optional accepted CRC32 per file (an .omwscripts: the file and the scripts it declares, as the
-- server log prints them, "Lua file crc"); without, any version is accepted. Data files (.esm, .esp) stay checked as
-- well by data/requiredDataFiles.json. Admin command: /requiredmod (next connections only). Example:
--   { name = "Tamriel Data", link = "https://www.nexusmods.com/morrowind/mods/44537",
--     files = { "Tamriel_Data.esm", "Tamriel_Data.omwscripts" }, hashes = { ["Tamriel_Data.omwscripts"] = { 0x1A2B3C4D } } }
CoopSettings.requiredMods = {}

-- Language of the Morrowind this server expects (the checksums of data/requiredDataFiles.json), told to a player refused
-- because theirs is in another language and shown in the server browser: "en", "fr", "de", "es", "it", "pl" or "ru".
-- "" (default): told by these checksums when they are the official English or French files, else unknown.
CoopSettings.gameLanguage = ""

if serverSettings ~= nil then serverSettings.Reapply() end

customEventHooks.registerHandler("OnServerPostInit", function(eventStatus)
    if type(CoopSettings.gameLanguage) == "string" and CoopSettings.gameLanguage ~= "" then
        tes3mp.SetRuleString("gameLanguage", CoopSettings.gameLanguage)
    end
end)
