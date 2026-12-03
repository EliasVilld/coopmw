#ifndef OPENMW_MWMP_SPELLPREDICTION_HPP
#define OPENMW_MWMP_SPELLPREDICTION_HPP

#include <string>

#include <components/esm3/refnum.hpp>
#include <components/esm/defs.hpp>
#include <components/esm/refid.hpp>
#include <components/esm3/effectlist.hpp>

#include "../mwmechanics/activespells.hpp"

namespace MWWorld
{
    class Ptr;
}

namespace mwmp
{
    // P147-1 (user decision, 03/12, T93): local prediction at the author of what cannot be wrong, the official 0.8.1
    // server keeping authority. A touch spell of the local player that hits a copy (remote player, actor simulated by
    // another client) is applied by the victim's owner only; its hit sound and non-looping hit VFX then came back here
    // with the active spell echo (one round trip through the server). They are now played at once, only when the
    // owner cannot refuse them: touch range (the caster chose the target, sent in the cast), a spell (not an item),
    // the direct target (not an area), the copy alive, no Reflect and no Spell Absorption on it, no full resistance
    // possible, PvP allowed. The echo then skips that sound and non-looping VFX once; the looping VFX, the effect and
    // its magnitude still come from the owner.
    namespace SpellPrediction
    {
        // Called by CastSpell::inflict on a copy target (one line hook)
        void onTouchHitCopy(const MWWorld::Ptr& caster, const MWWorld::Ptr& target, const ESM::RefId& spellId,
            const ESM::RefNum& item, const ESM::EffectList& effects, ESM::RangeType range, bool exploded);

        // Called when an effect is first applied (applyMagicEffect): true when its hit sound and non-looping VFX were
        // already predicted here for this copy, spell and effect (the prediction is consumed)
        bool consume(const MWWorld::Ptr& target, const MWMechanics::ActiveSpells::ActiveSpellParams& params,
            const ESM::ActiveEffect& effect);

        // Gym switch (q predict on|off) to measure the latency without the prediction
        bool setEnabled(bool enabled);
        bool isEnabled();
    }
}

#endif // OPENMW_MWMP_SPELLPREDICTION_HPP
