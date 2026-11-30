#include "LuaHooks.hpp"

#include <set>
#include <string>

#include <components/openmw-mp/TimedLog.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/containerstore.hpp"
#include "../mwworld/ptr.hpp"

#include "CellController.hpp"
#include "LocalPlayer.hpp"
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
    const Decision decision = decide(ptr.getCell(), "teleport");
    if (decision == Decision::KeepLocal)
        return;
    if (decision == Decision::Echo)
    {
        // Another client shares this write: a new object would be doubled by its echo, so the local copy goes
        if (isLocalOnly(ptr))
            MWBase::Environment::get().getWorld()->deleteObject(ptr);
        return;
    }

    if (isLocalOnly(ptr))
    {
        // New object in the world: placement request to the server, which sends it back to everyone (sender included)
        // with its network number; the local copy is removed so that it is not doubled (like PlaceAt in mwscript)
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
        MWBase::Environment::get().getWorld()->deleteObject(ptr);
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
    else
        warnOnce("teleport of an existing object to another cell is not synchronized");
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
