-- Coop channel (P28, batch (c)) for TES3MP 0.8.1: generic messages between the coop 0.52 clients and the server
-- scripts, carried by the existing ID_GUI_MESSAGEBOX packet with a reserved id (no binary change).
-- Client -> server: OnGUIAction(pid, CoopChannel.ID, "<channel>\n<payload>").
-- Server -> client: tes3mp.MessageBox(pid, CoopChannel.ID, "<channel>\n<sender>\n<payload>"), intercepted by the
-- coop client and never shown (an official 0.8.1 client would show it: send only to coop clients).
--
-- Other scripts register their channels:
--   CoopChannel.registerHandler("my.channel", function(pid, payload) ... end)
--   CoopChannel.send(pid, "my.channel", payload)             -- to one player (sender: the server)
--   CoopChannel.sendToOthers(pid, "my.channel", payload)     -- to every logged-in coop client but pid (sender: pid)
-- Built-in channels:
--   "coop.echo"  : answers the sender with the same payload (test);
--   "coop.relay" : forwards the payload to every other logged-in player on the same channel, sender = player name;
--   "coop.hello" : sent by a coop client once logged in (P28 batch (e)): only coop clients get relayed messages.
-- Channel without a handler (P28 batch (e), openmw.coop request of a mod): relayed on the same channel to every
-- coop client, the sender included (sender = player name), so that every client applies it at the echo.
--   CoopChannel.isCoopClient(pid), CoopChannel.sendToCoopClients(channel, payload, senderName)

CoopChannel = {}
CoopChannel.ID = 31971

local handlers = {}
local coopPids = {} -- players whose client sent a message on the channel (coop clients)

function CoopChannel.isCoopClient(pid)
    return coopPids[pid] == true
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
    tes3mp.MessageBox(pid, CoopChannel.ID, channel .. "\n" .. (sender or "") .. "\n" .. (payload or ""))
end

function CoopChannel.send(pid, channel, payload)
    deliver(pid, channel, "", payload)
end

function CoopChannel.sendToOthers(senderPid, channel, payload)
    local senderName = Players[senderPid] ~= nil and Players[senderPid].accountName or ""
    for otherPid, player in pairs(Players) do
        if otherPid ~= senderPid and coopPids[otherPid] and player:IsLoggedIn() then
            deliver(otherPid, channel, senderName, payload)
        end
    end
end

function CoopChannel.sendToCoopClients(channel, payload, senderName)
    for pid, player in pairs(Players) do
        if coopPids[pid] and player:IsLoggedIn() then
            deliver(pid, channel, senderName, payload)
        end
    end
end

CoopChannel.registerHandler("coop.hello", function(pid, payload)
end)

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

customEventHooks.registerValidator("OnGUIAction", function(eventStatus, pid, idGui, data)
    if idGui ~= CoopChannel.ID then return end

    local channel, payload = string.match(tostring(data), "^([^\n]+)\n(.*)$")
    if channel == nil then
        tes3mp.LogMessage(enumerations.log.WARN, "[CoopChannel] malformed message from " .. logicHandler.GetChatName(pid))
    else
        coopPids[pid] = true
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
    end
    -- The default handling of OnGUIAction (menus, login) never applies to this id
    return customEventHooks.makeEventStatus(false, false)
end)

customEventHooks.registerHandler("OnPlayerDisconnect", function(eventStatus, pid)
    if coopPids[pid] then
        tes3mp.LogMessage(enumerations.log.INFO, "[CoopChannel] " .. tostring(tes3mp.GetName(pid)) .. " (" .. pid ..
            ") left the coop")
    end
    coopPids[pid] = nil
end)
