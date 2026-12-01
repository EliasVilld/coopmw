#include "LuaHooks.hpp"

#include <chrono>
#include <set>
#include <string>
#include <vector>

#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/containerstore.hpp"
#include "../mwworld/ptr.hpp"
#include "../mwworld/worldmodel.hpp"

#include "CellController.hpp"
#include "LocalPlayer.hpp"
#include "MechanicsHelper.hpp"
#include "Main.hpp"
#include "Networking.hpp"
#include "ObjectList.hpp"
#include "PlayerList.hpp"

namespace
{
    constexpr const char* sLuaOrigin = "OpenMW Lua";

    bool isOnline()
    {
        return mwmp::Main::isConnected() && mwmp::Main::get().getLocalPlayer()->isLoggedIn();
    }

    // One warning per kind of write (a mod writing every frame does not flood the log)
    void warnOnce(const std::string& what)
    {
        static std::set<std::string> warned;
        if (warned.insert(what).second)
            LOG_MESSAGE_SIMPLE(TimedLog::LOG_WARN, "Lua (P28): %s", what.c_str());
    }

    mwmp::LuaHooks::Origin sOrigin = mwmp::LuaHooks::Autonomous;

    // What to do with a write made by Lua in this cell, given the origin of the running code
    enum class Decision
    {
        Send,      // this client shares the write
        Echo,      // another client shares it: the change comes back from the server
        KeepLocal, // offline, or nobody can share it: local only, as in single player
    };

    Decision decide(const MWWorld::CellStore* cell, const char* what)
    {
        if (!isOnline() || cell == nullptr)
            return Decision::KeepLocal;
        switch (sOrigin)
        {
            case mwmp::LuaHooks::LocalPlayer:
                return Decision::Send;
            case mwmp::LuaHooks::RemotePlayer:
                return Decision::Echo;
            default:
                break;
        }
        mwmp::CellController* cellController = mwmp::Main::get().getCellController();
        const ESM::Cell& esmCell = cell->getCell()->getEsm3();
        if (!cellController->isActiveWorldCell(esmCell))
        {
            // No player has this cell loaded through this client: nobody holds its authority
            warnOnce(std::string(what) + " by autonomous Lua logic kept local: the cell is not active");
            return Decision::KeepLocal;
        }
        return cellController->hasLocalAuthority(esmCell) ? Decision::Send : Decision::Echo;
    }

    bool shouldShare(const MWWorld::CellStore* cell, const char* what)
    {
        return decide(cell, what) == Decision::Send;
    }

    // Object unknown to the server: neither a content file reference nor a server-assigned number
    bool isLocalOnly(const MWWorld::Ptr& ptr)
    {
        return ptr.getCellRef().getMpNum() == 0 && !ptr.getCellRef().hasContentFile();
    }

    mwmp::ObjectList* newObjectList()
    {
        mwmp::ObjectList* objectList = mwmp::Main::get().getNetworking()->getObjectList();
        objectList->reset();
        objectList->packetOrigin = mwmp::CLIENT_SCRIPT_GLOBAL;
        objectList->originClientScript = sLuaOrigin;
        return objectList;
    }

    // Container whose changes go through ID_CONTAINER: not the local player (player inventory packets), not another
    // player (their inventory belongs to their client), and placed in a cell
    bool isSharedContainer(const MWWorld::Ptr& container)
    {
        if (container.isEmpty() || !container.isInCell())
            return false;
        if (container == MWMechanics::getPlayer())
            return false;
        if (container.getClass().isActor() && mwmp::PlayerList::isDedicatedPlayer(container))
        {
            warnOnce("change to another player's inventory kept local");
            return false;
        }
        return true;
    }

    // P107: objects created by Lua on this client, kept until the server's echo of their placement or spawn
    struct PendingEcho
    {
        ESM::RefNum refNum;
        std::chrono::steady_clock::time_point deadline;
    };
    std::vector<PendingEcho> sPendingEchoes;
    // The echo of another client's placement can differ: autonomous logic often places relative to a player, whose
    // position is not exactly the same on every client
    constexpr float sAdoptRadius = 256.f;
    constexpr std::chrono::seconds sEchoTimeout{ 5 };

    void waitForEcho(const MWWorld::Ptr& ptr)
    {
        MWBase::Environment::get().getWorldModel()->registerPtr(ptr);
        sPendingEchoes.push_back({ ptr.getCellRef().getRefNum(), std::chrono::steady_clock::now() + sEchoTimeout });
    }

    // P108: stacks lowered by Lua since the last frame, shared by update()
    std::vector<ESM::RefNum> sReducedStacks;

    // P108: the object leaves the server's world where it was (deletion in sourceCell) and comes back as a new placement
    // where it is now, with its current count: no 0.8.1 packet changes the count or the cell of a placed object (as a
    // pickup followed by a drop). The local copy gives way to the echo: kept, adopting it, when the server numbered it
    // and it stays in an active cell (P107: the mod's handle stays valid); removed when it comes from a content file
    // (the echo of the deletion finds it by its reference number) or lies in a cell this client does not run
    void sendReplacement(const MWWorld::Ptr& ptr, const MWWorld::CellStore* sourceCell)
    {
        if (::MechanicsHelper::netId(ptr.getCellRef().getRefId()).find("$dynamic") != std::string::npos)
        {
            warnOnce("change of the count or cell of an object with an unsynchronized record kept local");
            return;
        }
        mwmp::ObjectList* objectList = newObjectList();
        objectList->addObjectGeneric(ptr);
        objectList->cell = sourceCell->getCell()->getEsm3();
        objectList->sendObjectDelete();

        objectList = newObjectList();
        objectList->addObjectPlace(ptr);
        objectList->baseObjects.back().refNum = 0; // a new placement: the server gives the number
        objectList->baseObjects.back().mpNum = 0;
        objectList->sendObjectPlace();

        MWBase::World* world = MWBase::Environment::get().getWorld();
        if (ptr.getCellRef().hasContentFile() || !world->isCellActive(ptr.getCell()->getCell()->getEsm3()))
            world->deleteObject(ptr);
        else
        {
            ptr.getCellRef().setMpNum(0);
            waitForEcho(ptr);
        }
    }

    void sendContainerChange(const MWWorld::Ptr& container, const MWWorld::Ptr& item, int count, bool add)
    {
        mwmp::ObjectList* objectList = newObjectList();
        objectList->cell = container.getCell()->getCell()->getEsm3();
        objectList->action = add ? mwmp::BaseObjectList::ADD : mwmp::BaseObjectList::REMOVE;
        objectList->containerSubAction = mwmp::BaseObjectList::NONE;
        mwmp::BaseObject baseObject = objectList->getBaseObjectFromPtr(container);
        objectList->addContainerItem(baseObject, item, add ? count : 0, add ? 0 : count);
        objectList->addBaseObject(baseObject);
        objectList->sendContainer();
    }
}

void mwmp::LuaHooks::objectTeleported(const MWWorld::Ptr& ptr, const MWWorld::CellStore* sourceCell)
{
    if (ptr.isEmpty() || !ptr.isInCell())
        return;
    // P108: a known object leaving its cell is shared by whoever shares the cell it leaves
    const bool changesCell = !isLocalOnly(ptr) && sourceCell != nullptr && sourceCell != ptr.getCell();
    const Decision decision = decide(changesCell ? sourceCell : ptr.getCell(), "teleport");
    if (decision == Decision::KeepLocal)
        return;
    if (decision == Decision::Echo)
    {
        // Another client shares this write: a new object waits for its echo, which it adopts (P107)
        if (isLocalOnly(ptr))
            waitForEcho(ptr);
        return;
    }

    if (isLocalOnly(ptr))
    {
        // New object in the world: placement request to the server, which sends it back to everyone (sender included)
        // with its network number. Unlike PlaceAt in mwscript, the local object is kept and adopts the echo (P107):
        // a Lua mod keeps a handle on it (scripts added, scale, id saved)
        mwmp::ObjectList* objectList = newObjectList();
        if (ptr.getClass().isActor())
        {
            objectList->addObjectSpawn(ptr);
            if (objectList->baseObjects.empty())
                return;
            objectList->sendObjectSpawn();
        }
        else
        {
            objectList->addObjectPlace(ptr);
            if (objectList->baseObjects.empty())
                return; // object with an unsynchronized record: stays local
            objectList->sendObjectPlace();
        }
        waitForEcho(ptr);
        return;
    }

    if (sourceCell == ptr.getCell())
    {
        mwmp::ObjectList* objectList = newObjectList();
        objectList->addObjectMove(ptr);
        objectList->sendObjectMove();
        objectList = newObjectList();
        objectList->addObjectRotate(ptr);
        objectList->sendObjectRotate();
    }
    else if (ptr.getClass().isActor())
        warnOnce("teleport of an existing actor to another cell is not synchronized");
    else
        sendReplacement(ptr, sourceCell); // P108
}

void mwmp::LuaHooks::objectStateChanged(const MWWorld::Ptr& ptr, bool enabled)
{
    if (ptr.isEmpty() || !ptr.isInCell() || isLocalOnly(ptr) || !shouldShare(ptr.getCell(), "enable/disable"))
        return;

    const short state = enabled ? MWWorld::RefData::StateCommunication::Enabled
                                : MWWorld::RefData::StateCommunication::Disabled;
    if (ptr.getRefData().getLastCommunicatedState() == state)
        return; // already sent (same anti-spam guard as mwscript)
    ptr.getRefData().setLastCommunicatedState(state);

    mwmp::ObjectList* objectList = newObjectList();
    objectList->addObjectState(ptr, enabled);
    objectList->sendObjectState();
}

void mwmp::LuaHooks::objectScaled(const MWWorld::Ptr& ptr, float scale)
{
    if (ptr.isEmpty() || !ptr.isInCell() || isLocalOnly(ptr) || !shouldShare(ptr.getCell(), "setScale"))
        return;
    if (ptr.getClass().isActor() && mwmp::PlayerList::isDedicatedPlayer(ptr))
    {
        warnOnce("scale of another player kept local (only the server can change it)");
        return;
    }

    mwmp::ObjectList* objectList = newObjectList();
    objectList->addObjectScale(ptr, scale);
    objectList->sendObjectScale();
}

void mwmp::LuaHooks::objectDeleted(const MWWorld::Ptr& ptr)
{
    if (ptr.isEmpty() || !ptr.isInCell() || isLocalOnly(ptr) || !shouldShare(ptr.getCell(), "remove"))
        return;
    if (ptr.getRefData().getLastCommunicatedState() == MWWorld::RefData::StateCommunication::Deleted)
        return;
    ptr.getRefData().setLastCommunicatedState(MWWorld::RefData::StateCommunication::Deleted);

    mwmp::ObjectList* objectList = newObjectList();
    objectList->addObjectGeneric(ptr);
    objectList->sendObjectDelete();
}

void mwmp::LuaHooks::objectCountReduced(const MWWorld::Ptr& ptr)
{
    if (ptr.isEmpty() || !ptr.isInCell() || ptr.getContainerStore() != nullptr || !ptr.getCellRef().getRefNum().isSet()
        || isLocalOnly(ptr) || !shouldShare(ptr.getCell(), "partial removal of a stack"))
        return;
    sReducedStacks.push_back(ptr.getCellRef().getRefNum());
}

void mwmp::LuaHooks::containerItemAdded(const MWWorld::Ptr& container, const MWWorld::Ptr& item, int count)
{
    if (count <= 0 || !isSharedContainer(container) || !shouldShare(container.getCell(), "moveInto"))
        return;
    sendContainerChange(container, item, count, true);
}

void mwmp::LuaHooks::containerItemRemoved(const MWWorld::Ptr& item, int count)
{
    MWWorld::ContainerStore* store = item.getContainerStore();
    if (count <= 0 || store == nullptr)
        return;
    const MWWorld::Ptr& container = store->getPtr();
    if (!isSharedContainer(container) || !shouldShare(container.getCell(), "remove from a container"))
        return;
    sendContainerChange(container, item, count, false);
}

bool mwmp::LuaHooks::hasAuthority(const MWWorld::CellStore* cell)
{
    if (!isOnline())
        return true;
    if (cell == nullptr)
        return false;
    mwmp::CellController* cellController = mwmp::Main::get().getCellController();
    const ESM::Cell& esmCell = cell->getCell()->getEsm3();
    return cellController->isActiveWorldCell(esmCell) && cellController->hasLocalAuthority(esmCell);
}

bool mwmp::LuaHooks::isRemotePlayerObject(const MWWorld::Ptr& ptr)
{
    return PlayerList::isDedicatedPlayerObject(ptr);
}

mwmp::LuaHooks::Origin mwmp::LuaHooks::currentOrigin()
{
    return sOrigin;
}

mwmp::LuaHooks::Origin mwmp::LuaHooks::originOfActor(const MWWorld::Ptr& actor)
{
    if (actor.isEmpty())
        return Autonomous;
    if (actor == MWMechanics::getPlayer())
        return LocalPlayer;
    if (actor.getClass().isActor() && mwmp::PlayerList::isDedicatedPlayer(actor))
        return RemotePlayer;
    return Autonomous;
}

mwmp::LuaHooks::Origin mwmp::LuaHooks::originOfScripts(const MWWorld::Ptr& owner)
{
    // Only the local player has player scripts on this client (remote players have no Lua scripts, P5)
    return !owner.isEmpty() && owner == MWMechanics::getPlayer() ? LocalPlayer : Autonomous;
}

mwmp::LuaHooks::OriginScope::OriginScope(unsigned char origin)
    : mPrevious(sOrigin)
{
    sOrigin = origin <= RemotePlayer ? static_cast<Origin>(origin) : Autonomous;
}

mwmp::LuaHooks::OriginScope::~OriginScope()
{
    sOrigin = mPrevious;
}

std::function<void()> mwmp::LuaHooks::bindOrigin(std::function<void()> action)
{
    return [origin = sOrigin, action = std::move(action)] {
        OriginScope scope(origin);
        action();
    };
}

void mwmp::LuaHooks::reset()
{
    sPendingEchoes.clear();
    sReducedStacks.clear();
}

bool mwmp::LuaHooks::adoptEcho(MWWorld::CellStore* cell, const mwmp::BaseObject& baseObject)
{
    if (sPendingEchoes.empty() || baseObject.mpNum == 0)
        return false;
    MWWorld::WorldModel* worldModel = MWBase::Environment::get().getWorldModel();
    const ESM::RefId refId = ESM::RefId::stringRefId(baseObject.refId);
    const osg::Vec3f echoPosition = baseObject.position.asVec3();
    auto best = sPendingEchoes.end();
    MWWorld::Ptr bestPtr;
    float bestDistance = sAdoptRadius;
    for (auto it = sPendingEchoes.begin(); it != sPendingEchoes.end(); ++it)
    {
        const MWWorld::Ptr ptr = worldModel->getPtr(it->refNum);
        if (ptr.isEmpty() || ptr.getCell() != cell || ptr.getCellRef().getMpNum() != 0 || ptr.getCellRef().getCount() == 0
            || ptr.getCellRef().getRefId() != refId)
            continue;
        const float distance = (ptr.getRefData().getPosition().asVec3() - echoPosition).length();
        if (distance <= bestDistance)
        {
            best = it;
            bestPtr = ptr;
            bestDistance = distance;
        }
    }
    if (best == sPendingEchoes.end())
        return false;
    sPendingEchoes.erase(best);

    bestPtr.getCellRef().setMpNum(baseObject.mpNum);
    MWBase::World* world = MWBase::Environment::get().getWorld();
    // Every client keeps the position and rotation shared through the server
    if (bestDistance > 0.01f)
        bestPtr = world->moveObject(bestPtr, cell, echoPosition);
    const ESM::Position& position = bestPtr.getRefData().getPosition();
    if (position.rot[0] != baseObject.position.rot[0] || position.rot[1] != baseObject.position.rot[1]
        || position.rot[2] != baseObject.position.rot[2])
        world->rotateObject(bestPtr, baseObject.position.asRotationVec3(), MWBase::RotationFlag_none);
    LOG_APPEND(TimedLog::LOG_INFO, "-- Lua object %s adopted the echo %u (moved by %.1f)", baseObject.refId.c_str(),
        baseObject.mpNum, bestDistance);
    return true;
}

void mwmp::LuaHooks::update()
{
    MWWorld::WorldModel* worldModel = MWBase::Environment::get().getWorldModel();
    if (!sReducedStacks.empty())
    {
        const std::vector<ESM::RefNum> stacks = std::move(sReducedStacks);
        sReducedStacks.clear();
        for (const ESM::RefNum& refNum : stacks)
        {
            const MWWorld::Ptr ptr = worldModel->getPtr(refNum);
            // Skipped: already shared this frame (local-only after its first replacement), removed, or deleted through
            // another hook
            if (ptr.isEmpty() || !ptr.isInCell() || ptr.getCellRef().getCount() <= 0 || isLocalOnly(ptr)
                || ptr.getRefData().getLastCommunicatedState() == MWWorld::RefData::StateCommunication::Deleted)
                continue;
            sendReplacement(ptr, ptr.getCell());
        }
    }

    if (sPendingEchoes.empty())
        return;
    const auto now = std::chrono::steady_clock::now();
    for (auto it = sPendingEchoes.begin(); it != sPendingEchoes.end();)
    {
        if (it->deadline > now)
        {
            ++it;
            continue;
        }
        const MWWorld::Ptr ptr = worldModel->getPtr(it->refNum);
        it = sPendingEchoes.erase(it);
        if (ptr.isEmpty() || !ptr.isInCell() || ptr.getCellRef().getMpNum() != 0 || ptr.getCellRef().getCount() == 0)
            continue;
        // No echo: the server refused the placement, or this client made the object differently from the one that
        // shared it (it would double the shared one): as before P107, the local copy goes
        warnOnce("object created without an echo from the server removed ("
            + ptr.getCellRef().getRefId().toDebugString() + ")");
        MWBase::Environment::get().getWorld()->deleteObject(ptr);
    }
}
