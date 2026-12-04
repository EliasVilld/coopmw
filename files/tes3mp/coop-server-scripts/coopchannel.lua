-- Coop channel (P28, batch (c)): generic messages between the coop clients and the server scripts.
-- T108c (protocol 13): carried by the dedicated packet ID_COOP_CHANNEL (channel, sender, payload, each bounded).
-- Client -> server: event OnCoopChannel(pid, channel, payload) (serverCore.lua).
-- Server -> client: tes3mp.SendCoopChannel(pid, channel, sender, payload), sender = account name or "" for the server.
-- Every client of the server is a coop client: the version check at the connection refuses any other.
--
-- Other scripts register their channels:
--   CoopChannel.registerHandler("my.channel", function(pid, payload) ... end)
--   CoopChannel.send(pid, "my.channel", payload)             -- to one player (sender: the server)
--   CoopChannel.sendToOthers(pid, "my.channel", payload)     -- to every other logged-in player (sender: pid)
-- Built-in channels:
--   "coop.echo"  : answers the sender with the same payload (test);
--   "coop.relay" : forwards the payload to every other logged-in player on the same channel, sender = player name.
-- Channel without a handler (P28 batch (e), openmw.coop request of a mod): relayed on the same channel to every
-- logged-in player, the sender included (sender = player name), so that every client applies it at the echo.
--   CoopChannel.isCoopClient(pid), CoopChannel.sendToCoopClients(channel, payload, senderName)

CoopChannel = {}

local handlers = {}
-- T108c: every connected client is ours (version check); kept for the scripts that ask
function CoopChannel.isCoopClient(pid)
    return Players[pid] ~= nil
end

function CoopChannel.registerHandler(channel, handler)
    handlers[channel] = handler
end

-- Payload as logged: at most 200 characters, the size of the rest given (P113: state chunks of 3000 characters)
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

CoopChannel.registerHandler("coop.echo", function(pid, payload)
    CoopChannel.send(pid, "coop.echo", payload)
end)

CoopChannel.registerHandler("coop.relay", function(pid, payload)
    CoopChannel.sendToOthers(pid, "coop.relay", payload)
end)

-- D4 (T80): the result of a hit, sent by the client that simulates the victim only (mwmp/HitResult.cpp), replayed once
-- by every other coop client on its copy of the victim; never back to the sender
CoopChannel.registerHandler("coop.hitresult", function(pid, payload)
    CoopChannel.sendToOthers(pid, "coop.hitresult", payload)
end)

customEventHooks.registerHandler("OnCoopChannel", function(eventStatus, pid, channel, payload)
    if eventStatus.validCustomHandlers == false then return end
    local handler = handlers[channel]
    if handler == nil then
        tes3mp.LogMessage(enumerations.log.INFO, "[CoopChannel] " .. channel .. " from " ..
            logicHandler.GetChatName(pid) .. " relayed to the coop clients: " .. preview(payload))
        CoopChannel.sendToCoopClients(channel, payload, Players[pid] ~= nil and Players[pid].accountName or "")
    else
        tes3mp.LogMessage(enumerations.log.INFO, "[CoopChannel] " .. channel .. " from " ..
            logicHandler.GetChatName(pid) .. ": " .. preview(payload))
        handler(pid, payload)
    end
end)

customEventHooks.registerHandler("OnPlayerDisconnect", function(eventStatus, pid)
    tes3mp.LogMessage(enumerations.log.INFO, "[CoopChannel] " .. tostring(tes3mp.GetName(pid)) .. " (" .. pid ..
        ") left the coop")
end)
