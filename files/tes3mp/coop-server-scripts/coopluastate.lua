-- Lua mod state kept online, on the coop channel (custom/coopchannel.lua, channel
-- "lua.state"). Online there is no saved game, so the coop 0.52 client captures the onSave data of the Lua mods
-- itself (apps/openmw/mwmp/LuaState) and restores it with onLoad after the login:
--   - PLAYER scripts (personal state: settings, pins, marks) stay on the player's machine, never sent here,
--     except the ones listed in CoopSettings.luaStateServerScripts (game progression), kept here per account;
--   - GLOBAL scripts (shared game state) are kept here, one copy for the world, written by the host only: the
--     first coop client that asked for its state and is still connected (each client runs its own copy of the
--     global scripts, only one of them may be the reference).
-- Messages (payloads are opaque base64 chunks of the client's binary format):
--   client -> server: "get"                                 asks for its state once logged in
--                     "put <player|global> <seq> <i>/<n> <chunk>"  one chunk of a new state
--   server -> client: "host <0|1>"                          is this client the host (sent again on a change)
--                     "period <seconds>"                    capture period (sent again on a change)
--                     "scripts <path>;<path>..."            CoopSettings.luaStateServerScripts
--                     "data <player|global> <i>/<n> <chunk>", then "end"   answer to "get"
--                     "reset <local|server> <path>"         /luastatereset: drop this script's kept state
-- Capture period: CoopSettings.luaStateSavePeriod, in minutes (default 1); admin command /luastateperiod [minutes]
-- (until the next server restart). Server scripts: CoopSettings.luaStateServerScripts; admin command
-- /luastatescripts [path;path... | none] (until the next server restart, sent to the clients that log in afterwards).
-- Reset: /luastatereset <path> drops the player's own kept state of one script (its local file, on its
-- machine); /luastatereset server <path> (admin) drops the state kept here (global, and players' server scripts):
-- every coop client leaves the path out of its captures until its next connection, the host sends the global state
-- again without it. The mod starts again from onInit at the next connection.
-- Storage: data/custom/coopluastate.json ({ global = b64, players = { [account] = b64 } }).
-- Bounds of a "put": 1 <= i <= n <= MAX_CHUNKS, each chunk at most CHUNK characters, so a kept state is at most
-- MAX_CHUNKS * CHUNK characters; a chunk out of bounds is ignored with a warning (the state is not saved).
-- The client does not send a bigger state (apps/openmw/mwmp/LuaState.cpp, MaxChunks and ChunkSize): keep them equal.

local FILE = "custom/coopluastate.json"
local CHANNEL = "lua.state"
local CHUNK = 3000
local MAX_CHUNKS = 64

local data = nil
local periodOverride = nil -- minutes, set by /luastateperiod
local scriptsOverride = nil -- list of paths, set by /luastatescripts
local order = {}    -- pids in the order they asked for their state (coop clients); order[1] is the host
local pending = {}  -- pending[pid][kind] = { seq, n, parts, count }

local function load()
    if data == nil then
        data = jsonInterface.load(FILE) or {}
        data.players = data.players or {}
    end
    return data
end

local function save()
    jsonInterface.quicksave(FILE, data)
end

local function accountKey(pid)
    return string.lower(Players[pid].accountName)
end

local function name(pid)
    return Players[pid] ~= nil and Players[pid].accountName or tostring(pid)
end

local function host()
    return order[1]
end

local function sendChunks(pid, kind, b64)
    if b64 == nil or b64 == "" then return end
    local n = math.ceil(#b64 / CHUNK)
    for i = 1, n do
        CoopChannel.send(pid, CHANNEL, "data " .. kind .. " " .. i .. "/" .. n .. " " ..
            string.sub(b64, (i - 1) * CHUNK + 1, i * CHUNK))
    end
end

local function periodSeconds()
    local minutes = tonumber(periodOverride or (CoopSettings ~= nil and CoopSettings.luaStateSavePeriod) or 1) or 1
    return math.max(1, math.floor(minutes * 60 + 0.5))
end

local function serverScripts()
    local list = scriptsOverride or (CoopSettings ~= nil and CoopSettings.luaStateServerScripts) or {}
    return table.concat(list, ";")
end

local function onGet(pid)
    local known = false
    for _, p in ipairs(order) do if p == pid then known = true end end
    if not known then table.insert(order, pid) end
    local store = load()
    CoopChannel.send(pid, CHANNEL, "host " .. (host() == pid and "1" or "0"))
    CoopChannel.send(pid, CHANNEL, "period " .. periodSeconds())
    CoopChannel.send(pid, CHANNEL, "scripts " .. serverScripts())
    sendChunks(pid, "player", store.players[accountKey(pid)])
    sendChunks(pid, "global", store.global)
    CoopChannel.send(pid, CHANNEL, "end")
    tes3mp.LogMessage(enumerations.log.INFO, "[CoopLuaState] state sent to " .. name(pid) .. " (player " ..
        #(store.players[accountKey(pid)] or "") .. " chars, global " .. #(store.global or "") .. " chars, host " ..
        name(host()) .. ")")
end

local function onPut(pid, kind, seq, i, n, chunk)
    if n < 1 or n > MAX_CHUNKS or i < 1 or i > n or #chunk > CHUNK then
        CoopChannel.warn(pid, "luastate", "[CoopLuaState] lua.state chunk from " .. name(pid) .. " ignored: " ..
            kind .. " " .. i .. "/" .. n .. ", " .. #chunk .. " chars (at most " .. MAX_CHUNKS .. " chunks of " ..
            CHUNK .. ")")
        return
    end
    pending[pid] = pending[pid] or {}
    local p = pending[pid][kind]
    if p == nil or p.seq ~= seq or p.n ~= n then
        p = { seq = seq, n = n, parts = {}, count = 0 }
        pending[pid][kind] = p
    end
    if p.parts[i] == nil then
        p.parts[i] = chunk
        p.count = p.count + 1
    end
    if p.count < n then return end
    pending[pid][kind] = nil
    local b64 = table.concat(p.parts)
    local store = load()
    if kind == "player" then
        store.players[accountKey(pid)] = b64
        save()
        tes3mp.LogMessage(enumerations.log.INFO, "[CoopLuaState] player state saved for " .. name(pid) ..
            " (" .. #b64 .. " chars)")
    elseif host() ~= pid then
        tes3mp.LogMessage(enumerations.log.INFO, "[CoopLuaState] global state from " .. name(pid) ..
            " ignored (not the host, host is " .. name(host()) .. ")")
    else
        store.global = b64
        save()
        tes3mp.LogMessage(enumerations.log.INFO, "[CoopLuaState] global state saved from " .. name(pid) ..
            " (" .. #b64 .. " chars)")
    end
end

CoopChannel.registerHandler(CHANNEL, function(pid, payload)
    if Players[pid] == nil or not Players[pid]:IsLoggedIn() then return end
    if payload == "get" then
        onGet(pid)
        return
    end
    local kind, seq, i, n, chunk = string.match(payload, "^put (%a+) (%d+) (%d+)/(%d+) (.*)$")
    if kind ~= "player" and kind ~= "global" then
        CoopChannel.warn(pid, "luastate", "[CoopLuaState] lua.state message from " .. name(pid) .. " ignored: malformed")
        return
    end
    onPut(pid, kind, tonumber(seq), tonumber(i), tonumber(n), chunk)
end)

customEventHooks.registerHandler("OnPlayerDisconnect", function(eventStatus, pid)
    pending[pid] = nil
    local wasHost = host() == pid
    for index, p in ipairs(order) do
        if p == pid then table.remove(order, index) break end
    end
    if wasHost and host() ~= nil then
        tes3mp.LogMessage(enumerations.log.INFO, "[CoopLuaState] host is now " .. name(host()))
        CoopChannel.send(host(), CHANNEL, "host 1")
    end
end)

local function sendPeriod()
    for _, p in ipairs(order) do
        if Players[p] ~= nil and Players[p]:IsLoggedIn() then
            CoopChannel.send(p, CHANNEL, "period " .. periodSeconds())
        end
    end
end

if serverSettings ~= nil then
    serverSettings.Register({ key = "luaStateSavePeriod", group = "coop", type = "number", min = 0.1, max = 60, live = true,
        help = "Minutes between two saves of the state of Lua mods",
        get = function() return periodSeconds() / 60 end,
        set = function(value)
            CoopSettings = CoopSettings or {}
            CoopSettings.luaStateSavePeriod = value
            periodOverride = nil
        end,
        apply = sendPeriod })
end

customCommandHooks.registerCommand("luastateperiod", function(pid, cmd)
    if not Players[pid]:IsAdmin() then
        tes3mp.SendMessage(pid, color.Red .. "Admin only.\n", false)
        return
    end
    local minutes = tonumber(cmd[2])
    if minutes ~= nil and minutes > 0 then
        periodOverride = minutes
        tes3mp.LogMessage(enumerations.log.INFO, "[CoopLuaState] capture period set to " .. periodSeconds() ..
            " s by " .. logicHandler.GetChatName(pid))
        sendPeriod()
    end
    tes3mp.SendMessage(pid, color.Green .. "Lua state capture period: " .. periodSeconds() / 60 .. " min\n", false)
end)

customCommandHooks.registerCommand("luastatescripts", function(pid, cmd)
    if not Players[pid]:IsAdmin() then
        tes3mp.SendMessage(pid, color.Red .. "Admin only.\n", false)
        return
    end
    if cmd[2] ~= nil then
        scriptsOverride = {}
        if cmd[2] ~= "none" then
            for path in string.gmatch(cmd[2], "[^;]+") do table.insert(scriptsOverride, path) end
        end
        tes3mp.LogMessage(enumerations.log.INFO, "[CoopLuaState] server scripts set to '" .. serverScripts() ..
            "' by " .. logicHandler.GetChatName(pid))
    end
    tes3mp.SendMessage(pid, color.Green .. "Lua state server scripts: " .. serverScripts() .. "\n", false)
end)

customCommandHooks.registerCommand("luastatereset", function(pid, cmd)
    local server = cmd[2] == "server"
    local path = server and cmd[3] or cmd[2]
    if path == nil or path == "" then
        tes3mp.SendMessage(pid, "Use: /luastatereset <script path> or /luastatereset server <script path>\n", false)
        return
    end
    if server then
        if not Players[pid]:IsAdmin() then
            tes3mp.LogMessage(enumerations.log.INFO, "[CoopLuaState] server reset of " .. path .. " refused to " ..
                logicHandler.GetChatName(pid) .. " (not an admin)")
            tes3mp.SendMessage(pid, color.Red .. "Admin only.\n", false)
            return
        end
        for _, p in ipairs(order) do
            if Players[p] ~= nil and Players[p]:IsLoggedIn() then
                CoopChannel.send(p, CHANNEL, "reset server " .. path)
            end
        end
    else
        CoopChannel.send(pid, CHANNEL, "reset local " .. path)
    end
    tes3mp.LogMessage(enumerations.log.INFO, "[CoopLuaState] " .. (server and "server" or "local") .. " reset of " ..
        path .. " by " .. logicHandler.GetChatName(pid))
end)
