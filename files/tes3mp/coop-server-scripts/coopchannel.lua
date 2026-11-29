-- Coop channel (P28, batch (c)) for TES3MP 0.8.1: generic messages between the coop 0.52 clients and the server
-- scripts, carried by the existing ID_GUI_MESSAGEBOX packet with a reserved id (no binary change).
-- Client -> server: OnGUIAction(pid, CoopChannel.ID, "<channel>\n<payload>").
-- Server -> client: tes3mp.MessageBox(pid, CoopChannel.ID, "<channel>\n<sender>\n<payload>"), intercepted by the
-- coop client and never shown (an official 0.8.1 client would show it: send only to coop clients).
--
-- Other scripts register their channels:
--   CoopChannel.registerHandler("my.channel", function(pid, payload) ... end)
--   CoopChannel.send(pid, "my.channel", payload)             -- to one player (sender: the server)
--   CoopChannel.sendToOthers(pid, "my.channel", payload)     -- to every logged-in player but pid (sender: pid)
-- Built-in channels:
--   "coop.echo"  : answers the sender with the same payload (test);
--   "coop.relay" : forwards the payload to every other logged-in player on the same channel, sender = player name.

CoopChannel = {}
CoopChannel.ID = 31971

local handlers = {}

function CoopChannel.registerHandler(channel, handler)
    handlers[channel] = handler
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
        if otherPid ~= senderPid and player:IsLoggedIn() then
            deliver(otherPid, channel, senderName, payload)
        end
    end
end

CoopChannel.registerHandler("coop.echo", function(pid, payload)
    CoopChannel.send(pid, "coop.echo", payload)
end)

CoopChannel.registerHandler("coop.relay", function(pid, payload)
    CoopChannel.sendToOthers(pid, "coop.relay", payload)
end)

customEventHooks.registerValidator("OnGUIAction", function(eventStatus, pid, idGui, data)
    if idGui ~= CoopChannel.ID then return end

    local channel, payload = string.match(tostring(data), "^([^\n]+)\n(.*)$")
    if channel == nil then
        tes3mp.LogMessage(enumerations.log.WARN, "[CoopChannel] malformed message from " .. logicHandler.GetChatName(pid))
    else
        local handler = handlers[channel]
        if handler == nil then
            tes3mp.LogMessage(enumerations.log.INFO, "[CoopChannel] no handler for channel " .. channel .. " (from " ..
                logicHandler.GetChatName(pid) .. ")")
        else
            tes3mp.LogMessage(enumerations.log.INFO, "[CoopChannel] " .. channel .. " from " ..
                logicHandler.GetChatName(pid) .. ": " .. payload)
            handler(pid, payload)
        end
    end
    -- The default handling of OnGUIAction (menus, login) never applies to this id
    return customEventHooks.makeEventStatus(false, false)
end)
