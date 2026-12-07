local dkjson = require("dkjson")
local cjson
local cjsonExists = doesModuleExist("cjson")

if cjsonExists then
    cjson = require("cjson")
    cjson.encode_sparse_array(true)
    cjson.encode_invalid_numbers("null")
    cjson.encode_empty_table_as_object(false)
    cjson.decode_null_as_lightuserdata(false)
else
    tes3mp.LogMessage(enumerations.log.ERROR, "Could not find Lua CJSON! The decoding and encoding of JSON files will always use dkjson and be slower as a result.")
end

local jsonInterface = {}

jsonInterface.libraryMissingMessage = "No input/output library selected for JSON interface!"

-- Whether a file is written beside the previous one, then replaces it at once: it is never left truncated, even if the
-- server is killed. Far slower, so only for when the server stops.
jsonInterface.replacesFiles = false

-- How many times a file could not be written
jsonInterface.failedWrites = 0

function jsonInterface.setLibrary(ioLibrary)
    jsonInterface.ioLibrary = ioLibrary
end

-- Remove all text from before the actual JSON content starts
function jsonInterface.removeHeader(content)

    local closestBracketIndex

    local bracketIndex1 = content:find("\n%[")
    local bracketIndex2 = content:find("\n{")

    if bracketIndex1 and bracketIndex2 then
        closestBracketIndex = math.min(bracketIndex1, bracketIndex2)
    else
        closestBracketIndex = bracketIndex1 or bracketIndex2
    end

    return content:sub(closestBracketIndex)
end

-- Files that exist but couldn't be read: never written over, so that they can still be repaired
local unreadableFiles = {}

function jsonInterface.isUnreadable(fileName)
    return unreadableFiles[fileName] == true
end

local function decode(fileName, content)

    if cjsonExists then
        -- Lua CJSON does not support comments before the JSON data, so remove them if
        -- they are present
        if content:sub(1, 2) == "//" then
            content = jsonInterface.removeHeader(content)
        end

        local decodedContent
        local status, result = pcall(function() decodedContent = cjson.decode(content) end)

        if status then
            return decodedContent
        else
            tes3mp.LogMessage(enumerations.log.ERROR, "Could not load " .. fileName .. " using Lua CJSON " ..
                "due to improperly formatted JSON! Error:\n" .. result .. "\n" .. fileName .. " is being read " ..
                "via the slower dkjson instead.")
        end
    end

    return (dkjson.decode(content))
end

function jsonInterface.load(fileName)

    if jsonInterface.ioLibrary == nil then
        tes3mp.LogMessage(enumerations.log.ERROR, jsonInterface.libraryMissingMessage)
        return nil
    end

    local home = config.dataPath .. "/"
    local file = jsonInterface.ioLibrary.open(home .. fileName, 'r')

    if file ~= nil then
        -- io2 crashes when it reads an empty file
        local content = ""
        if file.size == nil or file:size() > 0 then content = file:read("*all") end
        file:close()

        local succeeded, data = pcall(decode, fileName, content)

        if not succeeded or (data == nil and content ~= "null") then
            unreadableFiles[fileName] = true
            tes3mp.LogMessage(enumerations.log.ERROR, "The file " .. fileName .. " is " .. (content == "" and "empty" or
                "damaged") .. ": it is kept as it is, until it is repaired or removed")
            return nil
        end

        unreadableFiles[fileName] = nil
        return data
    else
        return nil
    end
end


local function write(fileName, content)

    if jsonInterface.ioLibrary == nil then
        tes3mp.LogMessage(enumerations.log.ERROR, jsonInterface.libraryMissingMessage)
        return false
    end

    -- Checked before the file is opened, which empties it
    if type(content) ~= "string" then
        error("No content to write to " .. fileName .. ", which is left as it was")
    end

    local path = config.dataPath .. "/" .. fileName

    if unreadableFiles[fileName] and tes3mp.DoesFilePathExist(path) then
        tes3mp.LogMessage(enumerations.log.ERROR, "The damaged file " .. fileName .. " is not written over")
        return false
    end

    local temporaryPath = path .. ".tmp"
    local temporaryFile = jsonInterface.replacesFiles and jsonInterface.ioLibrary.open(temporaryPath, 'w+b')

    if temporaryFile then
        temporaryFile:write(content)
        temporaryFile:close()

        -- Checked by its size, as io2 doesn't tell whether it could write (and crashes when it reads an empty file)
        local size
        temporaryFile = jsonInterface.ioLibrary.open(temporaryPath, 'rb')

        if temporaryFile ~= nil then
            size = temporaryFile.size and temporaryFile:size() or temporaryFile:seek("end")
            temporaryFile:close()
        end

        if size ~= #content then
            tes3mp.LogMessage(enumerations.log.ERROR, "Could not write " .. fileName .. ", which is left as it was (is the " ..
                "disk full?)")
            return false
        end

        if tes3mp.RenameFilePath(temporaryPath, path) then return true end

        tes3mp.LogMessage(enumerations.log.WARN, "Could not replace " .. fileName .. ", which is written directly")
    end

    local file = jsonInterface.ioLibrary.open(path, 'w+b')

    if file ~= nil then
        file:write(content)
        file:close()
        if temporaryFile then os.remove(temporaryPath) end
        return true
    else
        tes3mp.LogMessage(enumerations.log.ERROR, "Could not write " .. fileName)
        return false
    end
end

function jsonInterface.writeToFile(fileName, content)
    -- Counted first, as an error may end it
    jsonInterface.failedWrites = jsonInterface.failedWrites + 1
    local succeeded = write(fileName, content)
    if succeeded then jsonInterface.failedWrites = jsonInterface.failedWrites - 1 end
    return succeeded
end

-- Save data to JSON in a slower but human-readable way, with identation and a specific order
-- to the keys, provided via dkjson
function jsonInterface.save(fileName, data, keyOrderArray)

    local content = dkjson.encode(data, { indent = true, keyorder = keyOrderArray })

    return jsonInterface.writeToFile(fileName, content)
end

-- Save data to JSON in a fast but minimized way, provided via Lua CJSON, ideal for large files
-- that need to be saved over and over
function jsonInterface.quicksave(fileName, data)

    if cjsonExists then
        local content = cjson.encode(data)
        return jsonInterface.writeToFile(fileName, content)
    else
        return jsonInterface.save(fileName, data)
    end
end

return jsonInterface
