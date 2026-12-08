#ifndef OPENMW_MWMP_COMBATSYNC_HPP
#define OPENMW_MWMP_COMBATSYNC_HPP

#include <string>
#include <string_view>

#include <components/openmw-mp/Base/BaseStructs.hpp>

#include <osg/Quat>
#include <osg/Vec3f>

#include "../mwmechanics/activespells.hpp"
#include "../mwmechanics/damagesourcetype.hpp"
#include "../mwworld/ptr.hpp"

namespace MWRender
{
    class Animation;
}

namespace mwmp
{
    // Attacks of the local player and actors (prepared for sending) and of their copies (received and replayed),
    // hits on actors simulated by another client, and the server's PvP rules
    namespace CombatSync
    {
        mwmp::Attack* getLocalAttack(const MWWorld::Ptr& ptr);
        mwmp::Attack* getDedicatedAttack(const MWWorld::Ptr& ptr);

        bool isUsingRangedWeapon(const MWWorld::Ptr& ptr);

        // Record the melee attack type chosen by the character controller of the local player or a local actor,
        // so the copies on other clients play the same one
        void recordLocalAttackType(const MWWorld::Ptr& ptr, const std::string& attackType);

        // Send a local actor's attack packet at once (the release, like the press, so the copies hold it as long)
        void sendLocalAttackNow(const MWWorld::Ptr& actor, mwmp::Attack& attack);

        // Tell a copied actor (DedicatedActor) that its character controller started winding up an attack, so it
        // releases the received press after as long as the authority held it (instant: animation without wind up)
        void notifyDedicatedWindUp(const MWWorld::Ptr& ptr, bool instant);
        // Tell the copy of a player (DedicatedPlayer) that its character controller released an attack
        void notifyDedicatedRelease(const MWWorld::Ptr& ptr);

        // Attack group of a non-bipedal creature (attack1/2/3, swimattack1/2/3) chosen from the melee attack type
        // (chop, slash, thrust: the one sent by the authority, or received by a copy), so both clients play the same
        // one; randomGroup (the engine's random choice) is kept when there is no type or no such group
        std::string chooseCreatureAttackGroup(const MWWorld::Ptr& ptr, std::string_view attackType,
            const std::string& randomGroup, const MWRender::Animation& animation);

        // Start and end of an attack of the local player (weapon drawn) prepared for sending, as in 0.8.1
        void updatePlayerAttack(const MWWorld::Ptr& player, bool attackingOrSpell);
        // Block decided by the attacker's client (its roll, sent in the attack packet); for a remote attacker, the
        // received result replaces the local roll, so that both clients see the same block
        bool resolveBlock(const MWWorld::Ptr& attacker, bool rolledBlock);
        // Bow, crossbow or thrown weapon shot on release (as in 0.8.1, lost in the merge). Local shooter: weapon,
        // ammunition, strength and projectile origin prepared for sending. Remote shooter: strength and origin
        // replaced by the received ones. ammo is empty for a thrown weapon
        void updateRangedAttack(const MWWorld::Ptr& actor, const MWWorld::Ptr& weapon, const MWWorld::Ptr& ammo,
            float& attackStrength, osg::Vec3f& launchPos, osg::Quat& orient);
        // A projectile of attacker lands, on an actor or not: its attack, when simulated here, starts again as a ranged
        // hit without the target and damage of the previous one. nullptr for an attacker that is not simulated here
        mwmp::Attack* beginProjectileHit(const MWWorld::Ptr& attacker);

        // A hit on an actor simulated by another client (remote player, or NPC
        // or creature whose cell authority is elsewhere) is not handled by its local copy. If the attacker is local,
        // the raw hit (before armor) is sent to the victim's client, whose Lua combat scripts apply armor,
        // difficulty, stagger and the mods' handlers (processAttack). A missed melee strike is already sent by
        // Npc/Creature::hit. Returns true if the hit belongs to another client (LuaManager::onHit then sends no
        // local Hit event). IsHealth (health or fatigue damage) for the local prediction of the hit sound
        // (HitResult::predict)
        bool redirectHitToVictimOwner(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim, float damage,
            const osg::Vec3f& hitPosition, bool successful, MWMechanics::DamageSourceType sourceType,
            bool isHealth = true);

        void assignAttackTarget(mwmp::Attack* attack, const MWWorld::Ptr& target);
        void resetAttack(mwmp::Attack* attack);

        void processAttack(mwmp::Attack attack, const MWWorld::Ptr& attacker);

        // See whether playerChecked belongs to playerWithTeam's team
        // Note: This is not supposed to also check if playerWithTeam is on playerChecked's
        //       team, because it should technically be possible to be allied to someone
        //       who isn't mutually allied to you
        bool isTeamMember(const MWWorld::Ptr& playerChecked, const MWWorld::Ptr& playerWithTeam);

        // Forgets the hits exchanged by players who are now allied, and stops the fights of their followers (summons,
        // companions) against the other one's side: only a hit received after the alliance can start a fight
        void forgetHitsBetweenAllies();
        // Whether the hit that ally (siding with actor) exchanged with target must not make actor attack target: both
        // are players, and target is allied to ally, or is the player actor follows or one of that player's allies
        bool isForgivenHit(const MWWorld::Ptr& actor, const MWWorld::Ptr& ally, const MWWorld::Ptr& target);

        // Attack or harmful spell of a player on another forbidden by the server's settings (PvP, PvP between
        // allies). Settings absent: allowed, as in TES3MP 0.8.1
        bool isPvpBlocked(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim);
        // Removes the harmful effects of a player caster from a spell reaching the target when PvP is blocked (every
        // path: touch, projectile, area, Lua mods). False if no effect is left
        bool removePvpBlockedEffects(
            const MWWorld::Ptr& target, MWMechanics::ActiveSpells::ActiveSpellParams& params);
    }
}

#endif // OPENMW_MWMP_COMBATSYNC_HPP
