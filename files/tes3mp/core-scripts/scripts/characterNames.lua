-- Names of the characters shown in game, apart from the accounts. One account has one character; the account (the
-- name signed in with, the file of the player) never changes, the character keeps the account's name unless its
-- player chose another one at character creation.
-- Account names and character names share one namespace, case aside: a character name is no other player's account
-- or character, and a new account takes no other player's character name. The character names that differ from
-- their account are kept in data/characterNames.json (lower case name -> { account, name }).

local characterNames = {}

local fileName = "characterNames.json"

-- Read at each use (a small file, changed by hand or by tools while the server runs)
local function load()
    return jsonInterface.load(fileName) or {}
end

local function save(names)
    jsonInterface.save(fileName, names)
end

-- The account owning a character name other than its own, or nil
function characterNames.GetOwner(name)
    local entry = load()[string.lower(name)]
    if entry ~= nil then return entry.account end
    return nil
end

-- The character name of an account when it differs from the account, or nil
function characterNames.GetNameOf(accountName)
    for _, entry in pairs(load()) do
        if string.lower(entry.account) == string.lower(accountName) then return entry.name end
    end
    return nil
end

-- Whether another account already uses this name, as its account or as its character
function characterNames.IsTakenByOther(name, accountName)
    local lowerName = string.lower(name)
    if accountName ~= nil and lowerName == string.lower(accountName) then return false end
    local owner = characterNames.GetOwner(name)
    if owner ~= nil and (accountName == nil or string.lower(owner) ~= string.lower(accountName)) then return true end
    -- A name may open the player's own account without being written the same ("M. Bob", account "M, Bob")
    local isOwnAccount = accountName ~= nil and string.lower(fileHelper.fixFilename(name)) == string.lower(accountName)
    if not isOwnAccount and logicHandler.GetPlayerByName(name) ~= nil then return true end
    for _, player in pairs(Players) do
        if player.name ~= nil and string.lower(player.name) == lowerName and
            (accountName == nil or string.lower(player.accountName) ~= string.lower(accountName)) then
            return true
        end
    end
    return false
end

-- Why this character name cannot be used by this account, or nil if it can
function characterNames.GetRefusal(name, accountName)
    if name == nil or name == "" or string.len(name) > 31 then
        return "Character names have 1 to 31 characters."
    elseif not logicHandler.IsNameAllowed(name) then
        return "The name " .. name .. " is not allowed on this server."
    elseif logicHandler.IsPlayerNameBanned(name) then
        return "The name " .. name .. " is not allowed on this server."
    elseif characterNames.IsTakenByOther(name, accountName) then
        return "The name " .. name .. " is already taken on this server."
    end
    return nil
end

-- Records the character name of an account (its own name: no entry)
function characterNames.Set(accountName, name)
    local names = load()
    for key, entry in pairs(names) do
        if string.lower(entry.account) == string.lower(accountName) then names[key] = nil end
    end
    if string.lower(name) ~= string.lower(accountName) then
        names[string.lower(name)] = { account = accountName, name = name }
    end
    save(names)
end

-- "Mira [rogue42]" when the character name differs from the account, else the name alone (logs, admins)
function characterNames.Describe(name, accountName)
    if accountName == nil or name == nil or string.lower(name) == string.lower(accountName) then
        return tostring(name or accountName)
    end
    return name .. " [" .. accountName .. "]"
end

return characterNames
