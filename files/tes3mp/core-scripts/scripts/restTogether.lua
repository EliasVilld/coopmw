-- Time passes for everyone when every player in the game rests or waits (config.restTogether, also a setting of the
-- host's tools). The messages of the channel are described in apps/openmw/mwmp/RestSync.hpp.
--
-- The hours that pass are the fewest chosen by a player, so that nobody loses more time than they accepted, cut short at
-- the first hour at which a creature wakes one of them. A player creating their character isn't counted. A player who
-- arrives has to rest too; one who leaves is no longer waited for.

local restTogether = {}

local CHANNEL = "coop.rest"

local MAX_HOURS = 1000     -- a rest until healed may be long
local ROLL_WAIT = 3000     -- milliseconds left to the clients to begin
local PASS_WAIT = 1000     -- milliseconds left to the clients to show the hours, which take them 1/60 s each
local NOTICE_INTERVAL = 10 -- seconds between two messages about the same player

local inGame = {}    -- pids whose character is in the game
local ready = {}     -- pid -> hours
local current = nil  -- the rest under way: hours, resters (pid -> true), rolls (pid -> hour), isPassing
local lastNotice = {}
local rollTimer, passTimer = nil, nil

if config.restTogether == nil then config.restTogether = false end -- config.lua of an earlier version

local function send(pid, message)
    tes3mp.SendCoopChannel(pid, CHANNEL, "", message)
end

local function startTimer(id, callback, delay)
    if id == nil then
        id = tes3mp.CreateTimer(callback, delay)
        tes3mp.StartTimer(id)
    else
        tes3mp.RestartTimer(id, delay)
    end
    return id
end

local function getReady()
    local count, hours = 0, nil
    for _, chosen in pairs(ready) do
        count = count + 1
        if hours == nil or chosen < hours then hours = chosen end
    end
    return count, hours
end

-- The rest begins if every player is ready; else those who are know how many they are
local function update()
    if current ~= nil then return end

    local count, hours = getReady()
    if count == 0 then return end

    local total = tableHelper.getCount(inGame)

    if count < total then
        for pid in pairs(ready) do
            send(pid, "status " .. count .. " " .. total .. " " .. hours)
        end
        return
    end

    current = { hours = hours, resters = {}, rolls = {}, isPassing = false }
    for pid in pairs(ready) do current.resters[pid] = true end
    ready = {}
    for pid in pairs(current.resters) do send(pid, "start " .. hours) end
    rollTimer = startTimer(rollTimer, "OnRestTogetherRollTimeout", ROLL_WAIT)
end

-- The hours pass for those whose client has begun
local function go()
    if next(current.rolls) == nil then
        current = nil
        update()
        return
    end

    local hours, wokenPid = current.hours, nil
    for pid, roll in pairs(current.rolls) do
        if roll > 0 and roll < hours then hours, wokenPid = roll, pid end
    end

    current.hours = hours
    current.isPassing = true

    for pid, roll in pairs(current.rolls) do
        send(pid, "go " .. hours .. " " .. (wokenPid ~= nil and roll == hours and 1 or 0))
    end

    if wokenPid ~= nil then
        for pid in pairs(inGame) do
            if pid ~= wokenPid then send(pid, "woken " .. logicHandler.GetChatName(wokenPid)) end
        end
    end

    tes3mp.LogMessage(enumerations.log.INFO, "[RestTogether] Every player rests: " .. hours .. " h pass" ..
        (wokenPid ~= nil and " (cut short by a creature)" or ""))
    passTimer = startTimer(passTimer, "OnRestTogetherPassed", PASS_WAIT + math.ceil(hours * 1000 / 60))
end

local function goIfAllRolled()
    for pid in pairs(current.resters) do
        if current.rolls[pid] == nil then return end
    end
    go()
end

local function withdraw(pid)
    ready[pid] = nil

    if current ~= nil and not current.isPassing and current.resters[pid] then
        current.resters[pid] = nil
        current.rolls[pid] = nil
        goIfAllRolled()
    end
end

function OnRestTogetherRollTimeout()
    if current ~= nil and not current.isPassing then go() end
end

function OnRestTogetherPassed()
    if current == nil or not current.isPassing then return end

    local hours = current.hours
    current = nil
    WorldInstance:PassHours(hours)
    update()
end

local function setReady(pid, hours)
    if hours == nil or hours < 1 or hours > MAX_HOURS or hours ~= math.floor(hours) then return end

    ready[pid] = hours
    update()

    if current ~= nil then return end -- it begins, or the others are resting

    local now = os.time()
    if lastNotice[pid] ~= nil and now - lastNotice[pid] < NOTICE_INTERVAL then return end
    lastNotice[pid] = now

    local message = "asked " .. getReady() .. " " .. tableHelper.getCount(inGame) .. " " .. logicHandler.GetChatName(pid)
    for otherPid in pairs(inGame) do
        if ready[otherPid] == nil then send(otherPid, message) end
    end
end

local function onMessage(pid, payload)
    if not inGame[pid] then return end

    local kind, argument = string.match(payload or "", "^(%a+) ?(%d*)$")

    if kind == "done" then
        -- The clock of a client that took longer than expected has gone too far
        if current == nil then
            WorldInstance:RefreshHour()
            WorldInstance:LoadTime(pid, false)
        end
    elseif kind == "cancel" then
        withdraw(pid)
        update()
    elseif not config.restTogether then
        return
    elseif kind == "ready" then
        setReady(pid, tonumber(argument))
    elseif kind == "roll" and current ~= nil and not current.isPassing and current.resters[pid] then
        current.rolls[pid] = tonumber(argument) or 0
        goIfAllRolled()
    end
end

local function sendState(pid)
    send(pid, config.restTogether and "on" or "off")
end

serverSettings.Register({ key = "restTogether", group = "players", type = "bool", live = true,
    help = "Time passes when every player rests or waits",
    get = function() return config.restTogether end,
    set = function(value) config.restTogether = value end,
    apply = function(value)
        if not value then
            ready = {}
            if current ~= nil and not current.isPassing then current = nil end
        end
        for pid in pairs(inGame) do sendState(pid) end
    end })

customEventHooks.registerHandler("OnPlayerAuthentified", function(eventStatus, pid)
    inGame[pid] = true
    sendState(pid)
    update()
end)

customEventHooks.registerHandler("OnPlayerDisconnect", function(eventStatus, pid)
    inGame[pid] = nil
    lastNotice[pid] = nil
    withdraw(pid)
    update()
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

return restTogether
