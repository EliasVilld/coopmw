-- Accounts created from each address (IP), to limit how many one address may create (config.maxAccountsPerAddress,
-- 0: no limit). One account has one character, so a player could otherwise multiply them. The address an account was
-- created from is kept in its file (login.creationAddress) and in data/accountAddresses.json (address -> account
-- names), read at each use; an account whose file is gone (removed by an admin) no longer counts.
-- Known limit: players of one household or behind one VPN share an address.

local accountAddresses = {}

local fileName = "accountAddresses.json"

local function load()
    return jsonInterface.load(fileName) or {}
end

local function save(addresses)
    jsonInterface.save(fileName, addresses)
end

local function accountExists(accountName)
    local lowerName = string.lower(accountName)
    for _, player in pairs(Players) do
        if player.accountName ~= nil and string.lower(player.accountName) == lowerName then return true end
    end
    return tes3mp.GetCaseInsensitiveFilename(config.dataPath .. "/player/",
        fileHelper.fixFilename(accountName) .. ".json") ~= "invalid"
end

-- The limit of the server, 0 meaning none
function accountAddresses.GetLimit()
    local limit = tonumber(config.maxAccountsPerAddress) or 0
    if limit < 0 then return 0 end
    return math.floor(limit)
end

-- How many existing accounts were created from this address
function accountAddresses.Count(address)
    local count = 0
    for _, accountName in ipairs(load()[address] or {}) do
        if accountExists(accountName) then count = count + 1 end
    end
    return count
end

-- Why this address cannot create one more account, or nil if it can; pending: creations from this address being
-- signed in right now
function accountAddresses.GetRefusal(address, pending)
    local limit = accountAddresses.GetLimit()
    if limit == 0 or address == nil or address == "" then return nil end
    if accountAddresses.Count(address) + (pending or 0) >= limit then
        return "Too many characters created from your address on this server (at most " .. limit .. ")."
    end
    return nil
end

-- Records the address an account was created from, in the index and in the player's file
function accountAddresses.Record(player, address)
    if address == nil or address == "" then return end
    player.data.login.creationAddress = address
    local addresses = load()
    local accounts = addresses[address] or {}
    local lowerName = string.lower(player.accountName)
    for _, accountName in ipairs(accounts) do
        if string.lower(accountName) == lowerName then return end
    end
    table.insert(accounts, player.accountName)
    addresses[address] = accounts
    save(addresses)
end

return accountAddresses
