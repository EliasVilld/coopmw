-- [coop] AI settings (hello, fight, flee, alarm) of the actors changed by a script on a client: relayed to the other
-- players and kept in the data of the actor (objectData[uniqueIndex].aiSettings) for those who load its cell later
-- Client side: mwmp/AiSettingSync

local actorAiSettings = {}

local CHANNEL = "actor.aisetting"
local CHUNK = 40 -- lines per message

local SETTING_NAMES = { [0] = "hello", [1] = "fight", [2] = "flee", [3] = "alarm" }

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

    -- [coop] A setting for a cell unknown to the server is refused, neither relayed nor kept
    if not cellExists(cellDescription) then
        CoopChannel.warn(pid, "aisetting-cell", "[ActorAiSettings] setting for an unknown cell from " ..
            logicHandler.GetChatName(pid) .. " refused")
        tes3mp.LogMessage(enumerations.log.VERBOSE, "[ActorAiSettings] unknown cell: " ..
            string.sub(cellDescription, 1, 100))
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
