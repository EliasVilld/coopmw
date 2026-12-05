-- Active spells of the players (coop).
-- The removal of an instance (ID_PLAYER_SPELLS_ACTIVE, REMOVE action) names it by its timestamp, which the server
-- keeps with the instance (BasePlayer:SaveSpellsActive). After the normal handling, a spell without any instance left
-- is removed from the record (otherwise an empty table stayed and was sent on every connection).

customEventHooks.registerHandler("OnPlayerSpellsActive", function(eventStatus, pid, playerPacket)
    local player = Players[pid]
    if player == nil or player.data == nil or player.data.spellsActive == nil then return end
    if playerPacket == nil or playerPacket.action ~= enumerations.spellbook.REMOVE then return end
    for spellId, _ in pairs(playerPacket.spellsActive or {}) do
        local instances = player.data.spellsActive[spellId]
        if instances ~= nil and next(instances) == nil then
            player.data.spellsActive[spellId] = nil
        end
    end
end)
