#ifndef OPENMW_MWMP_WORLDSYNC_HPP
#define OPENMW_MWMP_WORLDSYNC_HPP

#include <string>

#include <components/esm/refid.hpp>

#include <osg/Quat>

#include "../mwworld/ptr.hpp"

namespace MWPhysics
{
    class PhysicsSystem;
}

namespace mwmp
{
    // World objects: overrides sent by the server (collision, door destinations) and objects moved by scripts
    namespace WorldSync
    {
        // Collision of an item placed in the world when the server asks for it (ID_WORLD_COLLISION_OVERRIDE : all
        // placed objects, or some refIds), as the item classes did in 0.8.1 (their insertObject no longer exists
        // in 0.52)
        void addPlacedObjectCollision(const MWWorld::Ptr& ptr, const std::string& mesh, const osg::Quat& rotation,
            MWPhysics::PhysicsSystem& physics);

        // Destination of a teleport door, replaced if the server sent an override for it
        // (ID_WORLD_DESTINATION_OVERRIDE), as Door::activate did in 0.8.1
        ESM::RefId getDoorDestinationCell(const ESM::RefId& destCell);

        // Move or rotation of an object (not an actor) by a script, sent to the other players at most every 0.25 s
        // per object, always with the latest value (a mod that animates an object every frame does not flood the
        // network, and the final state always arrives). updateScriptedTransforms is called every frame
        void queueScriptedTransform(const MWWorld::Ptr& ptr, bool moved, bool rotated);
        void updateScriptedTransforms(float dt);

        // Nothing of the previous server kept after the return to the server browser (pending scripted
        // transforms would be sent for the object with the same RefNum in the next world)
        void reset();
    }
}

#endif // OPENMW_MWMP_WORLDSYNC_HPP
