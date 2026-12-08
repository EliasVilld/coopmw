#ifndef OPENMW_MWMP_CRIMESYNC_HPP
#define OPENMW_MWMP_CRIMESYNC_HPP

#include <components/esm3/effectlist.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/openmw-mp/Base/BaseStructs.hpp>

#include "../mwmechanics/damagesourcetype.hpp"
#include "../mwworld/ptr.hpp"

namespace mwmp
{
    // Crimes in coop. OpenMW only lets the local player commit a crime (MechanicsManager::commitCrime), so the
    // criminal's own client has to see it, while the NPCs involved may be copies run by another player (the authority
    // of their cell).
    // - A weapon or a hostile spell that hits a copy notifies it locally (assault), and the
    //   authority's ID_ACTOR_DEATH naming the local player as the killer reports the murder here.
    // - Beyond the 0.8.1 limit: a guard copy that starts pursuing the local player asks the
    //   guard's authority (coop channel "coop.crime", relayed by the server) to run the pursuit; once the guard
    //   reaches that player, the authority tells the player's client, which opens the arrest dialogue.
    // - An arrest waits while the local player is already in a dialogue or in jail (0.8.1 block).
    namespace CrimeSync
    {
        constexpr const char* Channel = "coop.crime";

        // Engine hook (CastSpell::inflict): the local player's spell reached the copy of an actor
        void onSpellHitCopy(const MWWorld::Ptr& caster, const MWWorld::Ptr& target, const ESM::EffectList& effects,
            ESM::RangeType range);

        // The local player hits the copy of an actor, or misses it: assault, combat and OnPCHitMe as in Npc::onHit, without
        // the damage, which the authority applies. Nothing for another attacker or a player's copy
        void onHitCopy(const MWWorld::Ptr& attacker, const MWWorld::Ptr& victim, MWMechanics::DamageSourceType sourceType);

        // Engine hook (Cell::readDeath): the authority reports the death of a copy, with its killer
        void onCopyDeath(const MWWorld::Ptr& victim, const Target& killer);

        // Engine hook (MechanicsManager::reportCrime): a guard starts pursuing the local player; bounty: the
        // player's bounty once this crime is added
        void onPursuit(const MWWorld::Ptr& guard, const MWWorld::Ptr& player, int bounty);

        // Engine hook (AiPursue): true while the arrest of this target must wait (local player in a
        // dialogue or in jail)
        bool deferArrest(const MWWorld::Ptr& target);

        // Engine hook (AiPursue, target reached): when the target is another player, asks that player's client to
        // open the arrest dialogue and returns true (the pursuit ends here)
        bool arrestRemotePlayer(const MWWorld::Ptr& guard, const MWWorld::Ptr& target);
    }
}

#endif // OPENMW_MWMP_CRIMESYNC_HPP
