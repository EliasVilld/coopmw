#ifndef OPENMW_MWMP_WORLDSYNC_HPP
#define OPENMW_MWMP_WORLDSYNC_HPP

#include <string>

#include <components/esm/refid.hpp>

#include <osg/Quat>

#include "../mwworld/doorstate.hpp"
#include "../mwworld/ptr.hpp"

namespace MWPhysics
{
    class PhysicsSystem;
}

namespace MWWorld
{
    class WeatherManager;
}

namespace mwmp
{
    struct Weather;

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

        // Puts a door at once where this state leads it, without animation nor sound: one that moved before the player
        // came, or that the player left while it moved. Nothing when offline
        void settleDoor(const MWWorld::Ptr& door, MWWorld::DoorState state);

        // Move or rotation of an object (not an actor) by a script, sent to the other players at most every 0.25 s
        // per object, always with the latest value (a mod that animates an object every frame does not flood the
        // network, and the final state always arrives). updateScriptedTransforms is called every frame
        void queueScriptedTransform(const MWWorld::Ptr& ptr, bool moved, bool rotated);
        void updateScriptedTransforms(float dt);

        // Latest weather received or sent for a region (ID_WORLD_WEATHER), whatever the region of the local player
        void rememberWeather(const Weather& weather);

        // Indoors the game keeps the weather of the last region visited, and shows it by the windows: after a
        // teleportation, players in the same room saw different ones. While connected, a player entering an interior
        // gets the weather of the region its nearest exit leads to. Called before every update of the weather
        void followInteriorWeather(MWWorld::WeatherManager& weatherManager);

        // Nothing of the previous server kept after the return to the server browser (pending scripted
        // transforms would be sent for the object with the same RefNum in the next world)
        void reset();
    }
}

#endif // OPENMW_MWMP_WORLDSYNC_HPP
