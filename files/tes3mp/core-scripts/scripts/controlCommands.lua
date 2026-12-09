-- Commands of the host's tools (tes3mp-host-cli), received from this computer only, by someone who can read the token of
-- the server: they need no rank. The server itself answers hello, status and stop.
--
-- A script may add its own: controlCommands.Register("name", function(arguments) ... end), given the arguments as texts
-- by name, and returning a result (any value JSON can hold), or nil and why it is refused. Never run code, open a file or
-- start a program named by the arguments.

local dkjson = require("dkjson")

local controlCommands = {}

local commands = {}

local ranks = accessLists.ranks
local rankNames = accessLists.rankNames

function controlCommands.Register(name, callback)
    commands[name] = callback
end

function controlCommands.Handle(name, encodedArguments)

    local callback = commands[name]

    if callback == nil then
        tes3mp.AnswerControlCommand(false, "unknown command")
        return
    end

    local arguments = dkjson.decode(encodedArguments) or {}
    local context = "command " .. name .. " of the control channel"
    tes3mp.LogMessage(enumerations.log.INFO, "Running " .. context)

    -- An error is contained even if those of other scripts aren't: it is only told to the host
    local succeeded, result, refusal = xpcall(function() return callback(arguments) end, function(err)
        tes3mp.LogScriptError(context, debug.traceback(tostring(err), 2))
    end)

    if not succeeded then
        tes3mp.AnswerControlCommand(false, "the command failed, see the log of the server")
    elseif refusal ~= nil then
        tes3mp.AnswerControlCommand(false, refusal)
    else
        tes3mp.AnswerControlCommand(true, result == nil and "null" or dkjson.encode(result))
    end
end

-- A text without control characters, or nil if it is missing or empty
local function getText(arguments, name)
    local text = arguments[name]
    if type(text) ~= "string" then return nil end
    text = text:gsub("%c", " ")
    if text:match("^%s*$") then return nil end
    return text
end

-- The player of an account, online or not, or nil and why
local function getPlayer(arguments)

    local name = getText(arguments, "account")
    if name == nil then return nil, "no account given" end

    local player = logicHandler.GetPlayerByName(name)

    if player == nil then
        return nil, "no account named " .. name
    elseif player.loadFailed then
        return nil, "the file of " .. name .. " is damaged"
    end

    return player
end

local function isOnline(player)
    return player.pid ~= nil and Players[player.pid] == player and player:IsLoggedIn()
end

controlCommands.Register("players", function()

    local result = {}

    for pid, player in pairs(Players) do
        if player:IsLoggedIn() then
            table.insert(result, { pid = pid, account = player.accountName, character = player.name,
                ip = tes3mp.GetIP(pid), cell = tes3mp.GetCell(pid), rank = rankNames[player.data.settings.staffRank],
                minutes = math.floor(os.difftime(os.time(), player.data.timestamps.lastLogin) / 60) })
        end
    end

    table.sort(result, function(left, right) return left.pid < right.pid end)
    return result
end)

controlCommands.Register("accounts", function()

    local folder = config.dataPath .. "/player/"
    local fileNames = {}

    -- Listed first: the folder listed is kept by the server, and may change while files are read
    for index = 0, tes3mp.GetFolderFileCount(folder) - 1 do
        table.insert(fileNames, tes3mp.GetFolderFileName(index))
    end

    local online = {}

    for _, player in pairs(Players) do
        if isOnline(player) then online[player.accountFile] = player end
    end

    local result = {}

    for _, fileName in ipairs(fileNames) do
        if string.lower(string.sub(fileName, -5)) == ".json" then

            local data = online[fileName] and online[fileName].data or jsonInterface.load("player/" .. fileName)

            if type(data) ~= "table" or type(data.login) ~= "table" or type(data.login.name) ~= "string" then
                table.insert(result, { account = string.sub(fileName, 1, -6), damaged = true })
            else
                table.insert(result, { account = data.login.name, character = (data.character or {}).name,
                    level = (data.stats or {}).level, rank = rankNames[(data.settings or {}).staffRank],
                    lastLogin = (data.timestamps or {}).lastLogin, online = online[fileName] ~= nil,
                    banned = logicHandler.IsPlayerNameBanned(data.login.name) })
            end
        end
    end

    table.sort(result, function(left, right) return string.lower(left.account) < string.lower(right.account) end)
    return result
end)

controlCommands.Register("say", function(arguments)

    local text = getText(arguments, "text")
    if text == nil then return nil, "no text given" end

    for pid, player in pairs(Players) do
        if player:IsLoggedIn() then
            tes3mp.SendMessage(pid, color.Warning .. "[Server] " .. color.Default .. text .. "\n", false)
        end
    end
end)

controlCommands.Register("kick", function(arguments)

    local player, refusal = getPlayer(arguments)

    if player == nil then
        return nil, refusal
    elseif not isOnline(player) then
        return nil, player.accountName .. " is not in the game"
    end

    tes3mp.SendMessage(player.pid, logicHandler.GetChatName(player.pid) .. " was kicked from the server by its host.\n",
        true)
    player:Kick()
end)

controlCommands.Register("ban", function(arguments)

    local name = getText(arguments, "account")
    if name == nil then return nil, "no account given" end

    local succeeded, message = logicHandler.BanAccount(name)
    if not succeeded then return nil, message end

    local player = logicHandler.GetPlayerByName(name)

    if isOnline(player) then
        tes3mp.SendMessage(player.pid, logicHandler.GetChatName(player.pid) ..
            " was banned from the server by its host.\n", true)
        player:Kick(true)
    end
end)

controlCommands.Register("unban", function(arguments)

    local name = getText(arguments, "account")
    if name == nil then return nil, "no account given" end

    local succeeded, message = logicHandler.UnbanAccount(name)
    if not succeeded then return nil, message end
end)

-- An IPv4 address, or nil and why
local function getAddress(arguments)

    local address = getText(arguments, "ip")
    local parts = { string.match(address or "", "^(%d+)%.(%d+)%.(%d+)%.(%d+)$") }

    for _, part in ipairs(parts) do
        if tonumber(part) > 255 then parts = {} end
    end

    if #parts ~= 4 then return nil, "not an IP address" end
    return address
end

controlCommands.Register("banip", function(arguments)

    local address, refusal = getAddress(arguments)

    if address == nil then
        return nil, refusal
    elseif tableHelper.containsValue(banList.ipAddresses, address) then
        return nil, address .. " was already banned"
    end

    table.insert(banList.ipAddresses, address)
    SaveBanList()
    tes3mp.BanAddress(address)

    for pid, player in pairs(tableHelper.shallowCopy(Players)) do
        if isOnline(player) and tes3mp.GetIP(pid) == address then player:Kick() end
    end
end)

controlCommands.Register("unbanip", function(arguments)

    local address, refusal = getAddress(arguments)

    if address == nil then
        return nil, refusal
    elseif not tableHelper.containsValue(banList.ipAddresses, address) then
        return nil, address .. " is not banned"
    end

    tableHelper.removeValue(banList.ipAddresses, address)
    SaveBanList()
    tes3mp.UnbanAddress(address)
end)

controlCommands.Register("banlist", function()
    return { accounts = banList.playerNames, ips = banList.ipAddresses }
end)

-- The allow list: an account may be added before it exists, so that its player can create it
controlCommands.Register("allow", function(arguments)

    local name = getText(arguments, "account")
    if name == nil then return nil, "no account given" end

    local succeeded, message = accessLists.Allow(name)
    if not succeeded then return nil, message end
end)

controlCommands.Register("disallow", function(arguments)

    local name = getText(arguments, "account")
    if name == nil then return nil, "no account given" end

    local succeeded, message = accessLists.Disallow(name)
    if not succeeded then return nil, message end

    -- The same as a ban while the list is used: a player in the game leaves it
    local player = accessLists.IsAllowListUsed() and logicHandler.GetPlayerByName(name)

    if player and isOnline(player) then
        tes3mp.SendMessage(player.pid, logicHandler.GetChatName(player.pid) ..
            " was removed from the players of the server by its host.\n", true)
        player:Kick()
    end
end)

controlCommands.Register("allowlist", function()
    local accounts = accessLists.GetAllowList()
    if accounts == nil then return nil, "allowlist.json cannot be read: repair it first" end
    return { used = accessLists.IsAllowListUsed(), accounts = accounts }
end)

controlCommands.Register("ranks", function()
    local declared = accessLists.GetRanks()
    if declared == nil then return nil, "ranks.json cannot be read: repair it first" end
    local result = {}
    for account, rank in pairs(declared) do table.insert(result, { account = account, rank = rank }) end
    table.sort(result, function(left, right) return string.lower(left.account) < string.lower(right.account) end)
    return result
end)

controlCommands.Register("setrank", function(arguments)

    local rank = ranks[arguments.rank or ""]
    if rank == nil then return nil, "the rank is player, moderator, admin or owner" end

    local player, refusal = getPlayer(arguments)
    if player == nil then return nil, refusal end

    -- Declared in ranks.json, which wins over the file of the player at each sign-in
    local declared, problem = accessLists.DeclareRank(player.accountName, arguments.rank)
    if not declared then return nil, problem end

    player.data.settings.staffRank = rank
    player:QuicksaveToDrive()
    tes3mp.LogMessage(enumerations.log.INFO, player.accountName .. " now has the rank of " .. arguments.rank)

    if isOnline(player) then
        tes3mp.SendMessage(player.pid, "Your rank is now: " .. arguments.rank .. ".\n", false)
    end
end)

-- The code is only in this answer: never log it
controlCommands.Register("resetpassword", function(arguments)
    local player, refusal = getPlayer(arguments)
    if player == nil then return nil, refusal end
    return { code = passwordReset.Start(player), minutes = passwordReset.validTime / 60 }
end)

for _, kind in ipairs({ "shutdown", "restart" }) do
    controlCommands.Register(kind, function(arguments)
        return nil, serverStop.Start(kind, arguments.delay)
    end)
end

-- Also run by the server before it copies the data for a backup
controlCommands.Register("save", function()
    if not eventHandler.SaveAll() then return nil, "something could not be saved, see the log of the server" end
end)

controlCommands.Register("cancel", function()
    if not serverStop.Cancel() then return nil, "the server is not about to stop" end
end)

controlCommands.Register("settings", function()
    return serverSettings.Describe()
end)

controlCommands.Register("set", function(arguments)
    return serverSettings.Set(arguments.key, arguments.value)
end)

controlCommands.Register("unset", function(arguments)
    return serverSettings.Unset(arguments.key)
end)

-- Events

local joinedAccounts = {}

local function sendEvent(name, account)
    tes3mp.SendControlEvent(dkjson.encode({ event = name, account = account }))
end

customEventHooks.registerHandler("OnPlayerAuthentified", function(eventStatus, pid)
    if Players[pid] ~= nil and joinedAccounts[pid] ~= Players[pid].accountName then
        joinedAccounts[pid] = Players[pid].accountName
        sendEvent("playerJoined", joinedAccounts[pid])
    end
end)

customEventHooks.registerHandler("OnPlayerDisconnect", function(eventStatus, pid)
    if joinedAccounts[pid] ~= nil then
        sendEvent("playerLeft", joinedAccounts[pid])
        joinedAccounts[pid] = nil
    end
end)

return controlCommands
