-- Rules per category of action: what a mod may change on the character or in the world. Categories:
--   acquired      : a spell, ability or power added to or removed from the record (custom/coopspells.lua)
--   innateRemoval : a race or birthsign ability removed (custom/coopspells.lua)
--   stats         : attributes and skills (health, magicka and fatigue are never ruled: survival mods)
--   level         : level and level progress
--   birthsign     : the birthsign (a sign changed by a Lua mod is not sent yet: no effect for now)
--   world         : objects placed, spawned, deleted, enabled or disabled, locked or scaled, container contents,
--                   mwscript local and global variables changed by a Lua mod (a move within a cell is not ruled)
-- Values: "allowed" (any change, default), "requiredMods" (only the required mods, custom/coopmods.lua), "refused"
-- (only the game itself). Changes made by the game (level up, merchants, trainers, mwscript, console, OpenMW's own
-- Lua scripts) are always allowed. Rules: CoopSettings.actionRules (custom/coopsettings.lua, loaded before), or the
-- admin command /cooprule [<category> <value>].
--
-- The client tells the source of each change: the game, Lua code whose mod is not identified (the Lua console), a
-- required mod or another mod (the content file of the running script). The rules are sent to the clients
-- (config.gameSettings "coop rule <category>"): a client does not apply a change refused for an identified mod and
-- tells its player once per mod and category. Here, a Lua change whose mod is not identified is allowed under
-- "requiredMods" (logged), refused under "refused". A refused change is not saved nor relayed; the player's record
-- is sent back to the client, which is corrected; the player is warned once per category and stays connected.

CoopRules = CoopRules or {}

local CATEGORIES = { "acquired", "innateRemoval", "stats", "level", "birthsign", "world" }
local VALUES = { allowed = true, requiredMods = true, refused = true }
local SOURCES = { [0] = "game", [1] = "lua", [2] = "requiredMod", [3] = "otherMod" }
local rules = {}
for _, category in ipairs(CATEGORIES) do rules[category] = "allowed" end
local warned = {} -- [pid][category] = true

CoopRules.rules = rules
CoopRules.values = VALUES

-- Source of the player packet being handled ("game", "lua", "requiredMod", "otherMod")
function CoopRules.playerSource(pid)
    return SOURCES[tes3mp.GetPlayerChangeSource(pid)] or "game"
end

-- Source of the object list being handled: a Lua write is sent with the client script "OpenMW Lua", followed by
-- " (game)", " (required: <file>)" or " (other: <file>)" when the client knows the script that made it
local OBJECT_SOURCES = { game = "game", required = "requiredMod", other = "otherMod" }
function CoopRules.objectSource()
    if tes3mp.GetObjectListOrigin() ~= enumerations.packetOrigin.CLIENT_SCRIPT_GLOBAL then return "game" end
    local script = tes3mp.GetObjectListClientScript()
    if script == "OpenMW Lua" then return "lua" end
    local kind = string.match(script, "^OpenMW Lua %((%a+)")
    return kind ~= nil and OBJECT_SOURCES[kind] or "game"
end

-- True when the rule of this category refuses a change from this source
function CoopRules.isRefused(category, source)
    local rule = rules[category] or "allowed"
    if source == "game" then return false end
    return rule == "refused" or (rule == "requiredMods" and source == "otherMod")
end

-- Warns the player once per category and connection that a change was refused
function CoopRules.warn(pid, category)
    warned[pid] = warned[pid] or {}
    if warned[pid][category] then return end
    warned[pid][category] = true
    tes3mp.SendMessage(pid, color.DarkOrange .. "This server refuses changes of this kind (" .. category ..
        ") made by mods it does not require. Your character was set back.\n", false)
end

-- True when the change is refused; logs it (game changes are not logged), warns the player once per category
function CoopRules.refuses(pid, category, source, what)
    local rule = rules[category] or "allowed"
    local refused = CoopRules.isRefused(category, source)
    if source ~= "game" then
        tes3mp.LogMessage(enumerations.log.INFO, "[CoopRules] " .. logicHandler.GetChatName(pid) .. " " .. what ..
            " category=" .. category .. " source=" .. source .. " rule=" .. rule ..
            (refused and " -> refused" or " -> saved"))
    end
    if refused then CoopRules.warn(pid, category) end
    return refused
end

local function describe()
    local shown = {}
    for _, category in ipairs(CATEGORIES) do table.insert(shown, category .. "=" .. rules[category]) end
    return table.concat(shown, " ")
end

-- The rules sent to the clients with the other game settings (config.gameSettings, sent at login)
local function shareRules()
    for _, category in ipairs(CATEGORIES) do
        local name = "coop rule " .. category
        local found = false
        for _, setting in ipairs(config.gameSettings) do
            if setting.name == name then
                setting.value = rules[category]
                found = true
            end
        end
        if not found then table.insert(config.gameSettings, { name = name, value = rules[category] }) end
    end
end

-- Sets a rule; false when the category or the value is unknown
function CoopRules.set(category, value)
    if rules[category] == nil or not VALUES[value] then return false end
    rules[category] = value
    shareRules()
    return true
end

shareRules()

local started = false -- the rules of CoopSettings are applied

if serverSettings ~= nil then
    for _, category in ipairs(CATEGORIES) do
        serverSettings.Register({ key = "rule." .. category, group = "rules", type = "enum",
            values = { "allowed", "requiredMods", "refused" }, live = true,
            help = "Changes of this kind made by mods: " .. category,
            get = function()
                if started then return rules[category] end
                return CoopSettings ~= nil and CoopSettings.actionRules ~= nil and CoopSettings.actionRules[category] or
                    rules[category]
            end,
            set = function(value)
                CoopSettings = CoopSettings or {}
                CoopSettings.actionRules = CoopSettings.actionRules or {}
                CoopSettings.actionRules[category] = value
                if started then CoopRules.set(category, value) end
            end,
            apply = serverSettings.SendToPlayers })
    end
end

customEventHooks.registerHandler("OnServerPostInit", function(eventStatus)
    started = true
    local configured = CoopSettings ~= nil and CoopSettings.actionRules or nil
    for category, value in pairs(configured or {}) do CoopRules.set(category, value) end
    tes3mp.LogMessage(enumerations.log.INFO, "[CoopRules] rules: " .. describe())
end)

customEventHooks.registerHandler("OnPlayerDisconnect", function(eventStatus, pid)
    warned[pid] = nil
end)

-- Attributes, skills, level: refused -> the record is sent back
local function playerValidator(category, what, reload)
    return function(eventStatus, pid, playerPacket)
        local player = Players[pid]
        if player == nil or not player:IsLoggedIn() then return end
        if CoopRules.refuses(pid, category, CoopRules.playerSource(pid), what) then
            reload(player)
            return customEventHooks.makeEventStatus(false, nil)
        end
    end
end

customEventHooks.registerValidator("OnPlayerAttribute", playerValidator("stats", "attributes",
    function(player) player:LoadAttributes() end))
customEventHooks.registerValidator("OnPlayerSkill", playerValidator("stats", "skills",
    function(player) player:LoadSkills() end))
customEventHooks.registerValidator("OnPlayerLevel", playerValidator("level", "level",
    function(player) player:LoadLevel() end))

-- World: refused -> not saved nor relayed (an object placed by the mod disappears on its client, its echo never
-- comes; a deletion or a state stays on the author's client until the cell is loaded again)
local function objectValidator(what)
    return function(eventStatus, pid)
        if Players[pid] == nil then return end
        if CoopRules.refuses(pid, "world", CoopRules.objectSource(), what) then
            return customEventHooks.makeEventStatus(false, nil)
        end
    end
end

for _, event in ipairs({ "OnObjectPlace", "OnObjectSpawn", "OnObjectDelete", "OnObjectState", "OnObjectLock",
    "OnObjectScale", "OnContainer", "OnClientScriptLocal" }) do
    customEventHooks.registerValidator(event, objectValidator(string.sub(event, 3)))
end

customEventHooks.registerValidator("OnClientScriptGlobal", function(eventStatus, pid)
    if Players[pid] == nil then return end
    local source = SOURCES[tes3mp.GetWorldstateChangeSource()] or "game"
    if CoopRules.refuses(pid, "world", source, "ClientScriptGlobal") then
        return customEventHooks.makeEventStatus(false, nil)
    end
end)

customCommandHooks.registerCommand("cooprule", function(pid, cmd)
    if not Players[pid]:IsAdmin() then
        tes3mp.SendMessage(pid, color.Red .. "Admin only.\n", false)
        return
    end
    if cmd[2] ~= nil then
        if not CoopRules.set(cmd[2], cmd[3]) then
            tes3mp.SendMessage(pid, "/cooprule [<category> <allowed|requiredMods|refused>]\n", false)
            return
        end
        tes3mp.LogMessage(enumerations.log.INFO, "[CoopRules] rule " .. cmd[2] .. "=" .. cmd[3] .. " set by " ..
            logicHandler.GetChatName(pid))
        -- the players already connected get the new rules
        for otherPid, player in pairs(Players) do
            if player:IsLoggedIn() then player:LoadSettings() end
        end
    end
    tes3mp.SendMessage(pid, "Action rules: " .. describe() .. "\n", false)
end)
