-- File of each account in the data/player folder (JSON backend). Account names ignore the case of ASCII letters only;
-- the file system of the server may ignore the case of other letters too, or refuse some names.
--
-- An account whose file exists keeps it, whatever its name, and a new account gets "<account>.json". When that name
-- opens the file of another account (names differing by the case of an accented letter, on Windows) or is not a usable file name, the new account gets
-- "account.<key>.json" instead: its name in lower case (ASCII letters), bytes other than a-z 0-9 space , _ ( ) -
-- written as %XX. No account name holds a period (fileHelper.fixFilename), so no other account can have that file.

local playerFiles = {}

local reservedNames = { con = true, prn = true, aux = true, nul = true, ["conin$"] = true, ["conout$"] = true }
for number = 1, 9 do
    reservedNames["com" .. number] = true
    reservedNames["lpt" .. number] = true
end

local function lowerAscii(text)
    return (string.gsub(text, "[A-Z]", function(letter) return string.char(string.byte(letter) + 32) end))
end

local function getSafeFileName(accountName)
    local key = string.gsub(lowerAscii(accountName), "[^a-z0-9 ,_()%-]", function(character)
        return string.format("%%%02X", string.byte(character))
    end)
    return "account." .. key .. ".json"
end

-- Whether a file opens at this name, asked to the library that would write it
local function opensFile(fileName)
    local file = jsonInterface.ioLibrary.open(config.dataPath .. "/player/" .. fileName, "r")
    if file == nil then return false end
    file:close()
    return true
end

-- Returns the file name of an account (as Player.accountName holds it) and whether that file exists
function playerFiles.Find(accountName)
    local folder = config.dataPath .. "/player/"
    local plainName = accountName .. ".json"
    local safeName = getSafeFileName(accountName)

    for _, fileName in ipairs({ plainName, safeName }) do
        local existing = tes3mp.GetCaseInsensitiveFilename(folder, fileName)
        if existing ~= "invalid" then return existing, true end
    end

    if accountName == "" or reservedNames[lowerAscii(accountName)] or string.find(accountName, "%c") then
        return safeName, false
    elseif string.find(accountName, "[\128-\255]") and opensFile(plainName) then
        return safeName, false
    end
    return plainName, false
end

return playerFiles
