-- [coop] What each character explored of the local maps, its notes and the places shown to it on the world map, as a saved
-- game would keep them. The client sends them and asks for them back (apps/openmw/mwmp/MapSync), on the channel "coop.map":
--   client -> server: "get", once logged in; "put" then one line per changed entry
--   server -> client: "data" then one line per entry, as many times as needed, then "end"
-- A line is "<key>\t<value>", an empty value removes the entry. The values are only read by the client.
--
-- They are personal, whatever config.shareMapExploration says (which is about the world map), and too large for the
-- player file, saved very often: each account has its own file, data/map/<name of its player file>, saved SAVE_DELAY
-- seconds after a change and when the player leaves. A file left by an earlier account of the same name isn't used.

local playerMaps = {}

local CHANNEL = "coop.map"
local SAVE_DELAY = 30 -- seconds

-- Bounds of MapSync.cpp: keep them equal
local MAX_KEY = 300
local MAX_VALUE = 12000
local MAX_MESSAGE = 15000

-- What one character may keep: far more than every cell of the game and of its largest mods
local MAX_ENTRIES = 20000
local MAX_SIZE = 8 * 1024 * 1024

local maps = {} -- by pid: fileName, data (creation and entries), count and size of its entries, isChanged
local timerId = nil
local isTimerRunning = false

local function warn(pid, text)
    text = "[PlayerMaps] " .. logicHandler.GetChatName(pid) .. ": " .. text
    if CoopChannel ~= nil then
        CoopChannel.warn(pid, "playermaps", text)
    else
        tes3mp.LogMessage(enumerations.log.WARN, text)
    end
end

local function save(map)
    if not map.isChanged then return end
    map.isChanged = false

    -- Never left truncated if the server is killed
    local replacesFiles = jsonInterface.replacesFiles
    jsonInterface.replacesFiles = true
    local succeeded, err = pcall(jsonInterface.quicksave, map.fileName, map.data)
    jsonInterface.replacesFiles = replacesFiles
    if not succeeded then error(err, 0) end
end

local function load(pid)

    local player = Players[pid]
    local map = { fileName = "map/" .. (player.accountFile or player.accountName .. ".json"), count = 0, size = 0 }
    local creation = player.data.timestamps ~= nil and player.data.timestamps.creation or nil

    map.data = jsonInterface.load(map.fileName)

    if type(map.data) ~= "table" or type(map.data.entries) ~= "table" or map.data.creation ~= creation then
        map.data = { creation = creation, entries = {} }
    end

    for key, value in pairs(map.data.entries) do
        map.count = map.count + 1
        map.size = map.size + #key + #value
    end

    return map
end

local function onGet(pid)

    if maps[pid] == nil then maps[pid] = load(pid) end

    local lines, size = { "data" }, 0

    local function flush()
        if #lines > 1 then tes3mp.SendCoopChannel(pid, CHANNEL, "", table.concat(lines, "\n")) end
        lines, size = { "data" }, 0
    end

    for key, value in pairs(maps[pid].data.entries) do
        local line = key .. "\t" .. value
        if size + #line > MAX_MESSAGE then flush() end
        table.insert(lines, line)
        size = size + #line + 1
    end

    flush()
    tes3mp.SendCoopChannel(pid, CHANNEL, "", "end")
    tes3mp.LogMessage(enumerations.log.VERBOSE, "[PlayerMaps] " .. maps[pid].count .. " entries (" .. maps[pid].size ..
        " bytes) sent to " .. logicHandler.GetChatName(pid))
end

local function isValid(key, value)
    return #key <= MAX_KEY and #value <= MAX_VALUE and string.find(key, "^[fnp]:[%w ,.'()_:%%#-]*$") ~= nil and
        string.find(value, "^[%w+/=,;-]*$") ~= nil
end

local function startTimer()
    if isTimerRunning then return end
    isTimerRunning = true
    if timerId == nil then
        timerId = tes3mp.CreateTimer("OnPlayerMapsSave", SAVE_DELAY * 1000)
        tes3mp.StartTimer(timerId)
    else
        tes3mp.RestartTimer(timerId, SAVE_DELAY * 1000)
    end
end

local function onPut(pid, lines)

    local map = maps[pid]

    if map == nil then
        warn(pid, "map entries received before they were asked for, ignored")
        return
    end

    local entries = map.data.entries

    for line in string.gmatch(lines, "[^\n]+") do

        local key, value = string.match(line, "^([^\t]*)\t(.*)$")

        if key == nil or not isValid(key, value) then
            warn(pid, "malformed map entry ignored")
        else
            local previous = entries[key]
            local count = map.count + (value ~= "" and 1 or 0) - (previous ~= nil and 1 or 0)
            local size = map.size + (value ~= "" and #key + #value or 0) -
                (previous ~= nil and #key + #previous or 0)

            if size > map.size and (count > MAX_ENTRIES or size > MAX_SIZE) then
                warn(pid, "too many map entries, the new ones aren't kept")
            elseif value ~= (previous or "") then
                entries[key] = value ~= "" and value or nil
                map.count, map.size, map.isChanged = count, size, true
            end
        end
    end

    if map.isChanged then startTimer() end
end

local function onMessage(pid, payload)

    if Players[pid] == nil or not Players[pid]:IsLoggedIn() or not Players[pid].hasAccount then return end

    if payload == "get" then
        onGet(pid)
    elseif string.sub(payload, 1, 4) == "put\n" then
        onPut(pid, string.sub(payload, 5))
    else
        warn(pid, "malformed message ignored")
    end
end

playerMaps.SaveAll = function()
    for _, map in pairs(maps) do
        save(map)
    end
end

function OnPlayerMapsSave()
    isTimerRunning = false
    playerMaps.SaveAll()
end

customEventHooks.registerHandler("OnPlayerDisconnect", function(eventStatus, pid)
    local map = maps[pid]
    maps[pid] = nil
    if map ~= nil then save(map) end
end)

-- With coopchannel.lua, the channel has to be registered there, or its messages would be relayed to every player
customEventHooks.registerHandler("OnServerPostInit", function(eventStatus)
    if CoopChannel ~= nil then
        CoopChannel.registerHandler(CHANNEL, onMessage)
    else
        customEventHooks.registerHandler("OnCoopChannel", function(handlerStatus, pid, channel, payload)
            if channel == CHANNEL then onMessage(pid, payload) end
        end)
    end
end)

return playerMaps
