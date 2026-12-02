-- Cells and region released when a player is kicked (P119), for TES3MP 0.8.1.
-- BasePlayer:Kick() (used by /kick, the state spam check and the gym's /gymkick) marks the player as logged out before
-- the disconnection, so OnPlayerDisconnect and OnCellUnload skip their cleanup: the pid stays a visitor (and maybe the
-- authority) of every cell it had loaded. When the slot is reused by a reconnecting player, BaseCell:AddVisitor sees
-- the pid already listed and sends no cell data: objects placed in the meantime are missing for that player.
-- The cells and region are unloaded for the player while still logged in, as the regular disconnection does.

local BasePlayer = require("player.base")
local originalKick = BasePlayer.Kick

BasePlayer.Kick = function(self)
    local pid = self.pid

    if self:IsLoggedIn() and Players[pid] == self then
        local cells = tableHelper.shallowCopy(self.cellsLoaded)

        for _, cellDescription in pairs(cells) do
            local eventStatus = customEventHooks.triggerValidators("OnCellUnload", {pid, cellDescription})
            if eventStatus.validDefaultHandler then
                logicHandler.UnloadCellForPlayer(pid, cellDescription)
            end
            customEventHooks.triggerHandlers("OnCellUnload", eventStatus, {pid, cellDescription})
        end

        if self.data.location ~= nil and self.data.location.regionName ~= nil then
            logicHandler.UnloadRegionForPlayer(pid, self.data.location.regionName)
        end

        tes3mp.LogMessage(enumerations.log.INFO, "[kickcleanup] " .. logicHandler.GetChatName(pid) ..
            ": " .. tableHelper.getCount(cells) .. " cell(s) unloaded before the kick")
    end

    originalKick(self)
end
