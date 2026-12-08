-- Coop channel: generic messages between the coop clients and the server scripts.
-- Carried by the dedicated packet ID_COOP_CHANNEL (channel, sender, payload, each bounded by the packet).
-- Client -> server: event OnCoopChannel(pid, channel, payload) (serverCore.lua).
-- Server -> client: tes3mp.SendCoopChannel(pid, channel, sender, payload), sender = account name or "" for the server.
-- Every client of the server is a coop client: the version check at the connection refuses any other.
--
-- Other scripts register their channels:
--   CoopChannel.registerHandler("my.channel", function(pid, payload) ... end)
--   CoopChannel.send(pid, "my.channel", payload)             -- to one player (sender: the server)
--   CoopChannel.sendToOthers(pid, "my.channel", payload)     -- to every other logged-in player (sender: pid)
--   CoopChannel.warn(pid, kind, text)                        -- rate-limited warning (text with its log tag)
-- Built-in channels:
--   "coop.echo"      : answers the sender with the same payload (test);
--   "coop.relay"     : forwards the payload to every other logged-in player on the same channel, sender = player name;
--   "coop.hitresult" : result of a hit, relayed only when the sender simulates the victim.
-- Channel without a handler (openmw.coop.request of a mod): relayed on the same channel to every logged-in player,
-- the sender included (sender = player name), so that every client applies it at the echo.
--   CoopChannel.isCoopClient(pid), CoopChannel.sendToCoopClients(channel, payload, senderName)
--
-- Checks (a refused message is ignored with a warning, never a kick):
--   - rate: each player may send at most RATE_MAX_MESSAGES messages and RATE_MAX_BYTES bytes of payload per second,
--     far above normal play (combat, chatty Lua mods, Lua state chunks); the rest of the second is dropped;
--   - coop.hitresult: the victim must be the sender's own player, or an actor of a cell the sender is the authority of.
-- Each message is logged at VERBOSE level; refusals at WARN, at most one line per player and kind every WARN_INTERVAL
-- milliseconds (the count of the silenced ones is given with the next line).

CoopChannel = {}

local RATE_MAX_MESSAGES = 400
local RATE_MAX_BYTES = 512 * 1024
local RATE_WINDOW = 1000   -- milliseconds
local WARN_INTERVAL = 10000 -- milliseconds
local MAX_DEPTH = 32       -- nesting limit of the client's payload encoding

local handlers = {}
local rates = {}    -- rates[pid] = { start, messages, bytes, peakMessages, peakBytes }
local warnings = {} -- warnings[pid][kind] = { last, silenced }

-- Every connected client is ours (version check); kept for the scripts that ask
function CoopChannel.isCoopClient(pid)
    return Players[pid] ~= nil
end

function CoopChannel.registerHandler(channel, handler)
    handlers[channel] = handler
end

local function now()
    return tes3mp.GetMillisecondsSinceServerStart()
end

local function elapsedSince(start, t)
    -- the millisecond counter is unsigned and wraps: a time before the start counts as a new period
    if t < start then return math.huge end
    return t - start
end

local function chatName(pid)
    return Players[pid] ~= nil and logicHandler.GetChatName(pid) or tostring(pid)
end

function CoopChannel.warn(pid, kind, text)
    warnings[pid] = warnings[pid] or {}
    local w = warnings[pid][kind]
    local t = now()
    if w ~= nil and elapsedSince(w.last, t) < WARN_INTERVAL then
        w.silenced = w.silenced + 1
        return
    end
    local silenced = w ~= nil and w.silenced or 0
    tes3mp.LogMessage(enumerations.log.WARN, text ..
        (silenced > 0 and (" (" .. silenced .. " more since the last warning)") or ""))
    warnings[pid][kind] = { last = t, silenced = 0 }
end

-- Payload as logged: at most 200 characters, the size of the rest given (Lua state chunks are 3000 characters)
local function preview(payload)
    payload = payload or ""
    if #payload <= 200 then return payload end
    return string.sub(payload, 1, 200) .. "... (" .. #payload .. " bytes)"
end

local function deliver(pid, channel, sender, payload)
    tes3mp.SendCoopChannel(pid, channel, sender or "", payload or "")
end

function CoopChannel.send(pid, channel, payload)
    deliver(pid, channel, "", payload)
end

function CoopChannel.sendToOthers(senderPid, channel, payload)
    local senderName = Players[senderPid] ~= nil and Players[senderPid].accountName or ""
    for otherPid, player in pairs(Players) do
        if otherPid ~= senderPid and player:IsLoggedIn() then
            deliver(otherPid, channel, senderName, payload)
        end
    end
end

function CoopChannel.sendToCoopClients(channel, payload, senderName)
    for pid, player in pairs(Players) do
        if player:IsLoggedIn() then
            deliver(pid, channel, senderName, payload)
        end
    end
end

-- Counts one message of the sender; false once its budget of the current second is spent
local function withinRate(pid, size)
    local t = now()
    local r = rates[pid]
    if r == nil then
        r = { start = t, messages = 0, bytes = 0, peakMessages = 0, peakBytes = 0 }
        rates[pid] = r
    elseif elapsedSince(r.start, t) >= RATE_WINDOW then
        r.start, r.messages, r.bytes = t, 0, 0
    end
    r.messages = r.messages + 1
    r.bytes = r.bytes + size
    if r.messages > r.peakMessages then r.peakMessages = r.messages end
    if r.bytes > r.peakBytes then r.peakBytes = r.bytes end
    return r.messages <= RATE_MAX_MESSAGES and r.bytes <= RATE_MAX_BYTES
end

-- Reads one value of the client's payload encoding (mwmp/LuaCoop.cpp, "lua1:" prefix removed):
--   n | T | F | d<number>; | s<length>:<bytes> | t<key><value>...e
-- Returns the position after it and the value (tables as Lua tables, the last of two equal keys wins, as in the
-- client), or nil when the payload is malformed.
local function readValue(wire, pos, depth)
    if depth > MAX_DEPTH or pos > #wire then return nil end
    local tag = string.sub(wire, pos, pos)
    pos = pos + 1
    if tag == "n" then return pos, nil end
    if tag == "T" then return pos, true end
    if tag == "F" then return pos, false end
    if tag == "d" then
        local stop = string.find(wire, ";", pos, true)
        if stop == nil then return nil end
        return stop + 1, tonumber(string.sub(wire, pos, stop - 1))
    end
    if tag == "s" then
        local digits = string.match(wire, "^(%d+):", pos)
        if digits == nil or #digits > 9 then return nil end
        local first = pos + #digits + 1
        local last = first + tonumber(digits) - 1
        if last > #wire then return nil end
        return last + 1, string.sub(wire, first, last)
    end
    if tag == "t" then
        local result = {}
        while pos <= #wire and string.sub(wire, pos, pos) ~= "e" do
            local key, item
            pos, key = readValue(wire, pos, depth + 1)
            if pos == nil or key == nil then return nil end
            pos, item = readValue(wire, pos, depth + 1)
            if pos == nil then return nil end
            result[key] = item
        end
        if pos > #wire then return nil end
        return pos + 1, result
    end
    return nil
end

-- The victim key of a hit result: "" for the sender's own player, "<refNum>-<mpNum> <refId>" for an actor;
-- nil when the payload is not an encoded table
local function victimKey(payload)
    if string.sub(payload, 1, 5) ~= "lua1:" then return nil end
    local pos, result = readValue(payload, 6, 0)
    if pos == nil or type(result) ~= "table" then return nil end
    -- the client reads a missing or non-string victim as its sender's own player
    return type(result.victim) == "string" and result.victim or ""
end

-- Does pid simulate the victim: its own player, or an actor of a loaded cell it is the authority of.
-- An actor the server does not know yet (no record in any loaded cell) is accepted from the authority of any cell.
local function simulatesVictim(pid, key)
    if key == "" then return true end
    local uniqueIndex = string.match(key, "^(%d+%-%d+) ")
    if uniqueIndex == nil then return false end
    local known, holdsCell = false, false
    for _, cell in pairs(LoadedCells) do
        local authority = cell:GetAuthority() == pid
        if cell.data.objectData[uniqueIndex] ~= nil then
            if authority then return true end
            known = true
        end
        holdsCell = holdsCell or authority
    end
    return not known and holdsCell
end

CoopChannel.registerHandler("coop.echo", function(pid, payload)
    CoopChannel.send(pid, "coop.echo", payload)
end)

CoopChannel.registerHandler("coop.relay", function(pid, payload)
    CoopChannel.sendToOthers(pid, "coop.relay", payload)
end)

-- The result of a hit, sent by the client that simulates the victim (mwmp/HitResult.cpp), replayed once by every
-- other coop client on its copy of the victim; never back to the sender
CoopChannel.registerHandler("coop.hitresult", function(pid, payload)
    local key = victimKey(payload)
    if key == nil then
        CoopChannel.warn(pid, "hitresult", "[CoopChannel] coop.hitresult from " .. chatName(pid) ..
            " ignored: malformed payload")
        return
    end
    if not simulatesVictim(pid, key) then
        CoopChannel.warn(pid, "hitresult", "[CoopChannel] coop.hitresult from " .. chatName(pid) ..
            " ignored: victim '" .. key .. "' is not simulated by this player")
        return
    end
    CoopChannel.sendToOthers(pid, "coop.hitresult", payload)
end)

customEventHooks.registerHandler("OnCoopChannel", function(eventStatus, pid, channel, payload)
    if eventStatus.validCustomHandlers == false then return end
    payload = payload or ""
    if not withinRate(pid, #payload) then
        CoopChannel.warn(pid, "rate", "[CoopChannel] messages from " .. chatName(pid) .. " ignored: more than " ..
            RATE_MAX_MESSAGES .. " messages or " .. RATE_MAX_BYTES .. " bytes in one second (last on " .. channel .. ")")
        return
    end
    local handler = handlers[channel]
    if handler == nil then
        tes3mp.LogMessage(enumerations.log.VERBOSE, "[CoopChannel] " .. channel .. " from " .. chatName(pid) ..
            " relayed to the coop clients: " .. preview(payload))
        CoopChannel.sendToCoopClients(channel, payload, Players[pid] ~= nil and Players[pid].accountName or "")
    else
        tes3mp.LogMessage(enumerations.log.VERBOSE, "[CoopChannel] " .. channel .. " from " .. chatName(pid) .. ": " ..
            preview(payload))
        handler(pid, payload)
    end
end)

customEventHooks.registerHandler("OnPlayerDisconnect", function(eventStatus, pid)
    local r = rates[pid]
    tes3mp.LogMessage(enumerations.log.INFO, "[CoopChannel] " .. tostring(tes3mp.GetName(pid)) .. " (" .. pid ..
        ") left the coop" .. (r ~= nil and (" (peak " .. r.peakMessages .. " messages, " .. r.peakBytes ..
        " bytes in one second)") or ""))
    rates[pid] = nil
    warnings[pid] = nil
end)
