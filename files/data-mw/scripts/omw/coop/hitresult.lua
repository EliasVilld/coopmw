-- Multiplayer (TES3MP coop): a hit is computed once, by the client that simulates the victim (the default handler of
-- scripts/omw/combat/local.lua: armor, difficulty, stagger, armor wear, skill progress, sounds, blood). At the end of
-- that handler, this module sends what it really did to the other clients, which replay only the audible and visible
-- part on their copy of the victim (scripts/omw/coop/hitfeedback.lua, event CoopHitResult; C++ for a remote player).
-- Nothing is sent offline, when a mod handler stopped the default one (it is then not called), in god mode, or by a
-- client that only holds a copy of the victim (refused by the engine). One message per hit, channel coop.hitresult.
local coop = require('openmw.coop')
local types = require('openmw.types')
local common = require('scripts.omw.combat.common')

local M = {}

function M.send(actor, data, godMode)
    if not coop.isOnline() or godMode then
        return
    end
    local successful = data.successful and true or false
    local hitPos = data.hitPos
    local result = {
        successful = successful,
        damage = successful and common.getDamage(data, 'health') or 0, -- after armor and difficulty, as applied
        muted = data.muteSound and true or false,
        hitPos = hitPos and { hitPos.x, hitPos.y, hitPos.z } or nil,
        -- applyStagger's own condition, so the copy reacts only when the victim did
        staggered = successful and not data.ignoreStagger and data.attacker ~= nil and common.hasDamage(data),
        knockdown = data._coopKnockdown and true or false, -- rolled by applyStagger (setKnockedDown is delayed)
        -- skill of the armor piece picked by applyArmor (its sound), nil when no armor piece was hit
        armorSkill = successful and data._coopArmorSkill or nil,
        -- the default handler plays 'miss' only for a player attacker
        missSound = not successful and data.attacker ~= nil and types.Player.objectIsInstance(data.attacker)
            and not data.muteSound,
    }
    -- the engine adds the victim key and the name of a player attacker (its client predicted the hit sound)
    coop._sendHitResult(actor, result, data.attacker)
end

return M
