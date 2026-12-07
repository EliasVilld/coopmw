-- NPC disposition in coop (Lua mod synchronisation) for TES3MP 0.8.1, on the coop channel (custom/coopchannel.lua,
-- channel "npc.disposition"). The coop 0.52 client sends every permanent change of an NPC's base disposition
-- ("<key>\t<value>", key "<refNum>-<mpNum> <refId>") and asks for its values once logged in ("?").
-- Mode (custom/coopsettings.lua, CoopSettings.npcDisposition):
--   "player" (default): each player has their own relation with an NPC, stored per account;
--   "shared"          : one value per NPC for the whole group, every change relayed to the other coop clients.
-- Both tables are kept: switching mode only changes which one is read and written.
-- Storage: data/custom/npcdisposition.json. Admin command: /npcdisposition [player|shared] (shows or switches the
-- mode until the next server restart).

local FILE = "custom/npcdisposition.json"
local CHANNEL = "npc.disposition"
local CHUNK = 40 -- values per message sent at login

local data = nil
local modeOverride = nil
local coopPids = {} -- players whose client asked for its values (coop clients: they understand the channel)

local function mode()
    local value = modeOverride or (CoopSettings ~= nil and CoopSettings.npcDisposition) or "player"
    if value == "shared" then return "shared" end
    return "player"
end

local function load()
    if data == nil then
        data = jsonInterface.load(FILE) or {}
        data.shared = data.shared or {}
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

-- Table of the values this player reads and writes in the current mode
local function valuesFor(pid)
    local store = load()
    if mode() == "shared" then return store.shared end
    local account = accountKey(pid)
    store.players[account] = store.players[account] or {}
    return store.players[account]
end

local function sendAll(pid)
    local lines, count = {}, 0
    for key, value in pairs(valuesFor(pid)) do
        table.insert(lines, key .. "\t" .. value)
        if #lines >= CHUNK then
            CoopChannel.send(pid, CHANNEL, table.concat(lines, "\n"))
            count = count + #lines
            lines = {}
        end
    end
    if #lines > 0 then
        CoopChannel.send(pid, CHANNEL, table.concat(lines, "\n"))
        count = count + #lines
    end
    tes3mp.LogMessage(enumerations.log.INFO, "[NpcDisposition] " .. count .. " value(s) sent to " ..
        logicHandler.GetChatName(pid) .. " (mode " .. mode() .. ")")
end

CoopChannel.registerHandler(CHANNEL, function(pid, payload)
    if Players[pid] == nil or not Players[pid]:IsLoggedIn() then return end
    coopPids[pid] = true

    if payload == "?" then
        sendAll(pid)
        return
    end

    local values = valuesFor(pid)
    local changed = {}
    for key, value in string.gmatch(payload, "([^\t\n]+)\t(%-?%d+)") do
        value = tonumber(value)
        if values[key] ~= value then
            values[key] = value
            table.insert(changed, key .. "\t" .. value)
            tes3mp.LogMessage(enumerations.log.INFO, "[NpcDisposition] " .. key .. " = " .. value .. " (" ..
                mode() .. ", " .. logicHandler.GetChatName(pid) .. ")")
        end
    end
    if #changed == 0 then return end
    save()

    if mode() == "shared" then
        local message = table.concat(changed, "\n")
        local senderName = Players[pid].accountName
        for otherPid, _ in pairs(coopPids) do
            if otherPid ~= pid and Players[otherPid] ~= nil and Players[otherPid]:IsLoggedIn() then
                tes3mp.SendCoopChannel(otherPid, CHANNEL, senderName, message) -- ID_COOP_CHANNEL
            end
        end
    end
end)

customEventHooks.registerHandler("OnPlayerDisconnect", function(eventStatus, pid)
    coopPids[pid] = nil
end)

-- Every coop client gets the values of the new mode
local function sendToAll()
    for otherPid, _ in pairs(coopPids) do
        if Players[otherPid] ~= nil and Players[otherPid]:IsLoggedIn() then sendAll(otherPid) end
    end
end

if serverSettings ~= nil then
    serverSettings.Register({ key = "npcDisposition", group = "coop", type = "enum", values = { "player", "shared" },
        live = true, help = "The relation of an NPC is the one of each player, or of the whole group",
        get = mode,
        set = function(value)
            CoopSettings = CoopSettings or {}
            CoopSettings.npcDisposition = value
            modeOverride = nil
        end,
        apply = sendToAll })
end

customCommandHooks.registerCommand("npcdisposition", function(pid, cmd)
    if not Players[pid]:IsAdmin() then
        tes3mp.SendMessage(pid, color.Red .. "Admin only.\n", false)
        return
    end
    if cmd[2] == "player" or cmd[2] == "shared" then
        modeOverride = cmd[2]
        tes3mp.LogMessage(enumerations.log.INFO, "[NpcDisposition] mode set to " .. modeOverride .. " by " ..
            logicHandler.GetChatName(pid))
        sendToAll()
    end
    tes3mp.SendMessage(pid, color.Green .. "NPC disposition mode: " .. mode() .. "\n", false)
end)
