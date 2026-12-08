-- [coop] The end of the fight of an actor against a player, told by the client that runs it: see logicHandler.HandOverFights
-- Client side: AiSync::updateFight

local CHANNEL = "coop.fightended"

local function onFightEnded(pid, uniqueIndex)

    local fight = logicHandler.actorFights[uniqueIndex]
    local cell = fight ~= nil and LoadedCells[fight.cell] or nil

    if cell ~= nil and cell:GetAuthority() == pid then
        logicHandler.actorFights[uniqueIndex] = nil
    end
end

-- With coopchannel.lua, the channel has to be registered there, or its messages would be relayed to every player
customEventHooks.registerHandler("OnServerPostInit", function(eventStatus)
    if CoopChannel ~= nil then
        CoopChannel.registerHandler(CHANNEL, onFightEnded)
    else
        customEventHooks.registerHandler("OnCoopChannel", function(handlerStatus, pid, channel, payload)
            if channel == CHANNEL then onFightEnded(pid, payload) end
        end)
    end
end)
