#include <components/esm3/loadlevlist.hpp>
#include <components/esm3/loadweap.hpp>
#include <components/misc/rng.hpp>
#include <components/openmw-mp/TimedLog.hpp>
#include <components/openmw-mp/Utils.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/creaturestats.hpp"
#include "../mwmechanics/drawstate.hpp"
#include "../mwmechanics/levelledlist.hpp"
#include "../mwrender/animation.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/worldmodel.hpp"

#include "ActorList.hpp"
#include "ActorSync.hpp"
#include "CellController.hpp"
#include "DedicatedActor.hpp"
#include "DedicatedPlayer.hpp"
#include "LocalActor.hpp"
#include "LocalPlayer.hpp"
#include "Main.hpp"
#include "NetId.hpp"
#include "Networking.hpp"
#include "PlayerRegistry.hpp"

using namespace mwmp;

osg::Vec3f mwmp::ActorSync::getLinearInterpolation(osg::Vec3f start, osg::Vec3f end, float percent)
{
    osg::Vec3f position(percent, percent, percent);

    return (start + osg::componentMultiply(position, (end - start)));
}

ESM::Position mwmp::ActorSync::getPositionFromVector(osg::Vec3f vector)
{
    ESM::Position position;
    position.pos[0] = vector.x();
    position.pos[1] = vector.y();
    position.pos[2] = vector.z();

    return position;
}

// Inspired by similar code in mwclass\creaturelevlist.cpp
//
// TODO: Add handling of scaling based on leveled list's assigned scale
void mwmp::ActorSync::spawnLeveledCreatures(MWWorld::CellStore* cellStore)
{
    MWWorld::CellRefList<ESM::CreatureLevList> *creatureLevList = cellStore->getCreatureLists();
    mwmp::ObjectList *objectList = mwmp::Main::get().getNetworking()->getObjectList();
    objectList->reset();
    objectList->packetOrigin = mwmp::CLIENT_GAMEPLAY;

    int spawnCount = 0;

    for (auto &lref : creatureLevList->mList)
    {
        MWWorld::Ptr ptr(&lref, cellStore);

        auto* levListBase = static_cast<const ESM::LevelledListBase*>(ptr.get<ESM::CreatureLevList>()->mBase);
        ESM::RefId id = MWMechanics::getLevelledItem(levListBase, true, Misc::Rng::getGenerator());

        if (!id.empty())
        {
            const MWWorld::ESMStore& store = MWBase::Environment::get().getWorld()->getStore();
            MWWorld::ManualRef manualRef(store, id);
            manualRef.getPtr().getCellRef().setPosition(ptr.getCellRef().getPosition());
            MWWorld::Ptr placed = MWBase::Environment::get().getWorld()->placeObject(manualRef.getPtr(), ptr.getCell(),
                                                                                     ptr.getCellRef().getPosition());
            objectList->addObjectSpawn(placed);
            MWBase::Environment::get().getWorld()->deleteObject(placed);

            spawnCount++;
        }
    }

    if (spawnCount > 0)
        objectList->sendObjectSpawn();
}

MWWorld::Ptr mwmp::ActorSync::getPlayerPtr(const Target& target)
{
    if (target.guid == mwmp::Main::get().getLocalPlayer()->guid)
    {
        return MWMechanics::getPlayer();
    }
    else
    {
        mwmp::DedicatedPlayer* dedicatedPlayer = mwmp::PlayerRegistry::getPlayer(target.guid);

        if (dedicatedPlayer != nullptr)
        {
            return dedicatedPlayer->getPtr();
        }
    }

    return nullptr;
}

// The actor a Target designates on this client. Unlike an actor id, it cannot be mistaken for
// another actor: actor ids are local counters and may collide between the local player and a player copy
MWWorld::Ptr mwmp::ActorSync::getTargetActorPtr(const mwmp::Target& target)
{
    MWWorld::Ptr targetPtr;

    if (target.isPlayer)
    {
        targetPtr = getPlayerPtr(target);
    }
    else
    {
        auto controller = mwmp::Main::get().getCellController();
        if (controller->isLocalActor(target.refNum, target.mpNum))
        {
            auto* la = controller->getLocalActor(target.refNum, target.mpNum);
            if (la) targetPtr = la->getPtr();
            else LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "mwmp::ActorSync::getTargetActorPtr: getLocalActor nullptr for %i-%i", target.refNum, target.mpNum);
        }
        else if (controller->isDedicatedActor(target.refNum, target.mpNum))
        {
            auto* da = controller->getDedicatedActor(target.refNum, target.mpNum);
            if (da) targetPtr = da->getPtr();
            else LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "mwmp::ActorSync::getTargetActorPtr: getDedicatedActor nullptr for %i-%i", target.refNum, target.mpNum);
        }
    }

    return targetPtr;
}

// Killer and death reporting, called from single hooks in the engine
void mwmp::ActorSync::recordKiller(const MWWorld::Ptr& victim, const MWWorld::Ptr& killer)
{
    if (victim.isEmpty() || killer.isEmpty())
        return;

    if (victim == MWMechanics::getPlayer())
    {
        mwmp::LocalPlayer* localPlayer = mwmp::Main::get().getLocalPlayer();
        if (isEmptyTarget(localPlayer->killer))
            localPlayer->killer = getTarget(killer);
    }
    else if (mwmp::Main::get().getCellController()->isLocalActor(victim))
    {
        mwmp::LocalActor* localActor = mwmp::Main::get().getCellController()->getLocalActor(victim);
        if (localActor && isEmptyTarget(localActor->killer))
            localActor->killer = getTarget(killer);
    }
}

void mwmp::ActorSync::sendActionSound(const MWWorld::Ptr& actor, const ESM::RefId& soundId)
{
    mwmp::ObjectList* objectList = mwmp::Main::get().getNetworking()->getObjectList();
    objectList->reset();
    objectList->packetOrigin = mwmp::CLIENT_GAMEPLAY;
    objectList->addObjectSound(actor, soundId.getRefIdString(), 1.0, 1.0);
    objectList->sendObjectSound();
}

bool mwmp::ActorSync::sheatheResurrected(const MWWorld::Ptr& ptr, MWRender::Animation& animation)
{
    if (!Main::isConnected() || (ptr != MWMechanics::getPlayer() && !PlayerRegistry::isDedicatedPlayer(ptr)))
        return false;

    MWMechanics::CreatureStats& stats = ptr.getClass().getCreatureStats(ptr);
    stats.setDrawState(MWMechanics::DrawState::Nothing);
    stats.setAttackingOrSpell(false);

    // The character controller has forgotten the weapon it had drawn, so it will not play its sheathing
    animation.showWeapons(false);
    animation.showCarriedLeft(animation.updateCarriedLeftVisible(ESM::Weapon::None));
    return true;
}

void mwmp::ActorSync::sendLocalDeath(const MWWorld::Ptr& ptr, int deathState)
{
    if (ptr == MWMechanics::getPlayer())
    {
        mwmp::LocalPlayer* localPlayer = mwmp::Main::get().getLocalPlayer();
        if (!localPlayer->waitingForResurrect)
            localPlayer->sendDeath(static_cast<char>(deathState));
    }
    else if (!ptr.getClass().getCreatureStats(ptr).isDeathAnimationFinished()
        && mwmp::Main::get().getCellController()->isLocalActor(ptr))
    {
        if (mwmp::LocalActor* localActor = mwmp::Main::get().getCellController()->getLocalActor(ptr))
            localActor->sendDeath(static_cast<char>(deathState));
    }
}

void mwmp::ActorSync::updateLocalDirection(const MWWorld::Ptr& ptr, const float position[3], const float rotation[3])
{
    ESM::Position* direction = nullptr;
    if (ptr == MWMechanics::getPlayer())
        direction = &mwmp::Main::get().getLocalPlayer()->direction;
    else if (mwmp::Main::get().getCellController()->isLocalActor(ptr))
    {
        if (mwmp::LocalActor* localActor = mwmp::Main::get().getCellController()->getLocalActor(ptr))
            direction = &localActor->direction;
    }
    if (!direction)
        return;
    for (int i = 0; i < 3; ++i)
    {
        direction->pos[i] = position[i];
        direction->rot[i] = rotation[i];
    }
}

void mwmp::ActorSync::sendActorCellChangeIfMoved(const MWWorld::Ptr& actor, const ESM::Cell& originalCell,
    const ESM::Cell& targetCell, const ESM::Position& targetPos)
{
    // 0.8.1 block of OpPositionCell, lost in the merge: sent with or without authority, the server decides.
    // The local player has its own packets (ID_PLAYER_CELL_CHANGE)
    if (!actor.getClass().isActor() || actor.getCell() == nullptr || actor == MWMechanics::getPlayer())
        return;
    // On the authority, the LocalActor already sends its cell change; a remote player is not a cell actor (its id
    // is generated) and must not be sent as ID_ACTOR_CELL_CHANGE
    if (mwmp::Main::get().getCellController()->isLocalActor(actor) || mwmp::PlayerRegistry::isDedicatedPlayer(actor))
        return;
    // Requested cell, not the actual one: without authority, the local move is refused
    if (mwmp::Main::get().getCellController()->isSameCell(originalCell, targetCell))
        return;

    mwmp::BaseActor baseActor;
    baseActor.refNum = actor.getCellRef().getMpRefNum();
    baseActor.mpNum = actor.getCellRef().getMpNum();
    baseActor.cell = targetCell;
    baseActor.position = targetPos;
    baseActor.isFollowerCellChange = true;

    mwmp::ActorList* actorList = mwmp::Main::get().getNetworking()->getActorList();
    actorList->reset();
    actorList->cell = originalCell;

    LOG_MESSAGE_SIMPLE(TimedLog::LOG_INFO, "Sending ID_ACTOR_CELL_CHANGE about %s %i-%i to server",
        actor.getCellRef().getRefId().toDebugString().c_str(), baseActor.refNum, baseActor.mpNum);
    LOG_APPEND(TimedLog::LOG_INFO, "- Moved from %s to %s", actorList->cell.getDescription().c_str(),
        baseActor.cell.getDescription().c_str());

    actorList->addCellChangeActor(baseActor);
    actorList->sendCellChangeActors();
}

bool mwmp::ActorSync::isActorCollisionDisabled(const MWWorld::Ptr& ptr)
{
    // As in 0.8.1: remote players follow hasPlayerCollision, other actors (local player included) hasActorCollision
    const mwmp::BaseWorldstate* worldstate = mwmp::Main::get().getNetworking()->getWorldstate();
    if (mwmp::PlayerRegistry::isDedicatedPlayer(ptr))
        return !worldstate->hasPlayerCollision;
    return !worldstate->hasActorCollision;
}

float mwmp::ActorSync::getDeathStartPoint(const MWWorld::Ptr& ptr, float startpoint)
{
    mwmp::CellController* cellController = mwmp::Main::get().getCellController();
    if (ptr.getClass().getCreatureStats(ptr).isDeathAnimationFinished()
        && (cellController->isLocalActor(ptr) || cellController->isDedicatedActor(ptr)))
        return 1.f;
    return startpoint;
}

bool mwmp::ActorSync::getRemoteDeathState(const MWWorld::Ptr& ptr, int& deathState)
{
    if (mwmp::PlayerRegistry::isDedicatedPlayer(ptr))
    {
        deathState = mwmp::PlayerRegistry::getPlayer(ptr)->deathState;
        return true;
    }
    mwmp::CellController* cellController = mwmp::Main::get().getCellController();
    if (cellController->hasQueuedDeathState(ptr))
    {
        deathState = static_cast<int>(cellController->getQueuedDeathState(ptr));
        cellController->clearQueuedDeathState(ptr);
        return true;
    }
    return false;
}

mwmp::Target mwmp::ActorSync::getTarget(const MWWorld::Ptr& ptr)
{
    mwmp::Target target;
    clearTarget(target);

    if (!ptr.isEmpty())
    {
        if (ptr == MWMechanics::getPlayer())
        {
            target.isPlayer = true;
            target.guid = mwmp::Main::get().getLocalPlayer()->guid;
        }
        else if (mwmp::PlayerRegistry::isDedicatedPlayer(ptr))
        {
            target.isPlayer = true;
            target.guid = mwmp::PlayerRegistry::getPlayer(ptr)->guid;
        }
        else
        {
            MWWorld::CellRef *ptrRef = &ptr.getCellRef();

            if (ptrRef)
            {
                target.isPlayer = false;
                target.refId = netId(ptrRef->getRefId());
                target.refNum = ptrRef->getMpRefNum();
                target.mpNum = ptrRef->getMpNum();
                target.name = std::string(ptr.getClass().getName(ptr));
            }
        }
    }

    return target;
}

void mwmp::ActorSync::clearTarget(mwmp::Target& target)
{
    target.isPlayer = false;
    target.refId.clear();
    target.refNum = -1;
    target.mpNum = -1;

    target.name.clear();
}

bool mwmp::ActorSync::isEmptyTarget(const mwmp::Target& target)
{
    if (target.isPlayer == false && target.refId.empty())
        return true;

    return false;
}

void mwmp::ActorSync::onDeathAnimationFinished(const MWWorld::Ptr& actor)
{
    mwmp::CellController* cellController = mwmp::Main::get().getCellController();
    if (!cellController->isLocalActor(actor))
        return;
    if (LocalActor* localActor = cellController->getLocalActor(actor))
        localActor->creatureStats.mDeathAnimationFinished = true;
}

bool mwmp::ActorSync::isCopy(const MWWorld::Ptr& actor)
{
    return mwmp::Main::get().getCellController()->isDedicatedActor(actor);
}

void mwmp::ActorSync::onCopyCellChange(const MWWorld::Ptr& actor, MWWorld::CellStore* cell)
{
    mwmp::CellController* cellController = mwmp::Main::get().getCellController();
    if (!cellController->isDedicatedActor(actor))
        return;
    if (mwmp::DedicatedActor* copy = cellController->getDedicatedActor(actor))
        copy->cell = cell->getCell()->getEsm3();
}
