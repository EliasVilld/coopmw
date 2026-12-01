-- Multiplayer (TES3MP coop): a hit landed by this client on an actor simulated by another client is applied there.
-- The engine sends this event to the local copy so the attacker still hears and sees the hit land: damage sound,
-- blood at the impact point, hit recovery (no damage, no armor sound). Effects go through I.Combat, so a mod that
-- replaces them applies to copies as well.
local core = require('openmw.core')
local self = require('openmw.self')
local types = require('openmw.types')
local I = require('openmw.interfaces')

local function onCoopHitFeedback(data)
    core.sound.playSound3d('Health Damage', self)
    if data.hitPos then
        I.Combat.spawnBloodEffect(data.hitPos)
    end
    if not types.Actor.getKnockedDown(self) then
        types.Actor.setHitRecovery(self, true)
    end
end

return {
    eventHandlers = {
        CoopHitFeedback = onCoopHitFeedback,
    },
}
