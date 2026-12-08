-- [coop] The clients send how much reputation their player gains or loses, not the result: two gains at the same time both
-- count. The server adds them up and sends the result to everyone, as for a PlayerReputation packet.
-- Client side: LocalPlayer::updateReputation

local CHANNEL = "coop.reputation"

local function onGain(pid, payload)

    local gain = tonumber(payload)

    if gain == nil or gain ~= math.floor(gain) or Players[pid] == nil or not Players[pid]:IsLoggedIn() then return end

    local owner = config.shareReputation == true and WorldInstance or Players[pid]
    local reputation = owner.data.fame ~= nil and owner.data.fame.reputation or 0

    tes3mp.SetReputation(pid, reputation + gain)
    eventHandler.OnPlayerReputation(pid)
end

-- With coopchannel.lua, the channel has to be registered there, or its messages would be relayed to every player
customEventHooks.registerHandler("OnServerPostInit", function(eventStatus)
    if CoopChannel ~= nil then
        CoopChannel.registerHandler(CHANNEL, onGain)
    else
        customEventHooks.registerHandler("OnCoopChannel", function(handlerStatus, pid, channel, payload)
            if channel == CHANNEL then onGain(pid, payload) end
        end)
    end
end)
