-- Lists of the host about who comes in, kept in data/ and read again at each sign-in, so that the host may edit them by
-- hand while the server runs (the bans stay in data/banlist.json):
--  - allowlist.json: { "accounts": [ "name", ... ] }, the only accounts let in while config.useAllowList is true;
--  - ranks.json: { "accounts": { "name": "owner", ... } }, the rank given to an account at each sign-in (player,
--    moderator, admin or owner), whatever its own file says. An account not listed keeps the rank of its file.
-- An account is named as the player types it to sign in; the case doesn't matter.

local accessLists = {}

local allowListFile = "allowlist.json"
local ranksFile = "ranks.json"

accessLists.ranks = { player = 0, moderator = 1, admin = 2, owner = 3 }
accessLists.rankNames = {}
for name, rank in pairs(accessLists.ranks) do accessLists.rankNames[rank] = name end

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

-- The ranks of the list, by account as written, or nil if it can't be read
local function loadRanks()
    local data = load(ranksFile)
    if data == nil then return nil end
    if data.accounts == nil then data.accounts = {} end
    if type(data.accounts) ~= "table" then
        tes3mp.LogMessage(enumerations.log.ERROR, "accounts of " .. ranksFile .. " is not an object: it is ignored")
        return nil
    end
    return data.accounts
end

-- The keys of the ranks that name this account (several spellings may)
local function findRankKeys(ranks, name)
    local wanted = normalize(name)
    local keys = {}
    for key in pairs(ranks) do
        if type(key) == "string" and normalize(key) == wanted then table.insert(keys, key) end
    end
    return keys
end

-- The ranks declared by the host, by account as written, or nil if the file can't be read
function accessLists.GetRanks()
    return loadRanks()
end

-- The rank (number) the host declared for this account, or nil
function accessLists.GetDeclaredRank(name)
    local ranks = loadRanks()
    if ranks == nil then return nil end
    for _, key in ipairs(findRankKeys(ranks, name)) do
        local rank = accessLists.ranks[ranks[key]]
        if rank ~= nil then return rank end
        tes3mp.LogMessage(enumerations.log.ERROR, "The rank of " .. key .. " in " .. ranksFile .. " is unknown: " ..
            tostring(ranks[key]))
    end
    return nil
end

-- Declare the rank of an account, by its name (player, moderator, admin or owner): a player is no longer listed, and
-- keeps the rank of its file. Returns whether it is done, and why not.
function accessLists.DeclareRank(name, rankName)
    if accessLists.ranks[rankName] == nil then return false, "the rank is player, moderator, admin or owner" end

    local ranks = loadRanks()
    if ranks == nil then return false, ranksFile .. " cannot be read: repair it first" end

    for _, key in ipairs(findRankKeys(ranks, name)) do ranks[key] = nil end
    if rankName ~= "player" then ranks[name] = rankName end

    if not jsonInterface.save(ranksFile, { accounts = ranks }) then
        return false, ranksFile .. " could not be written"
    end
    return true
end

-- Gives a player who signs in the rank the host declared; returns whether it changed
function accessLists.ApplyRank(player)
    local rank = accessLists.GetDeclaredRank(player.accountName)
    if rank == nil or player.data.settings.staffRank == rank then return false end

    tes3mp.LogMessage(enumerations.log.INFO, "- Rank of " .. player.accountName .. " set to " ..
        accessLists.rankNames[rank] .. " by " .. ranksFile)
    player.data.settings.staffRank = rank
    return true
end

return accessLists
