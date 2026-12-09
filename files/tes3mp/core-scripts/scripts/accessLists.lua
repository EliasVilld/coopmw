-- Lists of the host about who comes in, kept in data/ and read again at each sign-in, so that the host may edit them by
-- hand while the server runs (the bans stay in data/banlist.json):
--  - allowlist.json: { "accounts": [ "name", ... ] }, the only accounts let in while config.useAllowList is true;
-- An account is named as the player types it to sign in; the case doesn't matter.

local accessLists = {}

local allowListFile = "allowlist.json"

-- The name of the account a name opens, as compared: "M. Bob" and "M, Bob" open the same one
local function normalize(name)
    return string.lower(fileHelper.fixFilename(name))
end

-- The content of a list, {} for a missing file, or nil if the file can't be read
local function load(fileName)
    local data = jsonInterface.load(fileName)
    if data == nil then
        if jsonInterface.isUnreadable(fileName) then return nil end
        return {}
    elseif type(data) ~= "table" then
        tes3mp.LogMessage(enumerations.log.ERROR, "The file " .. fileName .. " is not a JSON object: it is ignored")
        return nil
    end
    return data
end

-- The accounts of the allow list as written, or nil if it can't be read
local function loadAllowList()
    local data = load(allowListFile)
    if data == nil then return nil end
    if data.accounts == nil then data.accounts = {} end
    if type(data.accounts) ~= "table" then
        tes3mp.LogMessage(enumerations.log.ERROR, "accounts of " .. allowListFile .. " is not a list: it is ignored")
        return nil
    end
    return data.accounts
end

local function findIn(names, name)
    local wanted = normalize(name)
    for index, listed in ipairs(names) do
        if type(listed) == "string" and normalize(listed) == wanted then return index end
    end
    return nil
end

function accessLists.IsAllowListUsed()
    return config.useAllowList == true
end

-- Why this name may not sign in, or nil if it may. An allow list that can't be read lets nobody in.
function accessLists.GetSignInRefusal(name)
    if not accessLists.IsAllowListUsed() then return nil end

    local accounts = loadAllowList()
    if accounts == nil then
        return "The list of the players of this server cannot be read. Tell its administrator."
    elseif findIn(accounts, name) == nil then
        return name .. " is not on the list of the players of this server. Ask its administrator."
    end
    return nil
end

function accessLists.MaySignIn(name)
    return accessLists.GetSignInRefusal(name) == nil
end

function accessLists.IsAllowed(name)
    local accounts = loadAllowList()
    return accounts ~= nil and findIn(accounts, name) ~= nil
end

-- The accounts of the allow list, or nil if it can't be read
function accessLists.GetAllowList()
    return loadAllowList()
end

-- Add an account to the allow list, or remove it: returns whether it is done, and what to tell whoever asks
function accessLists.Allow(name)
    local accounts = loadAllowList()
    if accounts == nil then return false, allowListFile .. " cannot be read: repair it first." end
    if findIn(accounts, name) ~= nil then return false, name .. " is already on the allow list." end

    table.insert(accounts, name)
    if not jsonInterface.save(allowListFile, { accounts = accounts }) then
        return false, allowListFile .. " could not be written."
    end
    tes3mp.LogMessage(enumerations.log.INFO, name .. " added to the allow list")
    return true, name .. " is now on the allow list."
end

function accessLists.Disallow(name)
    local accounts = loadAllowList()
    if accounts == nil then return false, allowListFile .. " cannot be read: repair it first." end

    local index = findIn(accounts, name)
    if index == nil then return false, name .. " is not on the allow list." end

    -- Every spelling of the same account
    repeat
        table.remove(accounts, index)
        index = findIn(accounts, name)
    until index == nil

    if not jsonInterface.save(allowListFile, { accounts = accounts }) then
        return false, allowListFile .. " could not be written."
    end
    tes3mp.LogMessage(enumerations.log.INFO, name .. " removed from the allow list")
    return true, name .. " is no longer on the allow list."
end

return accessLists
