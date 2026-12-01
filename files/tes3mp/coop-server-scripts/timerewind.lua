-- Hourly time synchronisation after a backwards hour change (P99), for TES3MP 0.8.1.
-- UpdateTime (serverCore.lua) only stores the hour, updates the time scale and sends the time to the players when
-- floor(hourCounter) exceeds its local previousHourFloor: after /sethour to an earlier hour, nothing happened until
-- the clock passed the old hour again. The global UpdateTime, called by name by the server timer, is wrapped: when
-- the clock has gone back, previousHourFloor is lowered so that the core synchronises on this very tick.

local function findUpvalue(func, wanted)
    local index = 1
    while true do
        local name = debug.getupvalue(func, index)
        if name == nil then return nil end
        if name == wanted then return index end
        index = index + 1
    end
end

customEventHooks.registerHandler("OnServerInit", function(eventStatus)
    local coreUpdateTime = UpdateTime
    local index = type(coreUpdateTime) == "function" and findUpvalue(coreUpdateTime, "previousHourFloor")
    if not index then
        tes3mp.LogMessage(enumerations.log.WARN, "[timerewind] previousHourFloor not found, P99 fix not installed")
        return
    end

    function UpdateTime()
        local _, previousFloor = debug.getupvalue(coreUpdateTime, index)
        if previousFloor ~= nil and type(hourCounter) == "number" then
            local hourFloor = math.floor(hourCounter)
            if hourFloor < previousFloor then
                tes3mp.LogMessage(enumerations.log.INFO, string.format(
                    "[timerewind] clock went back from hour %d to hour %d", previousFloor, hourFloor))
                debug.setupvalue(coreUpdateTime, index, hourFloor - 1)
            end
        end
        coreUpdateTime()
    end

    tes3mp.LogMessage(enumerations.log.INFO, "[timerewind] installed")
end)
