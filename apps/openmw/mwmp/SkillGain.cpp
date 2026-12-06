#include "SkillGain.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include <components/esm3/effectlist.hpp>
#include <components/esm3/loadmgef.hpp>
#include <components/misc/constants.hpp>
#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/ptr.hpp"

#include "CombatSync.hpp"
#include "DedicatedPlayer.hpp"
#include "PlayerRegistry.hpp"

namespace
{
    constexpr int sNoBolt = -1;

    struct PendingGain
    {
        ESM::RefId mSpellId;
        ESM::EffectList mEffects;
        ESM::RefId mSkill;
        int mUsageType;
        bool mHitAlly; // by the touch effects of the same spell
        int mProjectileId = sNoBolt;
    };
    std::vector<PendingGain> sPending;

    struct Hits
    {
        bool mAlly = false;
        bool mOther = false;
    };

    bool isProtectedAlly(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim)
    {
        return mwmp::CombatSync::isPvpBlocked(attacker, victim)
            && (mwmp::CombatSync::isTeamMember(attacker, victim) || mwmp::CombatSync::isTeamMember(victim, attacker));
    }

    bool hasProtectedAlly()
    {
        for (const auto& [guid, player] : mwmp::PlayerRegistry::getPlayers())
            if (player != nullptr && isProtectedAlly(MWMechanics::getPlayer(), player->getPtr()))
                return true;
        return false;
    }

    bool isHarmful(const ESM::IndexedENAMstruct& effect, ESM::RangeType range)
    {
        if (effect.mData.mRange != range)
            return false;
        const ESM::MagicEffect* magicEffect
            = MWBase::Environment::get().getESMStore()->get<ESM::MagicEffect>().search(effect.mData.mEffectID);
        return magicEffect != nullptr && (magicEffect->mData.mFlags & ESM::MagicEffect::Harmful);
    }

    bool hasHarmful(const ESM::EffectList& effects, ESM::RangeType range)
    {
        return std::any_of(effects.mList.begin(), effects.mList.end(),
            [&](const ESM::IndexedENAMstruct& effect) { return isHarmful(effect, range); });
    }

    // The actors reached by the harmful effects of this range: the direct target, and those in the area
    Hits findHits(const ESM::EffectList& effects, ESM::RangeType range, const MWWorld::Ptr& target,
        const osg::Vec3f& position)
    {
        std::vector<MWWorld::Ptr> actors;
        if (!target.isEmpty())
            actors.push_back(target);
        // Same radius as the explosion of a spell
        static const int unitsPerFoot = static_cast<int>(std::ceil(Constants::UnitsPerFoot));
        int area = 0;
        for (const ESM::IndexedENAMstruct& effect : effects.mList)
            if (isHarmful(effect, range))
                area = std::max(area, static_cast<int>(effect.mData.mArea));
        if (area > 0)
            MWBase::Environment::get().getMechanicsManager()->getActorsInRange(
                position, static_cast<float>(area * unitsPerFoot), actors);

        const MWWorld::Ptr player = MWMechanics::getPlayer();
        Hits hits;
        for (const MWWorld::Ptr& actor : actors)
        {
            if (actor == player || !actor.getClass().isActor()
                || actor.getClass().getCreatureStats(actor).isDead())
                continue;
            (isProtectedAlly(player, actor) ? hits.mAlly : hits.mOther) = true;
        }
        return hits;
    }

    void give(const PendingGain& gain, const char* why)
    {
        const MWWorld::Ptr player = MWMechanics::getPlayer();
        player.getClass().skillUsageSucceeded(player, gain.mSkill, gain.mUsageType);
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "[SKILLGAIN] %s: given (%s)",
            gain.mSpellId.toDebugString().c_str(), why);
    }
}

bool mwmp::SkillGain::isGainedOnHit(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim)
{
    return !isProtectedAlly(attacker, victim);
}

bool mwmp::SkillGain::isGainedAtCast(const MWWorld::Ptr& target, const osg::Vec3f& hitPosition,
    const ESM::RefId& spellId, const ESM::EffectList& effects, ESM::RefId skill, int usageType)
{
    const bool touch = hasHarmful(effects, ESM::RT_Touch);
    const bool bolt = hasHarmful(effects, ESM::RT_Target);
    if ((!touch && !bolt) || !hasProtectedAlly())
        return true;

    Hits hits;
    if (touch && !target.isEmpty())
        hits = findHits(effects, ESM::RT_Touch, target, hitPosition);
    if (hits.mOther || (!bolt && !hits.mAlly))
        return true;
    if (bolt)
        sPending.push_back({ spellId, effects, skill, usageType, hits.mAlly });
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "[SKILLGAIN] %s: %s", spellId.toDebugString().c_str(),
        bolt ? "waits for the impact" : "refused (only allies hit)");
    return false;
}

void mwmp::SkillGain::onBoltLaunched(const MWWorld::Ptr& caster, const ESM::RefId& spellId, int projectileId)
{
    if (sPending.empty() || caster != MWMechanics::getPlayer())
        return;
    // Launched by the cast that has just added its gain
    PendingGain& gain = sPending.back();
    if (gain.mProjectileId == sNoBolt && gain.mSpellId == spellId)
        gain.mProjectileId = projectileId;
}

void mwmp::SkillGain::onBoltHit(int projectileId, const MWWorld::Ptr& target, const osg::Vec3f& position)
{
    const auto it = std::find_if(sPending.begin(), sPending.end(),
        [&](const PendingGain& gain) { return gain.mProjectileId == projectileId; });
    if (it == sPending.end())
        return;
    const PendingGain gain = *it;
    sPending.erase(it);

    const Hits hits = findHits(gain.mEffects, ESM::RT_Target, target, position);
    if (hits.mOther)
        give(gain, "someone else hit");
    else if (!hits.mAlly && !gain.mHitAlly)
        give(gain, "nobody hit");
    else
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "[SKILLGAIN] %s: refused (only allies hit)",
            gain.mSpellId.toDebugString().c_str());
}

void mwmp::SkillGain::onBoltRemoved(int projectileId)
{
    for (PendingGain& gain : sPending)
        if (gain.mProjectileId == projectileId)
            gain.mProjectileId = sNoBolt;
}

void mwmp::SkillGain::update()
{
    std::erase_if(sPending, [](const PendingGain& gain) {
        if (gain.mProjectileId != sNoBolt)
            return false;
        if (!gain.mHitAlly)
            give(gain, "no impact");
        return true;
    });
}

void mwmp::SkillGain::clear()
{
    sPending.clear();
}
