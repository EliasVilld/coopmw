#include "SpellPrediction.hpp"

#include <chrono>
#include <vector>

#include <components/esm3/loadmgef.hpp>
#include <components/esm3/loadskil.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/esm3/loadstat.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/soundmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/magiceffects.hpp"
#include "../mwmechanics/spellresistance.hpp"
#include "../mwrender/animation.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/ptr.hpp"

#include "ActorSync.hpp"
#include "CombatSync.hpp"
#include "PlayerRegistry.hpp"

namespace
{
    struct Prediction
    {
        MWWorld::Ptr target;
        ESM::RefId spellId;
        ESM::RefId effectId;
        std::chrono::steady_clock::time_point time;
    };

    // The echo comes one round trip later (≈ 60-100 ms on the bench); past this delay the owner refused the effect
    // (stale state of the copy: reflect or absorption cast in the meantime) and the prediction is dropped
    constexpr std::chrono::milliseconds sLifetime{ 2000 };

    std::vector<Prediction> sPredictions;
    bool sEnabled = true;

    void dropExpired()
    {
        const auto now = std::chrono::steady_clock::now();
        std::erase_if(sPredictions, [&](const Prediction& p) { return now - p.time > sLifetime; });
    }

    // Why the owner may not apply this effect (nullptr: it will, as far as this client can know)
    const char* refusal(const MWWorld::Ptr& caster, const MWWorld::Ptr& target, const ESM::MagicEffect& magicEffect,
        const MWMechanics::MagicEffects& magnitudes)
    {
        const bool reflect = !(magicEffect.mData.mFlags & ESM::MagicEffect::Unreflectable)
            && magnitudes.getOrDefault(ESM::MagicEffect::Reflect).getMagnitude() > 0.f;
        if (reflect)
            return "reflect";
        if (magnitudes.getOrDefault(ESM::MagicEffect::SpellAbsorption).getMagnitude() > 0.f)
            return "spell absorption";
        // getEffectResistance: an effect without magnitude may be fully resisted by the roll; with a magnitude the
        // roll adds at most 1 to the resistance attribute
        if (!ESM::MagicEffect::getResistanceEffect(magicEffect.mId).empty())
        {
            if (magicEffect.mData.mFlags & ESM::MagicEffect::NoMagnitude)
                return "resistible (no magnitude)";
            if (MWMechanics::getEffectResistanceAttribute(magicEffect.mId, &magnitudes) >= 99.f)
                return "resistance";
        }
        if ((magicEffect.mData.mFlags & ESM::MagicEffect::Harmful) && mwmp::CombatSync::isPvpBlocked(caster, target))
            return "pvp not allowed";
        return nullptr;
    }

    // The non-looping part of MWMechanics::playEffects: hit sound and hit VFX (a looping VFX ends with the effect, it
    // comes with the echo)
    void playHit(const MWWorld::Ptr& target, const ESM::MagicEffect& magicEffect)
    {
        const auto& store = MWBase::Environment::get().getESMStore();
        MWBase::SoundManager* sndMgr = MWBase::Environment::get().getSoundManager();
        if (!magicEffect.mHitSound.empty())
            sndMgr->playSound3D(target, magicEffect.mHitSound, 1.0f, 1.0f);
        else
            sndMgr->playSound3D(
                target, store->get<ESM::Skill>().find(magicEffect.mData.mSchool)->mSchool->mHitSound, 1.0f, 1.0f);

        if (magicEffect.mData.mFlags & ESM::MagicEffect::ContinuousVfx)
            return;
        const ESM::Static* castStatic = !magicEffect.mHit.empty()
            ? store->get<ESM::Static>().find(magicEffect.mHit)
            : store->get<ESM::Static>().find(ESM::RefId::stringRefId("VFX_DefaultHit"));
        MWRender::Animation* anim = MWBase::Environment::get().getWorld()->getAnimation(target);
        if (anim && !castStatic->mModel.empty())
        {
            const VFS::Path::Normalized model = Misc::ResourceHelpers::correctMeshPath(castStatic->mModel.getNormalized());
            anim->addEffect(model.value(), magicEffect.mId.getRefIdString(), false, {}, magicEffect.mParticle.getOriginal());
        }
    }
}

void mwmp::SpellPrediction::onTouchHitCopy(const MWWorld::Ptr& caster, const MWWorld::Ptr& target,
    const ESM::RefId& spellId, const ESM::RefNum& item, const ESM::EffectList& effects, ESM::RangeType range,
    bool exploded)
{
    // Touch only: the caster sends its target with the cast, the owner applies it there whatever the positions (a
    // projectile or an area is decided again by the owner's own simulation)
    if (!sEnabled || caster.isEmpty() || caster != MWMechanics::getPlayer() || range != ESM::RT_Touch || exploded
        || item.isSet() || target.isEmpty() || !target.getClass().isActor())
        return;
    const MWWorld::ESMStore& store = *MWBase::Environment::get().getESMStore();
    if (store.get<ESM::Spell>().search(spellId) == nullptr)
        return;
    const MWMechanics::CreatureStats& stats = target.getClass().getCreatureStats(target);
    if (stats.isDead())
        return;
    dropExpired();
    const std::string name = target.getCellRef().getRefId().toDebugString();
    for (const ESM::IndexedENAMstruct& enam : effects.mList)
    {
        if (enam.mData.mRange != range)
            continue;
        const ESM::MagicEffect* magicEffect = store.get<ESM::MagicEffect>().search(enam.mData.mEffectID);
        if (magicEffect == nullptr)
            continue;
        if ((magicEffect->mData.mFlags & ESM::MagicEffect::CasterLinked) || ((magicEffect->mData.mFlags & ESM::MagicEffect::NonRecastable)
                && stats.getActiveSpells().isSpellActive(spellId)))
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[PREDICT] %s on %s: %s not predicted (linked or not recastable)",
                spellId.toDebugString().c_str(), name.c_str(), magicEffect->mId.toDebugString().c_str());
            continue;
        }
        if (const char* why = refusal(caster, target, *magicEffect, stats.getMagicEffects()))
        {
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[PREDICT] %s on %s: %s not predicted (%s)",
                spellId.toDebugString().c_str(), name.c_str(), magicEffect->mId.toDebugString().c_str(), why);
            continue;
        }
        playHit(target, *magicEffect);
        sPredictions.push_back({ target, spellId, magicEffect->mId, std::chrono::steady_clock::now() });
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[PREDICT] %s on %s: %s hit played", spellId.toDebugString().c_str(),
            name.c_str(), magicEffect->mId.toDebugString().c_str());
    }
}

bool mwmp::SpellPrediction::consume(const MWWorld::Ptr& target, const MWMechanics::ActiveSpells::ActiveSpellParams& params,
    const ESM::ActiveEffect& effect)
{
    if (!mwmp::PlayerRegistry::isDedicatedPlayer(target) && !mwmp::ActorSync::isCopy(target))
        return false;
    const std::string name = target.getCellRef().getRefId().toDebugString();
    const bool ownCast = params.getCaster() == MWMechanics::getPlayer().getCellRef().getRefNum();
    dropExpired();
    if (ownCast)
    {
        for (auto it = sPredictions.begin(); it != sPredictions.end(); ++it)
        {
            if (it->target == target && it->spellId == params.getSourceSpellId() && it->effectId == effect.mEffectId)
            {
                const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - it->time).count();
                sPredictions.erase(it);
                LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[PREDICT] echo %s on %s: %s already played %lld ms ago",
                    params.getSourceSpellId().toDebugString().c_str(), name.c_str(),
                    effect.mEffectId.toDebugString().c_str(), static_cast<long long>(ms));
                return true;
            }
        }
    }
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[PREDICT] echo %s on %s: %s hit played now (%s)",
        params.getSourceSpellId().toDebugString().c_str(), name.c_str(), effect.mEffectId.toDebugString().c_str(),
        ownCast ? "not predicted" : "other caster");
    return false;
}

bool mwmp::SpellPrediction::setEnabled(bool enabled)
{
    sEnabled = enabled;
    if (!enabled)
        sPredictions.clear();
    return sEnabled;
}

bool mwmp::SpellPrediction::isEnabled()
{
    return sEnabled;
}
