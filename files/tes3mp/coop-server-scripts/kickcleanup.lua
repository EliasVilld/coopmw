-- A kicked player goes through the regular disconnection path (T77: T66-2, P131, replaces the P119 cell cleanup),
-- for TES3MP 0.8.1. A deliberate difference from 0.8.1, where BasePlayer:Kick() (used by /kick, the state spam check
-- and the gym's /gymkick) logs the player out first, so that OnPlayerDisconnect skips everything: no save, cells and
-- region kept (P119), custom OnPlayerDisconnect handlers never run (coop handlers keep the pid: Lua state host,
-- coop channel, P131), Players[pid] never cleared.
-- Kick() now runs the original OnPlayerDisconnect while the player is still logged in ("has left", validators, save,
-- cells, region, handlers, Players[pid] = nil), then the 0.8.1 Kick. The engine's own OnPlayerDisconnect for that pid
-- comes later (notification or lost connection): it is skipped once, so nothing runs twice.

local BasePlayer = require("player.base")
local originalKick = BasePlayer.Kick
local originalOnDisconnect = eventHandler.OnPlayerDisconnect -- read at load, before it is wrapped below
local skipNext = {}

BasePlayer.Kick = function(self)
    local pid = self.pid
    if self:IsLoggedIn() and Players[pid] == self then
        tes3mp.LogMessage(enumerations.log.INFO, "[kickcleanup] " .. logicHandler.GetChatName(pid) ..
            ": disconnection path before the kick")
        originalOnDisconnect(pid)
        -- As in 0.8.1, the caller may still read Players[pid] after Kick() (the state spam check goes on with its
        -- loop): the logged out object stays there until the engine's disconnection
        if Players[pid] == nil then Players[pid] = self end
        skipNext[pid] = self
    end
    originalKick(self) -- Destroy (harmless on the old object) and tes3mp.Kick
end

eventHandler.OnPlayerDisconnect = function(pid)
    if skipNext[pid] then
        if Players[pid] == skipNext[pid] then Players[pid] = nil end
        skipNext[pid] = nil
        tes3mp.LogMessage(enumerations.log.INFO, "[kickcleanup] pid " .. pid ..
            ": disconnection already handled at the kick")
        return
    end
    originalOnDisconnect(pid)
end

-- Never skip the disconnection of a new player on a reused pid
customEventHooks.registerValidator("OnPlayerConnect", function(eventStatus, pid)
    skipNext[pid] = nil
end)
