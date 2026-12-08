#ifndef OPENMW_MWMP_ACTORSYNC_HPP
#define OPENMW_MWMP_ACTORSYNC_HPP

#include <components/esm/position.hpp>
#include <components/openmw-mp/Base/BaseStructs.hpp>

#include <osg/Vec3f>

#include "../mwworld/ptr.hpp"

namespace ESM
{
    struct Cell;
}

namespace MWRender
{
    class Animation;
}

namespace MWWorld
{
    class CellStore;
}

namespace mwmp
{
    // Actors on the network: copies of actors simulated by another client, targets named in packets, movement,
    // cell changes and deaths of the local player and local actors
    namespace ActorSync
    {
        osg::Vec3f getLinearInterpolation(osg::Vec3f start, osg::Vec3f end, float percent);
        ESM::Position getPositionFromVector(osg::Vec3f vector);

        void spawnLeveledCreatures(MWWorld::CellStore* cellStore);

        // An actor run here lies dead for good: what its body no longer does is no longer sent
        void onDeathAnimationFinished(const MWWorld::Ptr& actor);

        // A copy of an actor whose authority is another client (DedicatedActor)
        bool isCopy(const MWWorld::Ptr& actor);
        // A copy teleported to another cell records it on its DedicatedActor (cell change approved)
        void onCopyCellChange(const MWWorld::Ptr& actor, MWWorld::CellStore* cell);

        MWWorld::Ptr getPlayerPtr(const mwmp::Target& target);
        MWWorld::Ptr getTargetActorPtr(const mwmp::Target& target);

        mwmp::Target getTarget(const MWWorld::Ptr& ptr);
        void clearTarget(mwmp::Target& target);
        bool isEmptyTarget(const mwmp::Target& target);

        // Killer of the local player or a local actor (unless already known, e.g. from a weapon hit)
        void recordKiller(const MWWorld::Ptr& victim, const MWWorld::Ptr& killer);
        // Sends the death of the local player or a local actor with the chosen animation
        void sendLocalDeath(const MWWorld::Ptr& ptr, int deathState);
        // A player brought back to life has nothing in hand: draw state, attack in progress, weapon and shield shown.
        // False for any other actor and outside a multiplayer game, left as they are
        bool sheatheResurrected(const MWWorld::Ptr& ptr, MWRender::Animation& animation);
        // Action sound of the local player (pick up, harvest...) sent to the others
        void sendActionSound(const MWWorld::Ptr& actor, const ESM::RefId& soundId);
        // Death animation received for a remote player or actor (false if there is none)
        bool getRemoteDeathState(const MWWorld::Ptr& ptr, int& deathState);
        // Death start point, 1 (end of the animation) for a networked actor whose death animation
        // is already finished, as in 0.8.1, so a corpse lies down instead of replaying its fall
        float getDeathStartPoint(const MWWorld::Ptr& ptr, float startpoint);

        // Movement intent (position, rotation) of the local player or a local actor, read by updatePosition to know
        // whether to send the position; as in 0.8.1 (lost in the merge)
        void updateLocalDirection(const MWWorld::Ptr& ptr, const float position[3], const float rotation[3]);
        // Actor moved to another cell by a script (PositionCell): ID_ACTOR_CELL_CHANGE, as in 0.8.1
        // targetCell/targetPos : the cell and position requested by the script. On a client without authority the
        // local move of a DedicatedActor is denied (World::moveObject), so the request itself is sent, as in 0.8.1
        void sendActorCellChangeIfMoved(const MWWorld::Ptr& actor, const ESM::Cell& originalCell,
            const ESM::Cell& targetCell, const ESM::Position& targetPos);

        // Collision of a remote player (or of any other actor) disabled by the server (ID_WORLD_COLLISION_OVERRIDE)
        bool isActorCollisionDisabled(const MWWorld::Ptr& ptr);
    }
}

#endif // OPENMW_MWMP_ACTORSYNC_HPP
