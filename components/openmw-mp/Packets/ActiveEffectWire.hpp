#ifndef OPENMW_ACTIVEEFFECTWIRE_HPP
#define OPENMW_ACTIVEEFFECTWIRE_HPP

// tes3mp change (coop 0.52): network format of an active effect, the same as TES3MP 0.8.1 (the server reads and
// sends back these packets in this format): int32 effectId (index), int32 arg (skill or attribute index, -1
// otherwise), float magnitude, float duration, float timeLeft.
// In 0.52, ESM::ActiveEffect holds a RefId and a variant<RefId, RefNum>: written as they are, they could not be
// read by the other players ("MagicEffect 'Empty{}' not found").

#include <cstdint>
#include <variant>

#include <components/esm/attr.hpp>
#include <components/esm3/activespells.hpp>
#include <components/esm3/loadmgef.hpp>
#include <components/esm3/loadskil.hpp>

namespace mwmp
{
    struct ActiveEffectWire
    {
        int32_t effectId = -1;
        int32_t arg = -1;
        float magnitude = 0.f;
        float duration = 0.f;
        float timeLeft = 0.f;
    };

    inline bool effectTargetsSkill(const ESM::RefId& effectId)
    {
        return effectId == ESM::MagicEffect::DrainSkill || effectId == ESM::MagicEffect::DamageSkill
            || effectId == ESM::MagicEffect::RestoreSkill || effectId == ESM::MagicEffect::FortifySkill
            || effectId == ESM::MagicEffect::AbsorbSkill;
    }

    inline bool effectTargetsAttribute(const ESM::RefId& effectId)
    {
        return effectId == ESM::MagicEffect::DrainAttribute || effectId == ESM::MagicEffect::DamageAttribute
            || effectId == ESM::MagicEffect::RestoreAttribute || effectId == ESM::MagicEffect::FortifyAttribute
            || effectId == ESM::MagicEffect::AbsorbAttribute;
    }

    // Index of the skill or attribute of an effect, -1 otherwise
    inline int32_t effectArgToIndex(const ESM::RefId& effectId, const ESM::RefId& arg)
    {
        if (effectTargetsSkill(effectId))
            return ESM::Skill::refIdToIndex(arg);
        if (effectTargetsAttribute(effectId))
            return ESM::Attribute::refIdToIndex(arg);
        return -1;
    }

    // Skill or attribute of an effect from its index, empty otherwise
    inline ESM::RefId effectArgFromIndex(const ESM::RefId& effectId, int32_t index)
    {
        if (effectTargetsSkill(effectId))
            return ESM::Skill::indexToRefId(index);
        if (effectTargetsAttribute(effectId))
            return ESM::Attribute::indexToRefId(index);
        return ESM::RefId();
    }

    // Whether an effect on a skill or an attribute does not say which one: a client cannot apply it
    inline bool isEffectArgMissing(const ESM::RefId& effectId, const ESM::RefId& arg)
    {
        return arg.empty() && (effectTargetsSkill(effectId) || effectTargetsAttribute(effectId));
    }

    inline ActiveEffectWire toWire(const ESM::ActiveEffect& effect)
    {
        ActiveEffectWire wire;
        wire.effectId = ESM::MagicEffect::refIdToIndex(effect.mEffectId);
        if (const ESM::RefId* arg = std::get_if<ESM::RefId>(&effect.mArg); arg != nullptr && !arg->empty())
            wire.arg = effectArgToIndex(effect.mEffectId, *arg);
        wire.magnitude = effect.mMagnitude;
        // tes3mp change (coop 0.52): a per second effect is sent before its first real tick, so its magnitude is
        // still 0. Send the middle of the range, which the resistances of the sender have already scaled
        if (wire.magnitude == 0.f && effect.mDuration > 0.f)
            wire.magnitude = (effect.mMinMagnitude + effect.mMaxMagnitude) / 2.f;
        wire.duration = effect.mDuration;
        wire.timeLeft = effect.mTimeLeft;
        return wire;
    }

    inline void fromWire(const ActiveEffectWire& wire, ESM::ActiveEffect& effect)
    {
        effect.mEffectId = ESM::MagicEffect::indexToRefId(wire.effectId);
        effect.mArg = effectArgFromIndex(effect.mEffectId, wire.arg);
        effect.mMagnitude = wire.magnitude;
        effect.mMinMagnitude = wire.magnitude;
        effect.mMaxMagnitude = wire.magnitude;
        effect.mDuration = wire.duration;
        effect.mTimeLeft = wire.timeLeft;
        // tes3mp change (coop 0.52): as in 0.8.1, a received effect is applied as it is, the sender has resolved the
        // protections. Rolling them again would scale the copy twice, or reflect the spell on this client only
        effect.mFlags = ESM::ActiveEffect::Flag_Ignore_Resistances | ESM::ActiveEffect::Flag_Ignore_Reflect
            | ESM::ActiveEffect::Flag_Ignore_SpellAbsorption;
    }
}

#endif
