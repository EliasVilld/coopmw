-- Cell files of the JSON backend: each cell has a canonical key, its file a safe name made from that key, and the
-- index data/cellIndex.json maps the key to the file, so no folder is searched by display name.
--
-- Key: "x, y" for an exterior cell; the OpenMW id of an interior cell in lower case (ASCII letters only, as OpenMW
-- compares ids; other UTF-8 bytes are kept as they are). A cell renamed by a mod or a translation is another cell.
-- File name: the key, with every byte other than a-z 0-9 space , ' _ ( ) - written as %XX, plus ".json".
--
-- Cell files of the old format (named after the display name) are moved to their new name once, when no index
-- of the current version exists; the index can be deleted at any time and is then rebuilt from the cell files.

local cellIndex = {}

cellIndex.version = 1
cellIndex.indexFile = "cellIndex.json"
cellIndex.entries = nil

local reservedNames = { con = true, prn = true, aux = true, nul = true }
for number = 1, 9 do
    reservedNames["com" .. number] = true
    reservedNames["lpt" .. number] = true
end

local maxBaseLength = 180

local function lowerAscii(text)
    return (string.gsub(text, "[A-Z]", function(letter) return string.char(string.byte(letter) + 32) end))
end

local function hashText(text)
    local hash = 5381
    for position = 1, #text do
        hash = (hash * 33 + string.byte(text, position)) % 4294967296
    end
    return string.format("%08x", hash)
end

local function getCellFolder()
    return config.dataPath .. "/cell/"
end

function cellIndex.GetKey(description)
    local gridX, gridY = string.match(description, "^(%-?%d+), ?(%-?%d+)$")
    if gridX ~= nil then
        return tostring(tonumber(gridX)) .. ", " .. tostring(tonumber(gridY))
    end
    return lowerAscii(description)
end

function cellIndex.GetSafeFileName(key)
    local name = string.gsub(key, "[^a-z0-9 ,'_()%-]", function(character)
        return string.format("%%%02X", string.byte(character))
    end)
    -- Windows drops trailing spaces and refuses device names
    name = string.gsub(name, " $", "%%20")
    if name == "" or reservedNames[name] then
        name = string.format("%%%02X", string.byte(name .. "_")) .. string.sub(name, 2)
    end
    if #name > maxBaseLength then
        name = string.sub(name, 1, maxBaseLength) .. "~" .. hashText(key)
    end
    return name .. ".json"
end

function cellIndex.Save()
    jsonInterface.quicksave(cellIndex.indexFile, { version = cellIndex.version, cells = cellIndex.entries })
end

function cellIndex.Migrate()
    local folder = getCellFolder()
    local fileNames = {}
    for index = 0, tes3mp.GetFolderFileCount(folder) - 1 do
        table.insert(fileNames, tes3mp.GetFolderFileName(index))
    end

    local kept, moved, skipped = 0, 0, 0
    for _, fileName in ipairs(fileNames) do
        if string.sub(lowerAscii(fileName), -5) == ".json" then
            local data = jsonInterface.load("cell/" .. fileName)
            local description = data ~= nil and data.entry ~= nil and data.entry.description or nil

            if type(description) ~= "string" then
                tes3mp.LogMessage(enumerations.log.WARN, "[cellIndex] cell/" .. fileName ..
                    " has no cell description, left as it is")
                skipped = skipped + 1
            else
                local key = cellIndex.GetKey(description)
                local target = cellIndex.GetSafeFileName(key)

                if cellIndex.entries[key] ~= nil then
                    tes3mp.LogMessage(enumerations.log.WARN, "[cellIndex] cell/" .. fileName .. " is another file for " ..
                        "cell " .. description .. " (kept: cell/" .. cellIndex.entries[key] .. "), left as it is")
                    skipped = skipped + 1
                elseif fileName == target then
                    cellIndex.entries[key] = target
                    kept = kept + 1
                elseif lowerAscii(fileName) ~= lowerAscii(target) and tes3mp.DoesFilePathExist(folder .. target) then
                    -- The file at the target name belongs to the same cell and comes later in the list
                    tes3mp.LogMessage(enumerations.log.WARN, "[cellIndex] cell/" .. fileName .. " is another file for " ..
                        "cell " .. description .. " (kept: cell/" .. target .. "), left as it is")
                    skipped = skipped + 1
                elseif tes3mp.RenameFilePath(folder .. fileName, folder .. target) then
                    cellIndex.entries[key] = target
                    moved = moved + 1
                else
                    tes3mp.LogMessage(enumerations.log.WARN, "[cellIndex] cell/" .. fileName ..
                        " could not be renamed to " .. target .. ", kept under its old name")
                    cellIndex.entries[key] = fileName
                    kept = kept + 1
                end
            end
        end
    end

    tes3mp.LogMessage(enumerations.log.INFO, "[cellIndex] Cell index built: " .. kept .. " kept, " .. moved ..
        " renamed, " .. skipped .. " left as they are")
end

function cellIndex.Load()
    if cellIndex.entries ~= nil then return end

    local data = nil
    if tes3mp.DoesFilePathExist(config.dataPath .. "/" .. cellIndex.indexFile) then
        data = jsonInterface.load(cellIndex.indexFile)
    end

    if data ~= nil and data.version == cellIndex.version and type(data.cells) == "table" then
        cellIndex.entries = data.cells
        return
    end

    cellIndex.entries = {}
    cellIndex.Migrate()
    cellIndex.Save()
end

-- Returns the file name of a cell key and whether that file exists
function cellIndex.GetFileName(key)
    cellIndex.Load()

    local fileName = cellIndex.entries[key]
    if fileName ~= nil then
        return fileName, tes3mp.DoesFilePathExist(getCellFolder() .. fileName)
    end

    -- A file at the safe name missing from the index (index edited by hand) is adopted, never overwritten
    fileName = cellIndex.GetSafeFileName(key)
    if tes3mp.DoesFilePathExist(getCellFolder() .. fileName) then
        cellIndex.Add(key, fileName)
        return fileName, true
    end
    return fileName, false
end

function cellIndex.Add(key, fileName)
    cellIndex.Load()
    if cellIndex.entries[key] ~= fileName then
        cellIndex.entries[key] = fileName
        cellIndex.Save()
    end
end

return cellIndex
