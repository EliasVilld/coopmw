#ifndef OPENMW_MWMP_SKILLGAIN_HPP
#define OPENMW_MWMP_SKILLGAIN_HPP

#include <components/esm/refid.hpp>

namespace ESM
{
    struct EffectList;
}

namespace MWWorld
{
    class Ptr;
}

namespace osg
{
    class Vec3f;
}

namespace mwmp
{
    // Hitting an ally while the server forbids PvP between allies raises no skill, weapons and harmful spells alike.
    // A spell raises its skill when it is cast, before its targets are known: the gain of a harmful bolt waits for
    // its impact, only while the local player has such an ally. It is refused if the spell hit nobody but protected
    // allies, given otherwise (someone else hit, even with an ally; ground; lost bolt).
    namespace SkillGain
    {
        // Whether a hit of attacker on victim raises the attacker's skills (victim may be empty)
        bool isGainedOnHit(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim);

        // Whether the local player gains this skill right away when casting. False: never, or at the impact of the bolt
        bool isGainedAtCast(const MWWorld::Ptr& target, const osg::Vec3f& hitPosition, const ESM::RefId& spellId,
            const ESM::EffectList& effects, ESM::RefId skill, int usageType);

        void onBoltLaunched(const MWWorld::Ptr& caster, const ESM::RefId& spellId, int projectileId);
        void onBoltHit(int projectileId, const MWWorld::Ptr& target, const osg::Vec3f& position);
        // Any bolt removed: without an impact, its gain is given at the next update
        void onBoltRemoved(int projectileId);

        // Every frame in game: gives the gains whose bolt could not be launched, or was lost
        void update();
        // Out of a game
        void clear();
    }
}

#endif // OPENMW_MWMP_SKILLGAIN_HPP
