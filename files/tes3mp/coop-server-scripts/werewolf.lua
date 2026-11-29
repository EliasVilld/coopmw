-- Werewolf robe (P19) for TES3MP 0.8.1.
-- The "WerewolfRobe" is a technical item the game adds during the transformation and removes when changing back.
-- A player disconnecting as a werewolf was saved with the robe; on reconnection, the replayed transformation added a
-- second one and changing back removed only one: a robe stayed in the inventory.
-- So the robe is never saved: it is removed from the player record (inventory and equipment) right before the
-- disconnection save. If the player is still a werewolf, the transformation replayed on connection gives it back.

local ROBE = "werewolfrobe"

local function isRobe(item)
    return item ~= nil and type(item.refId) == "string" and string.lower(item.refId) == ROBE
end

customEventHooks.registerValidator("OnPlayerDisconnect", function(eventStatus, pid)
    local player = Players[pid]
    if player == nil or player.data == nil then return end

    local removed = 0
    local inventory = player.data.inventory
    if inventory ~= nil then
        for index, item in pairs(inventory) do
            if isRobe(item) then
                removed = removed + (item.count or 1)
                inventory[index] = nil
            end
        end
        tableHelper.cleanNils(inventory)
    end

    local equipment = player.data.equipment
    if equipment ~= nil then
        for slot, item in pairs(equipment) do
            if isRobe(item) then equipment[slot] = nil end
        end
    end

    if removed > 0 then
        tes3mp.LogMessage(enumerations.log.INFO, "[werewolf] robe removed from the record of " ..
            logicHandler.GetChatName(pid) .. " before saving (" .. removed .. ")")
    end
end)
