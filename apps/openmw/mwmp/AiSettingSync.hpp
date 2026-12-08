#ifndef OPENMW_MWMP_AISETTINGSYNC_HPP
#define OPENMW_MWMP_AISETTINGSYNC_HPP

#include "../mwmechanics/aisetting.hpp"
#include "../mwworld/ptr.hpp"

namespace mwmp
{
    // AI settings (hello, fight, flee, alarm) of an actor changed by a script, carried by the coop channel
    // (CoopChannel, "actor.aisetting"): a crime or an aggression can be judged by a client that only has a copy of
    // the actor. Changes made by Lua scripts, spells or the engine itself are not sent.
    // Server side (files/tes3mp/core-scripts/scripts/actorAiSettings.lua): relays the change to the other players and
    // keeps it with the actor in its cell, for the players who come later.
    // Payload lines: client -> server "<cell>\t<refNum>-<mpNum>\t<refId>\t<setting>\t<value>", server -> client the same
    // without the cell.
    namespace AiSettingSync
    {
        // Engine hook: a script run in this context (Interpreter::Context types) has set this AI setting.
        // Sent by the client that runs the AI of the actor (scripts and console), or by the one whose dialogue did
        // it, when the value differs from the last one sent or received
        void onScripted(const MWWorld::Ptr& actor, MWMechanics::AiSetting setting, unsigned short contextType);

        // This actor is now tracked in one of the loaded cells: applies the values received before that
        void onActorLoaded(const MWWorld::Ptr& actor);

        // Forgets the values of the previous server
        void reset();
    }
}

#endif // OPENMW_MWMP_AISETTINGSYNC_HPP
