-- Rented inn rooms: personal (TES3MP 0.8.1 default) or shared by the whole group, from
-- CoopSettings.innRent (custom/coopsettings.lua, loaded before) or the admin command /innrent [player|shared].
-- The inn scripts of the data files set a rent_* global (bed and door ownership); clientVariableScopes lists them as
-- "personal". In "shared" mode they are moved to "worldwide", so the server stores them in the world and sends them
-- to everyone. No protocol change: the clients already synchronize every personal and worldwide global.
-- A mode change does not convert the values already stored (a room rented before keeps its old scope).

local mode = "player"
local started = false -- the mode of CoopSettings is applied

local function isRentGlobal(id)
    return string.sub(string.lower(id), 1, 5) == "rent_"
end

-- Moves the rent_* globals from one scope list to the other; returns how many moved
local function moveRentGlobals(from, to)
    local globals = clientVariableScopes.globals
    globals[from] = globals[from] or {}
    globals[to] = globals[to] or {}
    local kept, moved = {}, 0
    for _, id in ipairs(globals[from]) do
        if isRentGlobal(id) then
            table.insert(globals[to], id)
            moved = moved + 1
        else
            table.insert(kept, id)
        end
    end
    globals[from] = kept
    return moved
end

local function applyMode(newMode)
    if newMode == mode then return 0 end
    local moved = newMode == "shared" and moveRentGlobals("personal", "worldwide")
        or moveRentGlobals("worldwide", "personal")
    mode = newMode
    return moved
end

if serverSettings ~= nil then
    serverSettings.Register({ key = "innRent", group = "coop", type = "enum", values = { "player", "shared" }, live = true,
        help = "A room of an inn is rented for the player who pays, or for the whole group",
        get = function()
            if started then return mode end
            return (CoopSettings ~= nil and CoopSettings.innRent) or "player"
        end,
        set = function(value)
            CoopSettings = CoopSettings or {}
            CoopSettings.innRent = value
            if started then applyMode(value) end
        end })
end

customEventHooks.registerHandler("OnServerPostInit", function(eventStatus)
    started = true
    local moved = applyMode((CoopSettings ~= nil and CoopSettings.innRent) or "player")
    tes3mp.LogMessage(enumerations.log.INFO, "[InnRent] Rented rooms are " ..
        (mode == "shared" and "shared (" .. moved .. " rent globals worldwide)" or "personal"))
end)

customCommandHooks.registerCommand("innrent", function(pid, cmd)
    if not Players[pid]:IsAdmin() then
        tes3mp.SendMessage(pid, color.Red .. "Admin only.\n", false)
        return
    end
    if cmd[2] == "player" or cmd[2] == "shared" then
        local moved = applyMode(cmd[2])
        tes3mp.LogMessage(enumerations.log.INFO, "[InnRent] mode set to " .. mode .. " by " ..
            logicHandler.GetChatName(pid) .. " (" .. moved .. " rent globals moved)")
    end
    tes3mp.SendMessage(pid, "Rented rooms: " .. mode .. "\n", false)
end)
