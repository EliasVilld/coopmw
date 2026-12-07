-- Global (background) scripts started during the game, such as the wait for a stronghold to be built: they go on when the
-- player who started them leaves, and after a restart of the server.
--
-- Shared scripts are kept in the world. One player's game runs each of them (the runner) and sends its variables, which
-- are given to everyone; the others only hold a copy. When the runner leaves, another player in the game takes over,
-- preferably the one who started the script; with nobody left, the next one to arrive.
--
-- Personal scripts, which act on the player themselves, are kept with the player and given back when they return. With
-- config.shareJournal set to false, every script is personal.
--
-- Messages of the channel and choice of what is personal: GlobalScriptSync.cpp, in the client.
-- A script that has stopped is kept with its variables, which it finds again if it is started once more.

local globalScripts = {}

local CHANNEL = "coop.globalscripts"

local inGame = {} -- pids whose character is in the game
local runners = {} -- runners[script] = pid
local unable = {} -- unable[script][pid]: players whose game doesn't have this script

local function split(text)
    local fields = {}
    for field in string.gmatch(text .. "\t", "([^\t]*)\t") do
        table.insert(fields, field)
    end
    return fields
end

-- Fields from the given one on are variables: "<type><name>=<value>". Returns whether one of them isn't a float, which
-- are mere timers most of the time
local function readVariables(entry, fields, first)
    local isImportant = false
    for index = first, #fields do
        local key, value = string.match(fields[index], "^([slf][^=]+)=([^=]+)$")
        if key ~= nil then
            entry.variables[key] = value -- kept as text, so that its value is exactly the same when sent
            if string.sub(key, 1, 1) ~= "f" then isImportant = true end
        end
    end
    return isImportant
end

local function worldScripts()
    if WorldInstance.data.globalScripts == nil then WorldInstance.data.globalScripts = {} end
    return WorldInstance.data.globalScripts
end

local function playerScripts(pid)
    local data = Players[pid].data
    if data.globalScripts == nil then data.globalScripts = {} end
    return data.globalScripts
end

local function isShared(scope)
    return scope == "w" and config.shareJournal == true
end

local function sendState(pid, name, entry, scope, isRunner)
    local fields = {"state", name, scope, entry.running and "1" or "0", isRunner and "1" or "0", entry.target or ""}
    for key, value in pairs(entry.variables) do
        table.insert(fields, key .. "=" .. value)
    end
    tes3mp.SendCoopChannel(pid, CHANNEL, "", table.concat(fields, "\t"))
end

local function sendStateToOthers(pid, name, entry)
    for otherPid in pairs(inGame) do
        if otherPid ~= pid then sendState(otherPid, name, entry, "w", false) end
    end
end

local function canRun(pid, name)
    return inGame[pid] ~= nil and not (unable[name] ~= nil and unable[name][pid])
end

-- A player for a script that nobody runs: the one who started it if possible, else the one who arrived first
local function chooseRunner(name, entry)
    local chosenPid = nil
    for pid, arrival in pairs(inGame) do
        if canRun(pid, name) then
            if Players[pid] ~= nil and Players[pid].accountName == entry.starter then return pid end
            if chosenPid == nil or arrival < inGame[chosenPid] then chosenPid = pid end
        end
    end
    return chosenPid
end

local function assignRunner(name, entry)
    runners[name] = chooseRunner(name, entry)
    if runners[name] ~= nil then
        tes3mp.LogMessage(enumerations.log.INFO, "[GlobalScripts] " .. name .. " now run by " ..
            logicHandler.GetChatName(runners[name]))
        sendState(runners[name], name, entry, "w", true)
    else
        tes3mp.LogMessage(enumerations.log.INFO, "[GlobalScripts] " .. name .. " waits for a player")
    end
end

-- Nothing to find again in a stopped script without variables
local function removeIfUseless(scripts, name)
    if not scripts[name].running and next(scripts[name].variables) == nil then scripts[name] = nil end
end

local function onStart(pid, name, scope, fields)
    local scripts = isShared(scope) and worldScripts() or playerScripts(pid)
    local entry = scripts[name]

    if not isShared(scope) then
        entry = {running = true, target = fields[4], variables = {}}
        scripts[name] = entry
        readVariables(entry, fields, 5)
        Players[pid]:QuicksaveToDrive()
        return
    end

    -- Already running: started by two players at the same time, or waiting for a player whose game has it
    if entry ~= nil and entry.running and runners[name] ~= pid then
        if unable[name] ~= nil then unable[name][pid] = nil end
        if runners[name] == nil then runners[name] = pid end
        sendState(pid, name, entry, "w", runners[name] == pid)
        return
    end

    entry = {running = true, target = fields[4], starter = Players[pid].accountName, variables = {}}
    scripts[name] = entry
    readVariables(entry, fields, 5)
    runners[name] = pid
    unable[name] = nil
    tes3mp.LogMessage(enumerations.log.INFO, "[GlobalScripts] " .. name .. " started by " ..
        logicHandler.GetChatName(pid))
    WorldInstance:QuicksaveToDrive()
    sendStateToOthers(pid, name, entry)
end

local function onChange(pid, name, scope, fields, isStop)
    local shared = isShared(scope)
    local scripts = shared and worldScripts() or playerScripts(pid)
    local entry = scripts[name]
    if entry == nil then return end

    local isImportant = readVariables(entry, fields, 4) or isStop

    if isStop then
        entry.running = false
        if shared then
            runners[name] = nil
            tes3mp.LogMessage(enumerations.log.INFO, "[GlobalScripts] " .. name .. " stopped by " ..
                logicHandler.GetChatName(pid))
            sendStateToOthers(pid, name, entry)
        end
        removeIfUseless(scripts, name)
    elseif shared then
        local message = {"set", name}
        for index = 4, #fields do
            table.insert(message, fields[index])
        end
        for otherPid in pairs(inGame) do
            if otherPid ~= pid then tes3mp.SendCoopChannel(otherPid, CHANNEL, "", table.concat(message, "\t")) end
        end
    end

    -- On the disk with what the script has just done, so that a server that crashes doesn't do it twice
    if isImportant then
        if shared then
            WorldInstance:QuicksaveToDrive()
        else
            Players[pid]:QuicksaveToDrive()
        end
    end
end

local function onRefuse(pid, name)
    if unable[name] == nil then unable[name] = {} end
    unable[name][pid] = true

    local entry = worldScripts()[name]
    if runners[name] == pid and entry ~= nil and entry.running then
        tes3mp.LogMessage(enumerations.log.WARN, "[GlobalScripts] " .. logicHandler.GetChatName(pid) ..
            " doesn't have the script " .. name)
        assignRunner(name, entry)
    end
end

globalScripts.OnMessage = function(pid, payload)
    if Players[pid] == nil or not Players[pid]:IsLoggedIn() or inGame[pid] == nil then return end

    local fields = split(payload)
    local kind, name, scope = fields[1], fields[2], fields[3]
    if name == nil or name == "" then return end

    if kind == "start" then
        onStart(pid, name, scope, fields)
    elseif kind == "set" or kind == "stop" then
        onChange(pid, name, scope, fields, kind == "stop")
    elseif kind == "refuse" then
        onRefuse(pid, name)
    end
end

local function joinNames(...)
    local names = {}
    for _, list in pairs({...}) do
        for _, name in pairs(list) do
            table.insert(names, name)
        end
    end
    return table.concat(names, ",")
end

local arrivals = 0

globalScripts.OnPlayerInGame = function(pid)
    arrivals = arrivals + 1
    inGame[pid] = arrivals

    -- A script that sets a variable of the player is personal
    local globals = clientVariableScopes.globals or {}
    tes3mp.SendCoopChannel(pid, CHANNEL, "", table.concat({"begin", config.shareJournal == true and "w" or "p",
        joinNames(config.worldStartupScripts or {}), joinNames(globals.personal or {}, globals.ignored or {})}, "\t"))

    local shared = config.shareJournal == true and worldScripts() or {}

    for name, entry in pairs(shared) do
        if entry.running and runners[name] == nil then
            assignRunner(name, entry)
        end
        if runners[name] ~= pid then sendState(pid, name, entry, "w", false) end
    end

    for name, entry in pairs(playerScripts(pid)) do
        if shared[name] == nil then sendState(pid, name, entry, "p", entry.running) end
    end
end

globalScripts.OnPlayerLeft = function(pid)
    if inGame[pid] == nil then return end
    inGame[pid] = nil

    for _, pids in pairs(unable) do
        pids[pid] = nil
    end

    local scripts = worldScripts()
    for name, runnerPid in pairs(tableHelper.shallowCopy(runners)) do
        if runnerPid == pid then
            runners[name] = nil
            if scripts[name] ~= nil and scripts[name].running then assignRunner(name, scripts[name]) end
        end
    end
end

customEventHooks.registerHandler("OnPlayerAuthentified", function(eventStatus, pid)
    globalScripts.OnPlayerInGame(pid)
end)

customEventHooks.registerHandler("OnPlayerDisconnect", function(eventStatus, pid)
    globalScripts.OnPlayerLeft(pid)
end)

-- With coopchannel.lua, the channel has to be registered there, or its messages would be relayed to every player
customEventHooks.registerHandler("OnServerPostInit", function(eventStatus)
    if CoopChannel ~= nil then
        CoopChannel.registerHandler(CHANNEL, globalScripts.OnMessage)
    else
        customEventHooks.registerHandler("OnCoopChannel", function(handlerStatus, pid, channel, payload)
            if channel == CHANNEL then globalScripts.OnMessage(pid, payload) end
        end)
    end
end)

return globalScripts
