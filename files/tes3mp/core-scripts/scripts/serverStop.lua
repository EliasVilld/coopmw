-- Stop or restart of the server, announced to its players: /shutdown and /restart, and the same commands of the host's
-- tools. A script never starts a program: to restart, the server ends with restartCode, and what started it
-- (tes3mp-host-cli run) starts it again. Without that, a restart is refused, as the server would stay stopped.

local serverStop = {}

serverStop.restartCode = 75
serverStop.defaultDelay = 60
serverStop.maxDelay = 3600

-- Seconds left at which the players are told again
local announcedDelays = { [1800] = true, [900] = true, [600] = true, [300] = true, [120] = true, [60] = true, [30] = true,
    [10] = true, [5] = true }

local verbs = { shutdown = "stops", restart = "restarts" }

local pending -- { kind, remaining }, or nil
local timerId

local function tellPlayers(message)
    tes3mp.LogMessage(enumerations.log.INFO, message)

    for pid, player in pairs(Players) do
        if player:IsLoggedIn() then
            tes3mp.SendMessage(pid, color.Warning .. message .. "\n" .. color.Default, false)
        end
    end
end

local function describeDelay(seconds)
    local count, unit = seconds, "second"
    if seconds >= 60 and seconds % 60 == 0 then count, unit = seconds / 60, "minute" end
    return count .. " " .. unit .. (count == 1 and "" or "s")
end

local function getAnnouncement()
    return "The server " .. verbs[pending.kind] .. " in " .. describeDelay(pending.remaining) .. "."
end

local function stop()
    local kind = pending.kind
    pending = nil
    tes3mp.LogMessage(enumerations.log.INFO, "The server " .. verbs[kind])
    tes3mp.StopServer(kind == "restart" and serverStop.restartCode or 0)
end

function ServerStopTick()

    if pending == nil then return end

    -- Restarted first, so that an error further down doesn't cancel the stop
    tes3mp.RestartTimer(timerId, time.seconds(1))
    pending.remaining = pending.remaining - 1

    if pending.remaining <= 0 then
        stop()
    elseif announcedDelays[pending.remaining] then
        tellPlayers(getAnnouncement())
    end
end

function serverStop.CanRestart()
    return os.getenv("TES3MP_RESTARTS") == "1"
end

-- kind: "shutdown" or "restart"; delay: in seconds. Returns nil, or why it is refused.
function serverStop.Start(kind, delay)

    delay = tonumber(delay or serverStop.defaultDelay)

    if delay == nil or delay ~= math.floor(delay) or delay < 0 or delay > serverStop.maxDelay then
        return "The delay is a whole number of seconds, " .. serverStop.maxDelay .. " at most."
    elseif kind == "restart" and not serverStop.CanRestart() then
        return "Nothing would start the server again: start it with \"tes3mp-host-cli run\" to be able to restart it."
    end

    pending = { kind = kind, remaining = delay }

    if delay == 0 then
        stop()
        return nil
    end

    tellPlayers(getAnnouncement())

    if timerId == nil then
        timerId = tes3mp.CreateTimer("ServerStopTick", time.seconds(1))
        tes3mp.StartTimer(timerId)
    else
        tes3mp.RestartTimer(timerId, time.seconds(1))
    end

    return nil
end

-- Whether there was something to cancel
function serverStop.Cancel()
    if pending == nil then return false end
    local kind = pending.kind
    pending = nil
    tellPlayers("The " .. kind .. " of the server is cancelled.")
    return true
end

local function runCommand(pid, cmd)

    local refusal

    if cmd[2] == "cancel" then
        if not serverStop.Cancel() then refusal = "The server is not about to stop." end
    else
        tes3mp.LogMessage(enumerations.log.INFO, logicHandler.GetChatName(pid) .. " asks for /" .. cmd[1])
        refusal = serverStop.Start(cmd[1], cmd[2])
    end

    if refusal ~= nil then
        tes3mp.SendMessage(pid, color.Error .. refusal .. "\n" .. color.Default, false)
    end
end

for kind in pairs(verbs) do
    customCommandHooks.registerCommand(kind, runCommand)
    customCommandHooks.setRankRequirement(kind, 2)
end

-- The players who join meanwhile
customEventHooks.registerHandler("OnPlayerAuthentified", function(eventStatus, pid)
    if pending ~= nil then
        tes3mp.SendMessage(pid, color.Warning .. getAnnouncement() .. "\n" .. color.Default, false)
    end
end)

return serverStop
