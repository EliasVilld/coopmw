-- Startup scripts of a new world, run once without an admin (they can still be run again with /runstartup).
--
-- They are run by the game of one player, who sends what they change (actors and objects disabled until a quest needs
-- them) to the server, which saves it and gives it to everyone, as with /runstartup. That player is the first one in
-- the game; if they leave before their client says it is done, another player is asked, at once or when one arrives.
-- Players who stay but never answer (clients of an older version) make the server give up after 5 minutes of waiting,
-- counted in coreVariables and thus across restarts, while a player who was asked is there: run much later, the scripts would put a world already played back to its beginning. It is then up to an admin.
--
-- Only a world created by this server is concerned: its coreVariables keep startupScriptsPending until the scripts have
-- run. A world that already existed never has it, so its state is never put back to the beginning.

local worldStartup = {}

local CHANNEL = "coop.startup"

worldStartup.maxWait = 5 * 60 -- seconds

local TICK = 5 -- seconds

local inGame = {} -- pids whose character is in the game
local runnerPid = nil
local timerId = nil
local isTicking = false

local function hasSavedCells()
    for index = 0, tes3mp.GetFolderFileCount(config.dataPath .. "/cell/") - 1 do
        if string.match(string.lower(tes3mp.GetFolderFileName(index)), "%.json$") then return true end
    end
    return false
end

worldStartup.IsPending = function()
    return WorldInstance.coreVariables.startupScriptsPending == true
end

-- The world has no file yet. Cells saved by an earlier world mean that it isn't a new one
worldStartup.OnWorldCreated = function()
    if config.runStartupScriptsInNewWorlds == false then return end

    if hasSavedCells() then
        tes3mp.LogMessage(enumerations.log.WARN, "[WorldStartup] The world has no file but there are saved cells: the " ..
            "startup scripts are left to /runstartup")
        return
    end

    WorldInstance.coreVariables.startupScriptsPending = true
end

local function askPlayer(pid)
    runnerPid = pid
    tes3mp.LogMessage(enumerations.log.INFO, "[WorldStartup] New world: startup scripts run by " ..
        logicHandler.GetChatName(pid))
    tes3mp.SendCoopChannel(pid, CHANNEL, "", table.concat(config.worldStartupScripts, "\n"))

    if isTicking then return end
    isTicking = true
    if timerId == nil then
        timerId = tes3mp.CreateTimer("OnWorldStartupTick", TICK * 1000)
        tes3mp.StartTimer(timerId)
    else
        tes3mp.RestartTimer(timerId, TICK * 1000)
    end
end

-- The scripts have run, or are left to an admin
worldStartup.Stop = function()
    WorldInstance.coreVariables.startupScriptsPending = nil
    WorldInstance.coreVariables.startupScriptsWait = nil
end

function OnWorldStartupTick()
    if runnerPid == nil or not worldStartup.IsPending() then
        isTicking = false
        return
    end

    local wait = (WorldInstance.coreVariables.startupScriptsWait or 0) + TICK

    if wait < worldStartup.maxWait then
        WorldInstance.coreVariables.startupScriptsWait = wait
        tes3mp.RestartTimer(timerId, TICK * 1000)
    else
        isTicking = false
        runnerPid = nil
        worldStartup.Stop()
        tes3mp.LogMessage(enumerations.log.WARN, "[WorldStartup] No answer from the players asked to run the startup " ..
            "scripts: they are left to /runstartup")
    end
    WorldInstance:QuicksaveToDrive()
end

worldStartup.OnPlayerInGame = function(pid)
    inGame[pid] = true

    if runnerPid == nil and worldStartup.IsPending() then
        askPlayer(pid)
    end
end

worldStartup.OnPlayerLeft = function(pid)
    inGame[pid] = nil

    if pid ~= runnerPid then return end

    runnerPid = nil
    if not worldStartup.IsPending() then return end

    tes3mp.LogMessage(enumerations.log.INFO, "[WorldStartup] Player " .. pid .. " left before the startup scripts had run")
    local otherPid = next(inGame)
    if otherPid ~= nil then
        askPlayer(otherPid)
    end
end

worldStartup.OnDone = function(pid)
    if pid ~= runnerPid then return end

    runnerPid = nil
    if not worldStartup.IsPending() then return end -- /runstartup used in the meantime

    -- What the scripts changed is on the disk before the world says that they have run
    for _, cell in pairs(LoadedCells) do
        cell:QuicksaveToDrive()
    end

    WorldInstance.coreVariables.hasRunStartupScripts = true
    worldStartup.Stop()
    WorldInstance:QuicksaveToDrive()
    tes3mp.LogMessage(enumerations.log.INFO, "[WorldStartup] Startup scripts have run, by " ..
        logicHandler.GetChatName(pid))
end

customEventHooks.registerHandler("OnPlayerAuthentified", function(eventStatus, pid)
    worldStartup.OnPlayerInGame(pid)
end)

customEventHooks.registerHandler("OnPlayerDisconnect", function(eventStatus, pid)
    worldStartup.OnPlayerLeft(pid)
end)

-- With coopchannel.lua, the channel has to be registered there, or its messages would be relayed to every player
customEventHooks.registerHandler("OnServerPostInit", function(eventStatus)
    if CoopChannel ~= nil then
        CoopChannel.registerHandler(CHANNEL, function(pid, payload)
            worldStartup.OnDone(pid)
        end)
    else
        customEventHooks.registerHandler("OnCoopChannel", function(handlerStatus, pid, channel, payload)
            if channel == CHANNEL then worldStartup.OnDone(pid) end
        end)
    end
end)

return worldStartup
