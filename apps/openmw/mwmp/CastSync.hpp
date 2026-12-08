#ifndef OPENMW_MWMP_CASTSYNC_HPP
#define OPENMW_MWMP_CASTSYNC_HPP

#include <string>

#include <components/openmw-mp/Base/BaseStructs.hpp>

#include "../mwworld/ptr.hpp"

namespace mwmp
{
    // Spell casts of the local player and actors (prepared for sending) and of their copies (received and replayed)
    namespace CastSync
    {
        mwmp::Cast* getLocalCast(const MWWorld::Ptr& ptr);
        mwmp::Cast* getDedicatedCast(const MWWorld::Ptr& ptr);

        // A scripted spell skips the success roll, and the release with it; send it anyway (always a
        // success, with its target) so that the copy casts the spell, as for a regular one
        void prepareScriptedCastRelease(const MWWorld::Ptr& caster, const MWWorld::Ptr& target);

        // Whether another client runs the caster, and keeps the charge of its enchanted items: here they cast what that
        // client says they cast
        bool isCopy(const MWWorld::Ptr& caster);

        void resetCast(mwmp::Cast* cast);

        bool getSpellSuccess(std::string spellId, const MWWorld::Ptr& caster);

        void processCast(mwmp::Cast cast, const MWWorld::Ptr& caster);
    }
}

#endif // OPENMW_MWMP_CASTSYNC_HPP
