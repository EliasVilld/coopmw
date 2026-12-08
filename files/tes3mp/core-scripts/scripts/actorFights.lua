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

CoopChannel.registerHandler(CHANNEL, onFightEnded)
