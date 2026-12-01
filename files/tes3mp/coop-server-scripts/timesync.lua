-- Current world time for joining players (P72), for TES3MP 0.8.1.
-- The core scripts only copy the running clock (hourCounter) into WorldInstance.data.time.hour when the hour changes,
-- and a joining player is sent that stored value: up to one game hour late until the next change.
-- The stored hour is refreshed right before each core step that sends the time to a joining player: connection, login
-- with an existing character and end of character generation.

local function refreshHour(pid)
    if WorldInstance == nil or type(hourCounter) ~= "number" or hourCounter < 0 or hourCounter >= 24 then return end

    local stored = WorldInstance.data.time.hour
    WorldInstance.data.time.hour = hourCounter
    tes3mp.LogMessage(enumerations.log.INFO, string.format("[timesync] pid %d: hour=%.4f (stored was %.4f)",
        pid, hourCounter, stored))
end

customEventHooks.registerValidator("OnPlayerConnect", function(eventStatus, pid)
    refreshHour(pid)
end)

customEventHooks.registerValidator("OnGUIAction", function(eventStatus, pid, idGui, data)
    local player = Players[pid]
    if player ~= nil and not player:IsLoggedIn() and idGui == guiHelper.ID.LOGIN then
        refreshHour(pid)
    end
end)

customEventHooks.registerValidator("OnPlayerEndCharGen", function(eventStatus, pid)
    refreshHour(pid)
end)
