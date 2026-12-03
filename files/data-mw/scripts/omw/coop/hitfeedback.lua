-- Multiplayer (TES3MP coop): a hit on an actor simulated by another client is computed there only, once. That client
-- sends what its default hit handler did (scripts/omw/coop/hitresult.lua); the engine gives it to the local copy of
-- the victim as the event CoopHitResult, replayed here with the rules of scripts/omw/combat/local.lua: armor sound,
-- damage sound, blood, hit recovery, 'miss'. No damage, no armor wear, no skill progress, no I.Combat.onHit (all done
-- by the victim's owner). Blood goes through I.Combat, so a mod replacing it applies to copies; a mod may also handle
-- CoopHitResult before this script (fields: successful, damage, muted, hitPos {x, y, z}, staggered, knockdown,
-- armorSkill, missSound, attacker, predicted) and return false to replace it. predicted: this client is the attacker
-- and already played "Health Damage" when its hit left (sure prediction, user decision of 03/12).
local core = require('openmw.core')
local self = require('openmw.self')
local types = require('openmw.types')
local util = require('openmw.util')
local I = require('openmw.interfaces')

local armorSounds = {
    lightarmor = 'Light Armor Hit',
    mediumarmor = 'Medium Armor Hit',
    heavyarmor = 'Heavy Armor Hit',
}

local function onCoopHitResult(r)
    if not r.successful then
        if r.missSound then
            core.sound.playSound3d('miss', self)
        end
        return
    end
    if r.armorSkill and not r.muted then
        core.sound.playSound3d(armorSounds[r.armorSkill] or 'Hand To Hand Hit', self)
    end
    if (r.damage or 0) > 0 then
        if not r.muted and not r.predicted then
            core.sound.playSound3d('Health Damage', self)
        end
        if r.hitPos then
            I.Combat.spawnBloodEffect(util.vector3(r.hitPos[1], r.hitPos[2], r.hitPos[3]))
        end
    end
    -- the knockdown itself follows the owner's animation sync; locally only the hit recovery, never over a knockdown
    if r.staggered and not r.knockdown and not types.Actor.getKnockedDown(self) then
        types.Actor.setHitRecovery(self, true)
    end
end

return {
    eventHandlers = {
        CoopHitResult = onCoopHitResult,
    },
}
