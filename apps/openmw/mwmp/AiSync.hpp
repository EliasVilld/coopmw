#ifndef OPENMW_MWMP_AISYNC_HPP
#define OPENMW_MWMP_AISYNC_HPP

#include <set>

#include <osg/Vec3f>

#include "../mwworld/ptr.hpp"

namespace MWMechanics
{
    class Actors;
    class SidingCache;
}

namespace mwmp
{
    // AI of the actors in multiplayer: where it runs, and the fights and followed players sent as ID_ACTOR_AI
    namespace AiSync
    {
        // What scripts and the character controller should read as "AI enabled". In multiplayer the global
        // AI flag stays off (0.8.1 legacy) while local actors run their AI, so this is true; offline, the real flag.
        bool isAIEnabled();

        // True when this client runs the AI of the actor: offline, or an actor we have authority over. The global
        // AI flag stays off online, which must not turn off collision avoidance for our own actors.
        bool isAIRunHere(const MWWorld::Ptr& ptr);

        // Squared distance from the actor to the player who brings it to life: the local player (playerPos) or, for an
        // actor run here, the closest player. Otherwise an actor far from its authority stands still, even next to
        // another player
        float getProcessingDistance2(const MWWorld::Ptr& actor, const osg::Vec3f& playerPos);

        // Whether an actor starting to greet the local player on approach says its greeting voice line. Turned off by the
        // "NPC greetings" setting, the actor then only turns toward the player. Logged in verbose mode
        bool canSayGreeting(const MWWorld::Ptr& actor);

        // "tai" and debug.toggleAI would turn the AI of every copied actor back on, against
        // the cell authority. True (logged) when the toggle is refused because we are online.
        bool isAIToggleBlocked();

        // A local actor entering combat on its own (engageCombat, hit, crime) tells the other players; their copy
        // only goes into combat on ID_ACTOR_AI (combat music, AI.getTargets of the copy)
        void sendStartCombat(const MWWorld::Ptr& actor, const MWWorld::Ptr& target);

        // A script has changed the Fight setting of an actor (SetFight, ModFight). In a dialogue, only the client of the
        // player who talks runs it: when that player does not run the actor, and it would now attack them on sight, the
        // fight is sent to the client that runs it
        void onScriptedFight(const MWWorld::Ptr& actor, unsigned short contextType);

        // The client that takes over an actor may never have heard of its fights, or of the player it follows (it connected or
        // loaded the cell after they started), and would run the actor without them: the client that stops running it
        // sends them again
        void sendOngoingAi(const MWWorld::Ptr& actor);

        // End of an actor's combat by a script (StopCombat), sent as ID_ACTOR_AI "COMBAT without a target": the
        // server relays it as is, and our client stops the combat (DedicatedActor::setAi). Not "CANCEL": it would
        // empty the actor's whole AI (a companion would stop following).
        // wasInCombat: local state before the stop. An actor whose authority is another player has no combat in its
        // local AI (it runs on the authority): the stop is then sent unconditionally, at most once per second and per
        // actor (a script can call StopCombat every frame)
        void sendStopCombat(const MWWorld::Ptr& actor, bool wasInCombat);

        // Adds the followers of the remote players present, recursively, as Actors::getEnemiesNearby does for those of the
        // local player: they are not enemies nearby for him
        void addRemotePlayersFollowers(const MWMechanics::Actors& actors, std::set<MWWorld::Ptr>& followers);

        // Whether the actor sides with a remote player present (follows or escorts them, directly or through another
        // follower). Like the local player's followers, it never starts a fight on its own against a player or a player's
        // follower: only a real fight (a hit) makes it attack them
        bool sidesWithRemotePlayer(const MWWorld::Ptr& actor, MWMechanics::SidingCache& cachedAllies);

        // Whether the actor follows this target, other than under a Command spell
        bool isFollowing(const MWWorld::Ptr& actor, const MWWorld::Ptr& target);

        // End of the following of a player, received as ID_ACTOR_AI "FOLLOW without a target"
        void stopFollowing(const MWWorld::Ptr& actor);

        // End of the escort of a player, received as ID_ACTOR_AI "ESCORT without a target". An escort about to arrive is left to
        // end by itself: a script may be waiting for that here (GetAiPackageDone)
        void stopEscorting(const MWWorld::Ptr& actor);

        // Whether the actor escorts someone to this place
        bool isEscorting(const MWWorld::Ptr& actor, const osg::Vec3f& destination);

        // A script makes an actor escort a player (called before it does): sent to the others whether we have authority over
        // the actor or not, as for AiFollow. An escort already under way is not sent again
        void onScriptedEscort(
            const MWWorld::Ptr& actor, const ESM::RefId& targetId, float duration, const osg::Vec3f& destination);

        // A script makes an actor wait or wander (called before it does): for one that follows or escorts a player and that
        // we do not run, possibly in a cell that nobody has loaded, the order is sent to the client that runs it and the
        // server forgets the following. The idle animations asked are not part of the packet
        void onScriptedWander(const MWWorld::Ptr& actor, int distance, int duration, bool repeat);

        // Sends that end when the actor has stopped following or escorting a player here (script, dialogue, mod, end of the package),
        // whether we have authority over it or not: the server must not give the follower back at the next connection
        void updateFollow(const MWWorld::Ptr& actor);

        // Tells the server that an actor run here no longer fights a player, so that it stops following that fight
        // (actorFights.lua)
        void updateFight(const MWWorld::Ptr& actor);

        // Forgets the fights and the followers known and the stops sent on the previous server (return to the server browser)
        void reset();
    }
}

#endif // OPENMW_MWMP_AISYNC_HPP
