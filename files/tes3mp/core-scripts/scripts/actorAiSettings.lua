-- [coop] AI settings (hello, fight, flee, alarm) of the actors changed by a script on a client: relayed to the other
-- players and kept in the data of the actor (objectData[uniqueIndex].aiSettings) for those who load its cell later
-- Client side: mwmp/AiSettingSync
-- [coop] A setting for a cell that the server does not know yet (never loaded by anyone, no data file) waits in a
-- bounded store (data/custom/aisettingspending.json), and goes into the cell when it is loaded for the first time

local actorAiSettings = {}

local CHANNEL = "actor.aisetting"
local CHUNK = 40 -- lines per message

local SETTING_NAMES = { [0] = "hello", [1] = "fight", [2] = "flee", [3] = "alarm" }

-- [coop] Store of the settings waiting for their cell: { [cell key (cellIndex.GetKey)] = { [uniqueIndex] = {
-- refId = ..., aiSettings = { fight = 77, ... } } } }. The names come from clients: bounded in entries (one per
-- actor) and size
local PENDING_FILE = "custom/aisettingspending.json"
local PENDING_MAX_ENTRIES = 500
local PENDING_MAX_BYTES = 65536
local PENDING_MAX_NAME = 200 -- characters of a cell description or a refId

local pending = nil
local pendingEntries = 0
local pendingBytes = 0

local function entrySize(cellKey, uniqueIndex, refId)
    return #cellKey + #uniqueIndex + #refId + 64 -- the four settings and the JSON around them
end

local function loadPending()
    if pending == nil then
        pending = jsonInterface.load(PENDING_FILE) or {}
        pendingEntries, pendingBytes = 0, 0
        for cellKey, actors in pairs(pending) do
            for uniqueIndex, actor in pairs(actors) do
                pendingEntries = pendingEntries + 1
                pendingBytes = pendingBytes + entrySize(cellKey, uniqueIndex, actor.refId or "")
            end
        end
    end
    return pending
end

local function savePending()
    jsonInterface.quicksave(PENDING_FILE, pending)
end

-- Keeps a setting for a cell unknown to the server: nil when the store is full, else whether the value changed
local function addPending(cellDescription, uniqueIndex, refId, setting, value)
    local store = loadPending()
    local cellKey = cellIndex.GetKey(cellDescription)
    local actors = store[cellKey]
    local actor = actors ~= nil and actors[uniqueIndex] or nil

    if actor == nil then
        local size = entrySize(cellKey, uniqueIndex, refId)
        if pendingEntries >= PENDING_MAX_ENTRIES or pendingBytes + size > PENDING_MAX_BYTES then return nil end
        if actors == nil then
            actors = {}
            store[cellKey] = actors
        end
        actor = { refId = refId, aiSettings = {} }
        actors[uniqueIndex] = actor
        pendingEntries = pendingEntries + 1
        pendingBytes = pendingBytes + size
    end

    local changed = actor.refId ~= refId or actor.aiSettings[SETTING_NAMES[setting]] ~= value
    actor.refId = refId
    actor.aiSettings[SETTING_NAMES[setting]] = value
    if changed then savePending() end
    return changed
end

-- [coop] Whether a cell exists on the server: loaded, or with a data file. The name comes from a client, so a cell
-- unknown to the server is never loaded (loading it would create its data file)
local function cellExists(cellDescription)
    return LoadedCells[cellDescription] ~= nil or Cell(cellDescription):HasEntry()
end

-- Runs a function on an existing cell, loaded for the time of the call when it is not yet (never for a
-- cell unknown to the server)
local function withCell(cellDescription, callback)

    if not cellExists(cellDescription) then return end

    local useTemporaryLoad = LoadedCells[cellDescription] == nil

    if useTemporaryLoad then logicHandler.LoadCell(cellDescription) end

    callback(LoadedCells[cellDescription])

    if useTemporaryLoad then logicHandler.UnloadCell(cellDescription) end
end

local function saveSetting(cell, uniqueIndex, refId, setting, value)

    cell:InitializeObjectData(uniqueIndex, refId)

    local object = cell.data.objectData[uniqueIndex]
    object.aiSettings = object.aiSettings or {}
    object.aiSettings[SETTING_NAMES[setting]] = value
    cell:QuicksaveToDrive()
end

-- [coop] Called by logicHandler.LoadCell when a cell is created (no data file yet): moves the settings waiting for it
-- into its data, before it is sent to the player who loads it
function actorAiSettings.OnCellCreated(cell, cellDescription)

    local cellKey = cellIndex.GetKey(cellDescription)
    local actors = loadPending()[cellKey]
    if actors == nil then return end

    for uniqueIndex, actor in pairs(actors) do
        cell:InitializeObjectData(uniqueIndex, actor.refId)
        local object = cell.data.objectData[uniqueIndex]
        object.aiSettings = object.aiSettings or {}
        for name, value in pairs(actor.aiSettings) do object.aiSettings[name] = value end
        pendingEntries = pendingEntries - 1
        pendingBytes = pendingBytes - entrySize(cellKey, uniqueIndex, actor.refId or "")
    end

    tes3mp.LogMessage(enumerations.log.VERBOSE, "[ActorAiSettings] waiting settings applied to " .. cellDescription)
    pending[cellKey] = nil
    cell:QuicksaveToDrive()
    savePending()
end

CoopChannel.registerHandler(CHANNEL, function(pid, payload)

    if Players[pid] == nil or not Players[pid]:IsLoggedIn() then return end

    local cellDescription, uniqueIndex, refId, setting, value =
        string.match(payload, "^([^\t\n]+)\t(%d+%-%d+)\t([^\t\n]+)\t(%d+)\t(%-?%d+)$")

    setting = tonumber(setting)
    value = tonumber(value)

    if SETTING_NAMES[setting] == nil then
        CoopChannel.warn(pid, "aisetting", "[ActorAiSettings] malformed message from " ..
            logicHandler.GetChatName(pid) .. " ignored")
        return
    end

    -- [coop] A setting for a cell unknown to the server is never relayed, and never creates the cell: it waits in
    -- the bounded store for the first load of that cell (refused when the store is full or the names too long)
    if not cellExists(cellDescription) then
        local changed = nil
        if #cellDescription <= PENDING_MAX_NAME and #refId <= PENDING_MAX_NAME then
            changed = addPending(cellDescription, uniqueIndex, refId, setting, value)
        end
        if changed ~= nil then
            -- A line for a value that changes, none when a script sets again the value already waiting
            if changed then
                tes3mp.LogMessage(enumerations.log.INFO, "[ActorAiSettings] " .. SETTING_NAMES[setting] .. " of " ..
                    refId .. " " .. uniqueIndex .. " = " .. value .. " waits for " ..
                    string.sub(cellDescription, 1, 100) .. " (" .. logicHandler.GetChatName(pid) .. ")")
            end
        else
            CoopChannel.warn(pid, "aisetting-cell", "[ActorAiSettings] setting for an unknown cell from " ..
                logicHandler.GetChatName(pid) .. " refused (store of waiting settings full, or names too long)")
            tes3mp.LogMessage(enumerations.log.VERBOSE, "[ActorAiSettings] unknown cell: " ..
                string.sub(cellDescription, 1, 100))
        end
        return
    end

    tes3mp.LogMessage(enumerations.log.VERBOSE, "[ActorAiSettings] " .. SETTING_NAMES[setting] .. " of " .. refId ..
        " " .. uniqueIndex .. " = " .. value .. " (" .. logicHandler.GetChatName(pid) .. ")")

    CoopChannel.sendToOthers(pid, CHANNEL, table.concat({ uniqueIndex, refId, setting, value }, "\t"))

    withCell(cellDescription, function(cell)
        local object = cell.data.objectData[uniqueIndex]

        -- The data of an actor that left this cell is in the one it went to
        if object ~= nil and object.cellChangeTo ~= nil and object.cellChangeTo ~= cellDescription then
            withCell(object.cellChangeTo, function(newCell)
                saveSetting(newCell, uniqueIndex, refId, setting, value)
            end)
        else
            saveSetting(cell, uniqueIndex, refId, setting, value)
        end
    end)
end)

-- Sends a player the settings kept for the actors of a cell, or for these actors only
function actorAiSettings.Load(pid, objectData, uniqueIndexArray)

    local lines = {}

    local function flush()
        if #lines > 0 then CoopChannel.send(pid, CHANNEL, table.concat(lines, "\n")) end
        lines = {}
    end

    local function add(uniqueIndex, object)
        if object == nil or object.aiSettings == nil or object.refId == nil then return end

        for setting, name in pairs(SETTING_NAMES) do
            local value = object.aiSettings[name]
            if value ~= nil then
                table.insert(lines, table.concat({ uniqueIndex, object.refId, setting, value }, "\t"))
            end
        end

        if #lines >= CHUNK then flush() end
    end

    if uniqueIndexArray ~= nil then
        for _, uniqueIndex in pairs(uniqueIndexArray) do add(uniqueIndex, objectData[uniqueIndex]) end
    else
        for uniqueIndex, object in pairs(objectData) do add(uniqueIndex, object) end
    end

    flush()
end

return actorAiSettings
