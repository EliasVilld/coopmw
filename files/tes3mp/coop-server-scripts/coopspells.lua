-- Server-kept spellbook additions (P136): innate abilities removed by a mod, and a spellbook validator.
-- TES3MP 0.8.1 keeps in player.data.spellbook only the spells the client added; race and birthsign abilities and
-- powers are rebuilt by the client from the race and the sign at each connection. A mod (Lua spells:remove/clear,
-- mwscript removespell) that removes one of them sends a REMOVE the 0.8.1 record ignores, so the ability came back
-- on reconnection. This script keeps those removals in player.data.customVariables.coopSpells and sends them again
-- (standard spellbook REMOVE packet) right after the login loading: record = innate + additions - removals.
--
-- Validator (P136-2, F5-2): every spellbook change is logged with its category, "acquired" (a spell added or removed
-- from the record) or "innateRemoval" (removal of an id the record does not hold: race or sign ability), and checked
-- against CoopSettings.spellbookRules[category] (custom/coopsettings.lua, loaded before) or the admin command
-- /coopspellrule <acquired|innateRemoval> <allowed|requiredMods|refused>:
--   allowed      : saved (default, beta rule: everything allowed, logged);
--   requiredMods : F5 (required mods) is not written yet: saved like "allowed", logged as such;
--   refused      : not saved; the server sends the opposite change back, so the client is corrected.
-- The server cannot tell which script made the change (mod or cheat): it keeps the reference record and the rules.

local VALUES = { allowed = true, requiredMods = true, refused = true }
local rules = { acquired = "allowed", innateRemoval = "allowed" }

local function lower(id) return string.lower(id) end

local function state(player)
    player.data.customVariables = player.data.customVariables or {}
    local s = player.data.customVariables.coopSpells
    if s == nil then
        s = { removedInnate = {}, innate = {} }
        player.data.customVariables.coopSpells = s
    end
    s.removedInnate = s.removedInnate or {}
    s.innate = s.innate or {}
    return s
end

local function inRecord(player, id)
    for _, spellId in pairs(player.data.spellbook or {}) do
        if type(spellId) == "string" and lower(spellId) == id then return true end
    end
    return false
end

local function sendChange(pid, action, ids)
    if #ids == 0 then return end
    tes3mp.ClearSpellbookChanges(pid)
    tes3mp.SetSpellbookChangesAction(pid, action)
    for _, id in ipairs(ids) do tes3mp.AddSpell(pid, id) end
    tes3mp.SendSpellbookChanges(pid)
end

local function actionName(action)
    for name, value in pairs(enumerations.spellbook) do
        if value == action then return name end
    end
    return tostring(action)
end

customEventHooks.registerHandler("OnServerPostInit", function(eventStatus)
    local configured = CoopSettings ~= nil and CoopSettings.spellbookRules or nil
    for category, value in pairs(configured or {}) do
        if rules[category] ~= nil and VALUES[value] then rules[category] = value end
    end
    tes3mp.LogMessage(enumerations.log.INFO, "[CoopSpells] rules: acquired=" .. rules.acquired ..
        " innateRemoval=" .. rules.innateRemoval)
end)

customEventHooks.registerValidator("OnPlayerSpellbook", function(eventStatus, pid, playerPacket)
    local player = Players[pid]
    if player == nil or player.data == nil or playerPacket == nil then return end
    local action = playerPacket.action
    if action ~= enumerations.spellbook.ADD and action ~= enumerations.spellbook.REMOVE then return end

    local s = state(player)
    local refused, accepted = {}, {}
    for _, spellId in pairs(playerPacket.spellbook) do
        local id = lower(spellId)
        local category = "acquired"
        if action == enumerations.spellbook.REMOVE and (s.innate[id] or not inRecord(player, id)) then
            category = "innateRemoval"
        end
        local rule = rules[category]
        tes3mp.LogMessage(enumerations.log.INFO, "[CoopSpells] " .. logicHandler.GetChatName(pid) .. " " ..
            actionName(action) .. " " .. id .. " category=" .. category .. " rule=" .. rule ..
            (rule == "refused" and " -> refused" or " -> saved"))
        if rule == "refused" then
            table.insert(refused, spellId)
        else
            table.insert(accepted, { id = id, category = category })
        end
    end

    if #refused > 0 then
        -- Not saved; the client is corrected with the opposite change. Accepted ids of a mixed packet are saved here.
        -- A refused REMOVE is undone by REMOVE then ADD: a Lua spells:remove only drops the id from the actor's
        -- instance list, while the client applies a server ADD to the base list too (Spells::add, modifyBase), which
        -- does nothing when the base list still holds the id (same as mwscript AddSpell in OpenMW 0.52 solo). The
        -- REMOVE clears it from both lists, so the ADD restores it.
        if action == enumerations.spellbook.REMOVE then
            sendChange(pid, enumerations.spellbook.REMOVE, refused)
            sendChange(pid, enumerations.spellbook.ADD, refused)
        else
            sendChange(pid, enumerations.spellbook.REMOVE, refused)
        end
        if #accepted > 0 then
            local partial = { action = action, spellbook = {} }
            for _, a in ipairs(accepted) do table.insert(partial.spellbook, a.id) end
            player:SaveSpellbook(partial)
        end
    end

    for _, a in ipairs(accepted) do
        if action == enumerations.spellbook.REMOVE and a.category == "innateRemoval" then
            s.innate[a.id] = true
            s.removedInnate[a.id] = true
        elseif action == enumerations.spellbook.ADD and s.removedInnate[a.id] then
            s.removedInnate[a.id] = nil
        end
    end
    if #refused > 0 then return customEventHooks.makeEventStatus(false, nil) end
end)

-- After FinishLogin (LoadCharacter rebuilt the innate abilities, LoadSpellbook sent the record): remove again
customEventHooks.registerHandler("OnPlayerAuthentified", function(eventStatus, pid)
    local player = Players[pid]
    if player == nil or player.data == nil then return end
    local s = state(player)
    local ids = {}
    for id in pairs(s.removedInnate) do table.insert(ids, id) end
    table.sort(ids)
    if #ids == 0 then return end
    sendChange(pid, enumerations.spellbook.REMOVE, ids)
    tes3mp.LogMessage(enumerations.log.INFO, "[CoopSpells] innate removals sent again to " ..
        logicHandler.GetChatName(pid) .. ": " .. table.concat(ids, ", "))
end)

customCommandHooks.registerCommand("coopspellrule", function(pid, cmd)
    if not Players[pid]:IsAdmin() then
        tes3mp.SendMessage(pid, color.Red .. "Admin only.\n", false)
        return
    end
    if rules[cmd[2]] ~= nil and VALUES[cmd[3]] then
        rules[cmd[2]] = cmd[3]
        tes3mp.LogMessage(enumerations.log.INFO, "[CoopSpells] rule " .. cmd[2] .. "=" .. cmd[3] .. " set by " ..
            logicHandler.GetChatName(pid))
    end
    tes3mp.SendMessage(pid, "Spellbook rules: acquired=" .. rules.acquired .. " innateRemoval=" ..
        rules.innateRemoval .. "\n", false)
end)
