#include <map>

#include <components/esm3/loadalch.hpp>
#include <components/esm3/loadappa.hpp>
#include <components/esm3/loadarmo.hpp>
#include <components/esm3/loadbook.hpp>
#include <components/esm3/loadclot.hpp>
#include <components/esm3/loadingr.hpp>
#include <components/esm3/loadmisc.hpp>
#include <components/esm3/loadrepa.hpp>
#include <components/esm3/loadweap.hpp>
#include <components/esm/util.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/misc/strings/lower.hpp>
#include <components/openmw-mp/Base/BaseWorldstate.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Utils.hpp>
#include <components/vfs/pathutil.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwphysics/collisiontype.hpp"
#include "../mwphysics/physicssystem.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/weather.hpp"
#include "../mwworld/worldmodel.hpp"

#include "Main.hpp"
#include "LocalPlayer.hpp"
#include "Networking.hpp"
#include "ObjectList.hpp"
#include "WorldSync.hpp"

using namespace mwmp;

void mwmp::WorldSync::addPlacedObjectCollision(const MWWorld::Ptr& ptr, const std::string& mesh,
    const osg::Quat& rotation, MWPhysics::PhysicsSystem& physics)
{
    if (mesh.empty())
        return;
    // Same classes as in 0.8.1
    const unsigned int type = ptr.getType();
    if (type != ESM::Apparatus::sRecordId && type != ESM::Armor::sRecordId && type != ESM::Book::sRecordId
        && type != ESM::Clothing::sRecordId && type != ESM::Ingredient::sRecordId
        && type != ESM::Miscellaneous::sRecordId && type != ESM::Potion::sRecordId && type != ESM::Repair::sRecordId
        && type != ESM::Weapon::sRecordId)
        return;
    mwmp::BaseWorldstate* worldstate = mwmp::Main::get().getNetworking()->getWorldstate();
    // Called for every inserted object: cheap tests first
    if (!worldstate->hasPlacedObjectCollision && worldstate->enforcedCollisionRefIds.empty())
        return;
    // Ids compared without case: the server sends them as typed, the engine keeps those of the data files.
    // A record created by a Lua mod has a generated id, which getRefIdString refuses (exception)
    const ESM::RefId& id = ptr.getCellRef().getRefId();
    bool enforced = false;
    if (id.is<ESM::StringRefId>())
    {
        const std::string& refId = id.getRefIdString();
        enforced = std::any_of(worldstate->enforcedCollisionRefIds.begin(), worldstate->enforcedCollisionRefIds.end(),
            [&](const std::string& enforcedId) { return Misc::StringUtils::ciEqual(enforcedId, refId); });
    }
    if (!worldstate->hasPlacedObjectCollision && !enforced)
        return;
    physics.addObject(ptr, VFS::Path::Normalized(mesh), rotation,
        worldstate->useActorCollisionForPlacedObjects ? MWPhysics::CollisionType_Actor : MWPhysics::CollisionType_World);
}

ESM::RefId mwmp::WorldSync::getDoorDestinationCell(const ESM::RefId& destCell)
{
    const auto& overrides = mwmp::Main::get().getNetworking()->getWorldstate()->destinationOverrides;
    if (overrides.empty())
        return destCell;
    MWWorld::WorldModel* worldModel = MWBase::Environment::get().getWorldModel();
    const MWWorld::CellStore* store = worldModel->findCell(destCell);
    if (store == nullptr)
        return destCell;
    // Keys are cell descriptions, as the server scripts write them ("Balmora, maison de Vori", "-2, -9")
    const auto it = overrides.find(store->getCell()->getEsm3().getShortDescription());
    if (it == overrides.end())
        return destCell;
    const MWWorld::CellStore* target = worldModel->findCell(it->second);
    if (target == nullptr)
        return destCell;
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Door destination %s replaced by %s (server override)",
        it->first.c_str(), it->second.c_str());
    return target->getCell()->getId();
}

namespace
{
    constexpr float sScriptedTransformInterval = 0.25f;

    struct PendingTransform
    {
        bool moved = false;
        bool rotated = false;
        float sinceSent = sScriptedTransformInterval; // first change goes out at once
    };

    std::map<ESM::RefNum, PendingTransform> sPendingTransforms;

    void sendTransform(const MWWorld::Ptr& ptr, PendingTransform& pending)
    {
        mwmp::ObjectList* objectList = mwmp::Main::get().getNetworking()->getObjectList();
        if (pending.moved)
        {
            objectList->reset();
            objectList->packetOrigin = mwmp::CLIENT_GAMEPLAY;
            objectList->addObjectMove(ptr);
            objectList->sendObjectMove();
        }
        if (pending.rotated)
        {
            objectList->reset();
            objectList->packetOrigin = mwmp::CLIENT_GAMEPLAY;
            objectList->addObjectRotate(ptr);
            objectList->sendObjectRotate();
        }
        LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "[TRANSFORM] sent%s%s of %s after %.2f s", pending.moved ? " move" : "",
            pending.rotated ? " rotate" : "", ptr.getCellRef().getRefId().toDebugString().c_str(), pending.sinceSent);
        pending.moved = pending.rotated = false;
        pending.sinceSent = 0.f;
    }
}

void mwmp::WorldSync::queueScriptedTransform(const MWWorld::Ptr& ptr, bool moved, bool rotated)
{
    if (ptr.isEmpty() || !ptr.isInCell() || ptr.getClass().isActor() || !mwmp::Main::get().getLocalPlayer()->isLoggedIn())
        return;
    const ESM::RefNum refNum = ptr.getCellRef().getRefNum();
    if (!refNum.hasContentFile() && refNum.mIndex == 0)
        return;
    PendingTransform& pending = sPendingTransforms[refNum];
    pending.moved |= moved;
    pending.rotated |= rotated;
    if (pending.sinceSent >= sScriptedTransformInterval)
        sendTransform(ptr, pending);
}

void mwmp::WorldSync::updateScriptedTransforms(float dt)
{
    for (auto it = sPendingTransforms.begin(); it != sPendingTransforms.end();)
    {
        PendingTransform& pending = it->second;
        pending.sinceSent += dt;
        if ((pending.moved || pending.rotated) && pending.sinceSent >= sScriptedTransformInterval)
        {
            // Looked up again: the object may have changed cell or been unloaded since
            const MWWorld::Ptr ptr = MWBase::Environment::get().getWorldModel()->getPtr(it->first);
            if (!ptr.isEmpty() && ptr.isInCell())
                sendTransform(ptr, pending);
            else
                pending.moved = pending.rotated = false;
        }
        if (!pending.moved && !pending.rotated && pending.sinceSent > 5.f)
            it = sPendingTransforms.erase(it);
        else
            ++it;
    }
}

namespace
{
    std::map<std::string, Weather> sRegionWeather; // by region, in lower case
    ESM::RefId sFollowedCell;

    // Region of the exterior cell that the nearest exit of an interior leads to, empty if it has none
    ESM::RefId getExitRegion(MWWorld::CellStore* cell)
    {
        osg::Vec3f exit;
        if (!MWBase::Environment::get().getWorld()->findInteriorPositionInWorldSpace(cell, exit))
            return ESM::RefId();
        return MWBase::Environment::get()
            .getWorldModel()
            ->getExterior(ESM::positionToExteriorCellLocation(exit.x(), exit.y()), false)
            .getCell()
            ->getRegion();
    }
}

void mwmp::WorldSync::rememberWeather(const Weather& weather)
{
    sRegionWeather[Misc::StringUtils::lowerCase(weather.region)] = weather;
}

void mwmp::WorldSync::followInteriorWeather(MWWorld::WeatherManager& weatherManager)
{
    const MWWorld::Ptr player = MWBase::Environment::get().getWorld()->getPlayerPtr();
    if (!Main::isConnected() || !player.isInCell())
        return;

    MWWorld::CellStore* cell = player.getCell();
    if (cell->getCell()->getId() == sFollowedCell)
        return;
    sFollowedCell = cell->getCell()->getId();

    // Outdoors, or a cell open to the sky or with its own region: the game's rules
    if (cell->isExterior() || cell->isQuasiExterior() || !cell->getCell()->getRegion().empty())
        return;

    const ESM::RefId region = getExitRegion(cell);
    if (!region.is<ESM::StringRefId>() || region == weatherManager.getCurrentRegion())
        return;

    weatherManager.playerTeleported(region, false);

    const std::string& name = region.getRefIdString();
    const auto known = sRegionWeather.find(Misc::StringUtils::lowerCase(name));
    if (known != sRegionWeather.end())
    {
        const Weather& weather = known->second;
        weatherManager.setRegionWeather(name, weather.currentWeather, weather.nextWeather, weather.queuedWeather,
            weather.transitionFactor, true);
    }
    LOG_MESSAGE_SIMPLE(TimedLog::LOG_VERBOSE, "Weather of region %s followed indoors", name.c_str());
}

void mwmp::WorldSync::settleDoor(const MWWorld::Ptr& door, MWWorld::DoorState state)
{
    if (!mwmp::Main::isConnected())
        return;
    osg::Vec3f rotation = door.getRefData().getPosition().asRotationVec3();
    rotation.z() = door.getCellRef().getPosition().rot[2];
    if (state == MWWorld::DoorState::Opening) // as World::rotateDoor
        rotation.z() += osg::DegreesToRadians(90.f);
    MWBase::Environment::get().getWorld()->rotateObject(door, rotation, MWBase::RotationFlag_none);
    door.getClass().setDoorState(door, MWWorld::DoorState::Idle);
}

void mwmp::WorldSync::reset()
{
    sPendingTransforms.clear();
    sRegionWeather.clear();
    sFollowedCell = ESM::RefId();
    mwmp::Main::get().getNetworking()->getWorldstate()->destinationOverrides.clear();
    mwmp::Main::get().getNetworking()->getWorldstate()->forgetExploredMapTiles();
    mwmp::Main::get().getNetworking()->getWorldstate()->destinationOverrides.clear();
}
