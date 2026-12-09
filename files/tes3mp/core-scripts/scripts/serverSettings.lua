-- Settings that the host can change without editing a script (tes3mp-host-cli settings, set and unset). Only what they
-- changed is kept, in data/serverSettings.json, and replaces the value given by config.lua or by a script: without that
-- file, nothing changes. A value that isn't valid is refused, or ignored with a line in the log if it is in the file.
--
-- A script may add its own settings with serverSettings.Register, given a table:
--   key      its name, unique                      group  what it is shown with
--   type     "bool", "int", "number" or "enum"     help   one sentence
--   min, max for a number                          values for an enum, the list of its values
--   live     whether a change applies at once, instead of the next start of the server
--   get      function that returns the value       set    function(value) that changes it, called when it is registered
--                                                         and by each change of a live setting
--   apply    optional function(value), called after a change of a live setting only, e.g. to tell the players
-- A script that is loaded again replaces its settings.

local serverSettings = {}

local fileName = "serverSettings.json"

local specs = {}   -- in the order of registration
local byKey = {}
local overrides = nil -- key -> value, as in the file; those of settings that aren't registered are kept

local function loadOverrides()

    if overrides ~= nil then return end

    local data = nil

    if tes3mp.DoesFilePathExist(config.dataPath .. "/" .. fileName) then
        data = jsonInterface.load(fileName)

        if type(data) ~= "table" then
            tes3mp.LogMessage(enumerations.log.ERROR, fileName .. " cannot be read: the settings it changed have their " ..
                "default values")
            data = nil
        end
    end

    overrides = data or {}
end

local function saveOverrides()
    -- Replaced at once: a server killed meanwhile doesn't lose every setting
    local previous = jsonInterface.replacesFiles
    jsonInterface.replacesFiles = true
    local succeeded, saved = pcall(jsonInterface.save, fileName, overrides)
    jsonInterface.replacesFiles = previous
    return succeeded and saved
end

-- Why this value isn't valid, or nil
local function getRefusal(spec, value)

    if spec.type == "bool" then
        if type(value) ~= "boolean" then return "true or false is expected" end
    elseif spec.type == "enum" then
        if not tableHelper.containsValue(spec.values, value) then
            return "one of these is expected: " .. table.concat(spec.values, ", ")
        end
    else
        -- value ~= value: not a number, which JSON can't hold
        if type(value) ~= "number" or value ~= value or (spec.type == "int" and value ~= math.floor(value)) then
            return spec.type == "int" and "a whole number is expected" or "a number is expected"
        elseif value < spec.min or value > spec.max then
            return "a number from " .. spec.min .. " to " .. spec.max .. " is expected"
        end
    end

    return nil
end

-- The value meant by a text
local function parse(spec, text)
    if spec.type == "bool" then
        if text == "true" then return true elseif text == "false" then return false end
    elseif spec.type == "int" or spec.type == "number" then
        -- Neither hexadecimal nor infinite
        if string.match(text, "^%-?%d+%.?%d*$") then return tonumber(text) end
    end
    return text
end

function serverSettings.Register(spec)

    if type(spec.key) ~= "string" then
        error("A setting has no name")
    elseif type(spec.get) ~= "function" or type(spec.set) ~= "function" then
        error("The setting " .. spec.key .. " can't be read or changed")
    end

    if spec.type == "enum" then
        assert(type(spec.values) == "table", "no values for the setting " .. spec.key)
    elseif spec.type == "int" or spec.type == "number" then
        assert(type(spec.min) == "number" and type(spec.max) == "number", "no limits for the setting " .. spec.key)
    else
        assert(spec.type == "bool", "unknown type for the setting " .. spec.key)
    end

    loadOverrides()

    local previous = byKey[spec.key]

    if previous == nil then
        table.insert(specs, spec)
    else
        specs[tableHelper.getIndexByValue(specs, previous)] = spec
    end

    byKey[spec.key] = spec

    -- Registered again: what it returns may be the value chosen by the host
    if previous ~= nil and (overrides[spec.key] ~= nil or not spec.live) then
        spec.default = previous.default
    else
        spec.default = spec.get()
    end

    local value = overrides[spec.key]
    if value == nil then return end

    local refusal = getRefusal(spec, value)

    if refusal == nil then
        spec.set(value)
        tes3mp.LogMessage(enumerations.log.INFO, "Setting " .. spec.key .. " = " .. tostring(value) .. " (" .. fileName .. ")")
    else
        tes3mp.LogMessage(enumerations.log.ERROR, "The setting " .. spec.key .. " of " .. fileName .. " is ignored: " ..
            refusal)
    end
end

-- For a script that gives their values to the settings of others: those chosen by the host still replace them if it is
-- loaded again
function serverSettings.Reapply()
    loadOverrides()

    for _, spec in ipairs(specs) do
        local value = overrides[spec.key]
        if spec.live and value ~= nil and getRefusal(spec, value) == nil then spec.set(value) end
    end
end

-- A setting of config.lua; a config.lua that lacks it doesn't have the setting
local function registerConfig(group, live, key, help, spec)

    if config[key] == nil then return end

    spec.key, spec.group, spec.live, spec.help = key, group, live, help
    spec.get = function() return config[key] end
    spec.set = function(value) config[key] = value end
    serverSettings.Register(spec)
end

local function change(key, value)

    local spec = byKey[key]
    local previous = overrides[key]
    overrides[key] = value

    if not saveOverrides() then
        overrides[key] = previous
        return nil, fileName .. " can't be written, see the log of the server"
    end

    if value == nil then value = spec.default end
    tes3mp.LogMessage(enumerations.log.INFO, "Setting " .. key .. " = " .. tostring(value) ..
        (spec.live and "" or " (at the next start)"))

    if spec.live then
        spec.set(value)
        if spec.apply ~= nil then spec.apply(value) end
    end

    return { value = value, live = spec.live == true }
end

-- The result, or nil and why it is refused
function serverSettings.Set(key, text)

    local spec = byKey[key or ""]

    if spec == nil then
        return nil, "no setting named " .. tostring(key)
    elseif type(text) ~= "string" then
        return nil, "no value given"
    end

    local value = parse(spec, text)
    local refusal = getRefusal(spec, value)
    if refusal ~= nil then return nil, key .. ": " .. refusal end

    return change(key, value)
end

function serverSettings.Unset(key)
    if byKey[key or ""] == nil then return nil, "no setting named " .. tostring(key) end
    return change(key, nil)
end

-- Every setting, for the tools of the host: value is the one in use, next the one after a restart if it differs
function serverSettings.Describe()

    local result = {}

    for _, spec in ipairs(specs) do

        local value, next = spec.get(), nil

        if not spec.live then
            next = overrides[spec.key]
            if next == nil or getRefusal(spec, next) ~= nil then next = spec.default end
            if next == value then next = nil end
        end

        table.insert(result, { key = spec.key, group = spec.group, type = spec.type, help = spec.help,
            live = spec.live == true, value = value, default = spec.default, next = next, min = spec.min, max = spec.max,
            values = spec.values })
    end

    return result
end

-- Sends their settings again to the players in the game
function serverSettings.SendToPlayers()
    for _, player in pairs(Players) do
        if player:IsLoggedIn() then player:LoadSettings() end
    end
end

local function applyPlayerSetting()
    PublishServerRules()
    serverSettings.SendToPlayers()
end

local function applyServerRule()
    PublishServerRules()
end

-- As soon as config.lua is loaded, before the scripts that read it
function serverSettings.RegisterConfig()

    local function bool(apply) return { type = "bool", apply = apply } end
    local function int(min, max, apply) return { type = "int", min = min, max = max, apply = apply } end

    registerConfig("accounts", true, "maxClientsPerIP", "Players in the game from one IP address, at most", int(1, 64))
    registerConfig("accounts", true, "maxAccountsPerAddress",
        "Accounts created from one IP address, at most (0: no limit)", int(0, 1000))
    if config.useAllowList == nil then config.useAllowList = false end -- config.lua of an earlier version
    registerConfig("accounts", true, "useAllowList", "Only the accounts of the allow list may sign in", bool())

    registerConfig("players", true, "difficulty", "Difficulty of the game", int(-100, 100, applyPlayerSetting))
    registerConfig("players", true, "allowConsole", "The players may open the console", bool(applyPlayerSetting))
    registerConfig("players", true, "allowBedRest", "The players may rest in beds", bool(applyPlayerSetting))
    registerConfig("players", true, "allowWildernessRest", "The players may rest outside", bool(applyPlayerSetting))
    registerConfig("players", true, "allowWait", "The players may wait", bool(applyPlayerSetting))
    registerConfig("players", false, "allowSuicideCommand", "The players may use /suicide", bool())
    registerConfig("players", false, "allowFixmeCommand", "The players may use /fixme", bool())
    registerConfig("players", false, "fixmeInterval", "Seconds between two uses of /fixme", int(0, 3600))

    registerConfig("death", true, "playersRespawn", "The players come back to life", bool())
    registerConfig("death", true, "deathTime", "Seconds before they do", int(0, 3600))
    registerConfig("death", true, "respawnAtImperialShrine", "They do at the nearest Imperial shrine", bool(applyServerRule))
    registerConfig("death", true, "respawnAtTribunalTemple", "They do at the nearest Tribunal temple", bool(applyServerRule))
    registerConfig("death", true, "deathPenaltyJailDays", "Days in jail after a death", int(0, 365, applyServerRule))
    registerConfig("death", true, "bountyResetOnDeath", "A death cancels the bounty", bool())
    registerConfig("death", true, "bountyDeathPenalty", "Days in jail after a death, for the bounty", bool())

    registerConfig("sharing", false, "shareJournal", "The journal is shared", bool())
    registerConfig("sharing", false, "shareFactionRanks", "The ranks in factions are shared", bool())
    registerConfig("sharing", false, "shareFactionExpulsion", "The expulsions from factions are shared", bool())
    registerConfig("sharing", false, "shareFactionReputation", "The reputation in factions is shared", bool())
    registerConfig("sharing", false, "shareTopics", "The topics of dialogue are shared", bool())
    registerConfig("sharing", false, "shareBounty", "The bounty is shared", bool())
    registerConfig("sharing", false, "shareReputation", "The reputation is shared", bool())
    registerConfig("sharing", false, "shareMapExploration", "The explored map is shared", bool())
    registerConfig("sharing", false, "shareVideos", "A video is played for everyone", bool())
    if config.shareEnemyHealth == nil then config.shareEnemyHealth = false end -- config.lua of an earlier version
    registerConfig("sharing", true, "shareEnemyHealth", "The health of an enemy hit by a player is shown to those nearby",
        bool(serverSettings.SendToPlayers))
    if config.showAllyStatus == nil then config.showAllyStatus = true end -- config.lua of an earlier version
    registerConfig("sharing", true, "showAllyStatus", "The health and the effects of the allies of a player are shown",
        bool(serverSettings.SendToPlayers))

    registerConfig("world", true, "passTimeWhenEmpty", "Time passes when nobody is in the game", bool())
    registerConfig("world", false, "enablePlayerCollision", "The players can't walk through other characters", bool())
    registerConfig("world", false, "enableActorCollision", "The other characters can't walk through each other", bool())
    registerConfig("world", false, "enablePlacedObjectCollision", "Placed objects can't be walked through", bool())

    registerConfig("limits", true, "maxAttributeValue", "Highest attribute, except speed", int(1, 10000))
    registerConfig("limits", true, "maxSpeedValue", "Highest speed", int(1, 10000))
    registerConfig("limits", true, "maxSkillValue", "Highest skill, except acrobatics", int(1, 10000))
    registerConfig("limits", true, "maxAcrobaticsValue", "Highest acrobatics", int(1, 10000))
end

-- Once the server has its network
function serverSettings.RegisterServer()

    local limit = tes3mp.GetMaxPlayers()

    serverSettings.Register({ key = "maximumPlayers", group = "accounts", type = "int", min = 1, max = limit, live = true,
        help = "Players in the game, at most (the limit is maximumPlayers in tes3mp-server.cfg)",
        get = function() return tes3mp.GetMaxPlayers() end,
        set = function(value) tes3mp.SetMaxPlayers(value) end })
end

return serverSettings
