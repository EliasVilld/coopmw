-- Removal of stacking effects (P14) for TES3MP 0.8.1.
-- When an active spell is removed (ID_PLAYER_SPELLS_ACTIVE, REMOVE action), the server always deletes instance 1 of
-- the spell in the player record (BasePlayer:SaveSpellsActive). For a stacking effect (two identical potions drunk in
-- a row), that is not always the one that just ended; and once instance 1 is gone, later removals remove nothing:
-- the other instances stayed in the record forever and came back on every reconnection.
-- Before the normal handling, the instance that ends first (start + longest remaining time of its effects, in real
-- seconds) is therefore moved to index 1. The packet carries no instance id (0.8.1 format): this is the best estimate
-- available on the server side.

local function estimatedEnd(instance)
    local maxLeft = 0
    for _, effect in pairs(instance.effects or {}) do
        if type(effect.timeLeft) == "number" and effect.timeLeft > maxLeft then maxLeft = effect.timeLeft end
    end
    return (instance.startTime or 0) + maxLeft
end

customEventHooks.registerValidator("OnPlayerSpellsActive", function(eventStatus, pid, playerPacket)
    local player = Players[pid]
    if player == nil or player.data == nil or player.data.spellsActive == nil then return end
    if playerPacket == nil or playerPacket.action ~= enumerations.spellbook.REMOVE then return end

    for spellId, _ in pairs(playerPacket.spellsActive or {}) do
        local instances = player.data.spellsActive[spellId]
        if instances ~= nil then
            local bestIndex, bestEnd = nil, nil
            for index, instance in pairs(instances) do
                local ending = estimatedEnd(instance)
                if bestEnd == nil or ending < bestEnd then
                    bestIndex, bestEnd = index, ending
                end
            end
            if bestIndex ~= nil and bestIndex ~= 1 then
                instances[1], instances[bestIndex] = instances[bestIndex], instances[1]
            end
        end
    end
end)

-- After the normal handling: a spell without any instance left is removed from the record (otherwise an empty table
-- stayed and was sent on every connection)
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
